/* Code on the taken page that changes at a bad moment, and code at the end of the page.
 * Usage: changes LIBRARY */
#define _DARWIN_C_SOURCE
#include <dlfcn.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include "page_interp.h"

#define PAGE ((uint8_t *)0x146A13000)
#define RWX (PROT_READ | PROT_WRITE | PROT_EXEC)

static const struct cyder_page_interp_ops *ops;
static uint8_t *change;     /* change this number at the n-th time the library asks for a protection */
static int countdown, restored, next_page = RWX;

static int try_lock( void ) { return 1; }
static void unlock( void ) { }

/* As if another thread of the program did it: the library asks while it copies code. */
static int page_prot( void *addr )
{
    if (countdown && !--countdown) *(int *)change = 2;
    return (uintptr_t)addr - (uintptr_t)PAGE - 4096 < 4096 ? next_page : RWX;
}

static void restore( void *addr )
{
    restored++;
    mprotect( PAGE, 4096, RWX );
}

static void handler( int sig, siginfo_t *info, void *context )
{
    if (ops->fault( context, info, (void *)0x1234 )) return;
    static const char msg[] = "FAIL: a fault was not handled\n";
    write( 1, msg, sizeof(msg) - 1 );
    _exit( 1 );
}

static int call( uint8_t *code ) { return ((int (*)(void))code)(); }

int main( int argc, char **argv )
{
    static const struct cyder_page_interp_host host = { CYDER_PAGE_INTERP_VERSION, page_prot, restore, try_lock, unlock };
    /* mov eax,1; then seven times add ecx,0; ret */
    static const uint8_t number[] = { 0xb8, 1, 0, 0, 0, 0x83, 0xc1, 0, 0x83, 0xc1, 0, 0x83, 0xc1, 0, 0x83, 0xc1, 0, 0x83, 0xc1, 0,
                                      0x83, 0xc1, 0, 0x83, 0xc1, 0, 0xc3 };
    /* movdqu xmm0,[rip+25]; pcmpeqd xmm1,xmm1; lea rdi,[rip+4]; maskmovdqu xmm0,xmm1; mov eax,1; ret; nops; then: mov eax,2; ret; nops */
    static const uint8_t masked[] = { 0xf3, 0x0f, 0x6f, 0x05, 31, 0, 0, 0, 0x66, 0x0f, 0x76, 0xc9, 0x48, 0x8d, 0x3d, 4, 0, 0, 0,
        0x66, 0x0f, 0xf7, 0xc1, 0xb8, 1, 0, 0, 0, 0xc3, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90,
        0xb8, 2, 0, 0, 0, 0xc3, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 };
    static const uint8_t return_42[] = { 0xb8, 42, 0, 0, 0, 0xc3 };
    stack_t stack = { .ss_size = 1 << 18, .ss_sp = malloc( 1 << 18 ) };
    struct sigaction action = { 0 };
    cyder_page_interp_start_func start;
    void *library;
    int i, bad = 0, missed = 0, got;

    setbuf( stdout, NULL );
    if (argc < 2 || !(library = dlopen( argv[1], RTLD_NOW ))) return 2;
    mmap( PAGE - 0x3000, 0x8000, RWX, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0 );
    sigaltstack( &stack, NULL );
    action.sa_sigaction = handler;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigaction( SIGSEGV, &action, NULL );
    sigaction( SIGBUS, &action, NULL );
    setenv( "CYDER_PAGE_INTERP_PAGE", "146A13000", 1 );
    start = (cyder_page_interp_start_func)dlsym( library, "cyder_page_interp_start" );
    if (!start || !(ops = start( &host ))) return 2;

    for (i = 1; i <= 40; i++)
    {
        uint8_t *code = PAGE + i * 64;
        memcpy( code, number, sizeof(number) );
        change = code + 1;
        countdown = i;
        call( code );       /* may still give the old number */
        countdown = 0;
        if (call( code ) != *(int *)change) missed++;
    }
    printf( "changes missed for good while code was copied: %d of 40 (want 0)\n", missed );
    bad |= missed != 0;

    memcpy( PAGE, masked, sizeof(masked) );
    got = call( PAGE );
    printf( "code written by maskmovdqu just before it runs: %d (want 2)\n", got );
    bad |= got != 2;

    memcpy( PAGE + 4096 - sizeof(return_42), return_42, sizeof(return_42) );
    next_page = 0;
    mprotect( PAGE + 4096, 4096, PROT_NONE );
    got = call( PAGE + 4096 - sizeof(return_42) );
    printf( "last instruction before memory that cannot be read: %d (want 42)\n", got );
    bad |= got != 42;

    printf( "times the page was given back: %d (want 0)\n", restored );
    return bad | !!restored;
}
