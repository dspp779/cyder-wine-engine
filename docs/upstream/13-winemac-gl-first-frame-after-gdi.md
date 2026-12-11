# winemac.drv: first OpenGL frame is lost when a window returns from GDI to OpenGL

Queue #13 · S3 · To: Wine Bugzilla · Component: winemac.drv · **Held: run on master was inconclusive.**

## Status (2026-12-10)

`repro/gl-gdi-gl.c` ran on master (window 300×300, each stage held 4 s).
Window captures by ID (`screencapture -l`, `repro/winid.swift`) showed
grey for the GL red stage, green for the GDI stage, and green for the final
GL blue stage. Because the first GL stage was not captured either, the
capture method does not see GL content, so this says nothing about the
bug. **Next:** run it with the window in front and someone watching (or
capture with a method that includes GL layers); file only if the third
stage stays green or red on screen.

## Report text

**Environment.** Wine master `<SHA>` (includes `1a1d1f3f`), macOS
`<version>`, `<Mac model>`.

After a window that presented with OpenGL switches to GDI drawing, the old
GL client view is hidden (since `1a1d1f3f`). When the program then creates a
new GL context for the same window and draws one frame, that frame is lost:
the window shows the previous content until something forces a redraw.

**Steps to reproduce.** One window: draw red with OpenGL and swap, then draw
green with GDI, then create a new GL context, draw blue and swap once.

**Expected.** red, green, blue.

**Actual.** red, green, red.

**Analysis.** The hidden view's new context is attached only at
`viewWillDraw`, so the first drawing commands have no drawable.

**Not known.** Whether real programs hit this outside our control test.

## Before filing

- [ ] Build the red/green/blue control as a standalone program and run it on
      master.
- [ ] Clean-room checklist (plan, section 10).

## Internal evidence (do not copy into the report)

- `docs/upstream-wine-11/three-game-soak-2026-10-30.md`, "GL → GDI → GL"
  section (the red/green/blue control).
- `patches/README.md`, `cyder-winemac-reattach-hidden-gl-client-view` entry.
