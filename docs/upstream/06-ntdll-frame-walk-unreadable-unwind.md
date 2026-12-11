# ntdll: RtlWalkFrameChain() on unreadable x86_64 unwind data

Queue #6 · S2 · To: Wine Bugzilla · Component: ntdll ·
**Held: cannot be tested on Apple Silicon; Windows behaviour unknown** ·
Checked 2026-12-10

## Result

- **Master on M4 (Rosetta):** inconclusive. Our fixture
  (`tests/fixtures/ntdll-frame-walk-guard.c`) registers a function table
  whose unwind data is on a `PAGE_NOACCESS` page and calls
  `RtlWalkFrameChain`. Under Rosetta the fault inside the walk produces
  "rosetta error: unexpectedly need to EmulateForward on a synchronous
  exception" and the process hangs; it ignores SIGTERM. That is a Rosetta
  limit, not a Wine result.
- **Windows:** unknown. This decides whether there is a bug at all: if
  Windows also faults when unwind data is unreadable, drop the item.
- **Prior art:** bug 54482 ("RtlCaptureStackBackTrace cause segv",
  UNCONFIRMED, stale since 2024-11) is about walking past the stack end, a
  different cause. Don't comment there.

**Next steps:** run the fixture on Windows, and on master on an Intel Mac
or Linux. File only if Windows returns the collected frames and master
faults.

## Report text (only if both checks above say "bug")

`RtlWalkFrameChain()` / `RtlCaptureStackBackTrace()` raise an access
violation when a registered function entry points to unreadable unwind
data; Windows `<result>`. Steps: `RtlAddFunctionTable` with unwind data on
a page set to `PAGE_NOACCESS`, then capture a backtrace from inside that
function.

## Internal evidence

- `tests/fixtures/ntdll-frame-walk-guard.c`; CyderBits
  `docs/upstream-prs/cyder-ntdll-frame-walk-page-fault.md`,
  `docs/maplestory-classic-cx26-frame-walk-debug.md` (MapleStory Classic's
  security module walking the stack).
