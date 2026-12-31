#include <stdio.h>
#include <windows.h>
static LONG CALLBACK v(EXCEPTION_POINTERS *e) {
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_BREAKPOINT)
        return 0;
    e->ContextRecord->Rip++;
    return -1;
}
int main(void) {
    AddVectoredExceptionHandler(1, v);
    unsigned char *P = VirtualAlloc(0, 4096, MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    P[0] = 0xcc;
    P[1] = 0xc3;
    DWORD t = GetTickCount();
    int n = 0;
    while (GetTickCount() - t < 6000) {
        ((void (*)(void))P)();
        n++;
    }
    printf("int3 only: %d in 6 s\n", n);
    return 0;
}
