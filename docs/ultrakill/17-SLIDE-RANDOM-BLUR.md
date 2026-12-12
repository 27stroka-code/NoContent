# Varied line opacity, blur and density — 1.4.14, 2026-10-17

Yellow and grey streaks each sample a floating-point opacity uniformly from
0.05 to 0.60 once at spawn, retaining that individual value for their lifetime.
Their existing colours are preserved. About 60% receive a soft-alpha line mask;
the rest remain sharp. Blur variants are 10%, 15%, 20% and 25%, generated as
Gaussian masks by tools/build_slide_line_masks.py. Only particle edges are
blurred; scene and HUD remain sharp. Soft variants use camera-facing planes
aligned to the streak axis, while sharp variants retain their thin box mesh.

Grey emissions increase from two to four per burst, alternating evenly between
left and right. The slide-only per-owner particle cap increases from 96 to 128
to accommodate the denser field without suppressing yellow streaks and dust.
The global cap remains 256; other effects retain their 96-owner cap. Black dust
retains its previous size, opacity and world-space behaviour.

Native GL/Vulkan checks pass for sampled opacity bounds and actual rendered
alpha values, blur range, colours, real alpha blending, emission, expiry and
mode cleanup. Eight CTest checks passed. GL preview inspected for a mix of
sharp and blurred lines with varied opacity and increased grey density:
docs/evidence/slide-random-blur-20261017/slide.png.

Ready folder and ZIP include all four blur textures. Backups:
C:/NoContent-backups/slide-random-blur-20261017.
