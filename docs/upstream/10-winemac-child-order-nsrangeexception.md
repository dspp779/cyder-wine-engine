# winemac.drv: NSRangeException in -[WineWindow order:childWindow:relativeTo:] when leaving native fullscreen

Queue #10 · S2 · To: Wine Bugzilla · Component: winemac.drv · Draft, not filed

## Report text

**Environment.** Wine master `<SHA>`, macOS `<version>`, `<Mac model>`.

Leaving macOS native fullscreen (green button) with a window that has child
windows can throw `NSRangeException` from the run loop:

    -[__NSArrayM insertObject:atIndex:]
    -[WineWindow order:childWindow:relativeTo:]
    -[WineWindow orderBelow:orAbove:activate:]
    PerformRequest

**Analysis.** The method removes the child from the window server's
front-to-back snapshot, then looks up the reference sibling. During a
fullscreen transition the sibling can be missing from that snapshot, so
`indexOfObject:` returns `NSNotFound`, and that value (or it plus one) is
used as the insertion index. The exception escapes from `PerformRequest`,
so pending requests are not drained. The Win32 thread waiting on the main
thread (`macdrv_set_cocoa_parent_window → OnMainThread`) stalls; the window
content stays at fullscreen size and later window operations or quitting can
hang.

**Steps to reproduce.** `<a free program with an owned or child window;
enter and leave native fullscreen several times; to be found>`.

**Not known.** How often the sibling is missing on other macOS versions.

## Before filing

- [ ] Read the method on master (`cocoa_window.m`); master has several
      `NSNotFound` checks, so confirm this one is still unchecked.
- [ ] Find a free reproducer; collect the exception from the unified log.
- [ ] Clean-room checklist (plan, section 10).

## Internal evidence (do not copy into the report)

- `docs/upstream-wine-11/bluecg-native-fullscreen-ordering.md` (stack,
  timeline; engine issue #4).
- `tests/test-winemac-missing-order-anchor.sh` reproduces the exception by
  running the original method.
- Seen with BlueCG.
