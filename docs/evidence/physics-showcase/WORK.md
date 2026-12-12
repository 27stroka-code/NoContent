# Physics Showcase work log

Scope: implement REQUEST.md fully in physics_exam, preserving world id physics_exam.exam and manual 1/2/3/N/B. R restarts an optional realtime tour; no slow motion. Keep user recording video themselves; do not control UI or recording.

## Plan
1. Reusable convex prism collider/mesh support and prepared non-uniform fracture patterns validated server-side. Deterministic Voronoi prisms; preserve mass/volume and use impact energy/impulse with rotational release. Preserve legacy cell/edge_chips behavior.
2. Reusable lightweight particle emissions via existing particle batching; impact dust/grit, secondary debris contacts, water ripples/splash/bubbles, joint/ground effects. Client quality separate from authority.
3. Rebuild physics_exam presentation: clean architecture/lighting, overview/free camera, pool with wood/steel/solid rubber/concrete, hinged segmented suspension with fixed braces/spring/motor/breakable supports and B load ramps.
4. Manual controls, optional realtime R tour, small HUD/hide, reset, save/restore.
5. Numerical geometry/physics tests + actual GL/VK sessions (GI on/off, quality independence, save/reload/reset), noninteractive native framebuffer images if possible; do not control user's UI. Install tested bundle after user closes EXEs if needed.

Source baseline backup: C:\NoContent-backups\physics-showcase-source-20261028-183833

## Implemented so far
- convexPrism ColliderPart with CCW polygon, volume validation and Jolt/Doriax existing convex-hull adapters; asset registry 512 logical prefabs, mod content 256, prefabs JSON 2MiB; physical world budget remains 64.
- Prepared fracture metadata on source prefab and server validation of tiling/no overlaps/volume/geometry/owner, support graph collapse, bounded linear+angular impulse. Optional mode prepared, legacy cell/edge_chips preserved.
- Builtin concrete now nominal breakable mechanics only activated by explicit damage model.
- Generic nc.ui.particles emission + camera optional position/target. New owner-scoped nc.physics.get_instances/get_joints for handle recovery after session restore.
- tools/generate_physics_showcase.py produced 24 Voronoi prisms per panel, static/dynamic/backing/surface GLB assets; 231 mod prefabs. Geometry report area12m², min .145 max .822.
- physics_exam main.lua rewritten (25.7KiB) for all3 scenes, realtime tour R, manual1/2/3/N/B, cameraC, HUDH, save/restore; needs native debugging.
- GL initial build succeeded BEFORE newest get_instances/get_joints API additions; legacy 419 numerical assertions pass. Rebuild both GL/VK after latest source. Existing tools/test_physics_exam_transitions.py targets OLD exam (wood3,chaininstant) and is no longer valid for redesigned showcase: create new native tester.
- No package installation yet. User game menu was running last checked. Do not control user's UI or NVIDIA.


## Final outcome

All scenes implemented and installed. Jamming diagnosed as contact between a tiled partition during initial rotation/gravity, not a disconnected renderer. Prepared pieces now share a temporary collision group only with their fracture siblings until actual geometric clearance (1s hard limit); world/projectile/ground contacts remain, and opening state persists. Impulses bounded including angular energy. All 10 baseline fragments demonstrably leave the slab and tumble. Empty contact groups are omitted on save after a rapid reset.

Source model release settings persist as rigid_body; cube retains controlled launch aiming and gets normal gravity after first contact. Support hardware was calibrated to survive deadweight (5 decks, each with actual steel density); break thresholds 18kN/16kN. Manual tests observed right then left failure ~0.47s apart.

31/31 CTests in both builds. Vulkan CPU-oversubscribed regression run hit pre-existing 50ms Lua watchdogs in three other generation tests; rerun with j2 passed. Native GL/VK 3 scenes, quality independence, GI on/off, 1080p, restore and GL realtime R tour passed. OpenGL frames inspected. Hidden-window WGC capture failed in Vulkan; no desktop/focus workaround used. Do not claim a Vulkan screenshot was inspected.

Package paths/hashes: installed-manifest.json. Installed root and backup: installation.json. User's game and main menu were closed for install; the remaining confirmed launcher-only process was closed normally with CloseMainWindow, not killed. Never resume NVIDIA/UI automation; user records themselves.

Limitations and first-use render spikes are documented in VALIDATION.md. No full 3D fracture/FEM/CFD or per-fragment render LOD claim. Do not apply old tools/test_physics_exam_transitions.py expectations (old 3 wood cubes/instant chain) to the new showcase; use test_physics_showcase_native.py.
