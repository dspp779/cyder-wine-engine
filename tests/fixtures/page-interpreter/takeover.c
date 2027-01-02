/* How the library takes a page and lets go of it, without Wine.
 * Usage: takeover LIBRARY fixed|late|freed|shared|locked|signals|killed
 *   fixed: single steps, a write to the running instruction, and protection changes
 *   late:  the signal that asks a thread to take its page arrives late
 *   freed: the program frees the page while it is taken
 *   shared: two threads run on the page; Rosetta aborts if one is on it when the other takes it
 *   locked: the same, and the other thread often holds the memory lock when it is paused
 *   signals: signals come for the thread while the library looks for its page
 *   killed: a thread is ended while the library copies code for it */
#define _DARWIN_C_SOURCE
#include <dlfcn.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ucontext.h>
#include <unistd.h>
#include "page_interp.h"

#define BASE ((uint8_t *)0x146A10000)
#define PAGE_A (BASE + 0x3000)
#define PAGE_B (BASE + 0x6000)
#define RWX (PROT_READ | PROT_WRITE | PROT_EXEC)

static const struct cyder_page_interp_ops *ops;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t thread_a, thread_b;
static _Atomic int prot_seen = RWX, restored, taken_a, taken_b, wrong_thread, traps, faults, declined, stop;
static _Thread_local bool owner;
static _Thread_local int die_at;        /* end this thread when the library asks for a protection so many times more */

static int try_lock( void ) { return owner = !pthread_mutex_trylock( &lock ); }
static void unlock( void ) { owner = false; pthread_mutex_unlock( &lock ); }

static int page_prot( void *addr )
{
    if (die_at && !--die_at) pthread_exit( NULL );
    if ((uintptr_t)addr - (uintptr_t)BASE >= 0x8000) return 0;      /* not the program's memory */
    if (owner)      /* called while the page is being taken: by the thread that runs on it? */
    {
        bool is_a = (uintptr_t)addr - (uintptr_t)PAGE_A < 4096;
        if (is_a) taken_a++; else taken_b++;
        if (!pthread_equal( pthread_self(), is_a ? thread_a : thread_b )) wrong_thread++;
    }
    return prot_seen;
}

static void restore( void *addr )
{
    restored++;
    mprotect( (void *)((uintptr_t)addr & ~4095ul), 4096, prot_seen );
}

static void fault_handler( int sig, siginfo_t *info, void *context )
{
    faults++;
    if (ops->fault( context, info, (void *)pthread_self() )) return;
    declined++;
    mprotect( (void *)((uintptr_t)info->si_addr & ~4095ul), 4096, RWX );
}

static void trap_handler( int sig, siginfo_t *info, void *context )
{
    traps++;
    ((ucontext_t *)context)->uc_mcontext->__ss.__rflags &= ~0x100ull;
}

static void use_signal_stack( void )
{
    stack_t stack = { .ss_size = 1 << 18, .ss_sp = malloc( 1 << 18 ) };
    sigaltstack( &stack, NULL );
}

static int real_prot( void *addr )
{
    mach_vm_address_t start = (uintptr_t)addr;
    mach_vm_size_t size;
    vm_region_basic_info_data_64_t info;
    mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
    mach_port_t object;

    if (mach_vm_region( mach_task_self(), &start, &size, VM_REGION_BASIC_INFO_64, (vm_region_info_t)&info, &count, &object )) return -1;
    return start <= (uintptr_t)addr ? info.protection : -1;
}

static int check( const char *what, long got, bool ok )
{
    printf( "%s: %s (%ld)\n", ok ? "ok" : "FAIL", what, got );
    return !ok;
}

static _Atomic int exec_seen;

static void *look_for_exec( void *arg )
{
    while (!stop) if (real_prot( PAGE_A ) & PROT_EXEC) exec_seen++;
    return NULL;
}

static int test_fixed( void )
{
    /* pushfq; or dword [rsp],0x100; popfq; nop; nop; pushfq; and dword [rsp],~0x100; popfq; ret */
    static const uint8_t single_step[] = { 0x9c, 0x81, 0x0c, 0x24, 0, 1, 0, 0, 0x9d, 0x90, 0x90,
                                           0x9c, 0x81, 0x24, 0x24, 0xff, 0xfe, 0xff, 0xff, 0x9d, 0xc3 };
    /* mov byte [rip-7],0xc6; ret: writes to its own first byte */
    static const uint8_t write_self[] = { 0xc6, 0x05, 0xf9, 0xff, 0xff, 0xff, 0xc6, 0xc3 };
    pthread_t thread;
    int i, bad = 0;

    /* first, because a single step gives the page back */
    pthread_create( &thread, NULL, look_for_exec, NULL );
    for (i = 0; i < 20000; i++) ops->protect( BASE, 0x8000, i & 1 ? RWX : PROT_READ | PROT_EXEC );
    stop = 1;
    pthread_join( thread, NULL );
    bad |= check( "times the page was executable during protection changes", exec_seen, !exec_seen );
    bad |= check( "protection before the page", real_prot( PAGE_A - 1 ), real_prot( PAGE_A - 1 ) == RWX );
    bad |= check( "protection of the page", real_prot( PAGE_A ), real_prot( PAGE_A ) == (PROT_READ | PROT_WRITE) );
    bad |= check( "protection after the page", real_prot( PAGE_A + 4096 ), real_prot( PAGE_A + 4096 ) == RWX );

    memcpy( PAGE_A, single_step, sizeof(single_step) );
    ((void (*)(void))PAGE_A)();
    bad |= check( "single steps", traps, traps == 1 );
    bad |= check( "page given back for it", restored, restored == 1 );

    memcpy( PAGE_A, write_self, sizeof(write_self) );
    faults = declined = 0;
    prot_seen = PROT_READ | PROT_EXEC;
    mprotect( PAGE_A, 4096, prot_seen );
    ((void (*)(void))PAGE_A)();
    bad |= check( "faults for a write to the running instruction", faults, faults == 1 && declined == 1 );
    return bad;
}

/* mov ecx,20000; 1: inc dword [rip+0x100]; dec ecx; jnz 1b; ret: what Rosetta is slow at */
static const uint8_t slow_code[] = { 0xb9, 0x20, 0x4e, 0, 0, 0xff, 0x05, 0x00, 0x01, 0, 0, 0xff, 0xc9, 0x75, 0xf6, 0xc3 };

static void block( int how )
{
    sigset_t set;
    sigemptyset( &set );
    sigaddset( &set, SIGUSR2 );
    pthread_sigmask( how, &set, NULL );
}

static double now( void )
{
    struct timespec t;
    clock_gettime( CLOCK_MONOTONIC, &t );
    return t.tv_sec + t.tv_nsec / 1e9;
}

static bool late;

/* If late: "server calls" of 400 to 700 ms, longer than the library waits. The signal
 * then arrives while the library asks the other thread. In between the signal comes through,
 * because the library also uses it to find out where the thread is. */
static void *run( void *page )
{
    unsigned int seed = (uintptr_t)page >> 12;

    *(page == PAGE_A ? &thread_a : &thread_b) = pthread_self();
    use_signal_stack();
    while (!stop)
    {
        double open_end = now() + rand_r( &seed ) % 100 / 1e3, end;

        while (late && !stop && now() < open_end) ((void (*)(void))page)();
        end = now() + 0.4 + rand_r( &seed ) % 300 / 1e3;

        if (late) block( SIG_BLOCK );
        do ((void (*)(void))page)(); while (!stop && now() < end);
        if (late) block( SIG_UNBLOCK );
    }
    return NULL;
}

static int test_late( void )
{
    pthread_t a, b;
    int bad = 0;

    late = true;
    *(int *)(PAGE_A + 1) = *(int *)(PAGE_B + 1) = 500;      /* short calls, to keep to the times in run() */
    pthread_create( &a, NULL, run, PAGE_A );
    pthread_create( &b, NULL, run, PAGE_B );
    sleep( 12 );
    stop = 1;
    pthread_join( a, NULL );
    pthread_join( b, NULL );
    bad |= check( "pages taken by a thread they were not meant for", wrong_thread, !wrong_thread );
    bad |= check( "times a page was taken", taken_a + taken_b, taken_a + taken_b > 0 );
    return bad;
}

static bool use_lock;

/* A second thread that is on page A about half of the time. */
static void *run_sometimes( void *arg )
{
    use_signal_stack();
    while (!stop)
    {
        double end = now() + 0.0005;
        ((void (*)(void))(PAGE_A + 0x400))();
        if (use_lock) pthread_mutex_lock( &lock );
        while (now() < end) ;
        if (use_lock) pthread_mutex_unlock( &lock );
    }
    return NULL;
}

static int test_shared( void )
{
    pthread_t a, b;
    int i, bad = 0;

    memcpy( PAGE_A + 0x400, slow_code, sizeof(slow_code) );
    *(int *)(PAGE_A + 0x401) = 50;
    pthread_create( &a, NULL, run, PAGE_A );
    pthread_create( &b, NULL, run_sometimes, NULL );
    for (i = 0; i < 80 && !taken_a; i++) usleep( 100000 );
    sleep( 1 );
    stop = 1;
    pthread_join( a, NULL );
    pthread_join( b, NULL );
    bad |= check( "times the page was taken", taken_a, taken_a > 0 );
    bad |= check( "pages taken by a thread they were not meant for", wrong_thread, !wrong_thread );
    return bad;
}

static _Atomic int signals;
static void count_signal( int sig ) { signals++; }

static int test_signals( void )
{
    struct sigaction action = { 0 };
    pthread_t a;
    int i;

    action.sa_handler = count_signal;
    action.sa_flags = SA_ONSTACK | SA_RESTART;
    sigaction( SIGUSR1, &action, NULL );
    pthread_create( &a, NULL, run, PAGE_A );
    for (i = 0; i < 20000 && !taken_a; i++)
    {
        usleep( 500 );
        if (thread_a) pthread_kill( thread_a, SIGUSR1 );
    }
    stop = 1;
    pthread_join( a, NULL );
    return check( "page taken in spite of signals", signals, taken_a > 0 && signals > 0 );
}

static int test_freed( void )
{
    pthread_t a;
    int i, bad = 0, before;

    pthread_create( &a, NULL, run, PAGE_A );
    for (i = 0; i < 100 && real_prot( PAGE_A ) != (PROT_READ | PROT_WRITE); i++) usleep( 100000 );
    sleep( 1 );     /* let the detector decide to keep it */
    bad |= check( "protection of the page in use", real_prot( PAGE_A ), real_prot( PAGE_A ) == (PROT_READ | PROT_WRITE) );
    stop = 1;
    pthread_join( a, NULL );
    before = restored;
    pthread_mutex_lock( &lock );
    ops->unmapped( BASE, 0x8000 );
    mmap( BASE, 0x8000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0 );
    ops->mapped( BASE, 0x8000, PROT_READ | PROT_WRITE );
    ops->protect( BASE, 0x8000, RWX );
    pthread_mutex_unlock( &lock );
    bad |= check( "protection of new memory at the address", real_prot( PAGE_A ), real_prot( PAGE_A ) == RWX );
    mprotect( BASE, 0x8000, PROT_READ );
    sleep( 3 );     /* longer than an unused page is kept */
    bad |= check( "later changes to the new memory", restored - before, restored == before && real_prot( PAGE_A ) == PROT_READ );
    return bad;
}

/* The second time is while it copies, the first before that. */
static void *die_on_page( void *arg )
{
    use_signal_stack();
    die_at = 2;
    ((void (*)(void))(PAGE_A + 0x400))();
    return (void *)1;       /* not reached */
}

static _Atomic int called_later;
static void *call_later( void *arg )
{
    use_signal_stack();
    ((void (*)(void))PAGE_A)();
    called_later = 1;
    return NULL;
}

static int test_killed( void )
{
    pthread_t a, b;
    void *result;
    int i, bad = 0;

    memcpy( PAGE_A + 0x400, slow_code, sizeof(slow_code) );
    pthread_create( &a, NULL, run, PAGE_A );
    for (i = 0; i < 100 && real_prot( PAGE_A ) != (PROT_READ | PROT_WRITE); i++) usleep( 100000 );
    sleep( 1 );     /* let the detector decide to keep it */
    pthread_create( &b, NULL, die_on_page, NULL );
    pthread_join( b, &result );
    bad |= check( "thread ended while it was on the page", (long)result, !result && real_prot( PAGE_A ) == (PROT_READ | PROT_WRITE) );
    stop = 1;
    pthread_join( a, NULL );
    for (i = 0; i < 80 && real_prot( PAGE_A ) != RWX; i++) usleep( 100000 );
    bad |= check( "protection of the page later", real_prot( PAGE_A ), real_prot( PAGE_A ) == RWX );
    pthread_create( &b, NULL, call_later, NULL );
    for (i = 0; i < 50 && !called_later; i++) usleep( 100000 );
    bad |= check( "another thread can use the page", called_later, called_later );
    return bad;
}

int main( int argc, char **argv )
{
    static const struct cyder_page_interp_host host = { CYDER_PAGE_INTERP_VERSION, page_prot, restore, try_lock, unlock };
    struct sigaction action = { 0 };
    cyder_page_interp_start_func start;
    void *library;

    setbuf( stdout, NULL );
    if (argc < 3 || !(library = dlopen( argv[1], RTLD_NOW ))) return 2;
    mmap( BASE, 0x8000, RWX, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0 );
    memcpy( PAGE_A, slow_code, sizeof(slow_code) );
    memcpy( PAGE_B, slow_code, sizeof(slow_code) );
    use_signal_stack();
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigaddset( &action.sa_mask, SIGUSR2 );
    action.sa_sigaction = fault_handler;
    sigaction( SIGSEGV, &action, NULL );
    sigaction( SIGBUS, &action, NULL );
    action.sa_sigaction = trap_handler;
    sigaction( SIGTRAP, &action, NULL );
    if (!strcmp( argv[2], "fixed" )) setenv( "CYDER_PAGE_INTERP_PAGE", "146A13000", 1 );
    start = (cyder_page_interp_start_func)dlsym( library, "cyder_page_interp_start" );
    if (!start || !(ops = start( &host ))) return 2;
    if (!strcmp( argv[2], "fixed" )) return test_fixed();
    if (!strcmp( argv[2], "late" )) return test_late();
    use_lock = !strcmp( argv[2], "locked" );
    if (use_lock || !strcmp( argv[2], "shared" )) return test_shared();
    if (!strcmp( argv[2], "signals" )) return test_signals();
    if (!strcmp( argv[2], "killed" )) return test_killed();
    return test_freed();
}
