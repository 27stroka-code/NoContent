# HUD and wheel selection — 1.4.7, 2026-10-17

Implemented from the three user-provided HUD screenshots. New monochrome SVG weapon silhouettes, chamfered translucent panels, cyan rail lightning, persistent blue Feedbacker icon, tilted health strip/+HP and three stamina segments. Bottom-left layout is sized for the engine's logical UI canvas; native 1920x1080 captures show a roughly 576px-wide HUD. Removed weapon_name and the unrelated thin charge strip. Rank widgets remain functional.

Rail recharge is now 10 seconds. Lightning background opacity is 0.5 after firing; a bright inner silhouette is clipped bottom-up over the cooldown, regardless of the selected weapon. Readiness restores full opacity and plays the new synthesized rail_ready.wav once on the positive-to-zero transition. Floating-point timer residue is snapped at 1e-9. No intro/equip false-ready cue.

Generic native HUD additions: fill_direction (horizontal/default or bottom_up) and text rotation (-45..45 degrees). Fill uses a transparent parent Image as a scissor container, leaving the child texture at its original dimensions. UI textures clamp to their edges, avoiding repeat seams/vertical edge streaks. No installed Doriax source changes.

Engine onMouseScroll forwards finite, bounded step offsets as the host-only input:scroll event while gameplay has mouse capture. The mod cycles previous on wheel-up and next on wheel-down, wraps, accumulates fractional steps, ignores cursor/inactive mode and preserves numeric weapon keys. Other mods may subscribe without registering a reserved keyboard action.

Validation: eight CTest checks passed. Extended native ULTRAKILL checks exercise both wheel directions, wrapping, fractional input, cursor gating, no weapon label, native ready-audio preload, half charge after five seconds, actual clipping dimensions, full charge after ten seconds while another weapon is selected, and exactly one ready cue. Twelve final portable launcher/physics/events/sandbox/ULTRAKILL/lighting checks passed across GL and Vulkan with isolated saves. Native GL preview images were inspected for all weapons and the discharged rail HUD; evidence: docs/evidence/ultrakill-hud-20261017. No image readback parity is claimed for Vulkan.

Published binaries, Lua, JSON, SVG/audio resources and API documentation are in C:/NoContent-Portable/NoContent. Originals are backed up in C:/NoContent-backups/ultrakill-hud-20261017. Restart is required to replace the running mod/API and cached HUD resources.
