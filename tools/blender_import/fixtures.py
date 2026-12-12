"""Author a small portable .blend fixture in Blender background mode."""
from pathlib import Path
import math
import sys

import bpy


def material(name, rgb, roughness, metallic=0.):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    shader = m.node_tree.nodes.get("Principled BSDF")
    shader.inputs['Base Color'].default_value = (*rgb,1)
    shader.inputs['Roughness'].default_value = roughness
    shader.inputs['Metallic'].default_value = metallic
    return m


def box(name, at, size, mat, mode=None):
    bpy.ops.mesh.primitive_cube_add(size=1, location=at)
    obj = bpy.context.object
    obj.name = name
    obj.dimensions = size
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    obj.data.materials.append(mat)
    if mode:
        obj['nc_collision'] = mode
    return obj


def main(directory, revised=False):
    directory.mkdir(parents=True, exist_ok=True)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.scene.unit_settings.system = 'METRIC'
    concrete = material('Concrete',(.38,.40,.42),.84)
    dark = material('Painted graphite',(.12,.16,.19),.52)
    orange = material('Ochre powder coat',(.75,.26,.056),.32,.12)
    mint = material('Sea green enamel',(.12,.42,.34),.26,.30)
    box('Floor',(0,0,-.12),(8,8,.24),concrete, 'mesh')
    box('North wall',(0,4,1.75),(8,.2,3.5),concrete)
    box('East wall',(4,0,1.75),(.2,8,3.5),concrete)
    box('West wall',(-4,0,1.75),(.2,8,3.5),dark)
    box('South wall',(0,-4,1.75),(8,.2,3.5),concrete)
    box('Ceiling',(0,0,3.6),(8,8,.2),dark)
    parent = bpy.data.objects.new('Display stand',None)
    bpy.context.collection.objects.link(parent)
    parent.location=(2.25,.75,0)
    parent.rotation_euler.z=math.radians(22)
    parent.scale=(1,1.2,1)
    ramp = box('Ramp',(0,0,.29),(1.65,1.10,.14),mint,'mesh')
    ramp.parent=parent
    ramp.rotation_euler.y=math.radians(16)
    panel = box('Mirror scale sign',(-2.3,3.79,1.66),(1.7,.12,.92),mint,'none')
    panel.scale.x=-1
    duplicate = panel.copy()
    duplicate.name='Second sign'
    duplicate.location.x += 3.6
    bpy.context.collection.objects.link(duplicate)
    crate = box('Weighted crate',(0,0,1.65),(.72 if revised else .68,.68,.68),orange)
    crate['nc_body_type']='dynamic'
    crate['nc_mass']=12.5
    crate['nc_friction']=.75
    crate['nc_restitution']=.08
    crate['nc_collision']='convex'
    crate.data.materials.append(dark)
    crate.data.polygons[0].material_index=1
    pill = box('Capsule body',(2.6,-.8,1.05),(.42,.42,.95),mint,'capsule')
    pill['nc_body_type']='dynamic'
    pill['nc_mass']=8.0
    image=bpy.data.images.new('Packed tile',8,8)
    image.pixels=[x for y in range(8) for i in range(8)
                  for x in ((.85,.66,.28,1) if (y//2+i//2)%2 else (.96,.91,.66,1))]
    image.pack()
    tex=orange.node_tree.nodes.new('ShaderNodeTexImage')
    tex.image=image
    orange.node_tree.links.new(tex.outputs['Color'],orange.node_tree.nodes.get('Principled BSDF').inputs['Base Color'])
    light_data=bpy.data.lights.new('Warm light','POINT')
    light_data.energy=20
    light_data.color=(1,.83,.65)
    light=bpy.data.objects.new('Warm light',light_data)
    bpy.context.collection.objects.link(light)
    light.location=(-1,-.35,3.03)
    spot_data=bpy.data.lights.new('Showcase spot','SPOT')
    spot_data.energy=9
    spot=bpy.data.objects.new('Showcase spot',spot_data)
    bpy.context.collection.objects.link(spot)
    spot.location=(1.4,1.4,3.0)
    spot.rotation_euler.x=math.radians(12)
    sun_data=bpy.data.lights.new('Fill direction','SUN')
    sun_data.energy=.055
    sun=bpy.data.objects.new('Fill direction',sun_data)
    bpy.context.collection.objects.link(sun)
    sun.rotation_euler=(math.radians(35),math.radians(-18),0)
    spawn=bpy.data.objects.new('NC_Spawn',None)
    spawn.location=(0,-3.0,.06)
    spawn['nc_spawn']=True
    bpy.context.collection.objects.link(spawn)
    bpy.ops.wm.save_as_mainfile(filepath=str(directory/'studio.blend'))


if __name__=='__main__':
    args = sys.argv[sys.argv.index('--')+1:]
    main(Path(args[0]),'--revise' in args)
