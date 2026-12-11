/* Research probe for upstream report draft #8 / Wine bug 60482 (not for upstream inclusion).
 *
 * MsgWaitForMultipleObjects with an invalid handle in the list while a posted
 * message is already queued, with and without a window created first.
 * Bug 60482 reports that Windows returns WAIT_OBJECT_0 + nCount in both cases.
 *
 * Build: x86_64-w64-mingw32-gcc -O1 -o msgwait-invalid-handle.exe msgwait-invalid-handle.c -luser32
 */
#include <windows.h>
#include <stdio.h>

static void probe(const char *label)
{
    HANDLE bad = (HANDLE)(ULONG_PTR)0xdead0;
    DWORD ret;

    PostThreadMessageW(GetCurrentThreadId(), WM_USER, 0, 0);
    SetLastError(0xdeadbeef);
    ret = MsgWaitForMultipleObjects(1, &bad, FALSE, 0, QS_POSTMESSAGE | QS_ALLPOSTMESSAGE);
    printf("%-16s ret %#lx (WAIT_OBJECT_0+1 is 0x1, WAIT_FAILED is 0xffffffff), error %lu\n",
           label, ret, GetLastError());
    { MSG msg; while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg); }
}

int main(void)
{
    MSG msg;
    PeekMessageW(&msg, NULL, 0, 0, PM_NOREMOVE); /* create the queue */
    probe("no window:");
    CreateWindowExW(0, L"static", L"probe", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
    probe("after window:");
    return 0;
}
