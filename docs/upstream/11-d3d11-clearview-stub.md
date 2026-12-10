# d3d11: ID3D11DeviceContext1::ClearView is a stub

Queue #11 · S3 · To: Wine Bugzilla · Component: directx-d3d ·
**Reproduced on master** · Ready for the user to check and file (Windows run optional)

## Report text

**Environment.** Wine master `f62d10f7ac` (wine-12.0-rc1-28), macOS 27.2.1,
Apple M4 (Rosetta 2), wined3d GL renderer (device created at feature level
9_3 on this system). The function is a stub on every platform.

`ID3D11DeviceContext1::ClearView()` is not implemented:

    fixme:d3d11:d3d11_device_context_ClearView iface ..., view ..., color ...,
    rect ..., num_rects 1 stub!

Programs that clear render targets, depth-stencil views or UAVs with it
(with or without rectangles) get nothing cleared and show stale content.

**Steps to reproduce.** Create an 8×8 `DXGI_FORMAT_R8G8B8A8_UNORM` texture
with a render target view, clear it to black with
`ClearRenderTargetView`, then `ClearView(rtv, red, &(D3D11_RECT){2, 3, 6, 7}, 1)`,
copy to a staging texture and read it back.

**Expected (per the API documentation).** The 4×4 rectangle is red, the
rest black.

**Actual.** All 64 pixels are black (0 of 16 inside the rectangle changed).

**Seen with.** MapleStory (TMS) draws parts of the map and UI with
`ClearView` and shows missing areas without it.

## Before filing

- [ ] Optional: run `repro/d3d11-clearview.c` on Windows and quote the
      result; the API contract is clear without it.
- [ ] Clean-room checklist (plan, section 10): nothing Microsoft involved.

## Internal evidence (do not copy into the report)

- `repro/d3d11-clearview.c` (written again 2026-12-10; the older probe
  named in the CyderBits dossier was lost). Run with `WINEDEBUG=fixme+d3d11`.
- Bugzilla search "ClearView": nothing.
- CyderBits `docs/upstream-prs/maplestory-d3d11-full-clear.md`.
