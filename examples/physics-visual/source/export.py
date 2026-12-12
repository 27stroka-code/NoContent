"""Blender 5: re-export the open, editable beacon scene without saving changes."""
from pathlib import Path
import bpy

dest = Path(bpy.data.filepath).parent.parent / "signal_pod/models"
dest.mkdir(parents=True, exist_ok=True)
bpy.ops.object.select_all(action="DESELECT")
rig = bpy.data.objects["Beacon"]
rig.select_set(True)
bpy.context.view_layer.objects.active = rig
for child in rig.children_recursive:
    child.select_set(True)
for name in ("beacon", "parked"):
    bpy.ops.export_scene.gltf(
        filepath=str(dest / (name + ".glb")), export_format="GLB",
        use_selection=True, export_yup=True, export_skins=True,
        export_animations=name == "beacon", export_animation_mode="ACTIONS",
        export_force_sampling=True, export_current_frame=False,
        export_image_format="AUTO", export_materials="EXPORT")
