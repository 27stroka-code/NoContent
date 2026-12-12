# ULTRAKILL camera translation — 2026-10-17

A/D now shift the camera horizontally by 0.20 metres in camera-yaw space.
With W held, the offset rotates forward by 45 degrees: lateral and forward
components are each 0.141421356 m, retaining the same total length. W alone and
opposing lateral keys target the center. S does not add a forward component.

Both components use exponential smoothing with rate 22/second (90% response in
about 0.105 s), including return to center and direction changes. Movement of
the Jolt body, yaw, pitch, viewmodel bob and the existing camera bob are unchanged.
The same translation is added to camera position and target. The effect is
enabled only while ULTRAKILL owns movement and cursor mode is off. Leaving the
mode or restoring a player position clears the displacement.

Implementation: src/doriax/WorldView.cpp and WorldView.h. Installed Doriax and
the original ULTRAKILL remain unchanged.

Native GL/Vulkan checks verify actual camera positions for both lateral and
both diagonal directions, unchanged aim vector and body position, smooth onset,
centering, cursor/base-game gating and matching responses at 30 and 120 fps.
Backups: C:/NoContent-backups/camera-lean-20261017.
