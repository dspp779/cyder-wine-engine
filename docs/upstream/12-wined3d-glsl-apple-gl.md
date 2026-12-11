# wined3d: shader model 4 enabled without EXT_shader_integer_mix on macOS (CrossOver)

Queue #12 · S3 · **Not a Wine bug.** To: CodeWeavers (CrossOver), if at all ·
Checked 2026-12-10

## Result

**Upstream Wine is correct here.** On master `f62d10f7ac`,
`shader_glsl_get_shader_model()` (`dlls/wined3d/glsl_shader.c`) reports
shader model 4 only when `EXT_shader_integer_mix` is supported, and shader
model 5 only with `ARB_derivative_control` as well. macOS's OpenGL 4.1 core
profile has neither, so upstream wined3d's GL renderer stays at shader
model 3 on macOS and never generates the GLSL that fails.

**CrossOver changes this.** The stock CrossOver 26.3 source (before our
patches) comments out the integer-mix requirement in that function, so it
reports shader model 4 on Apple GL and then emits integer `mix()` that does
not compile. Our patch adds fallbacks for that case. The SM5 opt-in in our
patch goes further than either.

So there is nothing to report to Wine. A note to CodeWeavers is possible:
"with the integer-mix requirement disabled, `ftoi`/`ftou` and the
coarse/fine derivatives emit GLSL that Apple GL rejects". It is low value
for them and needs no work from us; leave it unless we are in contact with
them for another reason.

## Internal evidence

- Master: `shader_glsl_get_shader_model()`; extension use at
  `glsl_shader.c` lines 7765 and 7880 (both guarded).
- CrossOver 26.3 tarball: `glsl_shader.c` line 11399,
  `/* && gl_info->supported[EXT_SHADER_INTEGER_MIX] */`.
- `patches/README.md`, `cyder-wined3d-gl-sm5-feature-level-11` entry.
- MapleStory (TMS) skill effects on the GL renderer.
