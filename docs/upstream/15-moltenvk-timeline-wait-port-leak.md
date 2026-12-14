# Timed-out vkWaitSemaphores leaks one Mach port per wait (notifyListener never fires)

Queue #15 · S3 · To: KhronosGroup/MoltenVK, GitHub issue · Ready to file
once the user has checked it

## Issue text

**Environment.** MoltenVK `main` (`5189f8de86`, 2026-10-13; same code in
1.4.2), macOS 27.2.1, Apple M4. First seen on Intel Macs with DXVK.

`mvkWaitSemaphores()` creates a new `MVKFenceSitter` for each call, and
`MVKTimelineSemaphoreMTLEvent::registerWait()` registers its
`MTLSharedEventListener` with
`-[MTLSharedEvent notifyListener:atValue:block:]` for the awaited value.
When the wait times out, `unregisterWait()` removes the sitter from
`_sitters`, but the Metal registration stays. Metal keeps one Mach port per
registration that has not fired, and does not give it back when the
listener or the event is released. A program that waits with a short
timeout many times per second (DXVK does) gains ports until the process
stutters; we saw about 80 per second in a long game session.

**Reproduction** (Metal only, mirroring what `mvkWaitSemaphores()` does per
call: new listener, `notifyListener:atValue:block:`, release the listener):

    value already reached (fires)      waits 2000: ports 53 -> 58 (+5)
    value never reached (timed out)    waits 2000: ports 58 -> 2058 (+2000)
    after the MTLSharedEvent is released: ports 2058

(`mach_port_names()` count of the task; small program attached on request.)

Each pending registration also holds a `retain()` on the semaphore until it
fires.

**Expected.** A timed-out wait leaves no resources behind.

**Suggestion.** Since a Metal registration cannot be cancelled, the host
wait could avoid it: poll `signaledValue` until the deadline (we use about
100 µs between checks), or keep one long-lived listener per semaphore and
re-arm it only for values not yet registered.

Related: #1860 (fixed the listener object leak, not the registration).

## Before filing

- [ ] The user reads the text and decides to file. Optional: run a small
      Vulkan loop against a stock `main` build to add an end-to-end number
      (not done; we only have our patched MoltenVK built locally).
- [ ] Our patch is not offered unless asked; a PR needs the Khronos CLA and
      a line-by-line review (plan, section 0).

## Internal evidence (do not copy into the issue)

- `repro/moltenvk-port-leak/` (the program above, with a README).
- `main` read 2026-12-10: `MVKSync.mm` `registerWait()` (line ~209) and
  `mvkWaitSemaphores()` (line ~402). `gh` searches for "notifyListener
  leak", "mach port leak", "timeline semaphore leak" found nothing.
- CyderBits `docs/maplestory-classic-dxvk-ports-leak.md`;
  `patches/cyder-moltenvk-timeline-wait-poll.patch`. Seen with MapleStory
  Classic on DXVK.
