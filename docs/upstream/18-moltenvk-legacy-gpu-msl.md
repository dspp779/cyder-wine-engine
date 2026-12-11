# MoltenVK #2603: MSL 3.x rejected on OCLP Macs — already covered

Queue #18 · S4 · **Dropped: nothing new to add.** Checked 2026-12-10

## Result

Issue KhronosGroup/MoltenVK#2603 is still open. A maintainer said OCLP
setups are likely unsupported (2025-09). On 2026-08-29 another user posted
a detailed comment on an OCLP iMac (AMD): the driver accepts MSL only up to
3.1, MoltenVK picks the MSL version from the OS version, and they published a
fork that probes and steps the MSL version down at start-up.

Our data point (Kepler NVIDIA GPU, capping at MSL 2.4 when the device lacks
GPU Family Mac 2) is the same idea on other hardware. Posting it would add
little, and the maintainers have said the setup is out of scope. **Do not
post.** Revisit only if a maintainer asks for more hardware data.

## Internal evidence

- `gh issue view 2603 -R KhronosGroup/MoltenVK` (4 comments as of 2026-12-10).
- `patches/cyder-moltenvk-legacy-gpu-msl-cap.patch`; seen with MapleStory
  (TMS) on an iMac 2011.
