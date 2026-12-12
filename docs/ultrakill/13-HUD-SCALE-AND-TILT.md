# Status HUD scale and tilt — 2026-10-17

The bottom-left ULTRAKILL status block now has a shared parent with scale
X=1.18/1.2, Y=1/1.2 and rotation -4 degrees in screen coordinates, rising toward
the right. This widens the reduced layout by 1.18 with unchanged height.
Weapon, health, stamina, rail and arm elements retain their relative
layout. Position includes clearance for the rotated top-left corner. Rank panel
at the top right retains its existing layout.

Parent ownership is shared by child HudWidgets and survives hide/cache/reopen.
Rotated fill widgets crop local vertex positions and matching UVs instead of
depending on an axis-aligned screen scissor, preserving full and partial charge
shapes after rotation. Existing generic HUD fill behavior is unchanged outside
this grouped status block. No installed Doriax or original game edits.

Validation: native GL capture inspected for scale, alignment, screen margins,
full health/stamina and the original sprites. Evidence:
docs/evidence/hud-tilt-20261017/hud.png. Native GL and Vulkan ULTRAKILL checks
passed, including charge/fill state and cleanup checks. Ready folder and clean
manifest-based ZIP updated. Backups: C:/NoContent-backups/hud-tilt-20261017.
