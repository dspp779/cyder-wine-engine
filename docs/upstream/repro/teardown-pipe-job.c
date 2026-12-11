/* Research reproducer for upstream report drafts #4 and #5 (not for upstream inclusion).
 *
 * Parent: creates a job with an I/O completion port, closes its port handle,
 * starts a child in the job, connects a named pipe to it with an overlapped
 * read pending on both ends, then kills the child with TerminateProcess.
 * Repeats N times. Run wineserver with MallocScribble=1.
 *
 * Build: x86_64-w64-mingw32-gcc -O1 -o teardown-pipe-job.exe teardown-pipe-job.c
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#define PIPE L"\\\\.\\pipe\\cyder_teardown_repro"

static int child(void)
{
    HANDLE pipe = CreateFileW(PIPE, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                              FILE_FLAG_OVERLAPPED, NULL);
    OVERLAPPED ov = {.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL)};
    char buf[16];
    ReadFile(pipe, buf, sizeof(buf), NULL, &ov); /* stays pending */
    Sleep(INFINITE);
    return 0;
}

int main(int argc, char **argv)
{
    WCHAR cmd[MAX_PATH + 16];
    int rounds = argc > 1 && strcmp(argv[1], "child") ? atoi(argv[1]) : 20;

    if (argc > 1 && !strcmp(argv[1], "child")) return child();

    for (int i = 0; i < rounds; i++)
    {
        JOBOBJECT_ASSOCIATE_COMPLETION_PORT assoc;
        OVERLAPPED ov = {.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL)};
        STARTUPINFOW si = {sizeof(si)};
        PROCESS_INFORMATION pi;
        HANDLE job, port, pipe;
        char buf[16];

        job = CreateJobObjectW(NULL, NULL);
        port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 1);
        assoc.CompletionKey = (void *)job;
        assoc.CompletionPort = port;
        SetInformationJobObject(job, JobObjectAssociateCompletionPortInformation, &assoc, sizeof(assoc));
        CloseHandle(port); /* the job keeps the only reference */

        pipe = CreateNamedPipeW(PIPE, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
                                PIPE_TYPE_BYTE, 1, 64, 64, 0, NULL);
        GetModuleFileNameW(NULL, cmd, MAX_PATH);
        wcscat(cmd, L" child");
        CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &si, &pi);
        AssignProcessToJobObject(job, pi.hProcess);
        ResumeThread(pi.hThread);
        ConnectNamedPipe(pipe, &ov);
        WaitForSingleObject(ov.hEvent, 5000);
        ResetEvent(ov.hEvent);
        ReadFile(pipe, buf, sizeof(buf), NULL, &ov); /* pending on the server end too */
        Sleep(50);

        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 5000);
        CloseHandle(pipe);
        CloseHandle(job);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        printf("round %d done\n", i);
        fflush(stdout);
    }
    printf("all rounds done; server alive: %p\n", CreateEventW(NULL, TRUE, FALSE, NULL));
    return 0;
}
