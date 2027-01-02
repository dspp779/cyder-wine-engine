/*
 * Runs a part of the program from copies of its code, because Rosetta would
 * otherwise translate one page of it again and again.
 *
 * Rosetta drops the translation of a 4 KB page when the program writes to it.
 * A program that keeps variables next to running code on one page therefore
 * runs about 19,000 times slower (docs/rosetta-page-interpreter/README.md).
 * Such a page is in memory that is both writable and executable. We take the
 * execute permission away from the largest block of it before the program
 * starts, on the Mac side only, so Rosetta has nothing to drop.  A jump into the
 * block raises a fault, and the fault handler sends the thread to a copy of the
 * code (page_copies.h).  After a few seconds the block gets its permission back.
 * Windows still reports the block as executable and no byte of the program
 * changes.  If some code cannot be copied, the block is given back at once: slow, but right.
 *
 * The permission is never taken away while the program runs: Rosetta aborts if
 * another thread is on the page at that moment.  Giving it back is always safe.
 *
 * Most of this file runs inside a signal handler: no malloc, no stdio.
 */
#define _DARWIN_C_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stdatomic.h>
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

typedef uint8_t u8;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t i8;
typedef int32_t i32;
typedef int64_t i64;

#define PAGE        4096ul
#define MAX_THREADS 32

#define QUIET_SECONDS   2.0     /* without a fault in the block: it is given back */
#define LIMIT_SECONDS   5.0     /* after the start: it is given back even if it is in use. Mabinogi's anti-cheat starts at 9 to 11 s */
#define WAIT_SECONDS    2.0     /* for a thread in our fault handler. It takes microseconds, unless the thread was killed there */

static struct cyder_page_interp_host host;
static int log_fd = -1;

static _Atomic uintptr_t taken_block;    /* the memory without execute permission, or 0 */
static _Atomic uintptr_t released_block; /* the same after it was given back */
static uintptr_t block_size = PAGE;
static double start_time;
static _Atomic long visits;
static uintptr_t signal_entry;          /* where the system starts a signal handler */
static _Atomic int inside;              /* threads in handle_fault(), or looking at the copies in cp_signal() */
static _Atomic int retries;             /* of threads that came to the block while it was given back */
static _Atomic uintptr_t image_start, image_end; /* the module around the block: known to be the program's code */

static void say( const char *format, ... )
{
    char buffer[300];
    va_list args;
    int len;

    if (log_fd == -1) return;
    va_start( args, format );
    len = vsnprintf( buffer, sizeof(buffer), format, args );
    va_end( args );
    if (len >= (int)sizeof(buffer)) len = sizeof(buffer) - 1;
    if (len > 0) (void)!write( log_fd, buffer, len );
}

static double now( void )
{
    struct timespec t;
    clock_gettime( CLOCK_MONOTONIC, &t );
    return t.tv_sec + t.tv_nsec / 1e9;
}


#define FLAG_TF    0x100

/* Stop using the block. False if somebody else did already, or if the memory is gone:
 * then its protection is not ours to restore. */
static bool release( uintptr_t page )
{
    uintptr_t expected = page;

    retries = 0;
    released_block = page;
    return atomic_compare_exchange_strong( &taken_block, &expected, 0 );
}

/* Only adds permissions: safe while threads run there. */
static void restore_all( uintptr_t start )
{
    uintptr_t at;
    for (at = start; at < start + block_size; at += PAGE) host.restore( (void *)at );
}

static void give_up( uintptr_t block, const char *reason, u64 ip )
{
    if (!release( block )) return;
    restore_all( block );
    say( "%.2f s: block given back because of code at %lx: %s\n", now() - start_time, (long)ip, reason );
}

#include "page_copies.h"

static int handle_fault( ucontext_t *context, siginfo_t *info, void *teb )
{
    const uintptr_t ip = context->uc_mcontext->__ss.__rip, addr = (uintptr_t)info->si_addr;
    /* The jump to an instruction failed, or an instruction reaches into the next page.
     * A write to the running instruction has the same address; the processor tells them apart. */
    const bool is_fetch = !(context->uc_mcontext->__es.__err & 2) &&
                          (ip == addr || (addr % PAGE == 0 && addr - ip < 15));
    uintptr_t page;
    int ret = 0;

    /* Another signal came at the same moment: its handler is about to start, and the fault is
     * reported there. Let it run; the thread then faults again at the right place. */
    if (ip == signal_entry && (addr - taken_block < block_size || addr - released_block < block_size || (copies_exist && addr == CP_TRAP)))
        return 1;

    inside++;   /* before reading taken_block and all_copies: see cp_free() */
    page = taken_block;
    if (all_copies[0])
    {
        struct copies *s = find_copies( teb );
        if (in_copies( s, ip ) && cp_is_ours( s, ip ))
        {
            ret = cp_fault( s, context, info, page );
            inside--;
            return ret;
        }
    }
    if (page && addr - page < block_size && (is_fetch || ip - page < block_size))
    {
        /* if the program itself made this page not executable, it is its own fault */
        if (is_fetch && !(host.page_prot( (void *)addr ) & PROT_EXEC)) ;
        else
        {
            const char *failure = context->uc_mcontext->__ss.__rflags & FLAG_TF
                ? "single step" : cp_enter( context, teb, page );      /* only the processor can raise that exception */
            if (failure) give_up( page, failure, ip );
            ret = 1;
        }
    }
    else if (is_fetch && addr - released_block < block_size && (host.page_prot( (void *)addr ) & PROT_EXEC) &&
             retries++ < 10000)
    {
        sched_yield();  /* the block was given back after this thread faulted on it */
        ret = 1;
    }
    inside--;
    return ret;
}

/* Does what mprotect() does, but our block stays without execute permission all the time:
 * another thread could start to run a translated block in between. */
static int set_protection( void *base, size_t size, int prot )
{
    const uintptr_t start = (uintptr_t)base, end = start + size, page = taken_block;
    uintptr_t from, to;

    if (!page || end <= page || start >= page + block_size || !(prot & PROT_EXEC)) return mprotect( base, size, prot );
    from = start > page ? start : page;
    to = end < page + block_size ? end : page + block_size;
    if (mprotect( (void *)from, to - from, prot & ~PROT_EXEC )) return -1;
    if (from > start && mprotect( base, from - start, prot )) return -1;
    if (end > to && mprotect( (void *)to, end - to, prot )) return -1;
    return 0;
}

static bool fixed_block;     /* set by hand, one page: it stays ours whatever the program does with the memory */

/* New memory with this protection. */
static void memory_mapped( void *base, size_t size, int prot )
{
    uintptr_t page = taken_block;

    if (!page || (uintptr_t)base + size <= page || (uintptr_t)base >= page + block_size) return;
    if (fixed_block) mprotect( (void *)page, PAGE, prot & ~PROT_EXEC );
    else if (release( page )) restore_all( page );
}

/* The memory is about to go away; what comes to this address later is not our block. It can be a part of
 * the block: the rest has to run again. */
static void memory_unmapped( void *base, size_t size )
{
    uintptr_t page = taken_block;

    if (!page || (uintptr_t)base + size <= page || (uintptr_t)base >= page + block_size || fixed_block || !release( page )) return;
    restore_all( page );
    say( "%.2f s: block given back, the program frees it\n", now() - start_time );
}


/***********************************************************************
 *           The block
 */

static void find_image( uintptr_t page )
{
    uintptr_t base = page & ~0xfffful;
    int i;

    for (i = 0; i < 0x10000 && base >= 0x10000; i++, base -= 0x10000)
    {
        u8 header[0x400];
        mach_vm_size_t got;
        u32 pe, size;

        if (mach_vm_read_overwrite( mach_task_self(), base, sizeof(header), (mach_vm_address_t)header, &got )) break;
        if (header[0] != 'M' || header[1] != 'Z') continue;
        memcpy( &pe, header + 0x3c, sizeof(pe) );
        if (pe >= sizeof(header) - 0x60 || memcmp( header + pe, "PE\0\0", 4 )) continue;
        memcpy( &size, header + pe + 0x50, sizeof(size) );
        if (page - base >= size) continue;
        image_start = base;
        image_end = base + size;
        return;
    }
    image_start = page - 15;    /* an instruction may start on the page before */
    image_end = page + block_size;
}

/* Gives the block back, and then the memory for the copies */
static void *watch( void *arg )
{
    const uintptr_t block = taken_block;
    long last_visits = 0;
    double last_time = now();

    (void)arg;
    pthread_setname_np( "cyder page watcher" );
    while (taken_block == block)
    {
        const bool late = now() - start_time > LIMIT_SECONDS;
        enum cp_state state;

        if (visits != last_visits)
        {
            last_visits = visits;
            last_time = now();
        }
        if (!late && now() - last_time < QUIET_SECONDS)
        {
            usleep( 100000 );
            continue;
        }
        if ((state = cp_stop()) == CP_BUSY && !late)    /* in the copies all the time, without a fault */
        {
            cp_go_on();
            last_time = now();
            continue;
        }
        if (release( block )) restore_all( block );
        say( "%.2f s: block given back, last used at %.1f s, %ld visits\n", now() - start_time, last_time - start_time, visits );
        if (state == CP_STUCK) cp_go_on();
    }
    cp_free();
    say( "%.2f s: done\n", now() - start_time );
    return NULL;
}

/* Take the largest memory that is writable and executable. Only the program's first thread exists, and it is here. */
static bool take_block( void )
{
    mach_vm_address_t at = 0x10000;
    uintptr_t best = 0, best_size = 0;

    for (;;)
    {
        mach_vm_size_t size;
        vm_region_basic_info_data_64_t info;
        mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
        mach_port_t object;

        if (mach_vm_region( mach_task_self(), &at, &size, VM_REGION_BASIC_INFO_64, (vm_region_info_t)&info, &count, &object ) || at >> 47) break;
        if (info.protection == (PROT_READ | PROT_WRITE | PROT_EXEC) && size > best_size &&
            host.page_prot( (void *)at ) == (PROT_READ | PROT_WRITE | PROT_EXEC))
        {
            best = at;
            best_size = size;
        }
        at += size;
    }
    if (!best) return false;
    block_size = best_size;
    find_image( best );
    if (mprotect( (void *)best, best_size, PROT_READ | PROT_WRITE )) return false;
    taken_block = best;
    say( "block %lx, %lu pages, in the module at %lx\n", best, best_size / PAGE, image_start );
    return true;
}


/***********************************************************************
 *           cyder_page_interp_start
 */
static const struct cyder_page_interp_ops ops = { handle_fault, set_protection, memory_mapped, memory_unmapped };

__attribute__((visibility("default")))
const struct cyder_page_interp_ops *cyder_page_interp_start( const struct cyder_page_interp_host *from_wine )
{
    const char *log = getenv( "CYDER_PAGE_INTERP_LOG" );
    const char *fixed = getenv( "CYDER_PAGE_INTERP_PAGE" );
    pthread_t thread;

    if (from_wine->version != CYDER_PAGE_INTERP_VERSION) return NULL;
    host = *from_wine;
    if (log && *log) log_fd = open( log, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600 );

    start_time = now();
    signal_entry = (uintptr_t)dlsym( RTLD_DEFAULT, "_sigtramp" );
    if (!signal_entry) say( "_sigtramp not found\n" );
    cp_find_wine();

    if (fixed && *fixed)    /* for tests: one known page, never given back because of the time */
    {
        uintptr_t page = strtoull( fixed, NULL, 16 ) & ~(PAGE - 1);

        find_image( page );
        fixed_block = true;
        taken_block = page;
        mprotect( (void *)page, PAGE, PROT_READ | PROT_WRITE );
    }
    else
    {
        if (!take_block())
        {
            say( "no memory that is writable and executable\n" );
            return NULL;
        }
        if (pthread_create( &thread, NULL, watch, NULL ))
        {
            uintptr_t block = taken_block;
            release( block );
            restore_all( block );
            return NULL;
        }
        pthread_detach( thread );
    }
    say( "started in process %d\n", getpid() );
    return &ops;
}
