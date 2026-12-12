# Ordered dash jump and airborne momentum — 1.4.19, 2026-10-17

Shift starts the existing 0.2-second dash. A subsequent fresh Space press while
that ground dash is still active turns it into a long jump: normal jump height
and gravity, horizontal dash launch speed 29.7 m/s, existing additional one-bar
dash-jump cost. A tapped Shift followed by Space also works. Simultaneous keys
and Space-before-Shift do not arm this ground move; it is not an extra air jump.

The old airborne lerp towards walking speed immediately erased most of this
boost while W was held. A dash-jump momentum state now bypasses that lerp.
Tangential air steering gently bends actual horizontal velocity while preserving
its magnitude. Releasing movement does not remove momentum. Actual physics
collisions/damping still apply. Landing restores ordinary ground acceleration;
a fresh dash, wall jump, slam, cursor mode or mode exit clears this state.
Cancelled/ordinary jumps terminate any remaining dash timer so a later dash
update cannot overwrite their upward velocity with zero.

All eight CTest suites passed. Timing fixture checks ordered/tapped/combined/
reversed inputs, sustained airborne speed with W and with no input, steering,
landing and absence of a new air jump. Published GL/Vulkan native checks launch
the actual Jolt capsule and assert upward speed and >28 m/s airborne horizontal
speed with movement held and released. No installed engine/original game edits.

Ready folder and ZIP updated. Backups:
C:/NoContent-backups/dash-jump-20261017.
