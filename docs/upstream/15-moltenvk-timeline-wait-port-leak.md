# Mach port leak when vkWaitSemaphores on a timeline semaphore times out

Queue #15 · S3 · To: KhronosGroup/MoltenVK, GitHub issue · Draft, not filed

## Issue text

**Environment.** MoltenVK `<main SHA>` (also seen with 1.4.2),
macOS `<version>`, `<Mac model, GPU>`.

When `vkWaitSemaphores` / `vkWaitSemaphoresKHR` waits on a timeline
semaphore with a finite timeout and the timeout expires, a Mach receive
right is left behind. A program that waits like this many times per second
(DXVK does) gains about 80 receive rights per second, shown as "Ports" in
Activity Monitor, until it stutters. Restarting the process clears them.

**Analysis.** The host wait registers a listener with
`-[MTLSharedEvent notifyListener:atValue:block:]` (through
`MVKFenceSitter`). When the wait gives up on timeout, the registration
cannot be cancelled, and each abandoned wait keeps its port. Releasing the
listener object does not cancel registrations already made. Polling the
semaphore's counter value until the deadline avoids listeners
altogether; we use a poll interval of about 100 µs downstream.

**Steps to reproduce.** `<small Vulkan program: a timeline semaphore that is
never signaled, waited on with a 1 ms timeout in a loop; watch the process's
port count with Activity Monitor or a mach_port_names() loop; to be
written>`.

**Expected.** The port count stays flat.

**Actual.** It grows with each timed-out wait.

## Before filing

- [ ] Search MoltenVK issues (#1860 is related: it frees the listener but
      not the registration) and comment there instead if it fits.
- [ ] Write the small reproducer; run it against `main`.
- [ ] The issue describes the cause; a PR would need the user's Khronos CLA
      and a line-by-line review (plan, section 0).

## Internal evidence (do not copy into the issue)

- CyderBits `docs/maplestory-classic-dxvk-ports-leak.md` (rate, mechanism).
- `patches/cyder-moltenvk-timeline-wait-poll.patch` and the shim under
  `tools/cyder-mvk-timeline-wait-poll/`.
- Seen with MapleStory Classic on DXVK.
