/*
 * Runs the program from copies of its code while it is on a page that Rosetta
 * would otherwise translate again and again.
 *
 * Rosetta drops the translation of a 4 KB page when the program writes to it.
 * A program that keeps variables next to running code on one page therefore
 * runs about 19,000 times slower (docs/rosetta-page-interpreter/README.md).
 * We take the execute permission away from that page on the Mac side only, so
 * Rosetta has nothing to drop.  The program's first jump into the page raises
 * a fault, and the fault handler sends it to a copy of the code (page_copies.h).
 * Windows still reports the page as executable and no byte of the program
 * changes.  Code that cannot be copied gets the page back: slow, but right.
 *
 * Most of this file runs inside a signal handler: no malloc, no stdio.
 */
#define _DARWIN_C_SOURCE
#include <dlfcn.h>
#include <errno.h>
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
#define MAX_PAGES   32

#define SERVER_BUSY     0.12    /* share of a core Rosetta's exception thread must use */
#define SERVER_QUIET    0.10    /* and what it must drop to for the page to be kept, */
#define VISIT_COST      12e-6   /* not counting the seconds it needs for each fault of ours: 5 to 12 us measured */
#define GIVE_BACK_TICKS 20      /* checks of 0.1 s without a visit */
#define MAX_TRIES       3       /* for a page that did not calm Rosetta: something else may have kept it busy */
#define WATCH_SECONDS   60.0    /* the detector ends this long after a page was given back that we could not run */
#define WATCH_UNUSED    600.0   /* or this long after the start if it never took one */
#define WAIT_SECONDS    2.0     /* for a thread in our fault handler. It takes microseconds, unless the thread was killed there */

static struct cyder_page_interp_host host;
static int log_fd = -1;

static _Atomic uintptr_t taken_page;    /* the page without execute permission, or 0 */
static _Atomic uintptr_t released_page; /* the last page that was given back */
static _Atomic uintptr_t unusable_page; /* the last page we could not run */
static _Atomic long visits;
static uintptr_t signal_entry;          /* where the system starts a signal handler */
static _Atomic int inside;              /* threads in handle_fault(), or looking at the copies in cp_signal() */
static _Atomic int retries;             /* of threads that came to a page while it was given back */
static _Atomic uintptr_t image_start, image_end; /* the module around the page: known to be the program's code */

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

/* Stop using the page. False if somebody else did already, or if the memory is gone:
 * then its protection is not ours to restore. */
static bool release( uintptr_t page )
{
    uintptr_t expected = page;

    retries = 0;
    released_page = page;
    return atomic_compare_exchange_strong( &taken_page, &expected, 0 );
}

/* Give the page back to Rosetta. If we cannot run it at all, the detector will not try it again. */
static void give_up( uintptr_t page, const char *reason, u64 ip, bool for_good )
{
    if (for_good) unusable_page = page;
    if (!release( page )) return;
    host.restore( (void *)page );
    say( "gave up on page %lx at %lx: %s\n", page, (long)ip, reason );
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
    if (ip == signal_entry && (addr - taken_page < PAGE || addr - released_page < PAGE || (copies_exist && addr == CP_TRAP)))
        return 1;

    inside++;   /* before reading taken_page and all_copies: see cp_free() */
    page = taken_page;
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
    if (page && addr - page < PAGE && (is_fetch || ip - page < PAGE))
    {
        /* if the program itself made the page not executable, this is its own fault */
        if (is_fetch && !(host.page_prot( (void *)addr ) & PROT_EXEC)) ;
        else
        {
            const char *failure = context->uc_mcontext->__ss.__rflags & FLAG_TF
                ? "single step" : cp_enter( context, teb, page );      /* only the processor can raise that exception */
            if (failure) give_up( page, failure, ip, !(context->uc_mcontext->__ss.__rflags & FLAG_TF) );
            ret = 1;
        }
    }
    else if (is_fetch && addr - released_page < PAGE && (host.page_prot( (void *)addr ) & PROT_EXEC) &&
             retries++ < 10000)
    {
        sched_yield();  /* the page was given back after this thread faulted on it */
        ret = 1;
    }
    inside--;
    return ret;
}

/* Does what mprotect() does, but our page stays without execute permission all the time:
 * another thread could start to run a translated block in between. */
static int set_protection( void *base, size_t size, int prot )
{
    const uintptr_t start = (uintptr_t)base, page = taken_page;
    size_t before = page - start;

    if (!page || before >= size || !(prot & PROT_EXEC)) return mprotect( base, size, prot );
    if (mprotect( (void *)page, PAGE, prot & ~PROT_EXEC )) return -1;
    if (before && mprotect( base, before, prot )) return -1;
    if (size - before > PAGE && mprotect( (void *)(page + PAGE), size - before - PAGE, prot )) return -1;
    return 0;
}

static bool fixed_page;     /* set by hand: it stays ours whatever the program does with the memory */

/* New memory with this protection. */
static void memory_mapped( void *base, size_t size, int prot )
{
    uintptr_t page = taken_page;

    if (!page || page - (uintptr_t)base >= size) return;
    if (fixed_page) mprotect( (void *)page, PAGE, prot & ~PROT_EXEC );
    else release( page );
}

/* The memory is about to go away; what comes to this address later is not our page. */
static void memory_unmapped( void *base, size_t size )
{
    uintptr_t page = taken_page;

    if (page && page - (uintptr_t)base < size && !fixed_page && release( page ))
        say( "page %lx was freed by the program\n", page );
}


/***********************************************************************
 *           Detector
 */

struct sample { mach_port_t ports[64]; int count; double server_time; };

static void take_sample( struct sample *s )
{
    thread_act_array_t list;
    mach_msg_type_number_t count, i;

    s->count = 0;
    s->server_time = 0;
    if (task_threads( mach_task_self(), &list, &count )) return;
    for (i = 0; i < count; i++)
    {
        thread_extended_info_data_t info;
        mach_msg_type_number_t size = THREAD_EXTENDED_INFO_COUNT;

        if (!thread_info( list[i], THREAD_EXTENDED_INFO, (thread_info_t)&info, &size ) &&
            strstr( info.pth_name, "rosetta.exceptionserver" ))
            s->server_time += (info.pth_user_time + info.pth_system_time) / 1e9;
        else if (s->count < 64 && list[i] != pthread_mach_thread_np( pthread_self() ))
        {
            s->ports[s->count++] = list[i];
            continue;
        }
        mach_port_deallocate( mach_task_self(), list[i] );
    }
    vm_deallocate( mach_task_self(), (vm_address_t)list, count * sizeof(*list) );
}

static void free_sample( struct sample *s )
{
    while (s->count) mach_port_deallocate( mach_task_self(), s->ports[--s->count] );
}

/* share of a core that Rosetta's exception thread uses */
static double server_share( unsigned int ms )
{
    struct sample s;
    double before, start = now();

    take_sample( &s );
    before = s.server_time;
    free_sample( &s );
    usleep( ms * 1000 );
    take_sample( &s );
    free_sample( &s );
    return (s.server_time - before) / (now() - start);
}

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
    image_end = page + PAGE;
}

/* pages that were tried and not kept */
static struct { uintptr_t page; int tries; } tried[MAX_PAGES];
static int tried_count;

static bool is_refused( uintptr_t page )
{
    int i;

    for (i = 0; i < tried_count; i++) if (tried[i].page == page) return tried[i].tries >= MAX_TRIES;
    return false;
}

static void add_tried( uintptr_t page )
{
    int i;

    for (i = 0; i < tried_count && tried[i].page != page; i++) ;
    if (i == tried_count) tried[tried_count++].page = page;
    tried[i].tries = unusable_page == page ? MAX_TRIES : tried[i].tries + 1;
}

/* Taking the permission away while another thread runs a translated block of
 * the page makes Rosetta abort, so the thread that uses the page does it, in a
 * signal handler. The signal can arrive late, because Wine blocks it during server
 * calls. Each request therefore has a number, and only the thread it is for can take it.
 * While it does, all others are paused, and none of them may be on the page. */
enum { IDLE, WANTED, READY, TAKING, TAKEN, FAILED };   /* low bits of request; the rest is the number */
#define PHASE(r)    ((r) & 7)
#define REQUEST(n)  ((n) & ~7u)

static _Atomic unsigned int request;
static _Atomic uintptr_t wanted_page;
static _Atomic(pthread_t) wanted_thread;

/* Wine's memory lock is held, so that it does not change the protection or free the page
 * meanwhile. Wine blocks the signal while a thread holds the lock: we never interrupt the owner. */
static bool take_page( uintptr_t page )
{
    bool taken = false;
    int prot, i;

    for (i = 0; !host.try_lock(); i++)
    {
        if (i == 100) return false;
        sched_yield();
    }
    prot = host.page_prot( (void *)page );
    if ((prot & (PROT_WRITE | PROT_EXEC)) == (PROT_WRITE | PROT_EXEC))
    {
        taken_page = page;
        taken = !mprotect( (void *)page, PAGE, prot & ~PROT_EXEC );
        if (!taken) release( page );
    }
    host.unlock();
    return taken;
}

/* Where is a thread?  It tells us itself, in a signal handler: under Rosetta, thread_get_state()
 * can crash or hang the process when a signal comes for the thread at that moment. */
static _Atomic(pthread_t) asked_thread;
static _Atomic uintptr_t asked_ip;

static uintptr_t ask_position( pthread_t thread )
{
    int i;

    asked_ip = 0;
    asked_thread = thread;
    if (!pthread_kill( thread, SIGUSR2 ))
        for (i = 0; i < 20 && !asked_ip; i++) usleep( 100 );
    asked_thread = NULL;
    return asked_ip;
}

static void take_page_handler( int sig, siginfo_t *info, void *context )
{
    unsigned int current = request;     /* first: the exchange fails if the rest belongs to a later one */
    pthread_t thread = wanted_thread;
    uintptr_t page = wanted_page;
    int saved_errno = errno;

    (void)sig; (void)info;
    if (asked_thread && pthread_equal( asked_thread, pthread_self() ))
        asked_ip = ((ucontext_t *)context)->uc_mcontext->__ss.__rip;
    if (PHASE( current ) == WANTED && pthread_equal( thread, pthread_self() ) &&
        atomic_compare_exchange_strong( &request, &current, REQUEST( current ) | READY ))
    {
        /* wait here, off the page, until the watcher has paused the others or gives up */
        while (PHASE( request ) == READY) ;
        if (PHASE( request ) == TAKING) request = REQUEST( current ) | (take_page( page ) ? TAKEN : FAILED);
    }
    errno = saved_errno;
}

/* Pause all other threads, and let the waiting one take the page if none of them is on it.
 * A paused thread may hold a lock that the taking one needs, in Rosetta or in Wine. We are
 * never paused and take no lock meanwhile, so the pause always ends after PAUSE_MS.
 * Rosetta translates code with a lock of its own, so all of this has to be translated before
 * the first pause: with page 0 every line runs once without effect. */
#define PAUSE_MS 5.0

static bool take_while_paused( uintptr_t page, pthread_t thread )
{
    const mach_port_t self = pthread_mach_thread_np( pthread_self() ), taker = pthread_mach_thread_np( thread );
    static bool paused[256];
    static _Atomic unsigned int practice_request;
    _Atomic unsigned int *const state = page ? &request : &practice_request;
    thread_act_array_t list;
    mach_msg_type_number_t count, i;
    bool is_free = true;
    double end;

    if (task_threads( mach_task_self(), &list, &count )) return false;
    for (i = 0; i < count && i < 256; i++)
    {
        thread_extended_info_data_t info;
        mach_msg_type_number_t size = THREAD_EXTENDED_INFO_COUNT;

        paused[i] = list[i] != self && list[i] != taker &&
                    !thread_info( list[i], THREAD_EXTENDED_INFO, (thread_info_t)&info, &size ) &&
                    !strstr( info.pth_name, "rosetta" );    /* Rosetta's own has to answer faults */
    }
    if (count > 256) is_free = false;
    for (i = 0; i < count && i < 256; i++)
        if (paused[i]) paused[i] = is_free && (!thread_suspend( page ? list[i] : MACH_PORT_NULL ) || !page);
    for (i = 0; is_free && i < count; i++)
    {
        x86_thread_state64_t regs;
        mach_msg_type_number_t size = x86_THREAD_STATE64_COUNT;

        if (!paused[i]) continue;
        if (page)       /* asleep for a while, so not on the page: read no more registers than necessary */
        {
            thread_extended_info_data_t info;
            mach_msg_type_number_t info_size = THREAD_EXTENDED_INFO_COUNT;
            if (!thread_info( list[i], THREAD_EXTENDED_INFO, (thread_info_t)&info, &info_size ) &&
                info.pth_run_state == TH_STATE_WAITING && !info.pth_cpu_usage) continue;
        }
        if (thread_get_state( list[i], x86_THREAD_STATE64, (thread_state_t)&regs, &size ))
        {
            /* A thread that has not run yet has no state. It is paused, so it cannot be on the page. */
            thread_extended_info_data_t info;
            size = THREAD_EXTENDED_INFO_COUNT;
            if (!thread_info( list[i], THREAD_EXTENDED_INFO, (thread_info_t)&info, &size ) && !info.pth_user_time) continue;
            is_free = !page;
        }
        else if (regs.__rip - page < PAGE) is_free = !page;
    }
    end = now() + PAUSE_MS / 1e3;
    if (is_free)
    {
        *state = REQUEST( *state ) | TAKING;
        while (PHASE( *state ) == TAKING && now() < end) ;
    }
    for (i = 0; i < count && i < 256; i++) if (paused[i]) thread_resume( page ? list[i] : MACH_PORT_NULL );
    for (i = 0; i < count; i++) mach_port_deallocate( mach_task_self(), list[i] );
    vm_deallocate( mach_task_self(), (vm_address_t)list, count * sizeof(*list) );
    return page && is_free;
}

/* Ask a thread to take the page. */
static bool request_page( uintptr_t page, pthread_t thread )
{
    unsigned int wanted = (REQUEST( request ) + 8) | WANTED, expected = wanted;
    int i;

    request = REQUEST( wanted ) | IDLE;
    wanted_page = page;
    wanted_thread = thread;
    request = wanted;
    take_while_paused( 0, thread );     /* see there */
    if (!pthread_kill( thread, SIGUSR2 ))
        for (i = 0; i < 200 && PHASE( request ) <= WANTED; i++) usleep( 1000 );
    if (atomic_compare_exchange_strong( &request, &expected, REQUEST( wanted ) | IDLE )) return false;
    for (i = 0; i < 40 && PHASE( request ) == READY; i++) if (!take_while_paused( page, thread )) usleep( 250 );
    if (PHASE( request ) == READY) request = REQUEST( wanted ) | FAILED;
    while (PHASE( request ) == TAKING) usleep( 100 );
    return PHASE( request ) == TAKEN;
}

static bool try_page( uintptr_t page, pthread_t thread, double share_before )
{
    const long visits_before = visits;
    long visits_then;
    double share, start, ours;

    find_image( page );
    if (!request_page( page, thread ))      /* not counted as a try */
    {
        say( "page %lx could not be taken\n", page );
        return false;
    }
    usleep( 20000 );
    visits_then = visits;
    start = now();
    share = server_share( 80 );
    /* every call from outside the module still costs a fault, which Rosetta's thread has to handle */
    ours = (visits - visits_then) * VISIT_COST / (now() - start);
    say( "server %.0f%%, page %lx -> server %.0f%%, up to %.0f%% of that for %ld visits\n",
         share_before * 100, page, share * 100, ours * 100, visits - visits_before );
    if (share - ours < SERVER_QUIET && visits != visits_before && taken_page == page) return true;
    if (release( page )) host.restore( (void *)page );
    add_tried( page );
    return false;
}

struct candidate { uintptr_t page; pthread_t thread; int hits, changes; };

/* Has the thread used a tenth of a core or more since the last call for it? */
static bool is_busy( mach_port_t port, double used )
{
    static struct { mach_port_t port; double used, when; } last[256];
    static int count;
    const double when = now();
    bool busy = false;
    int i;

    for (i = 0; i < count && last[i].port != port; i++) ;
    if (i == 256) i = count = 0;
    if (i < count) busy = used - last[i].used > 0.1 * (when - last[i].when);
    else count++;
    last[i].port = port;
    last[i].used = used;
    last[i].when = when;
    return busy;
}

/* Where do the threads run?  Only pages the program may both write and run. */
static int find_candidates( struct candidate *list )
{
    int count = 0, round, i, j;

    for (round = 0; round < 120; round++)
    {
        struct sample s;

        take_sample( &s );
        for (i = 0; i < s.count; i++)
        {
            thread_extended_info_data_t info;
            mach_msg_type_number_t size = THREAD_EXTENDED_INFO_COUNT;
            pthread_t thread;
            uintptr_t page;

            /* Only busy threads: the signal ends sleep() and the like early. */
            if (thread_info( s.ports[i], THREAD_EXTENDED_INFO, (thread_info_t)&info, &size ) ||
                strstr( info.pth_name, "rosetta" ) || !is_busy( s.ports[i], (info.pth_user_time + info.pth_system_time) / 1e9 )) continue;
            if (!(thread = pthread_from_mach_thread_np( s.ports[i] ))) continue;
            page = ask_position( thread ) & ~(PAGE - 1);
            if (page < 0x10000 || page >> 47) continue;
            if ((host.page_prot( (void *)page ) & (PROT_WRITE | PROT_EXEC)) != (PROT_WRITE | PROT_EXEC)) continue;
            /* by thread too: the one that is there most has to take the page */
            for (j = 0; j < count && (list[j].page != page || list[j].thread != thread); j++) ;
            if (j == MAX_PAGES) continue;
            if (j == count) list[count++] = (struct candidate){ page, thread, 0, 0 };
            list[j].hits++;
        }
        free_sample( &s );
        usleep( 1000 );
    }
    return count;
}

/* The page that Rosetta translates again and again is one whose bytes keep changing. */
static void count_changes( struct candidate *list, int count )
{
    static u8 before[MAX_PAGES][PAGE], after[PAGE];
    bool have[MAX_PAGES];
    mach_vm_size_t got;
    int i, round;

    for (i = 0; i < count; i++)
        have[i] = !mach_vm_read_overwrite( mach_task_self(), list[i].page, PAGE, (mach_vm_address_t)before[i], &got );
    for (round = 0; round < 10; round++)
    {
        usleep( 2000 );
        for (i = 0; i < count; i++)
        {
            if (!have[i] || mach_vm_read_overwrite( mach_task_self(), list[i].page, PAGE, (mach_vm_address_t)after, &got )) continue;
            if (!memcmp( before[i], after, PAGE )) continue;
            list[i].changes++;
            memcpy( before[i], after, PAGE );
        }
    }
}

/* Try the pages that changed most, then those with most samples. Pages that did not change are
 * tried only if none did: a program may write the same values. Returns the page that was kept, or 0. */
static uintptr_t choose_page( double share )
{
    static struct candidate list[MAX_PAGES];
    int count = find_candidates( list ), best, i;
    bool changed = false;

    count_changes( list, count );
    for (i = 0; i < count; i++) if (list[i].changes) changed = true;
    for (i = 0; changed && i < count; i++) list[i].hits = list[i].changes ? list[i].hits + 1000 * list[i].changes : 0;

    while (tried_count < MAX_PAGES)
    {
        for (best = -1, i = 0; i < count; i++)
            if (list[i].hits && (best < 0 || list[i].hits > list[best].hits)) best = i;
        if (best < 0) break;
        list[best].hits = 0;
        if (is_refused( list[best].page )) continue;
        if (try_page( list[best].page, list[best].thread, share )) return list[best].page;
    }
    return 0;
}

static void *watch( void *arg )
{
    double end = now() + WATCH_UNUSED;
    uintptr_t page = 0;     /* the page we took */
    long last_visits = 0;
    int calm = 0;
    bool done = false;

    (void)arg;
    pthread_setname_np( "cyder page watcher" );
    while (!done && now() < end && tried_count < MAX_PAGES)
    {
        double share = server_share( 100 );

        if (!page)
        {
            if (share < SERVER_BUSY) continue;
            if (!(page = choose_page( share ))) continue;
            calm = 0;
            last_visits = visits;
            end = now() + WATCH_SECONDS;
        }
        else if (taken_page != page)    /* given up, or freed by the program */
        {
            add_tried( page );
            page = 0;
        }
        else
        {
            enum cp_state state;

            end = now() + WATCH_SECONDS;
            calm = visits == last_visits ? calm + 1 : 0;
            last_visits = visits;
            if (calm <= GIVE_BACK_TICKS) continue;
            if ((state = cp_stop()) == CP_BUSY)     /* in the copies all the time, without a fault */
            {
                cp_go_on();
                calm = 0;
                continue;
            }
            if (release( page )) host.restore( (void *)page );
            say( "page %lx not used any more, given back after %ld visits\n", page, last_visits );
            /* Rosetta still busy: this was not the page, or not the only one. Keep the memory for the next. */
            done = share < SERVER_BUSY;
            if (!done || state == CP_STUCK) cp_go_on();
            page = 0;
        }
    }
    cp_free();
    say( "detector ended\n" );
    return NULL;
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

    signal_entry = (uintptr_t)dlsym( RTLD_DEFAULT, "_sigtramp" );
    if (!signal_entry) say( "_sigtramp not found\n" );
    cp_find_wine();

    if (fixed && *fixed)    /* for tests: one known page from the start, no detector */
    {
        uintptr_t page = strtoull( fixed, NULL, 16 ) & ~(PAGE - 1);

        find_image( page );
        fixed_page = true;
        taken_page = page;
        mprotect( (void *)page, PAGE, PROT_READ | PROT_WRITE );
    }
    else
    {
        struct sigaction action = { 0 };

        action.sa_sigaction = take_page_handler;
        action.sa_flags = SA_SIGINFO | SA_RESTART | SA_ONSTACK;
        sigfillset( &action.sa_mask );
        if (sigaction( SIGUSR2, &action, NULL ) || pthread_create( &thread, NULL, watch, NULL )) return NULL;
        pthread_detach( thread );
    }
    say( "started in process %d\n", getpid() );
    return &ops;
}
