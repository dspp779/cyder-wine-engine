# winemac.drv: window cannot be restored through Accessibility after minimizing (macOS 27)

Queue #14 · S3 · To: Wine Bugzilla · Component: winemac.drv · Draft, not filed

## Report text

**Environment.** Wine master `<SHA>`, macOS 27 `<build>`, `<Mac model>`.

On macOS 27, a minimized Wine window does not come back when restored
through the Accessibility API (setting `AXMinimized` to false, as window
managers and automation tools do). Clicking the Dock icon still works.

**Analysis.** Win32's iconic window geometry can clear the Cocoa
Miniaturizable style bit. AppKit then accepts `AXMinimized=false` but does
not call `deminiaturize:` on a window without that style, so nothing
happens.

**Steps to reproduce.** `<any windowed program: minimize it, then set
AXMinimized=false on its window, e.g. with a small Swift script; to be
written>`.

**Expected.** The window is restored, as with the Dock.

**Actual.** The window stays minimized.

**Not known.** Whether earlier macOS versions behave the same (seen on 27).

## Before filing

- [ ] Reproduce on master with a free program and a small AX script.
- [ ] Check macOS 15 or 26 too.
- [ ] Clean-room checklist (plan, section 10).

## Internal evidence (do not copy into the report)

- `docs/upstream-wine-11/ax-unminimize-2026-11-02.md`.
- `patches/README.md`, "Accessibility restore after iconic style changes".
- Seen with BlueCG.
