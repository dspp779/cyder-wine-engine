#include <intrin.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
static unsigned char *P;
static double ms(LARGE_INTEGER a) {
    LARGE_INTEGER b, f;
    QueryPerformanceCounter(&b);
    QueryPerformanceFrequency(&f);
    return (b.QuadPart - a.QuadPart) * 1e3 / f.QuadPart;
}
static void put(int o, const char *s, int n) { memcpy(P + o, s, n); }
static volatile int hits;
static ULONG_PTR a0, a1;
static DWORD code;
static ULONG_PTR rax, rip;
static LONG CALLBACK veh(EXCEPTION_POINTERS *e) {
    if (e->ContextRecord->Rip - (ULONG_PTR)P >= 4096)
        return EXCEPTION_CONTINUE_SEARCH;
    hits++;
    code = e->ExceptionRecord->ExceptionCode;
    a1 = e->ExceptionRecord->ExceptionInformation[1];
    rax = e->ContextRecord->Rax;
    rip = e->ContextRecord->Rip;
    e->ContextRecord->Rip += 2;
    return EXCEPTION_CONTINUE_EXECUTION;
}
static volatile LONG stop;
static DWORD WINAPI adder(void *x) {
    for (int i = 0; i < 200000; i++)
        InterlockedIncrement((LONG *)x);
    return 0;
}
int main(void) {
    setbuf(stdout, 0);
    P = VirtualAlloc((void *)0x146A10000, 0x5000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    if (!P) {
        puts("alloc failed");
        return 1;
    }
    P += 0x3000;
    AddVectoredExceptionHandler(1, veh);
    {
        put(0, "\x65\x48\x8b\x04\x25\x30\0\0\0\xc3", 10);
        void *t = ((void *(*)(void))P)();
        printf("gs/TEB %s\n", t == NtCurrentTeb() ? "OK" : "WRONG");
    }
    {
        int c[4], n;
        static const char s[] = "\x53\xb8\x01\0\0\0\x31\xc9\x0f\xa2\x89\xc8\x5b\xc3";
        put(0x40, s, 14);
        __cpuid(c, 1);
        n = ((int (*)(void))(P + 0x40))();
        printf("cpuid %s\n", n == c[2] ? "OK" : "WRONG");
    }
    {
        int d = 0x800 - 6;
        P[0] = 0xff;
        P[1] = 5;
        memcpy(P + 2, &d, 4);
        P[6] = 0xc3;
        *(int *)(P + 0x800) = 0;
        LARGE_INTEGER t;
        QueryPerformanceCounter(&t);
        for (int i = 0; i < 100000; i++)
            ((void (*)(void))P)();
        printf("write+call x100000: %.1f ms count %s\n", ms(t),
               *(int *)(P + 0x800) == 100000 ? "OK" : "WRONG");
    }
    {
        put(0x100, "\xb8\x07\0\0\0\x8b\x01\xc3", 8);
        for (int i = 0; i < 500; i++)
            ((int (*)(void *, void *, void *, void *))(P + 0x100))(0, 0, 0, 0);
        printf("own fault: %d code %lx rax %s rip %s\n", hits, code, rax == 7 ? "OK" : "WRONG",
               rip == (ULONG_PTR)P + 0x105 ? "OK" : "WRONG");
    }
    {
        hits = 0;
        char *g = VirtualAlloc(0, 4096, MEM_COMMIT, PAGE_READWRITE | PAGE_GUARD);
        put(0x120, "\x8a\x01\x90\xc3", 4);
        ((int (*)(void *))(P + 0x120))(g);
        ((int (*)(void *))(P + 0x120))(g);
        printf("guard page: %d (want 1) code %lx\n", hits, code);
    }
    {
        DWORD o;
        VirtualProtect(P, 4096, PAGE_EXECUTE_READ, &o);
        VirtualProtect(P, 4096, PAGE_EXECUTE_READWRITE, &o);
        MEMORY_BASIC_INFORMATION i;
        VirtualQuery(P, &i, sizeof i);
        printf("VirtualQuery protect %lx (want 40), old %lx (want 20)\n", i.Protect, o);
    }
    {
        put(0xffa, "\xb8\x2a\0\0\0\xc3", 6);
        DWORD o;
        VirtualProtect(P + 4096, 4096, PAGE_NOACCESS, &o);
        hits = 0;
        int r = ((int (*)(void))(P + 0xffa))();
        printf("last instruction of the page: %d (want 42), stray faults %d\n", r, hits);
        VirtualProtect(P + 4096, 4096, PAGE_EXECUTE_READWRITE, &o);
    }
    {
        *(LONG *)(P + 0x900) = 0;
        put(0x140, "\xb9\x40\x0d\x03\0\xf0\xff\x05\xb4\x07\0\0\xff\xc9\x75\xf5\xc3", 17);
        HANDLE h = CreateThread(0, 0, adder, P + 0x900, 0, 0),
               h2 = CreateThread(0, 0, (void *)(P + 0x140), 0, 0, 0);
        ((void (*)(void))(P + 0x140))();
        WaitForSingleObject(h, INFINITE);
        WaitForSingleObject(h2, INFINITE);
        printf("3 threads, locked adds: %ld (want 600000)\n", *(LONG *)(P + 0x900));
    }
    {
        put(0x180, "\xd9\xe8\xdd\x1a\xc3", 5);
        double d = 0;
        ((void (*)(void *, double *))(P + 0x180))(0, &d);
        printf("x87 falls back: %g (want 1)\n", d);
    }
    return 0;
}
