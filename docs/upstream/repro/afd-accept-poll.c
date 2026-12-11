/* Research reproducer for upstream report draft #3 (not for upstream inclusion).
 *
 * A poll is left pending with an unconnected socket as its poll handle, then
 * AcceptEx accepts a connection into that same socket (which replaces the
 * socket's fd in wineserver), then the poll is completed.
 * Run wineserver with MallocScribble=1 so a use of freed memory faults.
 *
 * Build: x86_64-w64-mingw32-gcc -O1 -o afd-accept-poll.exe afd-accept-poll.c -lntdll -lws2_32 -lmswsock
 */
#include <winsock2.h>
#include <mswsock.h>
#include <windows.h>
#include <winternl.h>
#include <stdio.h>

#define IOCTL_AFD_POLL CTL_CODE(0x00000001, 0x809, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define AFD_POLL_READ 0x0001

#include <pshpack4.h>
struct afd_poll_params
{
    LONGLONG timeout;
    unsigned int count;
    BOOLEAN exclusive;
    BOOLEAN padding[3];
    struct { SOCKET socket; int flags; int status; } sockets[1];
};
#include <poppack.h>

static SOCKET tcp(void) { return socket(AF_INET, SOCK_STREAM, IPPROTO_TCP); }

int main(void)
{
    struct sockaddr_in addr = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    struct afd_poll_params in = {0}, out = {0};
    char accept_buf[2 * (sizeof(struct sockaddr_in) + 16)];
    OVERLAPPED ov = {0};
    IO_STATUS_BLOCK io;
    SOCKET listener, c1, s1, c2, acceptsock;
    HANDLE poll_event;
    WSADATA wsa;
    DWORD bytes;
    int len = sizeof(addr);
    NTSTATUS st;

    setvbuf(stdout, NULL, _IONBF, 0);
    WSAStartup(MAKEWORD(2, 2), &wsa);
    listener = tcp();
    bind(listener, (struct sockaddr *)&addr, sizeof(addr));
    listen(listener, 4);
    getsockname(listener, (struct sockaddr *)&addr, &len);

    c1 = tcp();
    connect(c1, (struct sockaddr *)&addr, sizeof(addr));
    s1 = accept(listener, NULL, NULL);
    printf("pair: c1 %Iu s1 %Iu\n", c1, s1);

    acceptsock = tcp();
    poll_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    in.timeout = -60 * 10000000LL; /* 60 s relative */
    in.count = 1;
    in.sockets[0].socket = s1;
    in.sockets[0].flags = AFD_POLL_READ;
    st = NtDeviceIoControlFile((HANDLE)acceptsock, poll_event, NULL, NULL, &io, IOCTL_AFD_POLL,
                               &in, sizeof(in), &out, sizeof(out));
    printf("1. poll on acceptsock handle: %#lx (expect STATUS_PENDING 0x103)\n", st);

    ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!AcceptEx(listener, acceptsock, accept_buf, 0, sizeof(struct sockaddr_in) + 16,
                  sizeof(struct sockaddr_in) + 16, &bytes, &ov) && WSAGetLastError() != ERROR_IO_PENDING)
        printf("AcceptEx failed %d\n", WSAGetLastError());
    c2 = tcp();
    connect(c2, (struct sockaddr *)&addr, sizeof(addr));
    printf("2. AcceptEx into acceptsock: wait %lu\n", WaitForSingleObject(ov.hEvent, 5000));

    send(c1, "x", 1, 0);
    printf("3. data sent; poll wait %lu, io.Status %#lx\n",
           WaitForSingleObject(poll_event, 5000), io.Status);

    printf("4. CreateEvent after: %p (error %lu)\n", CreateEventW(NULL, TRUE, FALSE, NULL), GetLastError());
    closesocket(acceptsock);
    printf("5. closed acceptsock; CreateEvent: %p\n", CreateEventW(NULL, TRUE, FALSE, NULL));
    return 0;
}
