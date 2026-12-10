/* Research reproducer for upstream report draft #2 (not for upstream inclusion).
 *
 * Polls an AFD handle that was opened but never initialized as a socket
 * (\Device\Afd opened with NtOpenFile, no socket created on it). On Wine the
 * poll request ends with sock_reselect() on that handle's pseudo-fd.
 *
 * Build: x86_64-w64-mingw32-gcc -O1 -o afd-poll-uninit.exe afd-poll-uninit.c -lntdll -lws2_32
 */
#include <winsock2.h>
#include <windows.h>
#include <winternl.h>
#include <stdio.h>

#ifndef FILE_DEVICE_BEEP
#define FILE_DEVICE_BEEP 0x00000001
#endif
#define IOCTL_AFD_POLL CTL_CODE(FILE_DEVICE_BEEP, 0x809, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define AFD_POLL_READ 0x0001

#include <pshpack4.h>
struct afd_poll_params
{
    LONGLONG timeout;
    unsigned int count;
    BOOLEAN exclusive;
    BOOLEAN padding[3];
    struct
    {
        SOCKET socket;
        int flags;
        int status;
    } sockets[1];
};
#include <poppack.h>

NTSTATUS NTAPI NtOpenFile(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, PIO_STATUS_BLOCK, ULONG, ULONG);

static HANDLE open_afd(void)
{
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES attr;
    IO_STATUS_BLOCK io;
    HANDLE h = NULL;
    NTSTATUS st;

    RtlInitUnicodeString(&name, L"\\Device\\Afd\\repro");
    InitializeObjectAttributes(&attr, &name, 0, NULL, NULL);
    st = NtOpenFile(&h, SYNCHRONIZE, &attr, &io, 0, 0);
    printf("NtOpenFile(\\Device\\Afd\\repro) = %#lx, handle %p\n", st, h);
    return st ? NULL : h;
}

int main(void)
{
    struct afd_poll_params in = {0}, out = {0};
    IO_STATUS_BLOCK io;
    WSADATA wsa;
    HANDLE poll_handle, target, event;
    NTSTATUS st;

    WSAStartup(MAKEWORD(2, 2), &wsa);
    event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!(poll_handle = open_afd()) || !(target = open_afd())) return 1;

    in.timeout = 0; /* return at once */
    in.count = 1;
    in.sockets[0].socket = (SOCKET)target; /* uninitialized AFD handle */
    in.sockets[0].flags = AFD_POLL_READ;

    printf("IOCTL_AFD_POLL on an uninitialized AFD handle...\n");
    fflush(stdout);
    st = NtDeviceIoControlFile(poll_handle, event, NULL, NULL, &io, IOCTL_AFD_POLL,
                               &in, sizeof(in), &out, sizeof(out));
    if (st == STATUS_PENDING) WaitForSingleObject(event, 5000);
    printf("returned %#lx, io.Status %#lx, count %u, flags %#x, status %#x\n",
           st, io.Status, out.count, out.sockets[0].flags, out.sockets[0].status);

    /* If wineserver died, the next server call fails. */
    printf("CreateEvent after poll: %p (error %lu)\n", CreateEventW(NULL, TRUE, FALSE, NULL),
           GetLastError());
    return 0;
}
