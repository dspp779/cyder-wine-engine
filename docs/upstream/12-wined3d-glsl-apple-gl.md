# wined3d: GLSL shaders fail to compile on macOS OpenGL 4.1 (integer mix() and derivative-control functions)

Queue #12 · S3 · To: Wine Bugzilla · Component: directx-d3d · Draft, not filed

## Report text

**Environment.** Wine master `<SHA>`, macOS `<version>`, `<Mac model,
GPU>`, wined3d GL renderer.

On macOS's OpenGL 4.1 core profile, some shaders wined3d generates fail to
compile, and their draws are skipped:

- the `ftoi`/`ftou` code uses integer `mix()`, which needs
  `EXT_shader_integer_mix`; Apple GL does not expose it;
- `deriv_rtx/rty_coarse/fine` use `dFdxCoarse`/`dFdxFine` and friends, which
  need `ARB_derivative_control` (GL 4.5); Apple GL lacks it.

**Steps to reproduce.** `<a shader-model-4 D3D10/11 program that uses
ftoi/ftou or coarse/fine derivatives, run with the GL renderer on macOS;
to be found>`. The GLSL compile errors show with `WINEDEBUG=+d3d_shader`.

**Expected.** The shaders compile (plain arithmetic and `dFdx`/`dFdy` can
stand in when the extensions are missing).

**Actual.** GLSL compile errors; affected draws are missing.

**Not known.** Whether wined3d is meant to require these extensions for
shader model 4 (if so, the right outcome is a lower shader model on macOS,
not a fallback).

## Before filing

- [ ] Reproduce on master with a free program; capture the compile errors.
- [ ] Check on master whether these functions already check the
      extensions.
- [ ] Leave our separate shader-model-5 opt-in out of the report; it is a
      Cyder hack.
- [ ] Clean-room checklist (plan, section 10).

## Internal evidence (do not copy into the report)

- `patches/README.md`, `cyder-wined3d-gl-sm5-feature-level-11` entry.
- MapleStory (TMS) skill effects missing on Intel, NVIDIA and AMD Macs with
  the GL renderer.
