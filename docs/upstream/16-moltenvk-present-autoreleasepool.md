# Drain an autorelease pool in MoltenVK's present scheduled handler

Queue #16 · S3 · To: KhronosGroup/MoltenVK · **Held: no measurement yet.**
Checked 2026-12-10

## Result so far

- **Not already upstream (G1 passes).** On `main` (`5189f8de86`),
  `MVKPresentableSwapchainImage::presentCAMetalDrawable()` in `MVKImage.mm`
  presents from an `addScheduledHandler:` block (calling
  `addPresentedHandler()`, `presentAtTime:`/`present`) with no
  `@autoreleasepool`. The six existing pools in that file are elsewhere.
- **No evidence of a leak on stock MoltenVK.** Our patch was added while
  chasing the Mach-port leak, and that leak turned out to be #15. We have
  never measured what this patch changes on its own.

Without a before/after number from a stock build, an issue would be a
guess. **Do not file** until someone runs a present loop on stock `main`
for 30+ minutes, with and without the pool, and compares memory footprint
and port count. If the difference is nil, drop this item and consider
removing the patch from the engine.

## If a measurement shows growth

Issue text: environment, the measurement (footprint or objects over time,
before and after), and the one-line suggestion to wrap the handler body in
`@autoreleasepool`. A PR would need the user's Khronos CLA and line-by-line
review (plan, section 0); match PR #2829's length.

## Internal evidence

- `patches/cyder-moltenvk-present-autoreleasepool.patch` (marker
  `Cyder: Metal scheduled-handler threads`).
- CyderBits `docs/maplestory-classic-dxvk-ports-leak.md`.
