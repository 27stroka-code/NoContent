# Slide line colours and placement — 1.4.13, 2026-10-17

Yellow world streaks use sRGB #fffd72 (1,253/255,114/255), with constant 0.30
opacity. Particle material alphaMode is explicitly BLEND, with transparent
rendering enabled. Native checks assert actual material mode and colour/alpha.

Grey camera-local particles are now thin radial line meshes rather than soft
planes. Colour is #b2b2b2, alpha starts at 0.65 and fades with lifetime. Their
horizontal offset is 0.8–1.0 times spawn depth, moving the effect to the screen
edges. They retain camera-local placement, advancing outward as depth decreases.
Black world dust retains its soft texture, size and backwards velocity.

GL/Vulkan native ULTRAKILL checks passed. GL capture visually inspected for
peripheral grey lines, muted yellow and transparency:
docs/evidence/slide-muted-lines-20261017/slide.png.
Ready folder and clean ZIP updated. Backup:
C:/NoContent-backups/slide-muted-lines-20261017.
