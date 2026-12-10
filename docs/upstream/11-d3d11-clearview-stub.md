# d3d11: ID3D11DeviceContext1::ClearView is not implemented

Queue #11 · S3 · To: Wine Bugzilla · Component: directx-d3d · Draft, not filed ·
Search for an existing bug first

## Report text

**Environment.** Wine master `<SHA>`, any platform.

`ID3D11DeviceContext1::ClearView` is a stub (`FIXME ... stub!`). Programs
that use it to clear render targets, depth-stencil views or unordered access
views, with or without rectangles, get nothing cleared, so stale content
shows through.

**Steps to reproduce.** A small D3D11 program creates an 8×8
`R32G32B32A32_FLOAT` texture with a UAV, calls `ClearView` on the rectangle
(2,3)-(6,7), copies to a staging texture, and checks that only those pixels
changed.

**Expected (Windows).** `<to be run on Windows: only the rectangle is
cleared>`.

**Actual.** Nothing is cleared; the log shows the stub FIXME.

**Not known.** Nothing beyond the Windows result above.

## Before filing

- [ ] Search Bugzilla for "ClearView"; if a bug exists, add the probe result
      there instead.
- [ ] Run the probe on Windows and on master; quote both results.
- [ ] Clean-room checklist (plan, section 10).

## Internal evidence (do not copy into the report)

- Probe: the dossier names CyderBits `debug/d3d11-clearview-probe.c`, but
  that file is in neither repo (checked 2026-12-10). Write the probe again
  from the description above.
- CyderBits `docs/upstream-prs/maplestory-d3d11-full-clear.md` (PR dossier
  written before the report-only policy).
- MapleStory (TMS) showed missing map and UI parts without our
  implementation.
- Master check 2026-12-10: still a stub.
