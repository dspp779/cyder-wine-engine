# wineserver: set_fd_events() assertion when sock_reselect() runs on a socket that still has a pseudo-fd

Queue #2 · S1 · To: Wine Bugzilla · Component: wineserver · Draft, not filed

## Report text

**Environment.** Wine master `<SHA>`, macOS `<version>`, `<Mac model, CPU>`.

wineserver can abort with

    set_fd_events: Assertion `poll_users[user] == fd' failed.

which hangs every process in the prefix. A socket that has not been
initialized yet still uses a pseudo-fd, whose `poll_index` is -1.
`sock_reselect()` passes that fd to `set_fd_events()`, which then indexes
`poll_users[-1]`.

**Steps to reproduce.** `<synthetic program: create a socket and drive one
of the request handlers below before the socket is initialized; to be
written and confirmed on master>`.

**Expected.** No abort; nothing to poll on a pseudo-fd.

**Actual.** Assertion failure in `set_fd_events()`; wineserver aborts.

**Analysis.** Only the `sock_reselect_async()` call site checks for this
case. The other `sock_reselect()` callers do not, among them the
`recv_socket`, `send_socket` and `socket_get_events` request handlers. An
older version of `sock_reselect()` had an equivalent check (a
`sock->polling` test); it was lost when the socket code was rewritten.

Separately, the same assertion can be reached through a stale poll slot
after an fd is freed; that path was reported on wine-devel in 2018 and is a
different cause.

**Not known.** The exact Windows call sequence the program makes before the
socket is initialized.

## Before filing

- [ ] Write the synthetic reproducer and run it on master; without one,
      say plainly that the analysis comes from reading the code.
- [ ] Confirm which request handler hit it in our captured run.
- [ ] Find the 2018 wine-devel thread's own URL (not the mirror) and cite it
      only as related.
- [ ] Search Bugzilla for "poll_users" and "set_fd_events".
- [ ] Clean-room checklist (plan, section 10).

## Internal evidence (do not copy into the report)

- `patches/README.md`, entries for `cyder-wineserver-sock-reselect-pseudo-fd`
  and `cyder-wineserver-poll-slot-guard`.
- CyderBits `docs/maplestory-classic-wineserver-hang.md`. Note: most of the
  MapleStory Classic freezes recorded there were **silent** wineserver exits
  without this assertion. Do not present this bug as their cause.
- Master check 2026-12-10: `sock_reselect()` has no pseudo-fd check.
