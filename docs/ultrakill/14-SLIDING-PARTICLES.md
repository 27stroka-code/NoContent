# Sliding streaks and dust — 1.4.11, 2026-10-17

Lua emits paired yellow slide_sparks and a separate dark slide_dust effect while
grounded and sliding, with a 0.03-second emission interval. The existing generic
sparks effect is unchanged. The new effect names use the existing bounded effect
API; the native host requires the emitter to own player motion.

Native streaks are thin unlit transparent boxes, 1.32–2.52 m long (6x the first version). Their long
axis and velocity point against horizontal Jolt velocity, rising at 20 degrees
above the floor. Perspective affects their projected screen angle. The paired
emitters are placed ahead and to either side of the slide course, with raised
airborne streak origins to keep the floor effect in view. This is an adaptation
of the references, not an imported ULTRAKILL particle prefab.

Dust uses camera-facing planes and a soft radial-alpha PNG. Their initial
width/height is now 0.70–1.20 m (2.5x the first version), with unchanged expansion.
Black puffs are
emitted at the trailing foot position, travel against actual movement, rise,
expand and fade over 0.35–0.55 seconds. Looking or moving backwards does not
reverse the relationship between velocity and dust. Streaks expire sooner.
The slide_haze effect adds short-lived grey motes around the camera, offset to
either side with soft transparency. They use the same bounded particle pool.
Limits remain 96 particles per owner and 256 globally. Mode exit clears all types.

Changed: client/main.lua, ClientBridge effect validation, WorldView particle
spawn/update state, assets/textures/slide-dust.png, native sandbox checks.
The slide preview starts with the crouched capsule grounded, and logs the new
streak effect. Original ULTRAKILL and installed Doriax are unchanged.

Eight CTest checks passed. Native OpenGL and Vulkan checks passed for yellow
streaks, black dust, 20-degree trajectories, emission of both types, backwards
direction, expiry and cleanup. Ready package includes the new soft texture.
Updated GL/Vulkan checks also assert that grey camera motes are emitted and
expire. Native GL preview inspected; evidence: docs/evidence/slide-large-20261017.
Backups: C:/NoContent-backups/slide-large-haze-20261017.
