# wineserver: assertion in set_fd_events() when IOCTL_AFD_POLL includes an AFD handle with no socket

Queue #2 · S1 · To: Wine Bugzilla · Component: wineserver ·
**Reproduced on master** (2 of 2) · Ready for the user to check and file

## Report text

**Environment.** Wine master `f62d10f7ac` (wine-12.0-rc1-28), x86_64 build,
macOS 27.2.1 on Apple M4 (Rosetta 2). The code involved is not
macOS-specific.

wineserver aborts with

    Assertion failed: (poll_users[user] == fd), function set_fd_events, file fd.c, line 1619.

when a program issues `IOCTL_AFD_POLL` and one entry of the socket array is
a handle to `\Device\Afd` that has not been turned into a socket. Every
process in the prefix then hangs or loses its server. Wine's system
processes (`services.exe`, `winedevice.exe`, `plugplay.exe`, `svchost.exe`)
stay running without a server and have to be killed by hand.

**Steps to reproduce.**

1. Open `\Device\Afd\repro` twice with `NtOpenFile` (as
   `dlls/ws2_32/tests/afd.c` does); do not create a socket on either handle.
2. Call `NtDeviceIoControlFile(first, IOCTL_AFD_POLL)` with timeout 0 and
   one entry: the second handle, flags `AFD_POLL_READ`.

**Expected.** The call returns (an error or no events for that entry) and
wineserver keeps running. Windows' result for this entry is not known yet.

**Actual.** The assertion above; wineserver is gone.

**Analysis.** A handle opened on `\Device\Afd` gets a `struct sock` whose
fd comes from `alloc_pseudo_fd()`, so its `poll_index` is -1.
`poll_socket()` ends by calling `sock_reselect()` on every socket in the
request, and `set_fd_events()` then reads `poll_users[-1]`. The
`sock_reselect_async()` path already skips this case; `sock_reselect()`
itself does not. The other ntdll entry points fail earlier
(`server_get_unix_fd()`), so the poll array is the way in.

## Before filing

- [ ] The user decides whether to attach the program. It is our own code
      written with LLM help, so the safer choice for Wine is to describe
      the two steps above (they are enough) instead of attaching it.
- [ ] Optional: run the program on Windows to say what Windows returns for
      that entry.
- [ ] Clean-room checklist (plan, section 10): nothing Microsoft involved.

## Internal evidence (do not copy into the report)

- `repro/afd-poll-uninit.c`; run with `repro/run-master.sh` on 2026-12-10,
  2 of 2 runs aborted. Orphaned system processes were seen both times.
- Bugzilla searches "poll_users", "set_fd_events assertion": nothing.
- How MapleStory Classic reached it in our engine is still unknown. Most of
  its freezes were **silent** wineserver exits without this assertion, so
  do not present this bug as their cause.
- `patches/README.md`, `cyder-wineserver-sock-reselect-pseudo-fd` entry.
