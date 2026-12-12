# Grip arm visibility — 1.4.18, 2026-10-17

Removed the borrowed RightArmGrip mesh from shotgun and railgun exports.
Those weapons retain their original gun meshes, textures, skeletons and clips.
The revolver GLB was not regenerated: its RightArm, charge shake and animated
monitor are preserved. Explicit left-hand punch remains an independent action.

tools/export_ultrakill_viewmodels.py no longer appends the revolver grip arm to
other weapons, so subsequent exports retain this correction.

Verified GLB mesh lists: shotgun only Shotgun_New; railgun its six original gun
meshes; revolver retains RightArm. Native GL/Vulkan ULTRAKILL checks passed.
GL shotgun capture inspected without a gripping arm:
docs/evidence/weapon-arms-20261017/shotgun.png.
Ready models and ZIP updated. Backup:
C:/NoContent-backups/weapon-arms-20261017.
