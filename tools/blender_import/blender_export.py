"""Blender worker. Run by Blender itself or import from the Blender add-on."""
import json
from pathlib import Path
import sys

import bpy


def constant_world(scene):
    world = scene.world
    if not world or not world.use_nodes or not world.node_tree:
        return None
    for output in world.node_tree.nodes:
        if output.type != 'OUTPUT_WORLD' or not output.is_active_output:
            continue
        surface = output.inputs['Surface']
        if not surface.is_linked:
            return [0,0,0]
        background = surface.links[0].from_node
        if background.type != 'BACKGROUND' or any(background.inputs[k].is_linked for k in ('Color','Strength')):
            return None
        return [float(channel*background.inputs['Strength'].default_value)
                for channel in background.inputs['Color'].default_value[:3]]
    return None


def export_scene(path, source_root=None, *, selected_only=False):
    scene = bpy.context.scene
    objects = list(bpy.context.selected_objects if selected_only else scene.objects)
    if selected_only and not any(obj.type == 'MESH' for obj in objects):
        raise ValueError('Select at least one visible mesh before using Selected objects only')
    notes = []
    dependencies = set()
    if bpy.data.libraries:
        raise ValueError("Pack or make linked libraries local before exporting a portable map")
    for image in bpy.data.images:
        if image.users == 0 or image.source in {'GENERATED', 'VIEWER'} or image.packed_file:
            continue
        if image.source != 'FILE':
            raise ValueError(f"{image.name}: bake sequences, movies and UDIMs to ordinary PNG images")
        if source_root is None and image.filepath.startswith('//'):
            raise ValueError(f"{image.name}: save the Blender project or pack the texture")
        src = Path(bpy.path.abspath(image.filepath)).resolve()
        if source_root and not src.is_relative_to(source_root):
            raise ValueError(f"{image.name}: texture is outside the source folder. Pack it into the .blend")
        if not src.is_file():
            raise ValueError(f"{image.name}: missing texture {image.filepath}")
        dependencies.add(str(src))

    simple_nodes = {'BSDF_PRINCIPLED', 'OUTPUT_MATERIAL', 'TEX_IMAGE', 'NORMAL_MAP',
                    'UVMAP', 'TEX_COORD', 'SEPRGB', 'SEPARATE_COLOR', 'RGB', 'VALUE',
                    'EMISSION', 'VERTEX_COLOR'}
    for material in bpy.data.materials:
        if material.users and material.use_nodes and material.node_tree:
            other = sorted({node.type for node in material.node_tree.nodes
                            if node.type not in simple_nodes and node.type != 'REROUTE'})
            if other:
                notes.append(f"{material.name}: unsupported Blender nodes ({', '.join(other)}). "
                             "glTF exports supported inputs and constants. Bake procedural materials for fidelity.")
    for obj in objects:
        if obj.type=='LIGHT' and obj.data.type not in {'POINT','SPOT','SUN'}:
            notes.append(f'{obj.name}: area light is not part of glTF punctual lights; bake it or place a point light')

    lights = [obj for obj in objects if obj.type=='LIGHT']
    previous = []
    marker = None
    try:
        world = constant_world(scene)
        if world is not None:
            marker = bpy.data.objects.new('NoContent World Lighting', None)
            scene.collection.objects.link(marker)
            marker['nc_world_light_rgb'] = world
            if selected_only:
                marker.select_set(True)
        elif scene.world:
            notes.append('Blender World uses a shader graph. Its ambient layer requires baking or manual setup.')
        for obj in lights:
            light = obj.data
            previous.append((obj,obj.get('nc_light_shadows'),tuple(light.color),getattr(light,'use_temperature',None)))
            obj['nc_light_shadows'] = bool(light.use_shadow)
            if getattr(light,'use_temperature',False):
                # Blender 5.0's glTF exporter cannot multiply a scalar by this RGB value.
                light.color = [channel*tint for channel,tint in zip(light.color,light.temperature_color)]
                light.use_temperature = False
        result = bpy.ops.export_scene.gltf(filepath=str(path), export_format='GLB', export_yup=True,
                                           use_selection=selected_only,
                                           export_apply=True, export_extras=True, export_lights=True,
                                           export_cameras=False, export_animations=False, export_skins=False,
                                           export_morph=False, export_tangents=True)
    finally:
        if marker is not None:
            bpy.data.objects.remove(marker,do_unlink=True)
        for obj, shadow, color, use_temperature in reversed(previous):
            obj.data.color = color
            if use_temperature is not None:
                obj.data.use_temperature = use_temperature
            if shadow is None:
                del obj['nc_light_shadows']
            else:
                obj['nc_light_shadows'] = shadow
    if 'FINISHED' not in result:
        raise ValueError("Blender glTF exporter cancelled")
    settings=bpy.context.scene.unit_settings
    return {'dependencies': sorted(dependencies), 'warnings': notes,
            'metres_per_unit': settings.scale_length if settings.system!='NONE' else 1.0}


def main():
    source, target, metadata = map(Path, sys.argv[sys.argv.index('--')+1:])
    if source.suffix.lower() == '.obj':
        bpy.ops.wm.read_factory_settings(use_empty=True)
        if 'FINISHED' not in bpy.ops.wm.obj_import(filepath=str(source)):
            raise ValueError(f"{source.name}: OBJ import cancelled")
    info = export_scene(target, source.parent)
    sys.path.insert(0,str(Path(__file__).resolve().parent))
    from measure import peak_mib
    info['blender_peak_mib'] = peak_mib()
    metadata.write_text(json.dumps(info, ensure_ascii=False), encoding='utf-8')


if __name__ == '__main__':
    main()
