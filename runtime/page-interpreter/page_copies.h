/*
 * How the block runs that is not executable: copy the program's code from it, and from
 * the module around it, to an area of our own and let Rosetta run the copy. Included by page_interp.c.
 *
 * - Writes to the block drop no translation, because nothing runs there.
 * - One area per thread. Registers and return addresses on the stack are always the real ones.
 * - The program's bytes are read once for each block. The copy is made from them, and before it runs it
 *   compares them with what is in memory, and again after an instruction that may have written to
 *   the rest of the block. A change by another thread at any moment is therefore seen.
 * - Only jumps, calls and returns are rewritten; no instruction is emulated. What cannot be
 *   copied runs at its real address; if that is in the block, the block is given back.
 * - Memory is writable or executable, never both. Code that ran once is not written again, except when the
 *   area is full and all copies are dropped: links that are found later go through data.
 * - The program never sees an address in a copy: see cp_map_back().
 */
#include "insn.h"

#define CP_CODE    0x1000000ul      /* code */
#define CP_TABLE   0x10000u         /* entries of the jump table, plus a few for probing */
#define CP_PROBES  4
#define CP_LINKS   0x10000u
#define CP_PCS     0x20000u
#define CP_MAP     0x100000u
#define CP_BATCH   256
#define CP_BLOCK   48               /* instructions per block */
#define CP_TRAP    0x10             /* stubs fault by writing to this address */

struct cp_pc { u64 pc; u8 *code; u32 link, newer; };
struct cp_map { u32 off; u32 kind; u64 pc; };
enum { CP_CLEAN, CP_RCX, CP_LOOKUP, CP_STUB, CP_FLAGS, CP_STEP, CP_RAX, CP_FLAGS2, CP_PUSHED };

struct copies
{
    /* data that the copied code uses */
    u64 rcx, rdx, rax, tgt, inv, val;
    u64 keys[CP_TABLE + CP_PROBES], vals[CP_TABLE + CP_PROBES];
    u64 links[CP_LINKS];
    /* ours */
    struct cp_pc *pcs;      /* outside the program's memory */
    struct cp_map *map;
    u32 link_count, pc_count, map_count;
    u8 *code, *next, *lookup, *opened;
    _Atomic(void *) teb;
    bool full;
};

static struct copies *_Atomic all_copies[MAX_THREADS];
static u32 cp_used;     /* most code bytes in one area */
static _Atomic bool copies_exist;   /* areas in use */
static _Atomic long cp_misses, cp_blocks, cp_resets;

static _Atomic bool cp_drain;       /* the copies must not run: threads go back to the real addresses */
static _Atomic int cp_writing;      /* threads that make copies */
static _Atomic long cp_drained;

static inline bool in_copies( const struct copies *s, u64 ip ) { return s && ip - (u64)s->code < CP_CODE; }

static struct copies *find_copies( void *teb )
{
    int i;
    for (i = 0; i < MAX_THREADS; i++) { struct copies *s = all_copies[i]; if (s && s->teb == teb) return s; }
    return NULL;
}

/* ---- writing code ---- */
static void e8( struct copies *s, int b ) { *s->next++ = b; }
static void e32( struct copies *s, u32 v ) { memcpy( s->next, &v, 4 ); s->next += 4; }
static void ebytes( struct copies *s, const void *p, int n ) { memcpy( s->next, p, n ); s->next += n; }
#define E(...) do { static const u8 b_[] = { __VA_ARGS__ }; ebytes( s, b_, sizeof(b_) ); } while (0)
/* displacement to an address, for an instruction with `tail` more bytes after it */
static void erel( struct copies *s, const void *to, int tail ) { e32( s, (u32)((i64)to - (i64)(s->next + 4 + tail)) ); }
static void mark( struct copies *s, u64 pc, int kind )
{
    struct cp_map *e;
    if (s->map_count == CP_MAP) { s->full = true; return; }
    e = &s->map[s->map_count++]; e->off = s->next - s->code; e->pc = pc; e->kind = kind;
}
static void store_rcx( struct copies *s ) { E( 0x48,0x89,0x0d ); erel( s, &s->rcx, 0 ); }
static void load_rcx( struct copies *s )  { E( 0x48,0x8b,0x0d ); erel( s, &s->rcx, 0 ); }
static void store_tgt( struct copies *s ) { E( 0x48,0x89,0x0d ); erel( s, &s->tgt, 0 ); }
static void jmp_mem( struct copies *s, void *slot ) { E( 0xff,0x25 ); erel( s, slot, 0 ); }
static void ejmp( struct copies *s, const void *to ) { e8( s, 0xe9 ); erel( s, to, 0 ); }
static void trap( struct copies *s, u64 pc )
{
    mark( s, pc, CP_STUB );
    E( 0xc6,0x04,0x25 ); e32( s, CP_TRAP ); e8( s, 0 );
}

/* New code goes to pages that never ran: writable first, then executable, never both */
static void cp_open( struct copies *s ) { s->next = (u8 *)(((uintptr_t)s->next + PAGE - 1) & ~(PAGE - 1)); s->opened = s->next; }
static void cp_close( struct copies *s )
{
    size_t size = (s->next - s->opened + PAGE - 1) & ~(PAGE - 1);
    if (size) mprotect( s->opened, size, PROT_READ | PROT_EXEC );
    if (s->next - s->code > cp_used) cp_used = s->next - s->code;
}

/* jump to the program address in s->tgt; changes no register and no flag */
static void build_lookup( struct copies *s )
{
    int i;
    u8 *fix[CP_PROBES];

    s->lookup = s->next;
    mark( s, 0, CP_CLEAN );     /* registers still right, address in tgt: see cp_map_back() */
    store_rcx( s );
    E( 0x48,0x89,0x15 ); erel( s, &s->rdx, 0 );
    E( 0x48,0x89,0x05 ); erel( s, &s->rax, 0 );
    mark( s, 0, CP_LOOKUP );
    E( 0x48,0x8b,0x0d ); erel( s, &s->tgt, 0 );
    E( 0x0f,0xb7,0xd1 );                                    /* movzx edx,cx */
    E( 0x48,0x8d,0x05 ); erel( s, s->keys, 0 );             /* lea rax,[keys] */
    E( 0x48,0x8d,0x04,0xd0 );                               /* lea rax,[rax+rdx*8] */
    E( 0x48,0xf7,0xd1 );                                    /* not rcx */
    E( 0x48,0x89,0x0d ); erel( s, &s->inv, 0 );
    for (i = 0; i < CP_PROBES; i++)
    {
        if (i) { E( 0x48,0x8b,0x0d ); erel( s, &s->inv, 0 ); }
        E( 0x48,0x8b,0x50 ); e8( s, i * 8 );                /* mov rdx,[rax+8i] */
        E( 0x48,0x8d,0x4c,0x11,0x01 );                      /* lea rcx,[rcx+rdx+1] */
        E( 0xe3,0x00 ); fix[i] = s->next;                   /* jrcxz hit */
    }
    E( 0x48,0x8b,0x05 ); erel( s, &s->rax, 0 );
    E( 0x48,0x8b,0x15 ); erel( s, &s->rdx, 0 );
    load_rcx( s );
    trap( s, 0 );
    mark( s, 0, CP_LOOKUP );
    for (i = 0; i < CP_PROBES; i++)
    {
        fix[i][-1] = s->next - fix[i];
        E( 0x48,0x8b,0x80 ); e32( s, (u32)((u8 *)s->vals - (u8 *)s->keys + i * 8) );   /* mov rax,[rax+vals-keys+8i] */
        if (i < CP_PROBES - 1) { E( 0xeb,0x00 ); s->next[-1] = (CP_PROBES - 2 - i) * 9 + 7; }
    }
    E( 0x48,0x89,0x05 ); erel( s, &s->val, 0 );
    E( 0x48,0x8b,0x05 ); erel( s, &s->rax, 0 );
    E( 0x48,0x8b,0x15 ); erel( s, &s->rdx, 0 );
    load_rcx( s );
    jmp_mem( s, &s->val );
}

#define CP_MAPS  (CP_MAP * sizeof(struct cp_map) + CP_PCS * sizeof(struct cp_pc))
#define CP_DATA  ((sizeof(struct copies) + PAGE - 1) & ~(PAGE - 1))

/* Memory comes from Wine, so that the program's own calls know of it. Without Wine (tests) from the system. */
static int (*cp_nt_alloc)( void *, void **, unsigned long, size_t *, unsigned int, unsigned int );
static int (*cp_nt_protect)( void *, void **, size_t *, unsigned int, unsigned int * );
static int (*cp_nt_free)( void *, void **, size_t *, unsigned int );
static void *const cp_process = (void *)~(uintptr_t)0;      /* this one */

static void cp_find_wine( void )
{
    Dl_info info;
    void *handle;

    if (!dladdr( (void *)host.restore, &info ) || !(handle = dlopen( info.dli_fname, RTLD_NOLOAD | RTLD_NOW ))) return;
    cp_nt_alloc = dlsym( handle, "NtAllocateVirtualMemory" );
    cp_nt_protect = dlsym( handle, "NtProtectVirtualMemory" );
    cp_nt_free = dlsym( handle, "NtFreeVirtualMemory" );
    if (!cp_nt_protect || !cp_nt_free) cp_nt_alloc = NULL;
}

/* An area at this address, or NULL if something is there. On a thread of Wine's that came from the
 * program's code: it holds no lock. */
static struct copies *cp_alloc_at( uintptr_t at )
{
    void *addr = (void *)at, *code = (u8 *)at + CP_DATA;
    size_t size = CP_DATA + CP_CODE, code_size = CP_CODE;
    unsigned int old;

    if (!cp_nt_alloc)
    {
        addr = mmap( addr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0 );
        if (addr == MAP_FAILED) return NULL;
        if (addr == (void *)at) return addr;
        munmap( addr, size );
        return NULL;
    }
    if (cp_nt_alloc( cp_process, &addr, 0, &size, 0x3000, 0x04 )) return NULL;
    cp_nt_protect( cp_process, &code, &code_size, 0x20, &old );     /* Windows sees what it is: code */
    return addr;
}

static void cp_free_at( struct copies *s )
{
    void *addr = s;
    size_t size = 0;

    if (!cp_nt_alloc) munmap( s, CP_DATA + CP_CODE );
    else if (cp_nt_free( cp_process, &addr, &size, 0x8000 )) say( "copies: %lx not freed\n", (long)s );
}

/* Signals that Wine or the program look at: never with an address inside a copy. The thread then
 * goes on at the real address, and comes back here at the next jump to the block. */
static const int cp_signals[] = { SIGUSR1, SIGFPE, SIGILL, SIGTRAP };
static struct sigaction cp_old[4];
static _Atomic int cp_hooked;
static void cp_map_back( struct copies *s, ucontext_t *context );

/* After the memory was freed only the map is left, for a thread that was stopped in a copy. If there is
 * memory again at that address, it belongs to the program. */
static bool cp_is_ours( const struct copies *s, u64 ip ) { return s->lookup || !host.page_prot( (void *)ip ); }

static void cp_signal( int sig, siginfo_t *info, void *context )
{
    const u64 ip = ((ucontext_t *)context)->uc_mcontext->__ss.__rip;
    int i;

    inside++;       /* before reading all_copies: see cp_free(). Not for the handler below, which may wait for long */
    for (i = 0; i < MAX_THREADS; i++)
    {
        struct copies *s = all_copies[i];
        if (in_copies( s, ip ) && cp_is_ours( s, ip )) { cp_map_back( s, context ); break; }
    }
    inside--;
    for (i = 0; i < 4; i++)
        if (cp_signals[i] == sig && cp_old[i].sa_handler != SIG_DFL && cp_old[i].sa_handler != SIG_IGN)
            cp_old[i].sa_sigaction( sig, info, context );
}

static void cp_hook_signals( void )
{
    int i;

    if (atomic_exchange( &cp_hooked, 1 )) return;
    for (i = 0; i < 4; i++)
    {
        struct sigaction action;
        if (sigaction( cp_signals[i], NULL, &cp_old[i] ) || cp_old[i].sa_handler == SIG_DFL || cp_old[i].sa_handler == SIG_IGN) continue;
        action = cp_old[i];
        action.sa_flags |= SA_SIGINFO;
        action.sa_sigaction = cp_signal;
        sigaction( cp_signals[i], &action, NULL );
    }
}

/* Copies reach 2 GB at most. True if the area and all of `start` to `end` are well within that. */
static bool cp_in_reach( const void *area, u64 start, u64 end )
{
    return (u64)area + 0x70000000 > end && (u64)area + CP_DATA + CP_CODE < start + 0x70000000;
}

/* Start with an empty area: a new one, or one that is full. Only its own thread does that, in the fault
 * handler: so no thread is in the copies, and nothing else points to them. */
static bool cp_reset( struct copies *s )
{
    int i;

    if (mprotect( s->code, CP_CODE, PROT_READ | PROT_WRITE )) return false;
    memset( s->pcs, 0, CP_PCS * sizeof(*s->pcs) );
    memset( s->links, 0, sizeof(s->links) );
    for (i = 0; i < (int)(CP_TABLE + CP_PROBES); i++) s->keys[i] = 1;     /* no address the program uses */
    s->pc_count = s->map_count = 0;
    s->link_count = 1;      /* 0 is: no link */
    s->full = false;
    s->next = s->code;
    cp_open( s );
    build_lookup( s );
    cp_close( s );
    return true;
}

/* The area of this thread, or a new one as close after the program as possible, or before it */
static struct copies *get_copies( void *teb )
{
    const uintptr_t step = 0x1000000;
    struct copies *s = find_copies( teb );
    uintptr_t at;
    int i;

    if (s) return cp_in_reach( s, image_start, image_end ) ? s : NULL;
    for (i = 0; i < MAX_THREADS && all_copies[i]; i++) ;
    if (i == MAX_THREADS) return NULL;
    for (at = (image_end + step) & ~(step - 1); !s && cp_in_reach( (void *)at, image_start, image_end ); at += step) s = cp_alloc_at( at );
    for (at = image_start & ~(step - 1); !s && at > 2 * step && cp_in_reach( (void *)(at - 2 * step), image_start, image_end ); at -= step)
        s = cp_alloc_at( at - 2 * step );
    if (!s) return NULL;
    copies_exist = true;
    cp_hook_signals();
    s->code = (u8 *)s + CP_DATA;
    s->map = mmap( NULL, CP_MAPS, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0 );
    if (s->map != MAP_FAILED)
    {
        s->pcs = (struct cp_pc *)(s->map + CP_MAP);
        s->teb = teb;
        if (cp_reset( s ))
            for (i = 0; i < MAX_THREADS; i++)
            {
                struct copies *expected = NULL;
                if (atomic_compare_exchange_strong( &all_copies[i], &expected, s )) return s;
            }
        munmap( s->map, CP_MAPS );
    }
    cp_free_at( s );
    return NULL;
}

static struct cp_pc *get_pc( struct copies *s, u64 pc )
{
    u32 i = (u32)((pc * 0x9e3779b97f4a7c15ull) >> 40) % CP_PCS;

    while (s->pcs[i].pc && s->pcs[i].pc != pc) i = (i + 1) % CP_PCS;
    if (!s->pcs[i].pc)
    {
        if (s->pc_count > CP_PCS / 2 || s->link_count + 2 > CP_LINKS) { s->full = true; return NULL; }
        s->pc_count++;
        s->pcs[i].pc = pc;
        s->pcs[i].link = s->link_count++;
    }
    return &s->pcs[i];
}

static void table_insert( struct copies *s, u64 pc, u64 to )
{
    u32 i = pc & 0xffff, k;

    for (k = 0; k < CP_PROBES; k++) if (s->keys[i + k] == pc || s->keys[i + k] == 1) break;
    if (k == CP_PROBES) k = cp_misses % CP_PROBES;
    s->vals[i + k] = to;
    s->keys[i + k] = pc;
}

/* ---- reading the program ---- */

/* Copy the code from pc on to `to`: as much of `size` as may be run. The program can free it at any time. */
static int cp_read( u64 pc, u8 *to, int size )
{
    const int first = PAGE - pc % PAGE;
    mach_vm_size_t got = 0;

    if (!(host.page_prot( (void *)pc ) & PROT_EXEC)) return 0;
    if (size > first && !(host.page_prot( (void *)(pc + first) ) & PROT_EXEC)) size = first;
    if (mach_vm_read_overwrite( mach_task_self(), pc, size, (mach_vm_address_t)to, &got )) return 0;
    return got;
}

static i32 cp_i32( const u8 *b ) { i32 v; memcpy( &v, b, 4 ); return v; }

/* an operand relative to the instruction that the copy cannot reach? */
static bool cp_is_far( const struct copies *s, const struct insn *in, u64 after )
{
    u64 to = after + cp_i32( in->b + in->disp );
    return in->riprel && !cp_in_reach( s, to, to );
}

/* lea reg64,[rip+n] only needs the address: it can be copied at any distance */
static bool cp_is_lea( const struct insn *in ) { return in->op == 0x8d && in->rex >= 0 && (in->b[in->rex] & 8); }

static bool cp_decode( const struct copies *s, u64 pc, const u8 *bytes, int have, struct insn *in )
{
    return insn_decode( bytes, have, in ) && (!cp_is_far( s, in, pc + in->len ) || cp_is_lea( in ));
}

/* must the real processor see the real address here? */
static bool cp_is_system( const struct insn *in )
{
    int op = in->op, reg = in->b[in->modrm] >> 3 & 7;

    return op == 0xcc || op == 0xcd || op == 0xce || op == 0xcf || op == 0xf1 || op == 0xf4 || op == 0x105 || op == 0x107 ||
           op == 0x134 || op == 0x135 || op == 0x10b || op == 0x1b9 || op == 0x1ff || op == 0xca || op == 0xcb ||
           op == 0xe4 || op == 0xe5 || op == 0xe6 || op == 0xe7 || (op >= 0xec && op <= 0xef) || (op >= 0x6c && op <= 0x6f) ||
           op == 0x8e || op == 0xfa || op == 0xfb || op == 0x1c7 ||
           (op == 0xff && (reg == 3 || reg == 5 || reg == 7)) || (op >= 0xd8 && op <= 0xdf) /* x87 keeps the instruction address */;
}

/* May the instruction write to the code from `from` to `to`?  Then the rest has to be compared again after it. */
static bool cp_may_write( const struct insn *in, u64 after, u64 from, u64 to )
{
    int op = in->op, rm = in->b[in->modrm], reg = rm >> 3 & 7;

    if (op == 0xa2 || op == 0xa3 || op == 0xa4 || op == 0xa5 || op == 0xaa || op == 0xab || op == 0xc8) return true;
    if (op == 0x1f7) return true;       /* maskmovq, maskmovdqu: to [rdi] */
    if (!insn_has_modrm( op ) || rm >> 6 == 3 || op == 0x8d) return false;
    if (op < 0x40 && ((op & 7) >= 2 || op >> 3 == 7)) return false;         /* to a register, or cmp */
    if ((op == 0x80 || op == 0x81 || op == 0x83) && reg == 7) return false;
    if (op == 0x63 || op == 0x69 || op == 0x6b || op == 0x84 || op == 0x85 || op == 0x8a || op == 0x8b) return false;
    if ((op == 0xf6 || op == 0xf7) && reg != 2 && reg != 3) return false;
    if (op == 0xff && reg >= 2) return false;
    if ((op >= 0x140 && op <= 0x14f) || op == 0x1af || op == 0x1b6 || op == 0x1b7 || op == 0x1be || op == 0x1bf ||
        op == 0x110 || op == 0x128 || op == 0x16f || op == 0x1ef || op == 0x157 || op == 0x11f || op == 0x1a3) return false;
    if ((rm & 7) == 4 && (in->b[in->modrm + 1] & 0x3f) == 0x24 &&
        (in->rex < 0 || !(in->b[in->rex] & 3))) return false;       /* [rsp+n]: the stack; with REX.B or X it is r12 */
    if (in->riprel)
    {
        u64 operand = after + cp_i32( in->b + in->disp );
        return operand + 64 > from && operand < to;
    }
    return true;
}

/* ---- blocks ---- */
struct cp_fix { u8 *site; u64 pc; };
struct cp_work { u64 queue[CP_BATCH]; int count, done; struct cp_fix fix[CP_BATCH * 4]; int fixes; };
static struct cp_work cp_works[MAX_THREADS];

static void cp_want( struct copies *s, struct cp_work *w, u64 pc )
{
    struct cp_pc *p;
    int i;

    if (pc - image_start >= image_end - image_start || w->count == CP_BATCH) return;
    for (i = w->done; i < w->count; i++) if (w->queue[i] == pc) return;
    if ((p = get_pc( s, pc )) && !p->code) w->queue[w->count++] = pc;
}

/* a 4-byte displacement to the copy of pc, filled in at the end of the batch */
static void cp_site( struct copies *s, struct cp_work *w, u64 pc )
{
    if (w->fixes == CP_BATCH * 4) { s->full = true; return; }
    w->fix[w->fixes++] = (struct cp_fix){ s->next, pc };
    e32( s, 0 );
    cp_want( s, w, pc );
}

static void cp_push( struct copies *s, u64 v, u64 pc )
{
    e8( s, 0x68 ); e32( s, (u32)v );
    mark( s, pc, CP_PUSHED );
    if ((i64)(i32)(u32)v != (i64)v) { E( 0xc7,0x44,0x24,0x04 ); e32( s, v >> 32 ); }
}

static void cp_get_flags( struct copies *s, u64 pc )
{
    E( 0x04,0x7f );                                                 /* add al,127: sets OF if al was 1 */
    mark( s, pc, CP_FLAGS2 );
    E( 0x9e, 0x48,0x8b,0x05 ); erel( s, &s->rax, 0 );               /* sahf; mov rax,slot */
    mark( s, pc, CP_CLEAN );
}

static void cp_check( struct copies *s, u64 pc, const u8 *bytes, int len, u8 *stale )
{
    int i;

    E( 0x48,0x89,0x05 ); erel( s, &s->rax, 0 );
    mark( s, pc, CP_RAX );
    E( 0x9f, 0x0f,0x90,0xc0 );                                      /* lahf; seto al */
    mark( s, pc, CP_FLAGS );                                   /* rax in its slot, flags in ax */
    for (i = 0; i < len; )
    {
        int n = len - i >= 4 ? 4 : len - i >= 2 ? 2 : 1;
        if (n == 2) e8( s, 0x66 );
        e8( s, n == 1 ? 0x80 : 0x81 ); e8( s, 0x3d ); erel( s, (void *)(pc + i), n );
        ebytes( s, bytes + i, n );
        E( 0x0f,0x85 ); erel( s, stale, 0 );
        i += n;
    }
    cp_get_flags( s, pc );
}

static void cp_set_tgt( struct copies *s, u64 pc )
{
    E( 0xc7,0x05 ); erel( s, &s->tgt, 4 ); e32( s, (u32)pc );
    E( 0xc7,0x05 ); erel( s, (u8 *)&s->tgt + 4, 4 ); e32( s, pc >> 32 );
}

/* copy one block; false if nothing could be copied */
static bool cp_block( struct copies *s, struct cp_work *w, u64 pc )
{
    struct insn in[CP_BLOCK];
    u8 bytes[CP_BLOCK * 15];        /* the program's code, read once: see the top of this file */
    struct cp_pc *p = get_pc( s, pc );
    u64 at = pc, newer;
    int n = 0, i, have;
    bool open = true, cut = false;
    u8 *stale, *code;

    if (!p || s->full) return false;
    if (s->link_count == CP_LINKS) { s->full = true; return false; }
    have = cp_read( pc, bytes, sizeof(bytes) );
    while (n < CP_BLOCK && open && !cut)
    {
        int op;
        if (!cp_decode( s, at, bytes + (at - pc), have - (int)(at - pc), &in[n] ) || cp_is_system( &in[n] )) break;
        op = in[n].op;
        at += in[n].len;
        if ((op >= 0x70 && op <= 0x7f) || (op >= 0x180 && op <= 0x18f) || (op >= 0xe0 && op <= 0xe3) || op == 0xe8 || op == 0xe9 ||
            op == 0xeb || op == 0xc2 || op == 0xc3 || (op == 0xff && (in[n].b[in[n].modrm] >> 3 & 7) >= 2 && (in[n].b[in[n].modrm] >> 3 & 7) <= 4)) open = false;
        else cut = cp_may_write( &in[n], at, pc, pc + CP_BLOCK * 15 );
        n++;
    }
    if (!n) { return false; }
    /* where the block goes when the program's bytes are no longer those we copied */
    newer = s->link_count++;
    stale = s->next;
    mark( s, pc, CP_FLAGS );       /* always kept: the new code may need them */
    cp_get_flags( s, pc );
    jmp_mem( s, &s->links[newer] );
    s->links[newer] = (u64)s->next;
    mark( s, pc, CP_CLEAN );
    cp_set_tgt( s, pc );
    trap( s, newer );

    code = s->next;
    mark( s, pc, CP_CLEAN );
    cp_check( s, pc, bytes, at - pc, stale );
    for (i = 0, at = pc; i < n; i++)
    {
        struct insn *x = &in[i];
        u64 after = at + x->len;
        int op = x->op, reg = x->b[x->modrm] >> 3 & 7;

        mark( s, at, CP_CLEAN );
        if (op >= 0x70 && op <= 0x7f) { e8( s, 0x0f ); e8( s, op + 0x10 ); cp_site( s, w, after + (i8)x->b[x->len - 1] ); }
        else if (op >= 0x180 && op <= 0x18f) { i32 d; memcpy( &d, x->b + x->len - 4, 4 ); e8( s, 0x0f ); e8( s, op & 0xff ); cp_site( s, w, after + d ); }
        else if (op >= 0xe0 && op <= 0xe3)
        {
            if (x->pfx67) e8( s, 0x67 );
            e8( s, op ); e8( s, 2 );
            mark( s, after, CP_CLEAN ); E( 0xeb,0x05 );     /* rcx has changed by now */
            mark( s, after + (i8)x->b[x->len - 1], CP_CLEAN ); e8( s, 0xe9 ); cp_site( s, w, after + (i8)x->b[x->len - 1] );
        }
        else if (op == 0xe8)
        {
            i32 d; memcpy( &d, x->b + x->len - 4, 4 );
            cp_push( s, after, at ); mark( s, after + d, CP_CLEAN );
            e8( s, 0xe9 ); cp_site( s, w, after + d ); cp_want( s, w, after );
        }
        else if (op == 0xe9) { i32 d; memcpy( &d, x->b + x->len - 4, 4 ); e8( s, 0xe9 ); cp_site( s, w, after + d ); }
        else if (op == 0xeb) { e8( s, 0xe9 ); cp_site( s, w, after + (i8)x->b[x->len - 1] ); }
        else if (op == 0xc3 || op == 0xc2)
        {
            u32 extra = op == 0xc2 ? x->b[x->len - 2] | x->b[x->len - 1] << 8 : 0;
            store_rcx( s ); E( 0x48,0x8b,0x0c,0x24 );               /* mov rcx,[rsp] */
            mark( s, at, CP_RCX );
            store_tgt( s ); load_rcx( s );
            mark( s, at, CP_CLEAN );
            E( 0x48,0x8d,0xa4,0x24 ); e32( s, 8 + extra );          /* lea rsp,[rsp+8+n] */
            mark( s, 0, CP_CLEAN );
            ejmp( s, s->lookup );
        }
        else if (op == 0xff && (reg == 2 || reg == 4))
        {
            int k, start = x->rex >= 0 ? x->rex : x->modrm - 1;
            store_rcx( s );
            for (k = 0; k < start; k++) if (x->b[k] != 0x66 && x->b[k] != 0xf2 && x->b[k] != 0xf3) e8( s, x->b[k] );
            e8( s, 0x48 | (x->rex >= 0 ? x->b[x->rex] & 3 : 0) );   /* mov rcx,operand */
            e8( s, 0x8b ); e8( s, (x->b[x->modrm] & 0xc7) | 1 << 3 );
            if (x->riprel) { i32 d; memcpy( &d, x->b + x->disp, 4 ); erel( s, (void *)(after + d), 0 ); }
            else ebytes( s, x->b + x->modrm + 1, x->len - x->modrm - 1 );
            mark( s, at, CP_RCX );
            store_tgt( s ); load_rcx( s );
            mark( s, at, CP_CLEAN );
            if (reg == 2) { cp_push( s, after, at ); cp_want( s, w, after ); }
            mark( s, 0, CP_CLEAN );
            ejmp( s, s->lookup );
        }
        else if (op == 0x9d)
        {
            /* the program asks for a single step: only the processor can do that, at the real address */
            E( 0xf7,0x04,0x24,0x00,0x01,0x00,0x00, 0x74,0x08 );     /* test dword [rsp],0x100; jz */
            mark( s, at, CP_STEP );
            E( 0xc6,0x04,0x25 ); e32( s, CP_TRAP ); e8( s, 0 );
            mark( s, at, CP_CLEAN );
            ebytes( s, x->b, x->len );
        }
        else if (cp_is_far( s, x, after ))      /* lea: mov reg,address */
        {
            u64 value = after + cp_i32( x->b + x->disp );
            e8( s, 0x48 | (x->b[x->rex] >> 2 & 1) ); e8( s, 0xb8 | reg ); ebytes( s, &value, 8 );
        }
        else if (x->riprel)
        {
            i32 d; memcpy( &d, x->b + x->disp, 4 );
            ebytes( s, x->b, x->disp );
            erel( s, (void *)(after + d), x->len - x->disp - 4 );
            ebytes( s, x->b + x->disp + 4, x->len - x->disp - 4 );
        }
        else ebytes( s, x->b, x->len );
        at = after;
    }
    if (open || ((in[n-1].op & 0xf0) == 0x70) || (in[n-1].op >= 0x180 && in[n-1].op <= 0x18f) || (in[n-1].op >= 0xe0 && in[n-1].op <= 0xe3))
    {
        mark( s, at, CP_CLEAN );
        e8( s, 0xe9 ); cp_site( s, w, at );
    }
    p->code = code;
    p->newer = newer;
    s->links[p->link] = (u64)code;
    table_insert( s, pc, (u64)code );
    cp_blocks++;
    return true;
}

/* Copy the code from pc on. NULL if the instruction there cannot run as a copy. */
static u8 *cp_translate( struct copies *s, u64 pc )
{
    struct cp_work *w = NULL;
    struct cp_pc *p;
    int i;

    for (i = 0; i < MAX_THREADS; i++) if (all_copies[i] == s) w = &cp_works[i];
    cp_open( s );
    w->count = w->done = w->fixes = 0;
    w->queue[w->count++] = pc;
    while (w->done < w->count && !s->full)
    {
        if (s->next + 0x40000 > s->code + CP_CODE) { s->full = true; break; }
        if (!cp_block( s, w, w->queue[w->done++] ) && w->done == 1) { cp_close( s ); return NULL; }
    }
    for (i = 0; i < w->fixes && !s->full; i++)
    {
        i32 d;
        u8 *to;
        if (!(p = get_pc( s, w->fix[i].pc ))) break;
        if (!(to = p->code))
        {
            to = s->next;
            mark( s, p->pc, CP_CLEAN );
            jmp_mem( s, &s->links[p->link] );
            if (!s->links[p->link])
            {
                s->links[p->link] = (u64)s->next;
                cp_set_tgt( s, p->pc );
                trap( s, p->link );
            }
        }
        d = (i32)(to - (w->fix[i].site + 4));
        memcpy( w->fix[i].site, &d, 4 );
    }
    cp_close( s );
    if (s->full || !(p = get_pc( s, pc ))) return NULL;
    return p->code;
}

static const struct cp_map *cp_where( const struct copies *s, u64 ip )
{
    u32 off = ip - (u64)s->code, lo = 0, hi = s->map_count;
    while (hi - lo > 1) { u32 mid = (lo + hi) / 2; if (s->map[mid].off <= off) lo = mid; else hi = mid; }
    return &s->map[lo];
}

/* the state the program would have, for a fault or a signal inside the copy */
static void cp_map_back( struct copies *s, ucontext_t *context )
{
    _STRUCT_X86_THREAD_STATE64 *r = &context->uc_mcontext->__ss;
    const struct cp_map *e = cp_where( s, r->__rip );

    if (e->kind == CP_RCX) r->__rcx = s->rcx;
    if (e->kind == CP_LOOKUP) { r->__rcx = s->rcx; r->__rdx = s->rdx; r->__rax = s->rax; }
    if (e->kind == CP_RAX) r->__rax = s->rax;
    if (e->kind == CP_PUSHED) r->__rsp += 8;       /* the call starts again */
    if (e->kind == CP_FLAGS2)      /* after add al,127 */
    {
        u64 ax = r->__rax;
        r->__rflags = (r->__rflags & ~0x8d5ull) | (ax >> 8 & 0xd5) | (ax >> 7 & 1) << 11;
        r->__rax = s->rax;
    }
    if (e->kind == CP_FLAGS)       /* flags in ax */
    {
        u64 ax = r->__rax;
        r->__rflags = (r->__rflags & ~0x8d5ull) | (ax >> 8 & 0xd5) | (ax & 1) << 11;
        r->__rax = s->rax;
    }
    r->__rip = e->pc && e->kind != CP_STUB ? e->pc : s->tgt;
}

/* Continue at pc: in the copy if possible, otherwise at the real address. False: not in a block without execute permission */
static bool cp_continue2( struct copies *s, ucontext_t *context, u64 pc, uintptr_t page, u32 link );
static bool cp_continue( struct copies *s, ucontext_t *context, u64 pc, uintptr_t page, u32 link )
{
    bool ret = true;

    cp_writing++;       /* before reading cp_drain: see cp_stop() */
    if (!cp_drain) ret = cp_continue2( s, context, pc, page, link );
    else { context->uc_mcontext->__ss.__rip = pc; cp_drained++; }
    cp_writing--;
    return ret;
}

static bool cp_continue2( struct copies *s, ucontext_t *context, u64 pc, uintptr_t page, u32 link )
{
    _STRUCT_X86_THREAD_STATE64 *r = &context->uc_mcontext->__ss;
    struct cp_pc *p;
    u8 *code = NULL;
    bool was_full = false;

    if (taken_block != page || !page) { r->__rip = pc; return pc - page >= block_size || taken_block != page; }
    if (pc - image_start >= image_end - image_start)
    {
        table_insert( s, pc, pc );      /* code of another module runs where it is */
        r->__rip = pc;
        return true;
    }
    for (;;)
    {
        p = get_pc( s, pc );
        if (p && p->code && (!link || p->newer != link)) code = p->code;
        else if (p) { p->code = NULL; code = cp_translate( s, pc ); }
        if (!s->full || was_full) break;
        was_full = true;
        if (!cp_reset( s )) break;
        cp_resets++;
        link = 0;       /* it was in the code that is gone */
        code = NULL;
    }
    if (!code)
    {
        r->__rip = pc;
        return pc - page >= block_size;
    }
    if (link) s->links[link] = (u64)code;
    table_insert( s, pc, (u64)code );
    r->__rip = (u64)code;
    return true;
}

/* 1: resume, 0: the program's own fault, now with the real address */
static int cp_fault( struct copies *s, ucontext_t *context, siginfo_t *info, uintptr_t page )
{
    const struct cp_map *e = cp_where( s, context->uc_mcontext->__ss.__rip );

    if ((uintptr_t)info->si_addr == context->uc_mcontext->__ss.__rip || in_copies( s, (u64)info->si_addr ))
    {
        /* stopped by cp_stop(); if the copies run again by now, going back is right as well */
        cp_drained++;
        cp_map_back( s, context );
        return 1;
    }
    if (e->kind == CP_STUB && (uintptr_t)info->si_addr == CP_TRAP)
    {
        u64 pc = s->tgt;
        cp_misses++;
        /* if not as a copy, then from the real address: the next fault leads to cp_enter() */
        if (!cp_continue( s, context, pc, page, e->pc )) context->uc_mcontext->__ss.__rip = pc;
        return 1;
    }
    if (e->kind == CP_STEP && (uintptr_t)info->si_addr == CP_TRAP)
    {
        context->uc_mcontext->__ss.__rip = e->pc;
        if (page) give_up( page, "single step", e->pc );
        return 1;
    }
    cp_map_back( s, context );
    return 0;
}

/* The thread jumped to the block, or to an instruction that reaches into it. Returns why that cannot run as a copy, or NULL. */
static const char *cp_enter( ucontext_t *context, void *teb, uintptr_t page )
{
    const u64 pc = context->uc_mcontext->__ss.__rip;
    struct copies *s = get_copies( teb );

    visits++;
    if (!s) return "no memory for copies near the program";
    if (!cp_continue( s, context, pc, page, 0 )) return "instruction that cannot be copied";
    /* before the block, and not as a copy: it would fault again for ever */
    if (context->uc_mcontext->__ss.__rip == pc && pc - page >= block_size && taken_block == page && !cp_drain) return "instruction across the start of the block";
    return NULL;
}

static void cp_protect( int prot )
{
    int i;
    for (i = 0; i < MAX_THREADS; i++)
        if (all_copies[i]) mprotect( all_copies[i]->code, (all_copies[i]->next - all_copies[i]->code + PAGE - 1) & ~(PAGE - 1), prot );
}

/* Wait until no thread is there. False if that takes too long: then one was killed there, and will never leave. */
static bool cp_wait( _Atomic int *count )
{
    const double end = now() + WAIT_SECONDS;

    while (*count)
    {
        if (now() > end) return false;
        usleep( 100 );
    }
    return true;
}

/* Move all threads out of the copies (watcher thread). Call cp_go_on() after it if they have to run again:
 * until then a thread that comes to the block faults over and over.
 * Never asks for a thread's registers: Rosetta can crash when a signal comes at that moment. */
enum cp_state { CP_EMPTY, CP_BUSY, CP_STUCK };      /* no thread was in there; one was; cannot be found out */
static bool cp_stopped;

static enum cp_state cp_stop( void )
{
    const long before = cp_drained;

    cp_drain = true;
    if (!cp_wait( &cp_writing )) return CP_STUCK;
    cp_stopped = true;
    cp_protect( PROT_READ );
    usleep( 50000 );
    return cp_drained == before ? CP_EMPTY : CP_BUSY;
}

static void cp_go_on( void )
{
    if (cp_stopped) cp_protect( PROT_READ | PROT_EXEC );
    cp_stopped = false;
    cp_drain = false;
}

/* Give the memory back. The block was given back (watcher thread, at its end). If a thread was killed
 * in our handler, nothing shows when the last one has left: then the memory stays. */
static void cp_free( void )
{
    static struct copies *areas[MAX_THREADS], *rests[MAX_THREADS];
    enum cp_state state;
    int i;

    if (!copies_exist) return;
    say( "copies: %ld blocks, %u KB of code, %ld misses, full %ld times\n", cp_blocks, cp_used / 1024, cp_misses, cp_resets );
    while ((state = cp_stop()) == CP_BUSY) { cp_go_on(); usleep( 100000 ); }    /* after a give-up */
    usleep( 1000000 );
    if (state == CP_STUCK || !cp_wait( &inside ))
    {
        cp_go_on();
        say( "copies: kept, a thread was lost in the fault handler\n" );
        return;
    }
    for (i = 0; i < MAX_THREADS; i++)
    {
        struct copies *s = all_copies[i], *rest;
        if (!s) continue;
        /* outside the program's memory; pages that are not written to cost nothing */
        rest = mmap( NULL, CP_DATA, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0 );
        if (rest == MAP_FAILED) return;
        memcpy( rest, s, offsetof( struct copies, keys ) );
        rest->map = s->map;
        rest->map_count = s->map_count;
        rest->code = s->code;
        rest->teb = s->teb;
        rests[i] = rest;
        areas[i] = s;
        all_copies[i] = rest;
    }
    if (!cp_wait( &inside )) return;
    for (i = 0; i < MAX_THREADS; i++) if (areas[i]) cp_free_at( areas[i] );
    copies_exist = false;

    /* The maps too, once a thread that was stopped in a copy has surely gone on. Something else can be at these addresses later. */
    sleep( 10 );
    for (i = 0; i < MAX_THREADS; i++) all_copies[i] = NULL;
    if (!cp_wait( &inside )) return;
    for (i = 0; i < MAX_THREADS; i++)
    {
        if (!rests[i]) continue;
        munmap( rests[i]->map, CP_MAPS );
        munmap( rests[i], CP_DATA );
    }
}
