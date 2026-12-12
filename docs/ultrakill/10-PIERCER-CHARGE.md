# Piercer charge and discharge — 1.4.9, 2026-10-17

The mod-owned revolver GLB now includes a charge animation. A parent rig shakes
the weapon and gripping arm in translation on all three axes and small rotations
at 60 samples/sec. Amplitude rises during the first half second. Camera motion is
unchanged. Lua starts this clip on secondary hold, stops it on release/cursor mode,
and resets its state when changing weapons or leaving the mode. Very long holds
restart the shake clip before its 60-second end.

The monitor frame remains static. Its four inner bars are separate child meshes,
allowing animation of their vertical scale. Charging fills the bars over the
existing 1.2-second charge interval. The alternate shot retains the imported
firing motion while draining the monitor top-to-bottom over exactly 2.5 seconds;
the idle pose restores the ready display afterwards. Other clips reset shake
and segment transforms explicitly. Primary timing remains 0.49 seconds; charged
shots retain their 2.5-second lockout, including a secondary hold during cooldown.

Reproducible resource: tools/export_ultrakill_viewmodels.py, revolver export.
Original game and installed engine files are untouched. Backup:
C:/NoContent-backups/piercer-charge-20261017.

Validation: all eight CTest checks pass. The existing timing regression counts
shot clips separately from the new charge/idle clips, retaining animation/sound/
hitscan synchronization checks. Extended native OpenGL and Vulkan ULTRAKILL
checks verify the actual rig changes position, alternate duration is 2.5 seconds,
upper monitor bars are empty halfway through while lower bars remain filled,
shake stops on shot release, recovery returns to idle and cursor mode cancels
charge. Both published executable checks passed with clean error logs and
isolated saves. Ready folder and manifest-based ZIP updated. A running user's
older executable was moved to the backup without stopping its process.
