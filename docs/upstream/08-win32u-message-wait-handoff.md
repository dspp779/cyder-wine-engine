# MsgWaitForMultipleObjects with an invalid handle and queued input — already Wine bug 60482

Queue #8 · S2 · **Already reported** as
[bug 60482](https://bugs.winehq.org/show_bug.cgi?id=60482) (UNCONFIRMED) ·
Checked 2026-12-10

## Result

Bug 60482 (reported 2026-10-11 against 11.19 on Linux) describes our case:
`MsgWaitForMultipleObjects` with invalid handles and
`QS_POSTMESSAGE`/`QS_ALLPOSTMESSAGE` after a window has been created
returns `WAIT_FAILED`/`ERROR_INVALID_HANDLE` on Wine, but
`WAIT_OBJECT_0 + nCount` on Windows 10 22H2. It has a test program, a
Windows result, and the reporter names MapleStory (it disconnects after
about 30 s). Zeb Figura asked which application needs it; nothing since.

Our probe on master `f62d10f7ac` (macOS, M4) with a posted message queued
and one invalid handle: `WAIT_FAILED`, error 6, both before and after
creating a window.

**No new report.** A comment on 60482 would add only "also on macOS master
`f62d10f7ac`". Post it only if the user wants to bump the bug; the
reporter already named the application.

Note for the engine: our patch returns the queue-ready result when driver
events already reported the queue ready, which is what 60482 asks for.

## Internal evidence

- `repro/msgwait-invalid-handle.c` (master run 2026-12-10).
- `patches/maplestory-cx26-message-wait-handoff.patch`;
  `docs/maplestory-cx26-worklog.zh-TW.md`, 2026-08-15.
