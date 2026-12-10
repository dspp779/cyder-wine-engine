# wineserver: NULL fd dereferences while tearing down named pipes of a killed process

Queue #4 · S1 · To: Wine Bugzilla · Component: wineserver · Draft, not filed ·
File after #3; root cause unknown

## Report text

**Environment.** Wine master `<SHA>`, macOS `<version>`, `<Mac model, CPU>`.

When a process with named-pipe connections is killed (or `wineserver -k`
is used), wineserver can crash while destroying the pipe ends. Three
signatures were captured, all on one chain:

- `kill_process → handle_table_destroy → pipe_end_destroy →
  pipe_end_disconnect → fd_async_wake_up`, SIGSEGV at 0xf8 (`&fd->wait_q`
  with `pipe_end->fd` NULL);
- `async_terminate()` with `async->fd` already NULL, SIGSEGV at 0 in
  `is_fd_overlapped()` on a `STATUS_PIPE_BROKEN` wake-up;
- `free_async_queue()` reached from `pipe_end_disconnect()`, SIGSEGV at 0 in
  `fd_get_completion(async->fd)` with `async->fd` NULL.

**Analysis.** All three are a pipe end or async whose fd is already gone
when teardown reaches it. We have only guarded these paths; **we do not know
why the fd is NULL** at that point. #3 (dangling weak `async->fd` on
sockets) may be a related pattern for pipes.

**Steps to reproduce.** `<synthetic program: two processes connected by a
named pipe with pending overlapped reads, kill one; to be written>`.

**Not known.** The root cause, and whether it needs `wineserver -k` or a
plain kill.

## Before filing

- [ ] Write the synthetic reproducer; confirm on master. Without a
      reproduction on master, hold this report.
- [ ] Try once more to find where `pipe_end->fd` is cleared before destroy.
- [ ] Clean-room checklist (plan, section 10).

## Internal evidence (do not copy into the report)

- `patches/README.md`, entries for `cyder-wineserver-pipe-end-disconnect-null-fd`,
  `cyder-wineserver-async-terminate-null-fd` and
  `cyder-wineserver-free-async-queue-null-fd`.
- `docs/wineserver-teardown-hardening-cyder008.md`.
- Seen with MapleStory Classic when leaving the game.
