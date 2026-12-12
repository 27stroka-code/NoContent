# Slide particle visibility — 1.4.12, 2026-10-17

Grey motes now use camera-local offsets rather than remaining behind in world
space at slide speed. They spawn within the forward view on both sides, with
larger 0.12–0.22 m soft planes, greater opacity and 0.28–0.42 second lifetimes.
updateCamera repositions and aligns these billboards each frame; they advance
toward the camera without crossing the near plane. World dust stays independent.

Slide streaks are now RGB(1,1,0), alpha 0.60. Their colour no longer darkens with
age; opacity stays 60% until expiry. Existing length, angle and dust size remain.

GL/Vulkan native checks passed, including camera-neighbourhood positions and
actual streak alpha/colour. GL capture inspected: grey motes are visible above
the reticle at the sides; streaks appear bright yellow. Evidence:
docs/evidence/slide-visibility-20261017/slide.png.
Portable folder and ZIP updated. Backup:
C:/NoContent-backups/slide-visibility-20261017.
