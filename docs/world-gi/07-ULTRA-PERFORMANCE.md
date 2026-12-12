# Ultra GI performance — 2026-10-17

## Changes

- Preserve Ultra's 4096-probe cap, 256 radiance rays and two diffuse bounces.
- Cache geometry-only directional visibility. Invalidate all cached moments on geometry revisions. Light-only changes retain moments/BVH but reset irradiance history.
- Prepare triangle edges/normals once; include their allocation in BVH metrics.
- Use two CPU tracing lanes on machines with >=4 hardware threads. Scene/BVH are immutable, probe rows independent, work allocation atomic and ray counters thread-local. Publish only after both lanes finish. Other quality presets remain serial. The 8ms wall-time budget remains; total CPU consumption increases during filling.
- Service initial probes before preview refinement, then refine previews before stable work. Allow 64 probes/job until the first full sweep completes.
- Coalesce Ultra requests each rendered frame during filling, returning to the preset cadence afterwards. Do not queue stale requests.
- Track `refined_probes` separately from `initialized_probes`.

## Measurements

Same 25x25x25m fixture, Ultra, 4096 probes, VSync off. Raw evidence: `../evidence/world-gi/`.

| Run | All previews initialized | All probes received first full-quality update | GPU whole-frame mean after 8s |
|---|---:|---:|---:|
| Original GL: ultra-before | 1.465s | Not instrumented | 1.813ms |
| Cache/refinement scheduling, serial: ultra-after | 1.394s | 10.635s | 1.819ms |
| Two tracing lanes: ultra-parallel | 1.162s | 4.967s | 1.802ms |
| Final GL: ultra-final | 0.422s | 2.405s | 1.804ms |
| Final Vulkan: ultra-vk-final | 0.435s | 2.423s | 1.844ms |

Single runs, not hardware-independent guarantees. First full sweep does not mean complete temporal convergence. Original GL traced 3.18M rays over the capture; final GL traced 9.26M. GPU measurements cover the whole frame, not isolated GI overhead.

## Validation

Eight GL CTest tests pass. Added checks cover parallel Ultra colour transport, light reset, geometry invalidation, first-sweep completion and retained visibility on light-only changes. Native GL/Vulkan 25m Ultra integration runs pass. Standard 16x5x16m Ultra dynamic Lua fixture passes unchanged blue/red irradiance thresholds.

An extra dynamic run at 25m failed the fixed colour-dominance threshold. That fixture uses fixed local-light intensity and fixed 7.2/9.2s windows originally validated in a 5m-high room; the 25m run is not a passed dynamic acceptance test. Standard thresholds were not weakened. Larger-room dynamic colour dominance needs separate fixture calibration and verification.

Both portable binaries were hash-verified and passed smoke checks. Restart the game to load the new executable.

## Following stage: GPU smoothing

Keep filtering a separate measured change. Introduce an indirect-light render target, depth/normal-aware filtering and Off/Low/Medium/High settings. Filter linear irradiance before albedo; exclude HUD/viewmodel. Check GL4.1/Vulkan, resize/quality changes, thin-wall leakage, stationary noise, moving-camera ghosting and GPU cost against this baseline. Do not blur the whole scene or lower transport quality to hide cost.
