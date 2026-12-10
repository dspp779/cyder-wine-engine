# win32u: MsgWaitForMultipleObjects validates the handle list even when the message queue is already ready

Queue #8 · S2 · To: Wine Bugzilla · Component: win32u · Draft, not filed ·
Needs a Windows probe and a reproduction on master first

## Report text

**Environment.** Wine master `<SHA>`, macOS `<version>`, `<Mac model, CPU>`.

When a message wait is issued while input is already queued, Wine first
processes driver events, finds the queue ready, but still passes the
caller's handle list to `NtWaitForMultipleObjects`. If that list holds a
handle that is not valid yet, the wait fails with
`STATUS_INVALID_HANDLE` (0xc0000008) instead of returning the queue-ready
result. A program that hands off its message loop this way stays on a black
screen.

**Expected (Windows).** `<to be probed: MsgWaitForMultipleObjectsEx with
queued input and an invalid handle in the list; does it return
WAIT_OBJECT_0 + nCount, or fail?>`

**Actual.** The wait fails with an invalid-handle error.

**Not known.** Windows' behaviour (above). Whether upstream master behaves
the same; seen only on our CrossOver-based engine so far.

## Before filing

- [ ] Write the Windows probe and run it on Windows. If Windows also fails,
      drop this item.
- [ ] Run the same probe on master.
- [ ] Clean-room checklist (plan, section 10).

## Internal evidence (do not copy into the report)

- `patches/maplestory-cx26-message-wait-handoff.patch` (the fix returns the
  queue result only when driver events already reported the queue ready).
- `docs/maplestory-cx26-worklog.zh-TW.md`, 2026-08-15 entries: MapleStory
  (TMS) reached its login screen after the change.
