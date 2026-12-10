# ntdll: RtlWalkFrameChain() faults on unreadable or freed x86_64 unwind data

Queue #6 · S2 · To: Wine Bugzilla · Component: ntdll · Draft, not filed ·
Only if it reproduces on master

## Report text

**Environment.** Wine master `<SHA>`, macOS `<version>`, `<Mac model, CPU>`.

On x86_64, `RtlWalkFrameChain()` (used by `RtlCaptureStackBackTrace` and
similar) stops when no runtime function entry is found. But a non-NULL entry
can point to unwind data that is unreadable or was unmapped concurrently.
`RtlVirtualUnwind2()` then raises a page fault inside the frame walk, and
the caller (often an exception handler or a crash reporter) gets a second
exception instead of the frames collected so far.

**Steps to reproduce.** A small program registers a function table with
`RtlAddFunctionTable` whose unwind data lies on a page it then sets to
`PAGE_NOACCESS`, and calls `RtlCaptureStackBackTrace`.

**Expected (Windows).** `<to be probed on Windows: returns the frames
collected so far, or faults?>`

**Actual.** Access violation inside `RtlWalkFrameChain()`.

**Not known.** What Windows does here; that decides whether this is a bug at
all.

## Before filing

- [ ] Run the probe on Windows first. If Windows faults too, drop this item.
- [ ] Rebuild the probe as a standalone program (ours lives in our test
      suite) and run it on master.
- [ ] Clean-room checklist (plan, section 10).

## Internal evidence (do not copy into the report)

- `tests/fixtures/ntdll-frame-walk-guard.c`, `tests/test-ntdll-frame-walk-guard.sh`.
- CyderBits `docs/upstream-prs/cyder-ntdll-frame-walk-page-fault.md` (written
  as a PR dossier before the report-only policy; reuse its reproduction).
- CyderBits `docs/maplestory-classic-cx26-frame-walk-debug.md`: seen when
  MapleStory Classic's security module walks the stack.
