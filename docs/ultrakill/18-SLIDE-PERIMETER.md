# Denser randomized perimeter — 1.4.16, 2026-10-17

Both yellow and grey slide lines now form a camera-local perimeter rather than
restricting yellow to the floor or grey to two sides. Azimuth is sampled around
the full circle. Radius is now sampled continuously at 42–97% of an ellipse
derived from camera FOV/aspect, giving noticeably different distances to center.
The line center is shifted outward by half its length so even the long yellow
streaks do not reach into the clear central region. Lines travel outward as they
age. This supersedes the older world-space yellow placement; colours, individual
5–60% opacity, blur variants and lengths are preserved.

Per-burst counts increase to 6–7 grey lines, 4–5 yellow per yellow emitter and
3–4 dust puffs. Emission intervals vary randomly from 22–40 ms. Dust receives
random circular offsets around its trailing floor emitter and keeps backwards
world-space motion. Its base opacity drops from .45 to .28 to preserve sight.
Slide-only owner cap is 192; global cap remains 256 and other effects retain 96.

Native GL/Vulkan checks passed, including the updated normalized spawn-ring bounds, colours,
opacity, blur, expiry and cleanup. Eight CTest checks passed. Native GL capture
inspected for full perimeter coverage and clear center:
docs/evidence/slide-perimeter-20261017/slide.png.
Ready folder and ZIP updated. Backup:
C:/NoContent-backups/slide-perimeter-20261017.
