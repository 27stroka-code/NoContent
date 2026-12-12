# White Piercer beam and impact burst — 1.4.17, 2026-10-17

Primary and charged revolver traces now use white RGB(1,1,1). Other weapons
retain their beam colours. Revolver hits emit a dedicated revolver_hit effect,
including walls and props. Hit position is offset 0.025 m along the ray normal
to keep the flash visible outside the surface.

Each impact emits 16–20 unlit pixel cubes with independently sampled sizes
0.012–0.052 m and short scattered trajectories toward the visible hemisphere.
The compact cyan flash uses a 0.20 m soft billboard and 0.035 m pale-cyan core,
both fading and expiring in 50 ms. It is a visible impact sprite, not a muzzle
light or a new global illumination source. Original muzzle-light removal holds.

Effect validation allows the new bounded type. Owner cap for revolver impacts
is 224, leaving headroom above the 192 slide cap; global cap remains 256. Other
effects keep their limits. Native GL/Vulkan checks verify the white beam,
actual pixel-size variation, burst density, flash lifetime and availability
amid dense slide particles. Eight CTest checks passed. GL shot preview inspected:
docs/evidence/revolver-impact-20261017/shot.png.

Ready folder and clean ZIP updated. Backups:
C:/NoContent-backups/revolver-impact-20261017.
