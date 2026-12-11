# winemac.drv: OpenGL window goes black after resize, fullscreen toggle or minimize on Retina displays

Queue #9 · S2 · To: Wine Bugzilla, or CodeWeavers if CrossOver-only ·
Component: winemac.drv · **Held: not attempted on master.**

## Status (2026-12-10)

- **Code:** master's `cocoa_opengl.m` has the same backing-size logic as
  CrossOver 26.3 (the differences are types only), so the path exists
  upstream.
- **Not reproduced:** needs a GL program resized, toggled fullscreen and
  minimized on a Retina display, with someone watching the window (window
  captures from the host do not show GL content; see #13). Not done.
- **Next:** find a free GL/DirectDraw program, run it on master with the
  user watching, then decide. File nothing until then.

## Report text

**Environment.** Wine master `<SHA>`, macOS `<version>`, `<Mac model>`,
Retina display.

An OpenGL window (here a DirectDraw game drawn through wined3d's GL
renderer) turns black after a border resize, an Alt+Enter toggle, or a
minimize and restore on a Retina display. The window keeps its size; its
content never comes back.

**Analysis.** When the backing size changes while the GL context stays on
the same `NSView`, the driver resets and reattaches the drawable instead of
finishing the size update in place before the next present. The present
that follows draws to a drawable that is not ready.

**Steps to reproduce.** `<free GL or DirectDraw program; resize the window
and toggle fullscreen on a Retina display; to be found>`.

**Not known.** Whether master has the same code path; the driver code we
patched includes CrossOver changes. Whether non-Retina displays are affected.

## Before filing

- [ ] Check on master whether the same-view resize path still resets the
      drawable. If the code differs, send this to CodeWeavers instead.
- [ ] Find a free reproducer.
- [ ] Clean-room checklist (plan, section 10).

## Internal evidence (do not copy into the report)

- `patches/a6-final-same-view-backing-sync.patch`.
- CyderBits `docs/upstream-prs/a6-r3-same-view-in-place-backing.md` and
  `a6-r5-restore-rect-authority.md` (PR dossiers written before the
  report-only policy).
- CyderBits `docs/bluecg-winemac-resize-black-screen.md`: seen with BlueCG.
