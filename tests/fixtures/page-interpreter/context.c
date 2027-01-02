/* A thread runs on a page that it writes to, while another stops it and reads its registers.
 * In between the time is over and the page is given back. At the end no memory of ours may be left. */
#include <stdio.h>
#include <windows.h>
static unsigned char *P;
/* in a section that is writable and executable, as in Mabinogi's client */
__asm__(".section .both,\"xw\"\n.balign 4096\nblock: .fill 0x5000,1,0\n.text");
extern unsigned char block[];
static volatile LONG stop, calls;
static DWORD WINAPI worker(void *x) {
    while (!stop) {
        ((void (*)(void))P)();
        calls++;
    }
    return 0;
}
static void regions(const char *when) {
    MEMORY_BASIC_INFORMATION i;
    SIZE_T both = 0, code = 0, big = 0;
    for (char *a = (char *)0x141000000; a < (char *)0x1a0000000 && VirtualQuery(a, &i, sizeof i);
         a = (char *)i.BaseAddress + i.RegionSize)
        if (i.State == MEM_COMMIT) {
            big += i.RegionSize;
            if (i.Protect == PAGE_EXECUTE_READWRITE)
                both += i.RegionSize;
            if (i.Protect == PAGE_EXECUTE_READ)
                code += i.RegionSize;
        }
    printf("%s: %llu KB near the program, %llu KB code, %llu KB writable and executable\n", when, big / 1024,
           code / 1024, both / 1024);
}
int main(void) {
    static const unsigned char code[] = {0xb9, 0x40, 0x06, 0,    0,       /* mov ecx,1600 */
                                         0xff, 0x05, 0xf5, 0x07, 0,    0, /* inc dword [page+800] */
                                         0xe8, 0x05, 0,    0,    0,       /* call 21 */
                                         0xff, 0xc9, 0x75, 0xf1, 0xc3,    /* dec ecx; jnz 5; ret */
                                         0x48, 0x83, 0xc0, 0x01, 0xc3};   /* add rax,1; ret */
    setbuf(stdout, 0);
    P = block + 0x3000;
    memcpy(P, code, sizeof code);
    regions("start");
    HANDLE h = CreateThread(0, 0, worker, 0, 0, 0);
    Sleep(200);
    DWORD t = GetTickCount();
    int looks = 0, on_page = 0, ours = 0, other = 0;
    while (GetTickCount() - t < 8000) {
        CONTEXT c = {.ContextFlags = CONTEXT_FULL};
        if (SuspendThread(h) == (DWORD)-1)
            break;
        if (GetThreadContext(h, &c)) {
            looks++;
            if (c.Rip - (DWORD64)P < 4096)
                on_page++;
            else if (c.Rip - 0x141000000 < 0x5f000000)
                ours++;
            else
                other++;
            if (!(looks & 15))
                SetThreadContext(h, &c);
        }
        ResumeThread(h);
        if (looks == 2000)
            regions("running");
        if (!(looks & 7))
            Sleep(1);
    }
    stop = 1;
    WaitForSingleObject(h, INFINITE);
    printf("%d looks: %d on the page, %d elsewhere in the program or system, %d in memory of ours %s\n",
           looks, on_page, other, ours, ours ? "WRONG" : "OK");
    printf("count %lu of %lu %s\n", *(DWORD *)(P + 0x800), (DWORD)calls * 1600,
           *(DWORD *)(P + 0x800) == (DWORD)calls * 1600 ? "OK" : "WRONG");
    Sleep(12000);
    regions("quiet");
    ((void (*)(void))P)();
    puts("called again OK");
    return 0;
}
