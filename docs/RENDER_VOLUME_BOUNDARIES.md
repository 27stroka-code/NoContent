# Lighting volume boundary correction — 26 October 2026

## Reproduction and cause

An open 100 × 32 × 100 metre concrete room exposed two independent hard
boundaries. Walls coincide with the transport volume and the sun-fill cache.
Raster interpolation of mesh world positions crosses the GI boundary by a few
floating-point ULPs. Reconstructed depth positions cross the sun-fill boundary
by a slightly larger amount. A binary inside/outside test therefore selected
either valid indirect illumination or black/full ambient fallback on adjacent
pixels. This produced a mesh pattern and horizontal/vertical stripes; TAA
changed their appearance but could not correct the underlying lighting.

The diagnosis used isolated copies of the session and separate captures of the
raw world, surface normals, sunlight visibility and contact shading. Original
player saves were not edited. Disabling shadows alone did not cure the pattern.

## Correction

- GI clamps sampling to its existing edge probes. Outside the logical volume,
  irradiance fades continuously to zero across a **0.12 metre** guard band.
  At the declared map boundary its value and first derivative are continuous.
  No transport rays, shadow budgets or probe dimensions change.
- `Field::irradiance` uses the same border rule as the GPU sampler.
- The sunlight fill cache clamps its edge samples and fades to its existing
  fallback over **one outer cache cell**, instead of abruptly returning full
  fill. This also handles reconstructed depth slightly outside a boundary.
- Both corrections operate in world coordinates, independently of camera or
  TAA history. They add no render passes, depth taps or ray tracing work.
- The custom-world shader builder refreshes the shared GI sampling function
  in existing shader variants while preserving reflected resources, custom
  material effects, shadow receivers and the experimental HDR path.

No public API or serialized scene format changes. The experimental lighting
API remains version 0. The original Doriax checkout is unchanged.

## Verification

`tools/test_lighting_volume_edges.py` executes the actual GLSL on the GPU:
all six GI faces and all six sun-fill faces; subpixel-sized perturbations on
both sides; continuous guard fades; and zero/fallback outside their limits.
It requires the optional NumPy/moderngl test environment.

`nc_world_gi` additionally checks the CPU sampler on all six faces, while
retaining its existing thin-wall leakage and transport tests.

Related shader checks: `tools/test_sun_shafts.py` and
`tools/test_light_falloff.py` preserve sun occlusion, material hue, restrained
warmth, neutral small-object shadows, contact shading and fill falloff.

Native before/after captures use the same 100 metre room with TAA enabled and
disabled. OpenGL and Vulkan are checked separately; CPU and GPU RT transport
feed the same corrected display sampler. Custom-map and HDR smoke checks
remain separate from this legacy daylight reproduction.

Verified on the RTX 3060:

- GPU boundary perturbation spread: GI ≤ 0.0000021, sun fill ≤ 0.00000006.
- On a fixed interior wall crop without TAA, pixels with an adjacent brightness
  jump above 5/255 fell from 51.85% to 0%; with TAA, from 5.14% to 0%.
  This measures the reproduced wall pattern, not every image edge.
- OpenGL and Vulkan: 24/24 CTest checks passed, including CPU boundary checks.
- Native custom cylinder: CPU and GPU RT transport, actual 33,966-triangle GLB,
  1,815 initialized probes; clean shutdown and no shader errors.
- Native HDR save/restart/disabled-owner checks passed in both backends.
- All 36 updated GI shader variants retain identical reflected interfaces and
  vertex stages, including HDR bindings.

## Follow-up: luminous wedge at a floor/wall corner

A near-corner view revealed a separate fallback inside `sunFillFalloff`.
Receivers outside the **2D sun shadow projection** returned full ambient fill.
Some world-cache cells below the floor project outside that image; interpolating
their artificial full-fill values into the room produced a pale corner halo.
This was independent of GI, atmospheric scattering and contact occlusion.

The sun projection bounds the **emitter set**, not the receiver domain. Receivers
on both sides of that projection now evaluate the same finite-patch irradiance
sum. Empty/missing geometry still uses the existing safe fallback. The existing
outer-cache guard fade remains intact. No additional passes or shader resources
were introduced.

`test_light_falloff.py` now crosses all four 2D projection edges with a real
finite emitter. The old shader jumped from 0.18467 to 1.0; the corrected shader's
maximum jump for the same perturbation is 0.00000012. Native validation includes
the saved near-corner pose that exposed the halo, in both graphics backends.
