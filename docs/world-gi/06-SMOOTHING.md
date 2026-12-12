# GI spatial smoothing — 2026-10-17

## Symptom and changes
Ceiling gradients exposed probe-cell facets and visibility lookup seams.
- Keep all eight spatial neighbors in adaptive mode. Reduce SH from 9 to 4 coefficients instead of tetrahedral four-probe interpolation.
- Use cubic interpolation weights and smooth wrapped-normal facing weights in CPU and GPU sampling.
- Bilinearly sample directional distance moments across mirrored octahedral seams.
- Add static zero-mean +/-0.5/255 output dither after sRGB conversion to reduce quantization bands.
- Add a CPU regression for derivative continuity at a probe-cell boundary and optional upward capture camera (NC_GI_LOOK_UP).

## Validation
All 8 GL CTest tests passed, including GI transport, thin-wall occlusion and Lua API checks. All eight shader variants compiled and validated. Dynamic GL light test passed. Fresh final 25m-cube Medium runs passed: GL mean GPU frame 1.555ms, Vulkan 1.547ms (whole frame, not isolated GI overhead). Final upward GL capture: ../evidence/world-gi/smooth-final/room-preview.png. These runs are not a cross-version performance benchmark.

Ready OpenGL/Vulkan binaries, eight lit shaders and WORLD_GI.md were published with matching SHA256 hashes; both packaged smoke tests passed. Original running game was preserved by moving its loaded executable into the backup directory; restart is required. Broad soft lighting variation remains expected from finite probe sampling and scene illumination; this change does not promise a perfectly uniform ceiling.
