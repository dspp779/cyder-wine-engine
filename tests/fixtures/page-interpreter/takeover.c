/* How the library takes the block and gives it back, without Wine.
 * Usage: takeover LIBRARY fixed|shared|quiet|freed|part|killed|none
 *   fixed: single steps, a write to the running instruction, and protection changes
 *   shared: two threads run on one page, and still do when the time is over; Rosetta aborts
 *           if a page stops being executable while another thread is on it
 *   quiet: nobody uses the block any more: it is given back before the time is over
 *   freed: the program frees the block while it is taken
 *   part:  the program frees one page of it
 *   killed: a thread is ended while the library copies code for it
 *   none: no memory that is writable and executable */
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
#include <time.h>
#include <unistd.h>
#include "page_interp.h"

#define BASE ((uint8_t *)0x146A10000)
#define PAGE_A (BASE + 0x3000)
#define PAGE_B (BASE + 0x6000)
#define RWX (PROT_READ | PROT_WRITE | PROT_EXEC)

static const struct cyder_page_interp_ops *ops;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static _Atomic int prot_seen = RWX, restored, traps, faults, declined, stop;
static _Thread_local int die_at;        /* end this thread when the library asks for a protection so many times more */

static int try_lock( void ) { return !pthread_mutex_trylock( &lock ); }
static void unlock( void ) { pthread_mutex_unlock( &lock ); }

static int page_prot( void *addr )
{
    if (die_at && !--die_at) pthread_exit( NULL );
    if ((uintptr_t)addr - (uintptr_t)BASE >= 0x8000) return 0;      /* not the program's memory */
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

static double now( void )
{
    struct timespec t;
    clock_gettime( CLOCK_MONOTONIC, &t );
    return t.tv_sec + t.tv_nsec / 1e9;
}

static double start_time;
static void wait_until( double seconds ) { while (now() - start_time < seconds) usleep( 1000 ); }

/* What slow_code counts must be right, whether it ran from copies or not. While a page runs without copies, Rosetta
 * takes its write permission away for moments: then only the execute permission can be checked. */
static _Atomic long wrong_counts;
static _Atomic long calls;

static void *run( void *code )
{
    unsigned int count = 0;

    use_signal_stack();
    while (!stop)
    {
        ((void (*)(void))code)();
        count += *(unsigned int *)((uint8_t *)code + 1);
        if (*(unsigned int *)((uint8_t *)code + 0x10b) != count) wrong_counts++;
        calls++;
    }
    return NULL;
}

static int test_shared( void )
{
    uint8_t *small = mmap( NULL, 0x4000, RWX, MAP_PRIVATE | MAP_ANON, -1, 0 );
    pthread_t a, b, c;
    long before;
    int bad = 0;

    memcpy( PAGE_A + 0x400, slow_code, sizeof(slow_code) );
    *(int *)(PAGE_A + 1) = *(int *)(PAGE_A + 0x401) = *(int *)(PAGE_B + 1) = 50;
    pthread_create( &a, NULL, run, PAGE_A );
    pthread_create( &b, NULL, run, PAGE_A + 0x400 );
    pthread_create( &c, NULL, run, PAGE_B );
    wait_until( 2 );
    bad |= check( "protection while it is used", real_prot( PAGE_A ), real_prot( PAGE_A ) == (PROT_READ | PROT_WRITE) );
    ops->protect( BASE, 0x8000, RWX );
    bad |= check( "and after the program asked for it again", real_prot( PAGE_A ), real_prot( PAGE_A ) == (PROT_READ | PROT_WRITE) );
    bad |= check( "protection of other memory", real_prot( small ), real_prot( small ) == RWX );
    bad |= check( "calls so far", calls, calls > 1000 );
    wait_until( 6 );
    bad |= check( "protection when the time is over", real_prot( PAGE_A ), (real_prot( PAGE_A ) & real_prot( PAGE_B ) & PROT_EXEC) != 0 );
    before = calls;
    wait_until( 7 );
    bad |= check( "calls after that", calls - before, calls > before );
    stop = 1;
    pthread_join( a, NULL );
    pthread_join( b, NULL );
    pthread_join( c, NULL );
    bad |= check( "wrong counts", wrong_counts, !wrong_counts );
    return bad;
}

static int test_quiet( void )
{
    int i, bad = 0;

    for (i = 0; i < 100; i++) ((void (*)(void))PAGE_A)();
    bad |= check( "count", *(int *)(PAGE_A + 0x10b), *(int *)(PAGE_A + 0x10b) == 2000000 );
    bad |= check( "protection while it is used", real_prot( PAGE_A ), real_prot( PAGE_A ) == (PROT_READ | PROT_WRITE) );
    wait_until( 4 );
    bad |= check( "protection after a while", real_prot( PAGE_A ), real_prot( PAGE_A ) == RWX );
    return bad;
}

static int test_freed( bool part )
{
    uint8_t *start = part ? PAGE_B : BASE;
    const size_t size = part ? 0x1000 : 0x8000;
    pthread_t a;
    int bad = 0, before;

    *(int *)(PAGE_A + 1) = 50;
    pthread_create( &a, NULL, run, PAGE_A );
    wait_until( 0.5 );
    bad |= check( "protection of the page in use", real_prot( PAGE_A ), real_prot( PAGE_A ) == (PROT_READ | PROT_WRITE) );
    if (!part) { stop = 1; pthread_join( a, NULL ); }
    ops->unmapped( start, size );
    mmap( start, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0 );
    ops->mapped( start, size, PROT_READ | PROT_WRITE );
    ops->protect( start, size, RWX );
    before = restored;
    bad |= check( "protection of new memory at the address", real_prot( PAGE_B ), real_prot( PAGE_B ) == RWX );
    bad |= check( "the rest can run again", real_prot( PAGE_A ), (real_prot( PAGE_A ) & PROT_EXEC) != 0 );
    mprotect( start, size, PROT_READ );
    wait_until( 6 );        /* until the time is over */
    bad |= check( "later changes to the new memory", restored - before, restored == before && real_prot( PAGE_B ) == PROT_READ );
    if (part)
    {
        long before_calls = calls;
        wait_until( 7 );
        bad |= check( "calls after that", calls - before_calls, calls > before_calls );
        stop = 1;
        pthread_join( a, NULL );
    }
    bad |= check( "wrong counts", wrong_counts, !wrong_counts );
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
    wait_until( 0.5 );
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
    mmap( BASE, 0x8000, strcmp( argv[2], "none" ) ? RWX : PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0 );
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
    if (!start) return 2;
    start_time = now();
    ops = start( &host );
    if (!strcmp( argv[2], "none" )) return check( "library not used", 0, !ops );
    if (!ops) return 2;
    if (!strcmp( argv[2], "fixed" )) return test_fixed();
    if (!strcmp( argv[2], "shared" )) return test_shared();
    if (!strcmp( argv[2], "quiet" )) return test_quiet();
    if (!strcmp( argv[2], "killed" )) return test_killed();
    return test_freed( !strcmp( argv[2], "part" ) );
}
