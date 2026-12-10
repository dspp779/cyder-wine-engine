# wineserver: socket asyncs keep a dangling fd after accept or init replaces the socket's fd

Queue #3 · S1 · To: Wine Bugzilla · Component: wineserver · Draft, not filed ·
File after #2 and refer to it

## Report text

**Environment.** Wine master `<SHA>`, macOS `<version>`, `<Mac model, CPU>`.

wineserver can crash with SIGSEGV at address 0x58 in `fd_reselect_async()`
on the path `sock_poll_event → complete_async_poll → async_terminate →
async_reselect → fd_reselect_async`.

**Analysis.** `queue_async()` stores a weak (non-owning) `async->fd`.
Socket I/O asyncs live on the socket's own queues (`read_q`, `write_q`,
`accept_q`, `connect_q`, `poll_q`, `ifchange_q`), which `free_async_queue()`
clears only when the socket is destroyed. `accept_into_socket()` and
`init_socket()` release the socket's old fd and assign a new one without
updating the weak `async->fd` of asyncs already queued on those queues. A
later completion then dereferences the freed fd.

**Steps to reproduce.** `<synthetic program: queue an overlapped operation
on a socket, then have accept or init replace its fd, then complete the
operation; to be written and confirmed on master>`.

**Expected.** Queued asyncs refer to the socket's current fd, or are
completed when the old fd goes away.

**Actual.** Use of a freed fd; SIGSEGV.

**Not known.** Whether a Windows program can reach this order of calls
without a race.

## Before filing

- [ ] Write the synthetic reproducer; confirm on master.
- [ ] Re-read `accept_into_socket()` and `init_socket()` on master to make
      sure the fd replacement still works this way.
- [ ] Clean-room checklist (plan, section 10).

## Internal evidence (do not copy into the report)

- `patches/README.md`, entries for `cyder-wineserver-sock-rebind-async-fd`
  and `cyder-wineserver-fd-reselect-async-null-ops` (the `si_addr=0x58`
  capture).
- Seen with MapleStory Classic.
