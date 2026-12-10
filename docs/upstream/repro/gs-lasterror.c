/* Research reproducer for upstream report draft #7 (not for upstream inclusion).
 *
 * Unity Mono reads TEB.LastErrorValue as %gs:0x68 (x86_64). This program does
 * the same after SetLastError() and compares it with GetLastError() and the
 * TEB pointer at %gs:0x30.
 *
 * Build: x86_64-w64-mingw32-gcc -O1 -o gs-lasterror.exe gs-lasterror.c
 */
#include <windows.h>
#include <stdio.h>

int main(void)
{
    unsigned int via_gs;
    void *teb_gs;
    int fails = 0;

    for (DWORD value = 1000; value < 1005; value++)
    {
        SetLastError(value);
        __asm__ volatile("movl %%gs:0x68, %0" : "=r"(via_gs));
        __asm__ volatile("movq %%gs:0x30, %0" : "=r"(teb_gs));
        printf("SetLastError(%lu): GetLastError()=%lu %%gs:0x68=%u %%gs:0x30=%p NtCurrentTeb()=%p\n",
               value, GetLastError(), via_gs, teb_gs, (void *)NtCurrentTeb());
        if (via_gs != value) fails++;
    }
    printf(fails ? "MISMATCH: %%gs:0x68 is not LastErrorValue\n" : "OK: %%gs:0x68 matches\n");
    return fails ? 1 : 0;
}
