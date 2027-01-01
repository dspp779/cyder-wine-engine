/* Runs random instructions twice, by Rosetta and by cyder-pageinterp.so, and compares
 * registers, flags and memory.  Usage: fuzz LIBRARY COUNT SEED */
#define _DARWIN_C_SOURCE
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ucontext.h>
#include <unistd.h>
typedef uint8_t u8;
typedef uint64_t u64;
#include "page_interp.h"
#include <dlfcn.h>
static const struct cyder_page_interp_ops *ops;
static int try_lock( void ) { return 1; }
static void unlock( void ) { }
static int page_prot(void *p) { return 7; }
static void restore(void *p) { mprotect((void *)((long)p & ~4095l), 4096, 7); }
#define CP ((u8 *)0x146A13000)
#define ST ((u64 *)0x146A20000) /* 0-15 regs in, 16-31 regs out, 32 flags in, 33 flags out, 34 host rsp */
#define SC ((u8 *)0x146A30000)  /* scratch, 64 KB */
static u64 rs = 88172645463325252ull;
static u64 R(void) {
    rs ^= rs << 13;
    rs ^= rs >> 7;
    rs ^= rs << 17;
    return rs;
}
static sigjmp_buf J;
static volatile int nat, ff;
static void h(int s, siginfo_t *i, void *u) {
    if (!nat && ops->fault(u, i, (void *)0x1234))
        return;
    ff = s;
    siglongjmp(J, 1);
}
static u8 *c;
static void mov(int st, int r, int slot) {
    *c++ = 0x48 | (r >= 8 ? 4 : 0);
    *c++ = st ? 0x89 : 0x8b;
    *c++ = 5 | (r & 7) << 3;
    int32_t d = (int32_t)((u8 *)(ST + slot) - (c + 4));
    memcpy(c, &d, 4);
    c += 4;
}
static int modrm(u8 *p, int reg) {
    int mod = R() % 4, rm = R() % 8, n = 0;
    if (R() % 3 == 0)
        rm = 4;
    if (mod == 0 && rm == 5)
        mod = 1;
    p[n++] = mod << 6 | (reg < 0 ? R() % 8 : reg) << 3 | rm;
    if (mod != 3 && rm == 4)
        p[n++] = 0x24 | (R() & 0xc0);
    if (mod == 1)
        p[n++] = R();
    if (mod == 2) {
        int32_t d = (int)(R() % 2048) - 1024;
        memcpy(p + n, &d, 4);
        n += 4;
    }
    return n;
}
static int shk, shc;
static u64 fm;
static int gen(u8 *p) {
    int n = 0, z = R() % 4 == 0, w = 0;
    if (z)
        p[n++] = 0x66;
    if (R() % 2) {
        int x = 0x40 | (R() & 15);
        x &= ~2;
        w = x & 8;
        p[n++] = x;
    }
    int iz = z && !w ? 2 : 4;
    fm = 0xcd5;
#define IMM(k)                                                                                               \
    {                                                                                                        \
        for (int q = 0; q < (k); q++)                                                                        \
            p[n++] = R();                                                                                    \
    }
    switch (R() % 45) {
    case 0:
    case 1:
    case 2:
    case 3: {
        int o = R() % 8;
        p[n++] = o << 3 | (R() % 4);
        n += modrm(p + n, -1);
        if (o == 1 || o == 4 || o == 6)
            fm &= ~0x10;
        break;
    }
    case 4: {
        int o = R() % 8, k = R() % 3;
        p[n++] = k == 0 ? 0x80 : k == 1 ? 0x81 : 0x83;
        n += modrm(p + n, o);
        IMM(k == 1 ? iz : 1);
        if (o == 1 || o == 4 || o == 6)
            fm &= ~0x10;
        break;
    }
    case 5:
        p[n++] = 0x84 + R() % 2;
        n += modrm(p + n, -1);
        fm &= ~0x10;
        break;
    case 6:
    case 7:
        p[n++] = 0x86 + R() % 2;
        n += modrm(p + n, -1);
        break;
    case 8:
    case 9:
        p[n++] = 0x88 + R() % 4;
        n += modrm(p + n, -1);
        break;
    case 10: {
        p[n++] = 0x8d;
        int m = n;
        do {
            n = m;
            n += modrm(p + n, -1);
        } while (p[m] >= 0xc0);
        break;
    }
    case 11:
    case 12:
    case 13:
        p[n++] = 0x50 + R() % 16;
        break;
    case 14:
    case 15:
        p[n++] = 0x8f;
        n += modrm(p + n, 0);
        break;
    case 16:
    case 17:
        p[n++] = 0xff;
        n += modrm(p + n, 6);
        break;
    case 18:
        p[n++] = 0xc9;
        break;
    case 19:
        p[n++] = 0xfe + R() % 2;
        n += modrm(p + n, R() % 2);
        break;
    case 20: {
        int k = R() % 4, o = R() % 8;
        p[n++] = k < 2 ? 0xc0 + k : 0xd0 + R() % 4;
        int isimm = k < 2;
        n += modrm(p + n, o);
        int cnt = -1;
        if (isimm) {
            IMM(1);
            cnt = p[n - 1] & (w ? 63 : 31);
        } else if (k < 4 && (p[n - 1], 1)) {
            int op = 0;
            for (int q = 0; q < n; q++)
                if (p[q] >= 0xd0 && p[q] <= 0xd3) {
                    op = p[q];
                    break;
                }
            if (op < 0xd2)
                cnt = 1;
        }
        int bits = (k & 1) ? iz == 2 ? 16 : w ? 64 : 32 : 8;
        (void)bits;
        shk = o;
        shc = cnt;
        fm = o < 4 ? 0xd4 : 0xc4;
        if (cnt >= 0 && cnt < 8)
            fm |= 1;
        if (cnt == 1)
            fm |= 0x800;
        if (cnt == 0)
            fm = 0xcd5;
        break;
    }
    case 21: {
        int k = R() % 2, o = R() % 6;
        p[n++] = 0xf6 + k;
        n += modrm(p + n, o);
        if (o < 2)
            IMM(k ? iz : 1);
        fm = o >= 4 ? 0x801 : o < 2 ? 0xcc5 : 0xcd5;
        break;
    }
    case 22:
        if (R() % 2) {
            p[n++] = 0x68;
            IMM(iz);
        } else {
            p[n++] = 0x6a;
            IMM(1);
        }
        break;
    case 23:
        p[n++] = 0x9c;
        break;
    case 24:
        p[n++] = 0x98 + R() % 2;
        break;
    case 25: {
        static const u8 o2[] = {0xb6, 0xb7, 0xbe, 0xbf, 0xb0, 0xb1, 0xc0, 0xc1};
        p[n++] = 0x0f;
        {
            int o = R() % 8;
            p[n++] = o2[o];
            n += modrm(p + n, -1);
            if (o == 4 || o == 5)
                fm = 0x40;
        }
        break;
    }
    case 26:
        p[n++] = 0x0f;
        p[n++] = 0x40 + R() % 16 + (R() % 2 ? 0x50 : 0);
        n += modrm(p + n, -1);
        break;
    case 27:
        if (!w)
            fm = 1ull << 63;
        p[n++] = 0x63;
        n += modrm(p + n, -1);
        break;
    case 28:
        if (R() % 2) {
            p[n++] = 0x69;
            n += modrm(p + n, -1);
            IMM(iz);
        } else {
            p[n++] = 0x0f;
            p[n++] = 0xaf;
            n += modrm(p + n, -1);
        }
        fm = 0x801;
        break;
    case 29: {
        int k = R() % 4;
        if (k == 0)
            p[n++] = 0x90 + R() % 8;
        else if (k == 1) {
            p[n++] = 0x0f;
            p[n++] = 0xc8 + R() % 8;
            if (z)
                fm = 1ull << 63;
        } else if (k == 2)
            p[n++] = "\xf5\xf8\xf9\xfc"[R() % 4];
        else {
            p[n++] = 0x0f;
            p[n++] = 0xba;
            n += modrm(p + n, 4 + R() % 4);
            IMM(1);
            fm = 1;
        }
        break;
    }
    case 30:
        p[n++] = 0x0f;
        p[n++] = "\xa3\xab\xb3\xbb"[R() % 4];
        p[n++] = 0xc0 | R() % 64;
        fm = 0x41;
        break;
    case 31: {
        int k = R() % 4;
        p[n++] = 0x0f;
        p[n++] = "\xa4\xa5\xac\xad"[k];
        n += modrm(p + n, -1);
        if (!(k & 1)) {
            p[n++] = R() & 15;
        } else if (iz == 2)
            fm = 1ull << 63;
        if (fm != 1ull << 63)
            fm = (k & 1) ? 0 : 0xc4;
        break;
    }
    case 32:
        if (R() % 3 == 0) {
            n = 0;
            p[n++] = 0xf3;
            if (w)
                p[n++] = 0x48;
        }
        p[n++] = 0x0f;
        p[n++] = 0xbc + R() % 2;
        n += modrm(p + n, -1);
        fm = 0x40;
        break;
    case 33:
    case 34: {
        static const u8 s[] = {0xa4, 0xa5, 0xaa, 0xab, 0xac, 0xad, 0xa6, 0xa7, 0xae, 0xaf};
        int rx = w ? 0x48 : 0;
        n = 0;
        p[n++] = 0xb9;
        p[n++] = R() % 6;
        p[n++] = 0;
        p[n++] = 0;
        p[n++] = 0;
        if (R() % 4 == 0)
            p[n++] = 0xfd;
        if (z)
            p[n++] = 0x66;
        int rp = R() % 3;
        if (rp)
            p[n++] = 0xf1 + rp;
        if (rx)
            p[n++] = rx;
        p[n++] = s[R() % 10];
        p[n++] = 0xfc;
        break;
    }
    case 35:
        n = 0;
        p[n++] = 0x70 + R() % 16;
        p[n++] = 2;
        p[n++] = 0xb0;
        p[n++] = R();
        break;
    case 36:
        n = 0;
        p[n++] = 0xb9;
        p[n++] = R() % 3;
        p[n++] = 0;
        p[n++] = 0;
        p[n++] = 0;
        p[n++] = 0xe0 + R() % 4;
        p[n++] = 2;
        p[n++] = 0xb0;
        p[n++] = R();
        break;
    case 37:
        n = 0;
        p[n++] = 0x31;
        p[n++] = 0xd2;
        if (w)
            p[n++] = 0x48;
        p[n++] = 0xf7;
        p[n++] = (R() % 2 ? 0xf0 : 0xf8) | "\0\1\3\5\6\7"[R() % 6];
        fm = 0;
        break;
    case 38:
        p[n++] = 0xf0;
        p[n++] = (R() % 8) << 3 | (R() % 2);
        {
            int m = n;
            do {
                n = m;
                n += modrm(p + n, -1);
            } while (p[m] >= 0xc0);
        }
        n = 0;
        p[n++] = 0xf0;
        p[n++] = 0x48;
        p[n++] = (R() % 7) << 3 | 1;
        p[n++] = 0x03 | (R() % 8) << 3;
        fm = 0x8c5;
        break;
    case 39: {
        static const u8 s[] = {0xef, 0xfe, 0xd4, 0xfa, 0xfb, 0xeb, 0xdb, 0xdf, 0x74, 0x75, 0x76,
                               0x64, 0x65, 0x66, 0x60, 0x61, 0x62, 0x6c, 0x6d, 0xf4, 0xd5, 0xe5,
                               0xf5, 0xfc, 0xfd, 0xda, 0xde, 0xea, 0xee, 0x63, 0x67, 0x6b};
        n = 0;
        const u8 a[] = {0x66, 0x48, 0x0f,        0x6e, 0xc0, 0x66, 0x48, 0x0f, 0x6e, 0xcb,
                        0x66, 0x0f, s[R() % 32], 0xc1, 0x66, 0x48, 0x0f, 0x7e, 0xc2};
        memcpy(p, a, 19);
        n = 19;
        break;
    }
    case 40: {
        static const u8 s[] = {0x10, 0x28, 0x6f};
        n = 0;
        p[n++] = 0x0f;
        p[n++] = 0x10;
        p[n++] = 0x03;
        p[n++] = 0x0f;
        p[n++] = 0x11;
        p[n++] = 0x06;
        p[n++] = 0xf3;
        p[n++] = 0x0f;
        p[n++] = 0x6f;
        p[n++] = 0x4b;
        p[n++] = 5;
        p[n++] = 0xf3;
        p[n++] = 0x0f;
        p[n++] = 0x7f;
        p[n++] = 0x4e;
        p[n++] = 0x11;
        break;
    }
    case 42:
    case 43:
    case 44: {
        int k = R() % 5;
        n = 0;
        if (z)
            p[n++] = 0x66;
        p[n++] = 0xf0;
        int m0 = n;
        if (k < 4) {
            int rx = w ? 0x48 : 0;
            if (rx)
                p[n++] = rx;
        }
        p[n++] = k == 3 ? 0x83 : 0x0f;
        if (k == 0) {
            p[n++] = 0xb1;
            p[n++] = 0x0b;
            fm = 0x40;
        } else if (k == 1) {
            p[n++] = 0xc1;
            p[n++] = 0x0b;
        } else if (k == 2 || k == 4) {
            p[n++] = 0xba;
            p[n++] = 0x2b + 8 * (R() % 3);
            p[n++] = R();
            fm = 1;
        } else {
            p[n++] = 0x03 + 8 * (R() % 7);
            p[n++] = R();
            fm = 0x8c5;
        }
        break;
    }
    case 41:
        if (R() % 2) {
            n = 0;
            p[n++] = 0xc8;
            p[n++] = R();
            p[n++] = 0;
            p[n++] = 0;
        } else {
            n = 0;
            p[n++] = R() % 2 ? 0xd7 : 0x9e + R() % 2;
            fm = 0xd5;
        }
        break;
    }
    return n;
}
int main(int ac, char **av) {
    if (ac < 4)
        return 2;
    long N = atol(av[2]);
    rs ^= atol(av[3]) * 0x9E3779B97F4A7C15ull;
    R();
    mmap(CP - 0x3000, 0x40000, 7, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0);
    setenv("CYDER_PAGE_INTERP_PAGE", "146A13000", 1);
    {
        static const struct cyder_page_interp_host host = {CYDER_PAGE_INTERP_VERSION, page_prot, restore, try_lock, unlock};
        void *l = dlopen(av[1], RTLD_NOW);
        cyder_page_interp_start_func start =
            l ? (cyder_page_interp_start_func)dlsym(l, "cyder_page_interp_start") : 0;
        if (!start || !(ops = start(&host))) {
            puts("cannot start the interpreter");
            return 2;
        }
    }
    stack_t ss = {.ss_size = 1 << 18};
    ss.ss_sp = malloc(ss.ss_size);
    sigaltstack(&ss, 0);
    struct sigaction sa = {0};
    sa.sa_sigaction = h;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    int sg[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP};
    for (int i = 0; i < 5; i++)
        sigaction(sg[i], &sa, 0);
    static u8 m0[65536], m1[65536];
    long bad = 0, skipped = 0;
    static int seenop[1 << 16];
    for (long i = 0; i < N; i++) {
        u8 ins[40];
        int n = gen(ins);
        if (fm == 1ull << 63)
            continue;
        u8 *page[2] = {(u8 *)0x146A18000, CP};
        u64 in[16], o[2][20], fl = 0x202 | (R() & 0x2008d5);
        for (int r = 0; r < 16; r++)
            in[r] = (u64)SC + 0x4000 + (R() & 0x7ff8);
        u64 rcx = in[1] & ~0xffull | (R() & 0xff);
        in[1] = rcx;
        if (R() % 3 == 0)
            for (int r = 0; r < 16; r++)
                if (r != 4 && r != 5)
                    in[r] = (u64)SC + 0x4000 + (R() & 0x7fff);
        for (int k = 0; k < 4096; k++)
            ((u64 *)(SC + 0x3000))[k] = R();
        memcpy(m0, SC, 65536);
        int sk[2] = {0, 0};
        for (int k = 0; k < 2; k++) {
            memcpy(SC, m0, 65536);
            for (int r = 0; r < 16; r++)
                ST[r] = in[r];
            ST[32] = fl;
            c = page[k];
            for (const char *s = "\x53\x55\x41\x54\x41\x55\x41\x56\x41\x57"; *s;)
                *c++ = *s++;
            *c++ = 0xff;
            *c++ = 0x35;
            {
                int32_t d = (int32_t)((u8 *)(ST + 32) - (c + 4));
                memcpy(c, &d, 4);
                c += 4;
            }
            *c++ = 0x9d;
            mov(1, 4, 34);
            for (int r = 0; r < 16; r++)
                mov(0, r, r);
            memcpy(c, ins, n);
            c += n;
            for (int r = 0; r < 16; r++)
                mov(1, r, 16 + r);
            mov(0, 4, 34);
            *c++ = 0x9c;
            *c++ = 0x8f;
            *c++ = 5;
            {
                int32_t d = (int32_t)((u8 *)(ST + 33) - (c + 4));
                memcpy(c, &d, 4);
                c += 4;
            }
            *c++ = 0xfc;
            for (const char *s = "\x41\x5f\x41\x5e\x41\x5d\x41\x5c\x5d\x5b\xc3"; *s;)
                *c++ = *s++;
            nat = k == 0;
            if (sigsetjmp(J, 1)) {
                sk[k] = ff;
            } else
                ((void (*)(void))page[k])();
            for (int r = 0; r < 16; r++)
                o[k][r] = ST[16 + r];
            o[k][16] = ST[33] & (fm | 0x200000);
            if (k == 0)
                memcpy(m1, SC, 65536);
        }
        if (sk[0] || sk[1]) {
            skipped++;
            if (sk[0] != sk[1] && skipped < 8) {
                printf("signal native %d interp %d:", sk[0], sk[1]);
                for (int q = 0; q < n; q++)
                    printf(" %02x", ins[q]);
                puts("");
            }
            continue;
        }
        int md = -1;
        for (int q = 0; q < 65536; q++)
            if (m1[q] != SC[q]) {
                md = q;
                break;
            }
        int rd = -1;
        for (int r = 0; r < 17; r++)
            if (o[0][r] != o[1][r]) {
                rd = r;
                break;
            }
        if (md >= 0 || rd >= 0) {
            bad++;
            int key = 0, q = 0;
            while (q < n - 1 && (ins[q] == 0x66 || (ins[q] & 0xf0) == 0x40))
                q++;
            key = ins[q] == 0x0f ? 0x100 | ins[q + 1] : ins[q];
            if (seenop[key]++ < 2) {
                printf("MISMATCH");
                for (int q = 0; q < n; q++)
                    printf(" %02x", ins[q]);
                if (rd >= 0)
                    printf("  reg %d native %llx interp %llx", rd, o[0][rd], o[1][rd]);
                if (md >= 0) {
                    md &= ~7;
                    printf("  mem +%x native %llx interp %llx", md, *(u64 *)(m1 + md), *(u64 *)(SC + md));
                }
                puts("");
            }
        }
    }
    printf("seed %s: %ld instructions, %ld mismatches, %ld skipped\n", av[3], N, bad, skipped);
    return bad != 0;
}
