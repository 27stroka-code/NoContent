"""Install the add-on in Blender and run the same pipeline its button uses."""
import json
import sys
import time
from pathlib import Path

import bpy


args=list(map(Path,sys.argv[sys.argv.index("--")+1:]))
out,install=args[:2]
bpy.ops.wm.read_factory_settings(use_empty=True)
assert {'FINISHED'}==bpy.ops.preferences.addon_install(filepath=str(out/"Physical-Lab-Blender.zip"))
assert {'FINISHED'}==bpy.ops.preferences.addon_enable(module="physical_lab")
from physical_lab import bench, ui

s=bpy.context.scene.physical_lab
s.install=str(install)
assert {'FINISHED'}==bpy.ops.physical_lab.edit(operation="preset")
assert s.projectile and s.panel
scenario=ui.collect_settings(bpy.context,"single")
assert abs(scenario["wall"]["size"][2]-.30)<1e-6
assert scenario["shot"]["velocity"]==[0,0,-55]
run=bench.Run(install,"gl",scenario,out/"blender-run",
              prepare=lambda dest: ui.export_reference(bpy.context,dest/"scene.glb"))
try:
    while True:
        _,data=run.poll()
        if data:
            break
        time.sleep(.08)
finally:
    run.cancel()
assert (run.output/"scene.glb").read_bytes()[:4]==b"glTF"
assert data["trials"][0]["outcome"]=="opening"
ui.save_report(s,run,data)
ui.draw_path(bpy.context,data["trials"][0])
assert bpy.data.objects[bpy.context.scene["physical_lab_path"]].type=="CURVE"
s.group="rigid"
s.candidate="linear_damping"
assert {'FINISHED'}==bpy.ops.physical_lab.edit(operation="add")
assert len(s.options)==1 and s.options[0].key=="linear_damping"
s.install=""
s.export_path=""
save=out/"Physical-Lab-Concrete.blend"
bpy.ops.wm.save_as_mainfile(filepath=str(save))
bpy.ops.wm.open_mainfile(filepath=str(save))
s=bpy.context.scene.physical_lab
assert s.projectile and s.panel and s.report and json.loads(s.report.as_string())["trials"]
assert s.options[0].key=="linear_damping"
if len(args)==3:
    assert {'FINISHED'}==bpy.ops.preferences.addon_install(filepath=str(args[2]))
    assert {'FINISHED'}==bpy.ops.preferences.addon_enable(module="physicanim")
    import physicanim
    from physicanim import space_ui

    scene=bpy.context.scene
    model=s.projectile
    scene.physicanim_model=model
    model.shape_key_add(name="Basis")
    morph=model.shape_key_add(name="Physical reaction")
    morph.data[0].co.z+=.08
    mapping=model.physicanim_space
    mapping.enabled=True
    mapping.method="MAPPING"
    mapping.event="impact"
    space_ui.add_metric(bpy.context,model,"speed")
    assert {'FINISHED'}==bpy.ops.physicanim.space_edit(operation="neutral")
    mapping.inputs[0].scalar=55
    morph.value=.2
    assert {'FINISHED'}==bpy.ops.physicanim.space_edit(operation="capture")
    sampled=ui.trial(s)
    ui.feed_mapping(bpy.context,sampled)
    assert abs(mapping.inputs[0].scalar-sampled["impact"]["values"]["normal_speed"])<1e-4
    assert {'FINISHED'}==bpy.ops.physicanim.space_edit(operation="preview")
    first=morph.value
    assert abs(first-.2)<1e-4
    assert {'FINISHED'}==bpy.ops.physicanim.space_edit(operation="restore")
    model.data.shape_keys.key_blocks["Physical reaction"].value=.4
    assert {'FINISHED'}==bpy.ops.physicanim.space_edit(operation="capture")
    ui.feed_mapping(bpy.context,sampled)
    assert {'FINISHED'}==bpy.ops.physicanim.space_edit(operation="preview")
    morph=model.data.shape_keys.key_blocks["Physical reaction"]
    if abs(morph.value-.4)>=1e-4 or abs(first-morph.value)<=.19:
        recipe,_=space_ui.make_recipe(bpy.context,model,"debug")
        raise AssertionError((morph.value,first,mapping.inputs[0].scalar,recipe))
    assert ui.trial(s)==sampled
    print(f"PHYSICANIM_MAPPING real Physical Lab sample -> {first:.3f} / {morph.value:.3f}")
print("PHYSICAL_LAB_BLENDER_PASS GLB + JSON + real NoContent result + trajectory + catalog + .blend reload")
