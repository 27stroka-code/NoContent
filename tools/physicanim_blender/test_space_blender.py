"""Functional test against installed Blender and the reusable concrete bench project."""
import json
import math
import sys
from pathlib import Path

import bpy


output=Path(sys.argv[sys.argv.index("--")+1])
bpy.ops.wm.read_factory_settings(use_empty=True)
assert 'FINISHED' in bpy.ops.preferences.addon_install(filepath=str(output.parent/"PhysicAnim-Blender.zip"))
assert 'FINISHED' in bpy.ops.preferences.addon_enable(module="physicanim")
import physicanim
from physicanim import space, space_ui

bpy.ops.mesh.primitive_cube_add(size=.54)
model=bpy.context.object
model.name="Wall response"
bpy.context.scene.physicanim_model=model
material=bpy.data.materials.new("Concrete art")
material.diffuse_color=(.65,.43,.23,1)
model.data.materials.append(material)
model.shape_key_add(name="Basis")
for i,name in enumerate(("Face","Edge","Corner","Damage")):
    key=model.shape_key_add(name=name)
    key.value=0
    for v in key.data:
        if i==0:
            v.co.z*=.30
            v.co.x*=1.32
        elif i==1:
            v.co.x*=.46
            v.co.z*=1.6
            v.co.y+=.36*v.co.z
        elif i==2 and v.co.x>0:
            v.co.x*=.7
            v.co.z*=1.5
            v.co.y-=.20
        elif i==3:
            v.co.x+=.30*v.co.z-.15
            v.co.z*=.50 if v.co.x>0 else 1.26
            v.co.y+=.35*v.co.z

rig=bpy.data.objects.new("Clip rig",bpy.data.armatures.new("Clip rig"))
bpy.context.scene.collection.objects.link(rig)
bpy.context.view_layer.objects.active=rig
bpy.ops.object.mode_set(mode="EDIT")
bone=rig.data.edit_bones.new("Panel")
bone.head=(0,0,-.27)
bone.tail=(0,0,.27)
bpy.ops.object.mode_set(mode="OBJECT")
model.parent=rig
skin=model.modifiers.new("Rig","ARMATURE")
skin.object=rig
model.vertex_groups.new(name="Panel").add(list(range(8)),1,"REPLACE")
panel=rig.pose.bones["Panel"]
panel.rotation_mode='XYZ'
panel.keyframe_insert(data_path="rotation_euler",frame=1)
panel.rotation_euler.x=.25
panel.keyframe_insert(data_path="rotation_euler",frame=13)
panel.rotation_euler.x=0
panel.keyframe_insert(data_path="rotation_euler",frame=25)
bpy.context.scene.frame_set(1)
bpy.context.view_layer.objects.active=model
s=model.physicanim_space
s.enabled=True
s.method="POSE"
s.event="impact"

# Install a descriptor-only provider in a temporary mod library. Registration is data-driven.
provider=output/"catalog-fixture"/"qa_provider"
provider.mkdir(parents=True,exist_ok=True)
(provider/"manifest.json").write_text('{"id":"qa_provider"}',encoding="utf-8")
(provider/"physics-metrics.json").write_text(json.dumps({
    "version":1,"events":[{"id":"impact","label":"Contact","mode":"event"}],
    "metrics":[{"id":"qa_provider:contact_count","field":"contact_points","type":"scalar",
                "label":"QA contacts","unit":"points","min":0,"max":8,"events":["impact"]}],
}),encoding="utf-8")
scene=bpy.context.scene
scene.physicanim_mod_catalog=str(provider.parent)
assert "qa_provider:contact_count" in space_ui.catalog(scene)[1]
scene.physicanim_mod_catalog=""

assert 'FINISHED' in bpy.ops.physicanim.space_edit(operation="neutral")
fields=("body_size","body_mass","wall_thickness","incoming_velocity","body_up",
        "contact_feature","contact_area","wall_damage","speed")
for id in fields:
    space_ui.add_metric(bpy.context,model,id)
rows={id:s.inputs[id] for id in fields}


def set_case(size,speed,feature,area,damage,velocity_x=0,mass=None):
    rows["body_size"].vector=(size,)*3
    rows["body_mass"].scalar=2400*size**3 if mass is None else mass
    rows["wall_thickness"].scalar=.3
    rows["incoming_velocity"].vector=(velocity_x,0,-speed)
    rows["body_up"].vector=(0,1,0) if feature!="corner" else (0,.90,.44)
    rows["contact_feature"].category=feature
    rows["contact_area"].scalar=area
    rows["wall_damage"].scalar=damage
    rows["speed"].scalar=speed


def capture(case, shape, euler, envelope, dust):
    assert 'FINISHED' in bpy.ops.physicanim.space_edit(operation="restore")
    set_case(*case)
    for name,value in shape.items():
        model.data.shape_keys.key_blocks[name].value=value
    panel.rotation_euler.y=math.radians(euler)
    s.envelope=envelope
    s.dust=dust
    assert 'FINISHED' in bpy.ops.physicanim.space_edit(operation="capture")


capture((.52,12,"face",.25,0),{"Face":.85},6,(.02,.04,.45,1.3),.65)
capture((.61,20,"face",.37,.35,.6),{"Face":.65,"Edge":.5},-10,(.04,.04,.65,.8),.85)
capture((.62,18,"edge",0,.1,1.35),{"Edge":.87},27,(.025,.10,.55,2),.5)
capture((.72,28,"corner",0,.3,-1.6),{"Corner":.88},-31,(.012,.025,.32,1.6),.83)
capture((.61,55,"face",.372,1,0,2100),{"Damage":.92,"Face":.1},18,(.015,.15,.6,1),.85)
assert 'FINISHED' in bpy.ops.physicanim.space_edit(operation="load_state")
assert abs(model.data.shape_keys.key_blocks["Damage"].value-.92)<1e-6
assert abs(rows["body_mass"].scalar-2100)<1e-6
assert 'FINISHED' in bpy.ops.physicanim.space_edit(operation="restore")

curve=physicanim.add_channel(bpy.context,model)
curve.metric="speed"
curve.kind="morph"
curve.target="Corner"
curve.space_mix="multiply"
curve.space_gate="contact_feature"
curve.space_category="corner"
fcurve=physicanim.find_curve(model,curve)
fcurve.keyframe_points[0].co=(0,.7)
fcurve.keyframe_points[1].co=(40,1.1)
fcurve.update()

set_case(.565,16,"face",.31,.175,.3)
s.seconds=.10
assert 'FINISHED' in bpy.ops.physicanim.space_edit(operation="preview")
weights=model.data.shape_keys.key_blocks
assert .68<weights["Face"].value<.82 and .12<weights["Edge"].value<.4
assert weights["Corner"].value==0
coverage=json.loads(s.coverage)
assert not coverage["exact"] and not coverage["clipped"] and len(coverage["weights"])==3
assert abs(sum(w for _,w in coverage["weights"])-1)<1e-6
set_case(.61,100,"face",.372,1,0,2100)
assert abs(weights["Damage"].value-.92)<1e-5
coverage=json.loads(s.coverage)
assert coverage["exact"] and coverage["weights"]==[[4,1]]
clipped={item[0]:item[2] for item in coverage["clipped"]}
assert clipped["incoming_velocity"]==[0,0,-55] and clipped["speed"]==55
s_before=weights["Damage"].value
set_case(.61,55,"face",.372,1,0,2100)
assert abs(weights["Damage"].value-s_before)<1e-5
s.seconds=2
assert abs(weights["Damage"].value)<1e-6 and abs(weights["Edge"].value)<1e-6
assert 'FINISHED' in bpy.ops.physicanim.space_edit(operation="restore")
blend=output/"PhysicAnim-Pose-Space.blend"
bpy.ops.wm.save_as_mainfile(filepath=str(blend))
bpy.ops.wm.open_mainfile(filepath=str(blend))
model=bpy.context.scene.physicanim_model
assert len(model.physicanim_space.states)==5 and len(model.physicanim_space.inputs)==len(fields)
glb=output/"PhysicAnim-Pose-Space.glb"
assert 'FINISHED' in bpy.ops.export_scene.physicanim(filepath=str(glb),mod_id="physicanim_pose_space",include_clip=True)
recipe=json.loads(glb.with_suffix(".physics.json").read_text(encoding="utf-8"))
assert recipe["version"]==2 and recipe["domain"]=="clamp" and recipe["clip"] and len(recipe["states"])==5
print("PHYSICANIM_SPACE_PASS 5 poses, boundary clamping, preview weights, timing, .blend reopen, clip and runtime ZIP")
