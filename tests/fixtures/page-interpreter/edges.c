/* What happens at the edges of the taken page: an instruction that starts on the page
 * before it, more threads than the interpreter has room for, and a thread that arrives while the page
 * is given back.  Usage: edges LIBRARY */
#define _DARWIN_C_SOURCE
#include <dlfcn.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include "page_interp.h"

#define PAGE ((uint8_t *)0x146A13000)
#define THREADS 40

static const struct cyder_page_interp_ops *ops;
static _Atomic int restored;

static int try_lock( void ) { return 1; }
static void unlock( void ) { }
static int page_prot( void *addr ) { return PROT_READ | PROT_WRITE | PROT_EXEC; }

static void restore( void *addr )
{
    usleep( 2000 );     /* let the other threads run into the page first */
    mprotect( (void *)((uintptr_t)addr & ~4095ul), 4096, PROT_READ | PROT_WRITE | PROT_EXEC );
    restored++;
}

static void handler( int sig, siginfo_t *info, void *context )
{
    if (ops->fault( context, info, (void *)pthread_self() )) return;
    static const char msg[] = "FAIL: a fault was not handled\n";
    write( 1, msg, sizeof(msg) - 1 );
    _exit( 1 );
}

static void use_signal_stack(void)
{
    stack_t stack = { .ss_size = 1 << 18, .ss_sp = malloc( 1 << 18 ) };
    sigaltstack( &stack, NULL );
}

static _Atomic int waiting;

static void *thread_main( void *arg )
{
    long i, sum = 0;

    use_signal_stack();
    waiting++;
    while (waiting < THREADS) sched_yield();
    for (i = 0; i < 200; i++) sum += ((int (*)(void))(PAGE + 0x100))();
    return (void *)sum;
}

int main( int argc, char **argv )
{
    static const struct cyder_page_interp_host host = { CYDER_PAGE_INTERP_VERSION, page_prot, restore, try_lock, unlock };
    static const uint8_t return_42[] = { 0xb8, 42, 0, 0, 0, 0xc3 };
    struct sigaction action = { 0 };
    pthread_t threads[THREADS];
    cyder_page_interp_start_func start;
    void *library;
    int i, result;

    if (argc < 2 || !(library = dlopen( argv[1], RTLD_NOW ))) return 2;
    mmap( PAGE - 0x3000, 0x8000, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0 );
    memcpy( PAGE - 2, return_42, sizeof(return_42) );
    memcpy( PAGE + 0x100, return_42, sizeof(return_42) );
    use_signal_stack();
    action.sa_sigaction = handler;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigaction( SIGSEGV, &action, NULL );
    sigaction( SIGBUS, &action, NULL );
    setenv( "CYDER_PAGE_INTERP_PAGE", "146A13000", 1 );
    start = (cyder_page_interp_start_func)dlsym( library, "cyder_page_interp_start" );
    if (!start || !(ops = start( &host ))) return 2;

    result = ((int (*)(void))(PAGE - 2))();
    printf( "instruction that starts on the page before: %d (want 42)\n", result );
    if (result != 42) return 1;

    for (i = 0; i < THREADS; i++) pthread_create( &threads[i], NULL, thread_main, NULL );
    for (i = 0; i < THREADS; i++)
    {
        void *sum;
        pthread_join( threads[i], &sum );
        if ((long)sum != 200 * 42) { printf( "FAIL: thread %d got %ld\n", i, (long)sum ); return 1; }
    }
    printf( "%d threads: all right, page given back %d time(s) (want at least 1)\n", THREADS, restored );
    return restored < 1;
}
