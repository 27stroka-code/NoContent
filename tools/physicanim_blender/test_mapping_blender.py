"""Author and export two Mapping recipes from the existing Blender bench."""
import json
import math
import sys
from pathlib import Path

import bpy


args=sys.argv[sys.argv.index("--")+1:]
output,source=map(Path,args)
bpy.ops.wm.read_factory_settings(use_empty=True)
assert 'FINISHED' in bpy.ops.preferences.addon_install(filepath=str(output.parent/"PhysicAnim-Blender.zip"))
assert 'FINISHED' in bpy.ops.preferences.addon_enable(module="physicanim")
import physicanim
from physicanim import space, space_ui

bpy.ops.wm.open_mainfile(filepath=str(source))
model=bpy.context.scene.physicanim_model
bpy.context.view_layer.objects.active=model
s=model.physicanim_space
s.previewing=False
s.method="MAPPING"
s.dust=0
s.inputs.clear()
s.states.clear()
model.physicanim.channels.clear()
controls=model.physicanim.controls
if controls:
    bpy.data.objects.remove(controls,do_unlink=True)

fields=("speed","contact_feature","live_wall_damage","live_wall_temperature","live_projectile_temperature")
for id in fields:
    space_ui.add_metric(bpy.context,model,id)
rows={id:s.inputs[id] for id in fields}


def input_values(speed=0,feature="face",damage=0,wall=293.15,shot=393.15):
    rows["speed"].scalar=speed
    rows["contact_feature"].category=feature
    rows["live_wall_damage"].scalar=damage
    rows["live_wall_temperature"].scalar=wall
    rows["live_projectile_temperature"].scalar=shot


def points(curve,values,style='LINEAR'):
    curve.keyframe_points.clear()
    for x,y in values:
        key=curve.keyframe_points.insert(x,y)
        key.interpolation=style
        if style=='BEZIER':
            key.handle_left_type=key.handle_right_type='AUTO_CLAMPED'
    curve.update()


def channel(metric,target,values,mix="add",gate=None,style='LINEAR',kind="morph"):
    row=physicanim.add_channel(bpy.context,model)
    row.metric,row.kind,row.target,row.space_mix=metric,kind,target,mix
    if kind=="bone":
        row.axis="Y"
    if gate:
        row.space_gate="contact_feature"
        row.space_category=gate
    points(physicanim.find_curve(model,row),values,style)
    return len(model.physicanim.channels)-1


input_values()
assert 'FINISHED' in bpy.ops.physicanim.space_edit(operation="neutral")
s.input_index=0
input_values(speed=20)
model.data.shape_keys.key_blocks["Face"].value=.16
assert 'FINISHED' in bpy.ops.physicanim.space_edit(operation="capture")
assert len(model.physicanim.channels)==1 and len(s.states)==0,[(c.kind,c.target,c.axis) for c in model.physicanim.channels]
base=model.physicanim.channels[0]
base.space_gate="contact_feature"
base.space_category="face"
channel("speed","Edge",[(0,0),(12,.12),(32,.66)],gate="edge",style='BEZIER')
channel("speed","Corner",[(0,0),(12,.25),(32,.7)],gate="corner",style='BEZIER')
channel("live_wall_temperature","Face",[(293.15,1),(323.15,1.35)],"multiply")
channel("live_projectile_temperature","Face",[(293.15,1.4),(393.15,1)],"multiply")
index=channel("live_wall_damage","Damage",[(0,0),(1,.68)])
bound=model.physicanim.channels[index]
bound.mapping_bound=True
bound.mapping_min,bound.mapping_max=0,.45
channel("live_wall_temperature","Panel",[(293.15,0),(323.15,25)],kind="bone")

def face():
    return model.data.shape_keys.key_blocks["Face"].value


input_values(speed=55)
assert 'FINISHED' in bpy.ops.physicanim.space_edit(operation="preview")
assert math.isclose(face(),.44,abs_tol=1e-5),face()
input_values(speed=70)
assert math.isclose(face(),.56,abs_tol=1e-5),face()
input_values(speed=70,wall=303.15,shot=353.15,damage=.9)
assert math.isclose(face(),.56*(1+.35/3)*1.16,abs_tol=1e-5),face()
assert math.isclose(model.data.shape_keys.key_blocks["Damage"].value,.45,abs_tol=1e-5)
input_values(speed=20,feature="edge")
assert abs(face())<1e-6 and model.data.shape_keys.key_blocks["Edge"].value>.15
input_values(speed=20,feature="corner")
assert abs(face())<1e-6 and model.data.shape_keys.key_blocks["Corner"].value>.3
input_values(speed=20)
assert 'FINISHED' in bpy.ops.physicanim.space_edit(operation="restore")

def export(name,mod_id):
    blend=output/f"{name}.blend"
    glb=output/f"{name}.glb"
    bpy.ops.wm.save_as_mainfile(filepath=str(blend))
    assert 'FINISHED' in bpy.ops.export_scene.physicanim(filepath=str(glb),mod_id=mod_id,include_clip=True)
    recipe=json.loads(glb.with_suffix(".physics.json").read_text(encoding="utf-8"))
    assert recipe["version"]==3 and recipe["clip"] and not recipe["states"]
    return blend


first=export("PhysicAnim-Mapping-A","physicanim_mapping_a")
points(physicanim.find_curve(model,model.physicanim.channels[0]),[(0,0),(20,.08),(45,.33)],'BEZIER')
channel("speed","Damage",[(0,0),(20,.08)],gate="face")
export("PhysicAnim-Mapping-B","physicanim_mapping_b")
bpy.ops.wm.open_mainfile(filepath=str(first))
model=bpy.context.scene.physicanim_model
s=model.physicanim_space
assert s.method=="MAPPING" and len(model.physicanim.channels)==7 and len(s.states)==0
assert 'FINISHED' in bpy.ops.physicanim.space_edit(operation="preview")
assert math.isclose(face(),.16,abs_tol=1e-5),face()
print("PHYSICANIM_MAPPING_PASS Capture Pose, nonlinear curves, two interacting live inputs, boundary, visual limit, reopen and two exports")
