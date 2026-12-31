/* Two pages, one after the other, keep Rosetta's exception thread busy. The first one is full of breakpoints, which
 * the interpreter cannot run; the second is the kind it is for. The detector has to refuse
 * the first and still take the second. Usage: wrong-page-first */
#include <windows.h>
#include <stdio.h>

static LONG CALLBACK skip_breakpoint( EXCEPTION_POINTERS *e )
{
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_BREAKPOINT) return EXCEPTION_CONTINUE_SEARCH;
    e->ContextRecord->Rip++;
    return EXCEPTION_CONTINUE_EXECUTION;
}

int main(void)
{
    unsigned char *mem = VirtualAlloc( 0, 0x20000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE );
    unsigned char *breaks = mem, *mixed = mem + 0x10000;
    int offset = 0x800 - 6, i, round, *counter = (int *)(mixed + 0x800);

    setbuf( stdout, NULL );
    AddVectoredExceptionHandler( 1, skip_breakpoint );
    breaks[0] = 0xcc; breaks[1] = 0xc3;                                 /* int3; ret */
    mixed[0] = 0xff; mixed[1] = 5; memcpy( mixed + 2, &offset, 4 ); mixed[6] = 0xc3;  /* inc [rip+x]; ret */

    DWORD start = GetTickCount();
    while (GetTickCount() - start < 1500) ((void (*)(void))breaks)();
    for (round = 0; round < 6; round++)
    {
        *counter = 0;
        start = GetTickCount();
        for (i = 0; i < 100000; i++) ((void (*)(void))mixed)();
        printf( "round %d: %lu ms %s\n", round, GetTickCount() - start, *counter == 100000 ? "OK" : "WRONG" );
    }
    return 0;
}
