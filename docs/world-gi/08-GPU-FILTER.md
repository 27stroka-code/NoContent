# GPU GI filtering — 2026-10-17

## Pipeline

No original Doriax source was edited. The guarded build overlay extends the two G-buffer shader load conditions and inserts a main-camera hook before opaque colour rendering. It reuses the existing depth/normal/albedo MRT geometry pass without enabling SSR. Layer scenes (HUD/viewmodel) have no registered GI view.

1. Full-resolution packed depth and octahedral view-space normals.
2. Fullscreen resolve: reconstruct world position and normal, sample the native world probe atlas into a separate irradiance target at half resolution, capped at 1600 on the longest side.
3. Separable, geometry-aware spatial filtering. Low: one XY pair, step 8px, sigma 0.35m. Medium: two XY pairs, steps 8/24px, sigma 0.7m. High: three XY pairs, steps 4/16/48px, sigma 1.3m. Five taps per axis, reject normal dot <0.95 and plane distance >0.025m; world-space distance supplies a Gaussian weight.
4. Four-tap geometry-aware upsampling in the lit material shader. Reject mismatched surfaces; use the original probe lookup where no appropriate screen sample exists. Apply albedo afterwards. Direct light/shadows/specular/emissive and texture detail are retained.

The three ping-pong targets use RGBE in RGBA8. Alpha zero marks invalid geometry; other values encode a shared integer exponent. Decode before averaging, re-encode after each pass. Native Sokol pipelines explicitly disable blending: the built-in ObjectRender RTT pipeline enables alpha blending, which would attenuate exponent-encoded data. GL/Vulkan shaders use the engine's existing fullscreen vertex convention; Vulkan UV Y is flipped during reconstruction/projection, depth is unpacked to the projection's [-1,1] convention.

There is no temporal history/reprojection. This avoids accumulating old-camera light, but does not remove temporal transport noise or replace convergence. No full-screen final-colour blur and no changes to the Ultra ray/bounce settings.

## Settings and diagnostics

`GameSettings.giSmoothing` / JSON `gi_smoothing`: 0..3, default 2. Invalid values are rejected; missing keys retain the default. Settings apply on session launch. `NC_GI_SMOOTHING=0..3` overrides the value for native testing. `test_world_gi.ps1 -Smoothing N` scopes that override. CSV reports filter_passes, filter_width and filter_height. GI Off or filter Off allocates no filter targets and performs no filter passes.

`NC_GI_CAPTURE_FILTER=1` exports actual OpenGL GPU resolve/filter/depth/normal textures during the native GI check. Resolve/filter PNGs decode RGBE, tone-map for viewing and set alpha opaque. Empty-light output fails this diagnostic. Ordinary gameplay performs no GPU readback. `NC_GI_RESIZE_TEST=1` exits fullscreen only in the test process and exercises 1280x720 then 1920x1080.

## Validation and evidence

- Eight CTest checks passed, including settings persistence, range rejection, transport, thin-wall CPU visibility and Lua isolation.
- Eight lit material shaders, four custom fullscreen shaders and eight G-buffer variants compiled for GL4.1/Vulkan. Vulkan bytecode passed spirv-val.
- GL Ultra 25m cube: all strengths passed with actual 0/3/5/7 GPU passes; field coverage remained 4096 probes. Evidence: `gpu-filter-gl-0` through `gpu-filter-gl-3`.
- Same-frame intermediate GPU readback in Medium: resolve summed irradiance 1.03704M, filtered 1.03690M. This is an energy sanity check for the fixture, not a universal conservation guarantee. The intermediate images and ceiling screenshots were inspected; texture detail and wall/ceiling boundaries remain visible. Stronger levels produce larger spatial changes.
- Native Vulkan Ultra 25m cube Medium passed: five filter passes, valid resources and complete probe coverage. Evidence: `gpu-filter-vk-medium`. GPU texture image readback is currently GL-only; Vulkan has integration/resource validation rather than pixel-readback parity.
- Standard 16x5x16m Ultra dynamic Lua fixture, High filter: blue R/B 0.298/1.661, then red R/B 2.217/0.299; unchanged thresholds passed. Evidence: `gpu-filter-dynamic`.
- Resize test actually observed filter targets 640x360 and 960x540 in CSV, with no native rendering errors. Evidence: `gpu-filter-resize`.
- GI Off test confirms zero transport/filter work; this is a resource/disable check, not a visual-lighting acceptance test.
- Final portable package: all twelve launcher/physics/events/sandbox/ULTRAKILL/lighting smoke checks passed across OpenGL and Vulkan. Published 23 files with matching SHA256 hashes; the clean ZIP contains 170 entries, including the manifest and all required G-buffer/filter shaders. Backup: `C:/NoContent-backups/gi-gpu-filter-20261017`. User saves/mods were preserved.

## Performance (single controlled runs)

25m cube, Ultra, 1920x1080, VSync off. Timings include the whole frame; no isolated filter timer is claimed.

| GL strength | GPU mean after 8s | Mean frame interval | Approx. FPS |
|---|---:|---:|---:|
| Off | 1.835ms | 3.385ms | 295 |
| Low | 1.426ms | 3.398ms | 294 |
| Medium | 1.569ms | 3.536ms | 283 |
| High | 1.721ms | 3.820ms | 262 |

Half-resolution probe evaluation can reduce GPU work relative to the original per-pixel world lookup, but the extra geometry pass adds CPU submission cost. These data do not demonstrate a net FPS improvement. Measured process-local video allocation rose from about 146.7MB to 207.6MB (driver allocations included). Vulkan Medium: whole-frame GPU 1.619ms, mean frame interval 4.315ms. Hardware/load affect all results.

## Limits

The filter smooths local spatial variation, not arbitrary broad lighting gradients. Strong mode softens indirect shadow detail. RGBE adds quantization, mitigated by existing output dither; it is not a floating-point path-traced reference. Depth/normal quantization and very thin/near-coplanar geometry remain practical limits. No GPU temporal denoising, streaming GI volumes or specular denoising were added. Inspect future world model/terrain G-buffer variants before expanding the current primitive-prefab adapter.
