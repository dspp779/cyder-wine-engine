/*
 * Runs the program from copies of its code, or in an interpreter, while it is on
 * a page that Rosetta would otherwise translate again and again.
 *
 * Rosetta drops the translation of a 4 KB page when the program writes to it.
 * A program that keeps variables next to running code on one page therefore
 * runs about 19,000 times slower (docs/rosetta-page-interpreter/README.md).
 * We take the execute permission away from that page on the Mac side only, so
 * Rosetta has nothing to drop.  The program's first jump into the page raises
 * a fault, and the fault handler sends it to a copy of the code (page_copies.h)
 * or interprets it on the live memory with Blink's x86-64 core.  Windows still reports the page as executable and
 * no byte of the program changes.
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
#include <setjmp.h>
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

#include "blink/endian.h"
#include "blink/flags.h"
#include "blink/machine.h"
#include "blink/rde.h"
#include "blink/x86.h"

#include "page_interp.h"

#define PAGE        4096ul
#define MAX_THREADS 32
#define MAX_PAGES   32

/* The interpreter keeps going until this many instructions in a row ran off
 * the page, so that short calls out of it do not cost a fault each. */
#define STAY_OFF_PAGE   1500
/* It leaves after this many in any case (about 40 ms), because signals such as
 * the one behind GetThreadContext wait until then. */
#define STAY_TOTAL      4000000

#define SERVER_BUSY     0.12    /* share of a core Rosetta's exception thread must use */
#define SERVER_QUIET    0.10    /* and what it must drop to for the page to be kept */
#define GIVE_BACK_TICKS 20      /* checks of 0.1 s without a visit */
#define MAX_TRIES       3       /* for a page that did not calm Rosetta: something else may have kept it busy */
#define WATCH_SECONDS   60.0    /* the detector ends this long after giving a page back */
#define WATCH_UNUSED    600.0   /* or this long after the start if it never took one */

typedef void (*op_func)(P);

void LoadInstruction( struct Machine *, u64 );

static struct cyder_page_interp_host host;
static struct System blink_system;
static int log_fd = -1;

static _Atomic uintptr_t taken_page;    /* the page without execute permission, or 0 */
static _Atomic uintptr_t released_page; /* the last page that was given back */
static _Atomic uintptr_t unusable_page; /* the last page we could not run */
static _Atomic long visits;
static uintptr_t signal_entry;          /* where the system starts a signal handler */
static _Atomic int inside;              /* threads in handle_fault() */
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


/***********************************************************************
 *           Per-thread state
 */

/* A decoded instruction, found by address and compared with the bytes in
 * memory on every use, so self-modifying code stays right. */
struct decoded
{
    u64 pc, bytes[2], mask[2], rde, uimm0;
    i64 disp;
    op_func func;
    u8 len;
    enum { PLAIN, USES_XMM, UNSUPPORTED } kind;
};

#define DECODED_COUNT 65536

struct thread
{
    _Atomic(void *) teb;
    struct decoded *decoded;
    struct Machine m;

    /* registers before the current instruction, to undo it when it faults */
    u8 saved_regs[128], saved_xmm[256];
    u64 saved_ip;
    u32 saved_flags;
    bool xmm_saved;

    /* a fault raised by the program inside an interpreted instruction */
    volatile bool interpreting;
    void *landing_buf[5];
    siginfo_t fault_info;
    int fault_trap, fault_err;

    u64 last_code_page;     /* last page found to be the program's code */
    long instructions;
};

static struct thread *threads;

static struct thread *get_thread( void *teb )
{
    int i;

    for (i = 0; i < MAX_THREADS; i++)
    {
        struct thread *t = &threads[i];
        void *expected = NULL;

        if (t->teb != teb && !atomic_compare_exchange_strong( &t->teb, &expected, teb )) continue;
        if (!t->decoded)
        {
            void *ptr = mmap( NULL, DECODED_COUNT * sizeof(struct decoded), PROT_READ | PROT_WRITE,
                              MAP_PRIVATE | MAP_ANON, -1, 0 );
            if (ptr == MAP_FAILED) return NULL;
            t->decoded = ptr;
            t->m.system = &blink_system;
            t->m.mode = XED_MACHINE_MODE_LONG;
        }
        return t;
    }
    return NULL;
}

/* Give back the memory of all threads once no thread can be using it. New ones
 * come in only while a page is taken. */
static bool free_threads( void )
{
    int i;

    if (taken_page || inside) return false;
    for (i = 0; i < MAX_THREADS; i++)
    {
        if (threads[i].decoded) munmap( threads[i].decoded, DECODED_COUNT * sizeof(struct decoded) );
        threads[i].decoded = NULL;
        threads[i].teb = NULL;
    }
    return true;
}


/***********************************************************************
 *           Interpreter
 */

#define FOR_EACH_REG(X) \
    X(ax,rax) X(cx,rcx) X(dx,rdx) X(bx,rbx) X(sp,rsp) X(bp,rbp) X(si,rsi) X(di,rdi) \
    X(r8,r8) X(r9,r9) X(r10,r10) X(r11,r11) X(r12,r12) X(r13,r13) X(r14,r14) X(r15,r15)

/* CF PF AF ZF SF DF OF and ID. A thread with TF set is never interpreted. */
#define FLAGS_MASK 0x200cd5ull
#define FLAG_TF    0x100

static void load_context( struct Machine *m, const ucontext_t *context, void *teb )
{
    const _STRUCT_X86_THREAD_STATE64 *regs = &context->uc_mcontext->__ss;

#define X(a,b) Put64( m->a, regs->__##b );
    FOR_EACH_REG(X)
#undef X
    m->ip = regs->__rip;
    ImportFlags( m, regs->__rflags );
    memcpy( m->xmm, &context->uc_mcontext->__fs.__fpu_xmm0, 256 );
    m->mxcsr = context->uc_mcontext->__fs.__fpu_mxcsr;
    m->gs.base = (uintptr_t)teb;
    m->stashaddr = 0;
}

static void store_context( const struct Machine *m, ucontext_t *context )
{
    _STRUCT_X86_THREAD_STATE64 *regs = &context->uc_mcontext->__ss;

#define X(a,b) regs->__##b = Get64( m->a );
    FOR_EACH_REG(X)
#undef X
    regs->__rip = m->ip;
    regs->__rflags = (regs->__rflags & ~FLAGS_MASK) | (ExportFlags( m->flags ) & (FLAGS_MASK | FLAG_TF));
    memcpy( &context->uc_mcontext->__fs.__fpu_xmm0, m->xmm, 256 );
    context->uc_mcontext->__fs.__fpu_mxcsr = m->mxcsr;
}

static void undo_instruction( struct thread *t )
{
    memcpy( t->m.beg, t->saved_regs, sizeof(t->saved_regs) );
    if (t->xmm_saved) memcpy( t->m.xmm, t->saved_xmm, sizeof(t->saved_xmm) );
    t->xmm_saved = false;
    t->m.ip = t->saved_ip;
    t->m.flags = t->saved_flags;
    t->m.stashaddr = 0;
}

/* The nested fault handler returns here.  Jumping straight out of a nested
 * handler breaks the process under Rosetta. */
static void landing( struct thread *t )
{
    __builtin_longjmp( t->landing_buf, 1 );
}

/* State we do not carry over (x87, MMX, AVX, segment registers) and
 * instructions that belong to the system. */
static bool is_unsupported( u64 rde )
{
    unsigned int op = Mopcode( rde );

    if (IsVex( rde )) return true;
    if (op < 0x100)
        return (op >= 0xd8 && op <= 0xdf) || op == 0x9b ||      /* x87 */
               (op >= 0xcc && op <= 0xcf) || op == 0xf1 ||      /* interrupts, iret */
               op == 0xf4 || op == 0x8e || op == 0x8c;          /* hlt, segment registers */
    if (op == 0x1ae) return !(IsModrmRegister( rde ) && ModrmReg( rde ) >= 5 && !Rep( rde ) && !Osz( rde ));    /* fences are fine */
    if (op == 0x101 || op == 0x105 || op == 0x177 || op == 0x1c7) return true;
    /* MMX: these without a 66, F2 or F3 prefix */
    return ((op >= 0x160 && op <= 0x17f) || (op >= 0x1d0 && op <= 0x1ff) ||
            op == 0x12a || op == 0x12c || op == 0x12d) && !Osz( rde ) && !Rep( rde );
}

static bool is_general( unsigned int op )
{
    return op < 0x100 || op == 0x11f || (op >= 0x140 && op <= 0x14f) || (op >= 0x180 && op <= 0x19f) ||
           (op >= 0x1a2 && op <= 0x1a5) || (op >= 0x1ab && op <= 0x1ad) || (op >= 0x1af && op <= 0x1b1) ||
           op == 0x1b3 || (op >= 0x1b6 && op <= 0x1c1) || (op >= 0x1c8 && op <= 0x1cf);
}

static inline u64 read_code( u64 addr )
{
    return *(const volatile u64 *)addr;
}

static __attribute__((noinline)) void decode( struct Machine *m, struct decoded *d, u64 pc )
{
    u64 rde;

    LoadInstruction( m, pc );
    rde = m->xedd->op.rde;
    d->pc    = 0;
    d->rde   = rde;
    d->disp  = m->xedd->op.disp;
    d->uimm0 = m->xedd->op.uimm0;
    d->func  = (op_func)GetOpForRde( rde );
    d->len   = Oplength( rde );
    d->kind  = is_unsupported( rde ) ? UNSUPPORTED : is_general( Mopcode( rde )) ? PLAIN : USES_XMM;

    /* near the end of a page the comparison could read past it: decode every time */
    if ((pc & (PAGE - 1)) > PAGE - 16) return;
    d->bytes[0] = read_code( pc );
    d->bytes[1] = read_code( pc + 8 );
    d->mask[0]  = d->len >= 8 ? ~0ull : (1ull << d->len * 8) - 1;
    d->mask[1]  = d->len <= 8 ? 0 : (1ull << (d->len - 8) * 8) - 1;
    d->pc       = pc;
}

static inline struct decoded *get_decoded( struct thread *t, u64 pc )
{
    struct decoded *d = &t->decoded[pc % DECODED_COUNT];

    if (__builtin_expect( d->pc != pc || ((read_code( pc ) ^ d->bytes[0]) & d->mask[0]) ||
                          (d->mask[1] && ((read_code( pc + 8 ) ^ d->bytes[1]) & d->mask[1])), 0 ))
        decode( &t->m, d, pc );
    return d;
}

/* Only the program's own code is interpreted, never Wine's Mac-side code. */
static inline bool is_program_code( struct thread *t, u64 pc )
{
    if (pc - image_start < image_end - image_start) return true;
    if (t->last_code_page == pc / PAGE) return true;
    if (pc >> 47 || !(host.page_prot( (void *)pc ) & PROT_EXEC)) return false;
    t->last_code_page = pc / PAGE;
    return true;
}

/* Stop using the page. False if somebody else did already, or if the memory is gone:
 * then its protection is not ours to restore. */
static bool release( uintptr_t page )
{
    uintptr_t expected = page;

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

static void run( struct thread *t, uintptr_t page )
{
    struct Machine *m = &t->m;
    long off_page = 0, total = 0;

    for (;;)
    {
        struct decoded *d;

        if (m->ip - page < PAGE)
        {
            off_page = 0;
            if (total > STAY_TOTAL) break;
        }
        else if (!is_program_code( t, m->ip ) || ++off_page > STAY_OFF_PAGE) break;

        memcpy( t->saved_regs, m->beg, sizeof(t->saved_regs) );
        t->saved_ip = m->ip;
        t->saved_flags = m->flags;

        d = get_decoded( t, m->ip );
        if (d->kind == UNSUPPORTED) siglongjmp( m->onhalt, 1 );
        if (d->kind == USES_XMM)
        {
            memcpy( t->saved_xmm, m->xmm, sizeof(t->saved_xmm) );
            t->xmm_saved = true;
        }
        m->oplen = d->len;
        m->ip += d->len;
        d->func( m, d->rde, d->disp, d->uimm0 );
        m->oplen = 0;
        t->xmm_saved = false;
        total++;
        if (m->flags & FLAG_TF) break;  /* the program asked for a single step */
    }
    t->instructions += total;
}

/* The program's own fault, raised while we were executing its instruction. */
static bool redirect_nested_fault( ucontext_t *context, const siginfo_t *info, void *teb )
{
    _STRUCT_X86_THREAD_STATE64 *regs = &context->uc_mcontext->__ss;
    int i;

    for (i = 0; i < MAX_THREADS; i++)
    {
        struct thread *t = &threads[i];

        if (t->teb != teb || !t->interpreting) continue;
        t->interpreting = false;
        t->fault_info = *info;
        t->fault_trap = context->uc_mcontext->__es.__trapno;
        t->fault_err  = context->uc_mcontext->__es.__err;
        regs->__rip = (uintptr_t)landing;
        regs->__rdi = (uintptr_t)t;
        regs->__rsp = ((regs->__rsp - 512) & ~15ull) - 8;
        return true;
    }
    return false;
}

static int interpret( ucontext_t *context, siginfo_t *info, void *teb, uintptr_t page )
{
    const uintptr_t ip = context->uc_mcontext->__ss.__rip;
    const char *volatile failure = NULL;
    volatile int resume = 1;
    struct thread *t;
    sigset_t faults, old_mask;

    visits++;
    if (!(t = get_thread( teb )))
    {
        give_up( page, "too many threads", ip, true );
        return 1;
    }
    load_context( &t->m, context, teb );

    /* the program's own faults have to get through while we are in this handler */
    sigemptyset( &faults );
    sigaddset( &faults, SIGSEGV );
    sigaddset( &faults, SIGBUS );
    pthread_sigmask( SIG_UNBLOCK, &faults, &old_mask );

    if (__builtin_setjmp( t->landing_buf ))
    {
        /* hand the fault to Wine as if the instruction had run natively */
        undo_instruction( t );
        *info = t->fault_info;
        context->uc_mcontext->__es.__trapno     = t->fault_trap;
        context->uc_mcontext->__es.__err        = t->fault_err;
        context->uc_mcontext->__es.__faultvaddr = (uintptr_t)t->fault_info.si_addr;
        resume = 0;
    }
    else if (sigsetjmp( t->m.onhalt, 0 ))
    {
        /* An instruction for the real processor: let the thread run it natively. */
        t->interpreting = false;
        undo_instruction( t );
        if (t->m.ip - page < PAGE || page - t->m.ip < 15) failure = "unsupported instruction";
    }
    else
    {
        t->m.canhalt = true;
        t->interpreting = true;
        run( t, page );
        t->interpreting = false;
    }
    t->m.canhalt = false;
    pthread_sigmask( SIG_SETMASK, &old_mask, NULL );
    store_context( &t->m, context );
    if (failure) give_up( page, failure, t->m.ip, true );     /* takes a lock of Wine's: signals are blocked again */
    return resume;
}

#include "page_copies.h"

static int handle_fault( ucontext_t *context, siginfo_t *info, void *teb )
{
    static _Atomic int retries;
    const uintptr_t ip = context->uc_mcontext->__ss.__rip, addr = (uintptr_t)info->si_addr;
    /* The jump to an instruction failed, or an instruction reaches into the next page.
     * A write to the running instruction has the same address; the processor tells them apart. */
    const bool is_fetch = !(context->uc_mcontext->__es.__err & 2) &&
                          (ip == addr || (addr % PAGE == 0 && addr - ip < 15));
    uintptr_t page;
    int ret = 0;

    if (redirect_nested_fault( context, info, teb )) return 1;
    /* Another signal came at the same moment: its handler is about to start, and the fault is
     * reported there. Let it run; the thread then faults again at the right place. */
    if (ip == signal_entry && (addr - taken_page < PAGE || addr - released_page < PAGE || (copies_exist && addr == CP_TRAP)))
        return 1;

    inside++;   /* before reading taken_page: see free_threads() */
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
        else if (context->uc_mcontext->__ss.__rflags & FLAG_TF)
        {
            give_up( page, "single step", ip, false );     /* only the processor can raise that exception */
            ret = 1;
        }
        else
        {
            retries = 0;
            ret = use_copies && is_fetch && ip == addr ? cp_enter( context, info, teb, page ) : interpret( context, info, teb, page );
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
    image_start = page;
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
    double share;

    find_image( page );
    if (!request_page( page, thread ))      /* not counted as a try */
    {
        say( "page %lx could not be taken\n", page );
        return false;
    }
    usleep( 20000 );
    share = server_share( 80 );
    say( "server %.0f%%, page %lx -> server %.0f%%, %ld visits\n", share_before * 100, page, share * 100, visits - visits_before );
    /* with copies every call from outside the module still costs one fault */
    if ((share < SERVER_QUIET || (use_copies && share < 0.7 * share_before)) && visits != visits_before && taken_page == page) return true;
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
    bool clean = true;      /* no memory of threads to free */

    (void)arg;
    pthread_setname_np( "cyder page watcher" );
    while (now() < end && tried_count < MAX_PAGES)
    {
        double share = server_share( 100 );

        if (!page && !clean) clean = free_threads();
        if (!page)
        {
            if (share < SERVER_BUSY) continue;
            if (!(page = choose_page( share )))
            {
                clean = false;
                continue;
            }
            calm = 0;
            clean = false;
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
            end = now() + WATCH_SECONDS;
            calm = visits == last_visits ? calm + 1 : 0;
            last_visits = visits;
            if (calm <= GIVE_BACK_TICKS) continue;
            if (copies_exist && !cp_stop())     /* busy inside the copies */
            {
                cp_go_on();
                calm = 0;
                continue;
            }
            if (release( page )) host.restore( (void *)page );
            say( "page %lx not used any more, given back after %ld visits\n", page, last_visits );
            if (copies_exist) cp_free();
            page = 0;
        }
    }
    while (copies_exist && !cp_stop()) usleep( 100000 );   /* after a give-up threads may still be in there */
    if (copies_exist) cp_free();
    while (!clean && !(clean = free_threads())) usleep( 100000 );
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
    const char *log = getenv( "CYDER_PAGE_INTERP_LOG" ), *mode = getenv( "CYDER_PAGE_INTERP_MODE" );
    const char *fixed = getenv( "CYDER_PAGE_INTERP_PAGE" );
    pthread_t thread;
    void *ptr;

    if (from_wine->version != CYDER_PAGE_INTERP_VERSION) return NULL;
    host = *from_wine;
    if (log && *log) log_fd = open( log, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600 );

    ptr = mmap( NULL, MAX_THREADS * sizeof(*threads), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0 );
    if (ptr == MAP_FAILED) return NULL;
    threads = ptr;
    signal_entry = (uintptr_t)dlsym( RTLD_DEFAULT, "_sigtramp" );
    if (!signal_entry) say( "_sigtramp not found\n" );
    blink_system.mode = XED_MACHINE_MODE_LONG;
    pthread_mutex_init( &blink_system.sig_lock, NULL );

    if (!mode || strcmp( mode, "interpret" ))
    {
        cp_reserve();
        use_copies = true;
    }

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
    say( "started in process %d, %s\n", getpid(), use_copies ? "copies" : "interpreter" );
    return &ops;
}
