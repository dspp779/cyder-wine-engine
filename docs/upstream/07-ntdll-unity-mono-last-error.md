# Unity Mono reads the wrong LastErrorValue through %gs on macOS (CrossOver only)

Queue #7 · S2 · **Not a Wine bug.** To: CodeWeavers (CrossOver), if at all ·
Checked 2026-12-10

## Result

- **Upstream master works.** On macOS, master switches GSBASE to the TEB
  whenever Windows code runs (`_thread_set_tsd_base(data->teb)` in
  `dlls/ntdll/unix/signal_x86_64.c`). `repro/gs-lasterror.c` on master `f62d10f7ac`:
  `%gs:0x68` equals `GetLastError()` in 5 of 5 checks, and `%gs:0x30`
  equals `NtCurrentTeb()`.
- **CrossOver 26.3 differs.** Its `signal_x86_64.c` has no
  `_thread_set_tsd_base` call; `%gs` stays on the host pthread data with a
  few TEB fields mirrored. That's why Mono's `%gs:0x68` read returned host
  data in our engine (Cities: Skylines II stopped with an `IOException`).

Nothing to report to Wine. CodeWeavers probably know they trade this for
something else (their approach predates upstream's). A short note is
possible: "Unity Mono reads `%gs:0x68` directly; on CX26 that returns host
TSD; Cities: Skylines II fails at start-up". Leave it unless we are in
contact with them.

**For the engine:** a rebase onto upstream's GSBASE approach would make our
Mono code patch unnecessary.

## Internal evidence

- `repro/gs-lasterror.c` (master run 2026-12-10).
- `patches/README.md`, `cyder-ntdll-mono-gs-last-error` entry.
