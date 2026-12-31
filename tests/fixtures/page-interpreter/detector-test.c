#include <stdio.h>
#include <windows.h>
static volatile int hit;
static LONG CALLBACK v(EXCEPTION_POINTERS *e) {
    if (e->ExceptionRecord->ExceptionCode != 0xc0000005)
        return 0;
    hit++;
    DWORD o;
    VirtualProtect((void *)(e->ExceptionRecord->ExceptionInformation[1] & ~4095ull), 4096, PAGE_READWRITE,
                   &o);
    return -1;
}
int main(int c, char **av) {
    setbuf(stdout, 0);
    unsigned char *P = VirtualAlloc(0, 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    P += 0x5000;
    int d = 0x800 - 6;
    P[0] = 0xff;
    P[1] = 5;
    memcpy(P + 2, &d, 4);
    P[6] = 0xc3;
    for (int k = 0; k < 6; k++) {
        DWORD t = GetTickCount();
        int *q = (int *)(P + 0x800);
        *q = 0;
        for (int i = 0; i < 60000; i++)
            ((void (*)(void))P)();
        printf("round %d: %lu ms %s\n", k, GetTickCount() - t, *q == 60000 ? "OK" : "WRONG");
    }
    DWORD o;
    VirtualProtect(P, 4096, PAGE_READONLY, &o);
    Sleep(3500);
    AddVectoredExceptionHandler(1, v);
    P[0xf00] = 1;
    printf("made read-only while taken, then given back: write faults %d (want 1)\n", hit);
    VirtualProtect(P, 4096, PAGE_EXECUTE_READWRITE, &o);
    printf("after idle: ");
    ((void (*)(void))P)();
    puts("ok");
    return 0;
}
