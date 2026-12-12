# Materials Lib sample

Enable this independent mod in a test session. Six cubes demonstrate concrete,
painted wood with mod-owned textures, steel, alpha-blended glass, rubber and an
emissive panel. Density changes their actual Jolt mass. There are no new controls.

The sample registers its own `materials_lib_v0:painted_wood` through Lua; the
other definitions come from the core registry. Existing saves retain material
IDs and instance overrides. Full contract: `docs/MATERIALS_LIB.md`.

Glass uses blending, not refraction. Breakability metadata alone does not break
objects. Emissive surfaces enter existing GI; they do not create punctual lamps.
