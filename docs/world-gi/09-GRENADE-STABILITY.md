# Shotgun core GI stability — 2026-10-17

Three related discontinuities were identified in the existing renderer/solver:

1. Every moving-core snapshot increments geometry revision. The GI uniform
   enable flag was set only when the atlas revision exactly matched that scene
   revision, disabling all indirect illumination while the new job ran.
2. Solver geometry invalidation zeroed valid SH/validity texels before replacing
   them. Partial incremental publications could therefore introduce dark gaps.
3. The 75 ms explosion point light was included in the GI light hash, invalidating
   every probe on appearance, fade and removal despite being shorter than a GI
   refresh cycle.

The renderer now keeps displaying its last completed atlas while processing a
new revision. Worker publications still require the current snapshot revision;
stale jobs are not installed. Geometry invalidation resets sample state and
cached visibility but retains displayed probe values until each probe is
replaced. Ordinary persistent light changes still clear solver history, keeping
lamp-off and colour-change behaviour correct. Existing stale-history deadlines
and geometry visibility retracing remain in place.

WorldView passes the IDs of active transient flash lights into WorldGIRender;
capture excludes only those lights from bounce transport. They still render
immediate direct lighting, and permanent/mod lights continue to affect GI.
Grenade rendering, collisions, blast damage and impulses are unchanged.

Validation:
- All eight CTest suites pass, including transported colour, lamp off, moving
  geometry, visibility caching, parallel Ultra and thin-wall leakage checks.
- Native OpenGL and Vulkan ULTRAKILL tests use the actual ejected-core mesh to
  force a geometry revision, verify the existing atlas remains enabled, and
  assert stable GI light hash through flash creation/fade/removal.
- Ultra GI dynamic/turn checks pass on both renderers in a 25 m room. Evidence
  is saved in C:/NoContent-backups/gi-grenade-stability-20261017/*-gi-evidence.json.

Original Doriax and original ULTRAKILL are not edited. Source backups and prior
ready package are in C:/NoContent-backups/gi-grenade-stability-20261017.
