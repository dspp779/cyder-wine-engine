# wineserver: crash in async_reselect() when a pending AFD poll's handle is used as the AcceptEx socket

Queue #3 · S1 · To: Wine Bugzilla · Component: wineserver ·
**Reproduced on master** (server lost in 6 of 6 runs) · Ready for the user to check and file

## Report text

**Environment.** Wine master `f62d10f7ac` (wine-12.0-rc1-28), x86_64 build,
macOS 27.2.1 on Apple M4 (Rosetta 2).

wineserver crashes when a poll is pending with an unconnected socket as its
poll handle, `AcceptEx` then accepts a connection into that same socket, and
the poll later completes.

**Steps to reproduce.**

1. Listening socket `L` on loopback; connect `c1` and `accept()` it as `s1`.
2. Create socket `A`. Issue `IOCTL_AFD_POLL` **on handle `A`**, waiting for
   `AFD_POLL_READ` on `s1`, timeout 60 s. It returns `STATUS_PENDING`.
3. `AcceptEx(L, A, …)`, then connect a second client; the accept completes.
4. `send(c1, "x", 1)` so the poll completes.

**Expected.** The poll completes; wineserver keeps running.

**Actual.** wineserver dies at step 4 in every run (6 of 6, with or
without `MallocScribble`); 4 of the 6 printed "wineserver crashed, please
enable coredumps". The macOS crash report:

    EXC_BAD_ACCESS (SIGBUS) KERN_PROTECTION_FAILURE at 0x00007f9df7897b20
    async_reselect
    async_terminate
    complete_async_polls
    sock_poll_event
    fd_poll_event
    main_loop_epoll

`WINEDEBUG=+server` shows the last server events as "socket … select
event: 1", then "completing poll for socket …, wanted 0x1 got 0x41".

**Analysis.** `accept_into_socket()` gives the accept socket a new fd and
releases the old one, while the poll async queued on that socket's
`poll_q` was created against the old fd. Completing that async then reads
freed memory in `async_reselect()`. (The async holds a reference on its fd
on master, so the freed object may be the queue or socket state rather
than the fd itself; we have not pinned down which.)

## Before filing

- [ ] The user decides whether to attach the program; the four steps are
      enough to write a Wine test from.
- [ ] Optional: run it on Windows to confirm the poll completes normally.
- [ ] Clean-room checklist (plan, section 10): nothing Microsoft involved.

## Internal evidence (do not copy into the report)

- `repro/afd-accept-poll.c`; runs on 2026-12-10: 3 plain + 3 with
  `MallocScribble=1`; the persistent wineserver was gone after all 6, 4 printed the crash message. Crash reports
  `wineserver-2026-12-10-204923.ips` and `-204927.ips`.
- Our engine captured the same path (`si_addr=0x58`,
  `sock_poll_event → complete_async_poll → async_terminate → async_reselect
  → fd_reselect_async`) with MapleStory Classic. Our patch explained it as a
  weak `async->fd`; master's `create_async()` holds a reference, so that
  explanation is at least incomplete.
