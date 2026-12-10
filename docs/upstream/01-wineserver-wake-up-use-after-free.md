# wineserver: use-after-free in wake_up() when a waiting process is killed by a signal

Queue #1 · S1 · To: Wine Bugzilla · Component: wineserver · Draft, not filed

## Report text

**Environment.** Wine master `<SHA>`, macOS `<version>`, `<Mac model, CPU>`.
MSync/ESync off.

When a Windows process is killed by a Unix signal while other threads wait
on an object it holds, wineserver can crash with SIGSEGV in
`event_sync_signal()`, called from `main_loop()`. The fault addresses seen
were 0x18, 0x1d and 0x47. After the crash Wine's system processes
(`services.exe`, `winedevice.exe`, `plugplay.exe`, `svchost.exe`,
`rpcss.exe`, `explorer.exe /desktop`) stay alive with no server, blocked in
`mach_msg`, and must be killed by hand.

**Steps to reproduce.**

1. Start `winver.exe` in a fresh prefix.
2. When its window is up, send SIGTERM to the `winver.exe` process itself.
3. Watch wineserver.

Closing the program normally (`taskkill /im winver.exe`) does not crash.

**Expected.** The process ends, its handles are closed, and wineserver keeps
running (or exits cleanly once no clients remain).

**Actual.** wineserver crashes with SIGSEGV in `event_sync_signal()`.

**Analysis.** `wake_up()` walks `obj->wait_queue` without holding a
reference to `obj`. Waking a thread of the dying process fails with EPIPE,
so `send_thread_wakeup()` calls `kill_thread()`. When that is the process's
last thread, its handle table is destroyed. If one of those handles held the
last reference to `obj`, `obj` is freed while `wake_up()` is still walking
its wait queue:

`wake_up → wake_thread → send_thread_wakeup → kill_thread →
remove_process_thread → handle_table_destroy → release_object(obj)`

macOS malloc stack logging shows the freed block is the 80-byte
`event_sync` object, freed by `handle_table_destroy` along that chain.
Holding a reference to `obj` for the duration of the loop avoids it. A
non-empty wait queue proves `obj` is still alive, since each waiter holds a
reference.

**Not known.** Whether it reproduces on Linux (the EPIPE path depends on
timing). Whether SIGKILL or a real game crash triggers it the same way.

## Before filing

- [ ] Reproduce on unpatched upstream master on macOS; record SHA and count
      of runs (we saw 2 of 2 on our engine).
- [ ] Try the same steps on Linux master, and say the result either way.
- [ ] Get the malloc stack log again on master, trimmed to the free and the
      use, with no local paths.
- [ ] Search Bugzilla for `event_sync_signal`, `wake_up` and
      "wineserver crash SIGTERM".
- [ ] Clean-room checklist (plan, section 10).

## Internal evidence (do not copy into the report)

- Engine issue #15 (steps, log, effects).
- `patches/README.md`, `cyder-wineserver-wake-up-hold-object.patch` entry.
- Master check 2026-12-10 (`f62d10f7ac`): `wake_up()` unchanged.
