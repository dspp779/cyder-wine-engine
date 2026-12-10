# Drain an autorelease pool on Metal present and presented-handler threads

Queue #16 · S3 · To: KhronosGroup/MoltenVK, PR (or issue) · Draft, not filed ·
Check first that main does not already do this

## PR or issue text

**Environment.** MoltenVK `<main SHA>`, macOS `<version>`, `<Mac model>`.

Objects autoreleased on the threads that present drawables and run
`addPresentedHandler:` / scheduled-handler callbacks are not drained
promptly, so memory grows during long sessions. Wrapping those blocks in
`@autoreleasepool` releases them each frame.

**Steps to reproduce.** `<present in a loop for 30 minutes; measure the
process's memory footprint or count autoreleased objects with Instruments;
to be done on main>`.

## Before filing

- [ ] G1: `MVKImage.mm` on main already has six `@autoreleasepool` blocks.
      Check whether the present and presented-handler paths are covered. If
      they are, drop this item.
- [ ] Measure the growth on main, before and after, with numbers.
- [ ] For a PR: the user signs the Khronos CLA and reviews every line
      (plan, section 0); match the length of PR #2829's description.
- [ ] Otherwise file an issue with the measurement.

## Internal evidence (do not copy into the PR)

- `patches/cyder-moltenvk-present-autoreleasepool.patch`, marker
  `Cyder: Metal scheduled-handler threads` in `MVKImage.mm`.
- CyderBits `docs/maplestory-classic-dxvk-ports-leak.md` (mentioned as
  related, not the same leak).
