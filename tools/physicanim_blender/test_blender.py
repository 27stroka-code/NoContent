"""Installable add-on smoke and reusable authoring fixture. Run with blender -b --python."""
import json
import math
import sys
from pathlib import Path

import bpy


output = Path(sys.argv[sys.argv.index("--") + 1])
bpy.ops.wm.read_factory_settings(use_empty=True)
assert 'FINISHED' in bpy.ops.preferences.addon_install(filepath=str(output.parent/"PhysicAnim-Blender.zip"))
assert 'FINISHED' in bpy.ops.preferences.addon_enable(module="physicanim")
import physicanim

bpy.ops.mesh.primitive_cube_add(size=.7)
model = bpy.context.object
model.name = "Reaction Panel"
model.shape_key_add(name="Basis")
dent = model.shape_key_add(name="Вмятина")
dent.value = 0
for vertex in dent.data:
    if vertex.co.z > 0:
        vertex.co.z = .05
        vertex.co.x += .20
mat = bpy.data.materials.new("Panel")
mat.diffuse_color = (.25, .65, .82, 1)
mat.use_nodes = True
texture = bpy.data.images.new("Panel colours", width=4, height=4, alpha=False)
texture.pixels = tuple(component for y in range(4) for x in range(4)
                       for component in ((.08, .73, .85, 1) if (x + y) % 2 else (.95, .53, .07, 1)))
texture.pack()
nodes = mat.node_tree.nodes
image = nodes.new("ShaderNodeTexImage")
image.image = texture
image.interpolation = 'Closest'
mat.node_tree.links.new(image.outputs["Color"], nodes.get("Principled BSDF").inputs["Base Color"])
model.data.materials.append(mat)

rig = bpy.data.objects.new("TestRig", bpy.data.armatures.new("TestRig"))
bpy.context.scene.collection.objects.link(rig)
bpy.context.view_layer.objects.active = rig
bpy.ops.object.mode_set(mode='EDIT')
bone = rig.data.edit_bones.new("Panel")
bone.head = (0, 0, -.35)
bone.tail = (0, 0, .35)
bpy.ops.object.mode_set(mode='OBJECT')
skin = model.modifiers.new("Rig", "ARMATURE")
skin.object = rig
model.parent = rig
group = model.vertex_groups.new(name="Panel")
group.add(list(range(len(model.data.vertices))), 1.0, 'REPLACE')

pose_bone = rig.pose.bones["Panel"]
pose_bone.rotation_mode = 'XYZ'
pose_bone.keyframe_insert(data_path="rotation_euler", frame=1)
pose_bone.rotation_euler.x = .25
pose_bone.keyframe_insert(data_path="rotation_euler", frame=16)
bpy.context.scene.frame_set(1)
bpy.context.view_layer.objects.active = model
bpy.context.scene.physicanim_model = model

shape = physicanim.add_channel(bpy.context, model)
shape.metric = "impulse"
shape.target = "Вмятина"
curve = physicanim.find_curve(model, shape)
curve.keyframe_points[-1].co.x = 32
curve.update()
turn = physicanim.add_channel(bpy.context, model)
turn.metric = "force"
turn.kind = 'bone'
turn.target = "Panel"
turn.axis = 'Y'
curve = physicanim.find_curve(model, turn)
curve.keyframe_points[-1].co = (1920, 35)
curve.update()

assert 'FINISHED' in bpy.ops.physicanim.preview()
shape.input_slider = .75
turn.input_value = 960
assert abs(dent.value - .75) < 1e-5
assert abs(pose_bone.rotation_euler.y - math.radians(17.5)) < 1e-5
assert 'FINISHED' in bpy.ops.physicanim.preview(stop=True)
assert abs(dent.value) < 1e-5 and abs(pose_bone.rotation_euler.y) < 1e-5, (
    dent.value, tuple(pose_bone.rotation_euler), list(shape.base), list(turn.base))
blend = output / "PhysicAnim-Bench.blend"
bpy.ops.wm.save_as_mainfile(filepath=str(blend))
bpy.ops.wm.open_mainfile(filepath=str(blend))
model = bpy.context.scene.physicanim_model
assert len(model.physicanim.channels) == 2
assert abs(physicanim.find_curve(model, model.physicanim.channels[0]).evaluate(24)-.75) < 1e-5

assert 'FINISHED' in bpy.ops.export_scene.physicanim(
    filepath=str(output / "PhysicAnim-Bench.glb"), mod_id="physicanim_blender_demo", include_clip=True)
recipe = json.loads((output / "PhysicAnim-Bench.physics.json").read_text())
assert [item["metric"] for item in recipe["curves"]] == ["impulse", "force"]
assert recipe["curves"][1]["target"] == {"kind": "bone", "axis": "z", "name": "Panel"}
assert recipe["curves"][1]["keys"][-1] == [1920, -35]
document = physicanim.schema.glb_document(output / "PhysicAnim-Bench.glb")
assert document["skins"] and document["animations"]
assert document["meshes"][0]["extras"]["targetNames"] == ["Вмятина"]
assert document["images"][0]["mimeType"] == "image/png"
print("PHYSICANIM_BLENDER_PASS two channels, live preview, .blend reopen, skinned/morphed GLB, active clip, JSON, playable mod")

for count in (8, 16):
    settings = model.physicanim
    _, metrics = physicanim.catalog(bpy.context.scene)
    while len(settings.channels) < count:
        assert 'FINISHED' in bpy.ops.physicanim.channel()
    assert len({binding.metric for binding in settings.channels}) == count
    for i, binding in enumerate(settings.channels):
        metric = metrics[binding.metric]
        curve = physicanim.find_curve(model, binding)
        if i % 2:
            binding.kind, binding.target, binding.axis = "bone", "Panel", "Y"
            low, high = 24, 36
        else:
            binding.kind, binding.target = "morph", "Вмятина"
            low, high = .6, .9
        curve.keyframe_points[0].co = (metric["min"], low / (count // 2))
        curve.keyframe_points[1].co = (metric["max"], high / (count // 2))
        if count == 16:
            for step in range(1,11):
                fraction=step/11
                x=metric["min"]+(metric["max"]-metric["min"])*fraction
                y=(low+(high-low)*fraction)/(count//2)
                curve.keyframe_points.insert(x,y).interpolation='LINEAR'
        curve.update()
        binding.input_slider = .5
    assert settings.active_metric == count-1
    assert 'FINISHED' in bpy.ops.physicanim.preview()
    target_morph = model.data.shape_keys.key_blocks["Вмятина"]
    target_bone = model.find_armature().pose.bones["Panel"]
    assert abs(target_morph.value - .75) < 1e-5, target_morph.value
    assert abs(target_bone.rotation_euler.y - math.radians(30)) < 1e-5, target_bone.rotation_euler.y
    # Moving one slider must leave the other contributions intact.
    settings.channels[0].input_slider = 1
    assert abs(target_morph.value - (.75 + .15 / (count // 2))) < 1e-5
    assert abs(target_bone.rotation_euler.y - math.radians(30)) < 1e-5
    assert 'FINISHED' in bpy.ops.physicanim.preview(stop=True)
    assert abs(target_morph.value) < 1e-5 and abs(target_bone.rotation_euler.y) < 1e-5
    blended = output / f"PhysicAnim-{count}-metrics.blend"
    bpy.ops.wm.save_as_mainfile(filepath=str(blended))
    bpy.ops.wm.open_mainfile(filepath=str(blended))
    model = bpy.context.scene.physicanim_model
    assert len(model.physicanim.channels) == count
    exported = output / f"PhysicAnim-{count}-metrics.glb"
    assert 'FINISHED' in bpy.ops.export_scene.physicanim(
        filepath=str(exported), mod_id=f"physicanim_metrics_{count}", include_clip=True)
    recipe = json.loads(exported.with_suffix(".physics.json").read_text(encoding="utf-8"))
    assert recipe["version"] == 1 and len({curve["metric"] for curve in recipe["curves"]}) == count
    assert all(len(curve["keys"]) == (12 if count == 16 else 2) for curve in recipe["curves"])
    print(f"PHYSICANIM_BLENDER_PASS {count} metrics, isolated slider, .blend reopen and v1 export")
