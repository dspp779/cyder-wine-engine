# wineserver: use-after-free in wake_up() when a waiting process is killed by a signal

Queue #1 · S1 · To: Wine Bugzilla · Component: wineserver ·
**Held: not reproduced on master** (0 of 20 on Apple Silicon) · Checked 2026-12-10

## Result

- **Master, M4 under Rosetta:** `winver.exe` started, then SIGTERM to its
  process. A persistent wineserver (`-p`, so a normal exit can't hide a
  crash) survived 10 of 10 plain runs and 10 of 10 with `MallocScribble=1`.
  No crash reports.
- **Our engine, Intel Mac, macOS 15.8:** 2 of 2 crashed (engine issue #15).

The code pattern is still there on master: `wake_up()` walks
`obj->wait_queue` without holding `obj`, and waking a dead client can end
in `kill_thread()` and `handle_table_destroy()`. But the trigger needs the
wake-up write to fail with EPIPE at the right moment, which may depend on
timing that Rosetta changes, or on CrossOver's process teardown.

**Do not file from code reading alone.** Next steps, in order:

1. Run `repro/run-sigterm.sh` against master on an **Intel Mac** (or Linux).
2. If it still does not crash, run the same steps on our current engine
   build with the wake-up fix reverted, on this M4, to tell "Intel only"
   from "CrossOver only".
3. File only after a crash on master; then use the report text below.

## Report text (use only after a reproduction on master)

**Environment.** Wine master `<SHA>`, `<macOS / Linux, CPU>`.

When a process is killed by a Unix signal, wineserver can crash with SIGSEGV
in `event_sync_signal()` called from `main_loop()`, and Wine's system
processes stay running without a server.

**Steps.** Start `winver.exe`; send SIGTERM to the `winver.exe` process.

**Analysis.** `wake_up()` walks `obj->wait_queue` without holding a
reference to `obj`. Waking a thread of the dying process fails with EPIPE,
so `send_thread_wakeup()` calls `kill_thread()`; for the process's last
thread its handle table is destroyed, which can drop the last reference to
`obj` while `wake_up()` is still walking its queue
(`wake_up → wake_thread → send_thread_wakeup → kill_thread →
remove_process_thread → handle_table_destroy → release_object(obj)`).
Malloc stack logging showed the freed block is the 80-byte `event_sync`.

## Internal evidence (do not copy into the report)

- `repro/run-sigterm.sh` (master runs 2026-12-10); engine issue #15;
  `patches/README.md`, `cyder-wineserver-wake-up-hold-object.patch`.
- Bugzilla search "event_sync_signal", "wineserver crash SIGTERM": nothing
  relevant.
