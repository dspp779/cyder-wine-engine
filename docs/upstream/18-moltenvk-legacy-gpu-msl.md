# Comment on MoltenVK #2603: MSL 3.x rejected on GPUs below GPU Family Mac 2

Queue #18 · S4 · To: KhronosGroup/MoltenVK, comment on #2603 · Draft, not posted

## Comment text

Data point for this issue, on an OpenCore Legacy Patcher machine (which we
know is not supported): iMac 2011, NVIDIA GTX 780M (Kepler), macOS
`<version>`. The GPU reports no `MTLGPUFamilyMac2`. Its driver rejects
`-std=metal3.2`, and some MSL 3.x shaders crash `MTLCompilerService`
(`GeForceAIRPlugin`), which hangs pipeline creation. Capping the MSL version
at 2.4 when the device lacks GPU Family Mac 2 made it work for us. Every Mac
supported by macOS 13 or later is Mac 2 or Apple family, so the cap would not
affect supported hardware.

## Before posting

- [ ] Read #2603 again; post only if it adds something new (a maintainer
      already said OCLP is likely unsupported).
- [ ] Confirm the GPU family values with a small Metal query, not from
      memory.
- [ ] No PR unless a maintainer asks for one.

## Internal evidence (do not copy into the comment)

- `patches/cyder-moltenvk-legacy-gpu-msl-cap.patch`.
- Engine commit "fix(graphics): run TMS on legacy Intel Macs with Kepler
  GPUs".
- Seen with MapleStory (TMS).
