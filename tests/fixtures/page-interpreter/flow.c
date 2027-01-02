/* Usage: flow LIBRARY SEED COUNT [KIND|signals]
 * Random programs of 60 pieces in random places on the page and its neighbours, joined by
 * jumps, calls, returns and loops (KIND: only one of them; signals: with another thread that sends signals all the time). Each runs natively and then with the page
 * taken; registers, flags and memory must be the same. */
#define _DARWIN_C_SOURCE
#include <dlfcn.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ucontext.h>
#include <unistd.h>
#include "page_interp.h"
typedef uint8_t u8;
typedef uint64_t u64;
typedef int32_t i32;
#define I ((u8 *)0x146A00000)
#define P ((u8 *)0x146A13000)
#define D ((u64 *)0x146A20000)
static const struct cyder_page_interp_ops *ops;
static int tl(void) { return 1; }
static void ul(void) {}
static int pp(void *a) {
    uintptr_t x = (uintptr_t)a;
    return x >= 0x146A00000 && x < 0x146A40000 ? 7 : x >= 0x10000 ? 7 : 0;
}
static void rs(void *a) { mprotect((void *)((uintptr_t)a & ~4095ul), 4096, 7); }
static int prog, phase, only = -1;
static _Atomic int stop, signals;
static pthread_t main_thread;
static _Atomic int our_addresses;
static void count_signal(int s, siginfo_t *i, void *c) {
    u64 ip = ((ucontext_t *)c)->uc_mcontext->__ss.__rip;
    signals++;
    if (ip - 0x146A40000 < 0x60000000) /* between the module and the system: only copies are there */
        our_addresses++;
}
static void *send_signals(void *a) {
    while (!stop) {
        pthread_kill(main_thread, SIGUSR1);
        usleep(20);
    }
    return 0;
}
static void h(int s, siginfo_t *i, void *c) {
    if (ops && ops->fault(c, i, (void *)0x1234))
        return;
    static char b[99];
    ucontext_t *u = c;
    int n = snprintf(b, 99, "UNHANDLED %d addr %lx rip %lx prog %d phase %d\n", s, (long)i->si_addr,
                     (long)u->uc_mcontext->__ss.__rip, prog, phase);
    write(1, b, n);
    Dl_info di;
    if (dladdr((void *)u->uc_mcontext->__ss.__rip, &di))
        write(1, di.dli_sname ? di.dli_sname : "?", di.dli_sname ? strlen(di.dli_sname) : 1);
    write(1, "\n", 1);
    _exit(1);
}
static u64 rs_;
static u64 R(void) {
    rs_ ^= rs_ << 13;
    rs_ ^= rs_ >> 7;
    rs_ ^= rs_ << 17;
    return rs_;
}
static u8 *c;
static void b(int n, ...) {
    __builtin_va_list a;
    __builtin_va_start(a, n);
    while (n--)
        *c++ = __builtin_va_arg(a, int);
}
static void d4(i32 v) {
    memcpy(c, &v, 4);
    c += 4;
}
static void rel(void *t) { d4((i32)((u8 *)t - (c + 4))); }
#define N 60
// each piece i: some arithmetic, then a transfer to the next piece (pieces lie in random places, on P and on
// other pages)
static u8 *at[N + 1];
static void arith(void) {
    static const u8 regs[] = {0, 1, 2, 3, 6, 7};
    for (int k = R() % 5; k >= 0; k--) {
        int x = regs[R() % 6], y = regs[R() % 6];
        switch (R() % 9) {
        case 0:
            b(3, 0x48, (int)(R() % 8) << 3 | 1, 0xc0 | x << 3 | y);
            break;
        case 1:
            b(3, 0x48, 0xff, 0xc0 | (R() % 2) << 3 | y);
            break;
        case 2:
            b(4, 0x48, 0xc1, 0xc0 | (int)(R() % 6) << 3 | y, 1);
            break;
        case 3:
            b(3, 0x48, 0x8d, 0x05 | x << 3);
            rel(D + R() % 32);
            break;
        case 4:
            b(3, 0x48, 0x31, 0x05 | x << 3);
            rel(D + R() % 32);
            break;
        case 5:
            b(3, 0x48, 0x03, 0x05 | x << 3);
            rel(D + R() % 32);
            break;
        case 6:
            b(4, 0x48, 0x0f, 0x40 | (int)(R() % 16), 0xc0 | x << 3 | y);
            break;
        case 7:
            b(2, 0x48, 0x81);
            b(1, 0x05 | (int)(R() % 8) << 3);
            {
                i32 q = (i32)((u8 *)(D + R() % 32) - (c + 8));
                d4(q);
                d4((i32)R());
            }
            break;
        case 8:
            b(3, 0x0f, 0x90 | (int)(R() % 16), 0xc0 | x);
            break;
        }
    }
}
int main(int ac, char **v) {
    stack_t ss = {.ss_size = 1 << 19, .ss_sp = malloc(1 << 19)};
    sigaltstack(&ss, 0);
    struct sigaction sa = {0};
    sa.sa_sigaction = h;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    for (int s = 4; s <= 11; s++)
        if (s != 9)
            sigaction(s, &sa, 0);
    mmap(I, 0x40000, 7, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0);
    memcpy(I, "MZ", 2);
    *(uint32_t *)(I + 0x3c) = 0x80;
    memcpy(I + 0x80, "PE\0\0", 4);
    *(uint32_t *)(I + 0xd0) = 0x40000;
    static const struct cyder_page_interp_host host = {CYDER_PAGE_INTERP_VERSION, pp, rs, tl, ul};
    setenv("CYDER_PAGE_INTERP_PAGE", "146A13000", 1);
    cyder_page_interp_start_func st =
        (cyder_page_interp_start_func)dlsym(dlopen(v[1], RTLD_NOW), "cyder_page_interp_start");
    int n = atoi(v[3]), bad = 0;
    int with_signals = ac > 4 && !strcmp(v[4], "signals");
    if (ac > 4 && !with_signals)
        only = atoi(v[4]);
    rs_ = strtoull(v[2], 0, 10) * 0x9e3779b97f4a7c15ull | 1;
    static u8 code[3][0x3000];
    static u64 m0[256], m1[256], mi[256];
    ops = st(&host);
    pthread_t sender;
    if (with_signals) {
        struct sigaction u = {0};
        u.sa_sigaction = count_signal;
        u.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESTART;
        sigaction(SIGUSR1, &u, 0);
        main_thread = pthread_self();
        pthread_create(&sender, 0, send_signals, 0);
    }
    for (int q = 0; q < n; q++) {
        for (int k = 0; k < 256; k++)
            mi[k] = R();
        u8 save[3][4096];
        mprotect(P, 4096, 7);
        // places: slots of 128 bytes over 3 pages, shuffled
        int sl[96];
        for (int k = 0; k < 96; k++)
            sl[k] = k;
        for (int k = 95; k; k--) {
            int j = R() % (k + 1), t = sl[k];
            sl[k] = sl[j];
            sl[j] = t;
        }
        for (int k = 0; k <= N; k++)
            at[k] = P - 0x1000 + sl[k] * 128;
        for (int k = 0; k < 3 * 4096; k++)
            (P - 0x1000)[k] = R();
        for (int k = 0; k < N; k++) {
            c = at[k];
            arith();
            u8 *t = at[k + 1];
            int how = only >= 0 ? only : R() % 15;
            switch (how) {
            case 0:
                b(1, 0xe9);
                rel(t);
                break;
            case 1:
                b(2, 0x0f, 0x80 | (int)(R() % 16));
                rel(t);
                b(1, 0xe9);
                rel(t);
                break;
            case 2:
                b(1, 0xe8);
                rel(t);
                break; // leaves a return address, dropped at the end
            case 3:
                b(3, 0x48, 0x8d, 0x05);
                rel(t);
                b(1, 0x50);
                b(1, 0xc3);
                break; // lea rax; push; ret
            case 4:
                mi[100 + k] = (u64)t;
                b(2, 0xff, 0x25);
                rel(D + 100 + k);
                break;
            case 5:
                mi[100 + k] = (u64)t;
                b(2, 0xff, 0x15);
                rel(D + 100 + k);
                break;
            case 6: {
                int r = (int)(R() % 6);
                static const u8 g[] = {0, 1, 2, 3, 6, 7};
                r = g[r];
                b(3, 0x48, 0x8d, 0x05 | r << 3);
                rel(t);
                if (R() % 2)
                    b(2, 0xff, 0xe0 | r);
                else
                    b(2, 0xff, 0xd0 | r);
                break;
            }
            case 7:
                mi[100 + k] = (u64)t;
                b(3, 0x48, 0x8d, 0x0d);
                rel(D);
                b(2, 0xff, 0xa1);
                d4((100 + k) * 8);
                break; // jmp [rcx+d]
            case 8:
                b(1, 0xe8);
                d4(0);
                b(1, 0x58);
                b(2, 0x48, 0x05);
                d4((i32)(t - (c - 3)));
                b(2, 0xff, 0xe0);
                {
                }
                break; // call $+5; pop rax; add rax; jmp rax
            case 9:
                mi[100 + k] = (u64)t;
                b(2, 0xff, 0x35);
                rel(D + 100 + k);
                b(3, 0xc2, 16, 0);
                b(0);
                break; // push [m]; ret 16
            case 10:
                b(4, 0x48, 0xc7, 0xc1, 3);
                b(3, 0, 0, 0);
                {
                    u8 *l = c;
                    b(3, 0x48, 0xff, 0xc2);
                    b(1, 0xe0 + (int)(R() % 3));
                    b(1, (int)(u8)(l - (c + 1)));
                }
                b(1, 0xe9);
                rel(t);
                break;
            case 11:
                b(1, 0x9c);
                b(1, 0x9d);
                b(1, 0xe3);
                b(1, 5);
                b(1, 0xe9);
                rel(t);
                b(1, 0xe9);
                rel(t);
                break;
            case 13: // lea rax,[2 GB below]; add rdx,rax: a copy above the module cannot reach that
                b(3, 0x48, 0x8d, 0x05);
                d4(0x80010000);
                b(3, 0x48, 0x01, 0xc2);
                b(1, 0xe9);
                rel(t);
                break;
            case 12: { // lea rax,[number in the add below]; mov [rax],bl; add rdx,number
                b(3, 0x48, 0x8d, 0x05);
                u8 *f = c;
                c += 4;
                b(2, 0x88, 0x18);
                b(3, 0x48, 0x81, 0xc2);
                i32 q = (i32)(c - (f + 4));
                memcpy(f, &q, 4);
                d4(0x01020304);
                b(1, 0xe9);
                rel(t);
                break;
            }
            case 14: { // the same through r12, whose encoding looks like the stack's
                b(2, 0x41, 0x54); // push r12
                b(3, 0x4c, 0x8d, 0x25);
                u8 *f = c;
                c += 4;
                b(4, 0x41, 0x88, 0x1c, 0x24);
                b(2, 0x41, 0x5c); // pop r12
                b(3, 0x48, 0x81, 0xc2);
                i32 q = (i32)(c - (f + 4));
                memcpy(f, &q, 4);
                d4(0x01020304);
                b(1, 0xe9);
                rel(t);
                break;
            }
            }
            if (c - at[k] > 128) {
                puts("piece too long");
                return 2;
            }
        }
        c = at[N];
        b(1, 0x9c);
        b(1, 0x8f);
        b(1, 5);
        rel(D + 33);
        static const u8 rg[] = {0, 1, 2, 3, 6, 7};
        for (int k = 0; k < 6; k++) {
            b(3, 0x48, 0x89, 5 | rg[k] << 3);
            rel(D + 40 + k);
        }
        b(3, 0x48, 0x8b, 0x25);
        rel(D + 50);
        b(4, 0x41, 0x5f, 0x41, 0x5e);
        b(6, 0x41, 0x5d, 0x41, 0x5c, 0x5d, 0x5b);
        b(1, 0xc3);
        // entry: saves, switches stack pointer down a little, sets registers
        u8 *en = I + 0x1000;
        c = en;
        b(6, 0x53, 0x55, 0x41, 0x54, 0x41, 0x55);
        b(4, 0x41, 0x56, 0x41, 0x57);
        b(3, 0x48, 0x89, 0x25);
        rel(D + 50);
        b(3, 0x48, 0x81, 0xec);
        d4(0x2000);
        for (int k = 0; k < 6; k++) {
            b(3, 0x48, 0x8b, 5 | rg[k] << 3);
            rel(D + 60 + k);
        }
        b(1, 0xe9);
        rel(at[0]);
        u8 keep[0x3000];
        memcpy(keep, P - 0x1000, 0x3000);
        prog = q;
        phase = 0;
        memcpy(D, mi, sizeof mi);
        ((void (*)(void))en)();
        memcpy(m0, D, sizeof m0);
        memcpy(P - 0x1000, keep, 0x3000);
        memcpy(D, mi, sizeof mi);
        mprotect(P, 4096, 3);
        phase = 1;
        ((void (*)(void))en)();
        memcpy(m1, D, sizeof m1);
        m0[50] = m1[50] = 0;
        m0[33] &= ~0x10;
        m1[33] &= ~0x10; /* AF is undefined after logic */
        for (int k = 0; k < 256; k++)
            if (m0[k] != m1[k]) {
                if (bad++ < 6)
                    printf("program %d: slot %d native %llx copy %llx\n", q, k, m0[k], m1[k]);
                break;
            }
    }
    stop = 1;
    if (with_signals) {
        pthread_join(sender, 0);
        printf("%d signals, %d with an address in a copy, ", signals, our_addresses);
        bad += !signals + our_addresses;
    }
    printf("seed %s: %d programs, %d wrong\n", v[2], n, bad);
    return !!bad;
}
