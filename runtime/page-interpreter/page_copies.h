/*
 * The fast way to run a page that is not executable: copy the program's code from it, and from
 * the module around it, to an area of our own and let Rosetta run the copy. Included by page_interp.c.
 *
 * - Writes to the page drop no translation, because nothing runs there.
 * - One area per thread. Registers and return addresses on the stack are always the real ones.
 * - Every copied block first compares the original's bytes in memory with what was copied, and
 *   again after an instruction that may have written to the rest of the block.
 * - Only jumps, calls and returns are rewritten; no instruction is emulated. What cannot be
 *   copied runs at its real address, or in the interpreter if that is on the page.
 * - Memory is writable or executable, never both. Code that ran once is not written again: links
 *   that are found later go through data.
 * - The program never sees an address in a copy: see cp_map_back().
 */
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
    struct Machine *m;
    _Atomic(void *) teb;
    bool full;
};

static struct copies *_Atomic all_copies[MAX_THREADS];
static _Atomic bool use_copies;     /* for threads that come to the page; else the interpreter */
static u32 cp_used;     /* most code bytes in one area */
static _Atomic bool copies_exist;   /* areas in use, or reserved */
static _Atomic long cp_misses, cp_blocks;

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

/* Areas from Wine, near the program: taken once at the start, on a thread of Wine's */
#define CP_AREAS 2
#define CP_DATA  ((sizeof(struct copies) + PAGE - 1) & ~(PAGE - 1))
static _Atomic uintptr_t cp_areas[CP_AREAS];

static uintptr_t cp_taken[CP_AREAS];      /* to free them */
static int (*cp_nt_free)( void *, void **, size_t *, unsigned int );

static void cp_reserve( void )
{
    int (*alloc)( void *, void **, unsigned long, size_t *, unsigned int, unsigned int ) = NULL;
    int (*protect)( void *, void **, size_t *, unsigned int, unsigned int * ) = NULL;
    void *const process = (void *)~(uintptr_t)0;
    Dl_info info;
    void *handle;
    uintptr_t near = 0x150000000;
    int i;

    if (dladdr( (void *)host.restore, &info ) && (handle = dlopen( info.dli_fname, RTLD_NOLOAD | RTLD_NOW )))
    {
        alloc = dlsym( handle, "NtAllocateVirtualMemory" );
        protect = dlsym( handle, "NtProtectVirtualMemory" );
        cp_nt_free = dlsym( handle, "NtFreeVirtualMemory" );
    }
    for (i = 0; alloc && protect && cp_nt_free && i < CP_AREAS; i++)
        for (; near < 0x1a0000000; near += 0x1000000)
        {
            void *addr = (void *)near, *code;
            size_t size = CP_DATA + CP_CODE, code_size = CP_CODE;
            unsigned int old;
            if (alloc( process, &addr, 0, &size, 0x3000, 0x04 )) continue;
            code = (u8 *)addr + CP_DATA;
            protect( process, &code, &code_size, 0x20, &old );     /* Windows sees what it is: code */
            cp_areas[i] = cp_taken[i] = (uintptr_t)addr;
            near += (size + 0xffffff) & ~0xfffffful;
            break;
        }
    copies_exist = true;
}

/* Signals that Wine or the program look at: never with an address inside a copy. The thread then
 * goes on at the real address, and comes back here at the next jump to the page. */
static const int cp_signals[] = { SIGUSR1, SIGFPE, SIGILL, SIGTRAP };
static struct sigaction cp_old[4];
static _Atomic int cp_hooked;
static void cp_map_back( struct copies *s, ucontext_t *context );

/* After the memory was freed only the map is left, for a thread that was stopped in a copy */
static bool cp_is_ours( const struct copies *s, u64 ip ) { return s->lookup || !(host.page_prot( (void *)ip ) & PROT_EXEC); }

static void cp_signal( int sig, siginfo_t *info, void *context )
{
    const u64 ip = ((ucontext_t *)context)->uc_mcontext->__ss.__rip;
    int i;

    for (i = 0; i < MAX_THREADS; i++)
        if (in_copies( all_copies[i], ip ) && cp_is_ours( all_copies[i], ip )) { cp_map_back( all_copies[i], context ); break; }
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

static struct copies *get_copies( struct thread *t, void *teb )
{
    struct copies *s = find_copies( teb );
    uintptr_t near;
    size_t size = (sizeof(*s) + PAGE - 1) & ~(PAGE - 1);
    int i;

    if (s) return cp_in_reach( s, image_start, image_end ) ? s : NULL;
    for (i = 0; i < CP_AREAS && !s; i++)
        if (cp_areas[i] && cp_in_reach( (void *)cp_areas[i], image_start, image_end )) s = (struct copies *)atomic_exchange( &cp_areas[i], 0 );
    if (!s && cp_taken[0]) return NULL;     /* with Wine, only memory that it knows of */
    for (near = (image_end + 0x1000000) & ~0xffffful; !s && near < image_start + 0x60000000; near += 0x1000000)
    {
        void *p = mmap( (void *)near, size + CP_CODE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0 );
        if (p == MAP_FAILED) { return NULL; }
        if (cp_in_reach( p, image_start, image_end )) { s = p; break; }
        munmap( p, size + CP_CODE );
    }
    if (!s) { return NULL; }
    s->code = (u8 *)s + size;
    s->next = s->code;
    if (mprotect( s->code, CP_CODE, PROT_READ | PROT_WRITE )) { return NULL; }
    cp_hook_signals();
    s->map = mmap( NULL, CP_MAP * sizeof(*s->map) + CP_PCS * sizeof(*s->pcs), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0 );
    if (s->map == MAP_FAILED) { return NULL; }
    s->pcs = (struct cp_pc *)(s->map + CP_MAP);
    s->m = &t->m;
    s->teb = teb;
    s->link_count = 1;      /* 0 is: no link */
    for (i = 0; i < (int)(CP_TABLE + CP_PROBES); i++) s->keys[i] = 1;     /* no address the program uses */
    cp_open( s );
    build_lookup( s );
    cp_close( s );
    for (i = 0; i < MAX_THREADS; i++)
    {
        struct copies *expected = NULL;
        if (atomic_compare_exchange_strong( &all_copies[i], &expected, s )) return s;
    }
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
struct insn { u8 b[16]; int len, op, modrm, rex, disp; bool riprel, pfx67; };

static bool cp_has_modrm( int op );

static bool cp_decode( struct copies *s, u64 pc, struct insn *in )
{
    sigjmp_buf outer;
    int i = 0;

    if (!(host.page_prot( (void *)pc ) & PROT_EXEC) || !(host.page_prot( (void *)(pc + 15) ) & PROT_READ)) return false;
    memset( in, 0, sizeof(*in) );
    memcpy( outer, s->m->onhalt, sizeof(outer) );
    if (sigsetjmp( s->m->onhalt, 0 ))       /* not an instruction: data after a call, for example */
    {
        memcpy( s->m->onhalt, outer, sizeof(outer) );
        return false;
    }
    LoadInstruction( s->m, pc );
    memcpy( s->m->onhalt, outer, sizeof(outer) );
    in->len = Oplength( s->m->xedd->op.rde );
    memcpy( in->b, (void *)pc, 16 );
    for (;; i++)
    {
        u8 b = in->b[i];
        if (b == 0x67) in->pfx67 = true;
        else if (b != 0x66 && b != 0xf2 && b != 0xf3 && b != 0xf0 && b != 0x2e && b != 0x36 && b != 0x3e && b != 0x26 && b != 0x64 && b != 0x65) break;
        if (i == 14) return false;
    }
    in->rex = -1;
    if ((in->b[i] & 0xf0) == 0x40) in->rex = i++;
    in->op = in->b[i++];
    if (in->op == 0xc4 || in->op == 0xc5 || in->op == 0x62) return false;    /* AVX: length not checked */
    if (in->op == 0x0f)
    {
        in->op = 0x100 | in->b[i++];
        if (in->op == 0x138 || in->op == 0x13a) in->op = in->op << 8 | in->b[i++];
    }
    in->modrm = i;
    in->disp = i + 1;
    in->riprel = (in->b[i] & 0xc7) == 5;
    if (in->riprel && in->pfx67) return false;
    if (in->riprel && in->disp + 4 <= in->len)      /* an operand that the copy cannot reach */
    {
        i32 d;
        u64 to;
        memcpy( &d, in->b + in->disp, 4 );
        to = pc + in->len + d;
        if (!cp_in_reach( s, to, to )) return false;
    }
    /* data after a call, decoded: no operand where there has to be one */
    if (in->riprel && cp_has_modrm( in->op ) && in->disp + 4 > in->len) return false;
    return in->len > 0 && in->len <= 15;
}

static bool cp_has_modrm( int op )
{
    if (op < 0x40) return (op & 7) < 4;
    if (op < 0x100) return op == 0x63 || op == 0x69 || op == 0x6b || (op >= 0x80 && op <= 0x8f) || op == 0xc0 || op == 0xc1 ||
                           op == 0xc6 || op == 0xc7 || (op >= 0xd0 && op <= 0xd3) || (op >= 0xd8 && op <= 0xdf) ||
                           op == 0xf6 || op == 0xf7 || op == 0xfe || op == 0xff;
    return !(op >= 0x180 && op <= 0x18f) && !(op >= 0x1c8 && op <= 0x1cf) && op != 0x1a2 && op != 0x131 && op != 0x1a0 &&
           op != 0x1a1 && op != 0x1a8 && op != 0x1a9 && op != 0x177 && op != 0x10b && op != 0x105;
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
    if (!cp_has_modrm( op ) || rm >> 6 == 3 || op == 0x8d) return false;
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
        i32 d;
        memcpy( &d, in->b + in->disp, 4 );
        return after + d + 64 > from && after + d < to;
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
    struct cp_pc *p = get_pc( s, pc );
    u64 at = pc, newer;
    int n = 0, i;
    bool open = true, cut = false;
    u8 *stale, *code;

    if (!p || s->full) return false;
    while (n < CP_BLOCK && open && !cut)
    {
        int op;
        if (!cp_decode( s, at, &in[n] ) || cp_is_system( &in[n] )) break;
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
    cp_check( s, pc, (const u8 *)pc, at - pc, stale );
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
        else if (x->riprel && cp_has_modrm( op ))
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

/* Continue at pc: in the copy if possible, otherwise at the real address. False: not on a page without execute permission */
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

    if (taken_page != page || !page || s->full) { r->__rip = pc; return pc - page >= PAGE || taken_page != page; }
    if (pc - image_start >= image_end - image_start)
    {
        table_insert( s, pc, pc );      /* code of another module runs where it is */
        r->__rip = pc;
        return true;
    }
    if (!sigsetjmp( s->m->onhalt, 0 ))
    {
        s->m->canhalt = true;
        p = get_pc( s, pc );
        if (p && p->code && (!link || p->newer != link)) code = p->code;
        else if (p) { p->code = NULL; code = cp_translate( s, pc ); }
    }
    s->m->canhalt = false;
    if (!code)
    {
        r->__rip = pc;
        return pc - page >= PAGE;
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
        if (page) give_up( page, "single step", e->pc, false );
        return 1;
    }
    cp_map_back( s, context );
    return 0;
}

/* The thread jumped to the page. */
static int cp_enter( ucontext_t *context, siginfo_t *info, void *teb, uintptr_t page )
{
    struct thread *t = get_thread( teb );
    struct copies *s = t ? get_copies( t, teb ) : NULL;

    if (!s || !cp_continue( s, context, context->uc_mcontext->__ss.__rip, page, 0 )) return interpret( context, info, teb, page );
    visits++;
    return 1;
}

static void cp_protect( int prot )
{
    int i;
    for (i = 0; i < MAX_THREADS; i++)
        if (all_copies[i]) mprotect( all_copies[i]->code, (all_copies[i]->next - all_copies[i]->code + PAGE - 1) & ~(PAGE - 1), prot );
}

/* Move all threads out of the copies. True if there was none (watcher thread).
 * Never asks for a thread's registers: Rosetta can crash when a signal comes at that moment. */
static bool cp_stop( void )
{
    const long before = cp_drained;

    cp_drain = true;
    while (cp_writing) usleep( 100 );
    cp_protect( PROT_READ );
    usleep( 50000 );
    return cp_drained == before;
}

static void cp_go_on( void )
{
    cp_protect( PROT_READ | PROT_EXEC );
    cp_drain = false;
}

/* Give the memory back, after cp_stop() (watcher thread). From now on pages are interpreted. */
static void cp_free( void )
{
    static struct copies *own[MAX_THREADS];
    int i, k;

    say( "copies: %ld blocks, %u KB of code, %ld misses\n", cp_blocks, cp_used / 1024, cp_misses );
    use_copies = false;
    usleep( 1000000 );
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
        all_copies[i] = rest;
        for (k = 0; k < CP_AREAS && cp_taken[k] != (uintptr_t)s; k++) ;
        if (k == CP_AREAS) own[i] = s;      /* not from Wine */
    }
    while (inside) usleep( 1000 );
    for (i = 0; i < MAX_THREADS; i++) if (own[i]) munmap( own[i], CP_DATA + CP_CODE );
    for (i = 0; i < CP_AREAS; i++)
    {
        void *addr = (void *)cp_taken[i];
        size_t size = 0;
        cp_areas[i] = 0;
        if (addr && cp_nt_free( (void *)~(uintptr_t)0, &addr, &size, 0x8000 )) say( "copies: %lx not freed\n", cp_taken[i] );
        cp_taken[i] = 0;
    }
    copies_exist = false;
}
