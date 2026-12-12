"""Installed as the Blender add-on package's __init__.py."""
bl_info = {
    'name': 'Export to NoContent',
    'author': 'NoContent',
    'version': (1, 2, 0),
    'blender': (4, 5, 0),
    'location': 'File > Export > NoContent Mod',
    'category': 'Import-Export',
}

import os
from pathlib import Path
import shutil
import subprocess
import tempfile

import bpy
from bpy.props import BoolProperty, EnumProperty, FloatProperty, FloatVectorProperty, StringProperty
from bpy_extras.io_utils import ExportHelper

from .blender_export import export_scene


class NC_ExportPreferences(bpy.types.AddonPreferences):
    bl_idname = __package__

    python_path: StringProperty(
        name='Python executable',
        description='Python 3.11+ with Pillow. SciPy is only needed for convex hulls',
        subtype='FILE_PATH',
    )

    def draw(self, context):
        self.layout.prop(self, 'python_path')


class EXPORT_SCENE_OT_nocontent(bpy.types.Operator, ExportHelper):
    bl_idname = 'export_scene.nocontent_mod'
    bl_label = 'Export to NoContent'
    filename_ext = ''
    filter_glob: StringProperty(default='*', options={'HIDDEN'})
    mod_id: StringProperty(name='Mod ID', default='blender_map')
    export_mode: EnumProperty(name='Export as', default='INSERT', items=[
        ('INSERT','Insert into a map','Toggle the scene from Q Workspace'),
        ('MAP','Selectable map','Create a separate world preset'),
        ('MODELS','Models','Export prefabs for Lua'),
    ])
    selected_only: BoolProperty(
        name='Selected objects only',
        description='Export the selected meshes, collider helpers and lights',
        default=False,
    )
    light_scale: FloatProperty(
        name='Light intensity scale', default=.05, min=.000001, max=10, precision=3,
        description='Scale imported light intensity without editing the Blender scene',
    )
    scene_offset: FloatVectorProperty(name='Game offset (m)', size=3,
                                      description='Translation XYZ in the Y-up game coordinates')
    use_global_lighting: BoolProperty(name='Include Sun and World lighting', default=False)
    python_path: StringProperty(name='Python 3.11+ executable', default='',
                               description='Needs Pillow and, for convex hulls, SciPy', subtype='FILE_PATH')

    def draw(self, context):
        self.layout.prop(self,'mod_id')
        self.layout.prop(self,'export_mode')
        if self.export_mode != 'MAP':
            self.layout.prop(self,'selected_only')
        if self.export_mode != 'MODELS':
            self.layout.prop(self,'light_scale')
        if self.export_mode=='INSERT':
            self.layout.prop(self,'scene_offset')
            self.layout.prop(self,'use_global_lighting')
        self.layout.prop(self,'python_path')

    def execute(self, context):
        path = Path(bpy.path.abspath(self.filepath))
        if path.name != self.mod_id:
            self.report({'ERROR'}, 'Enter an output folder whose name matches Mod ID')
            return {'CANCELLED'}
        preferences = context.preferences.addons.get(__package__)
        preferred = preferences.preferences.python_path if preferences else ''
        chosen = self.python_path or preferred or os.environ.get('NOCONTENT_PYTHON')
        python = bpy.path.abspath(chosen) if chosen else shutil.which('python')
        if not python:
            self.report({'ERROR'}, 'Choose a system Python 3.11+ with Pillow installed')
            return {'CANCELLED'}
        try:
            with tempfile.TemporaryDirectory(prefix='nc-blender-export-') as temp:
                asset = Path(temp)/'scene.glb'
                root = Path(bpy.data.filepath).resolve().parent if bpy.data.filepath else None
                info = export_scene(asset, root, selected_only=self.selected_only and self.export_mode != 'MAP')
                cli = Path(__file__).with_name('nc_import.py')
                command = [python,str(cli),str(asset),'--id',self.mod_id,'--output',str(path),
                           '--name',context.scene.name,'--metres-per-unit',str(info['metres_per_unit']),
                           '--light-scale',str(self.light_scale)]
                if self.export_mode == 'MAP':
                    command.append('--map')
                elif self.export_mode == 'INSERT':
                    command.extend(['--scene','--at',*map(str,self.scene_offset)])
                    if self.use_global_lighting:
                        command.append('--global-lighting')
                result = subprocess.run(command,capture_output=True,encoding='utf-8',errors='replace',timeout=240)
                if result.returncode:
                    raise ValueError(result.stderr.strip()[-1500:] or result.stdout.strip()[-1500:])
                for warning in info['warnings']:
                    self.report({'WARNING'},warning)
                for line in result.stdout.splitlines():
                    if 'warning:' in line:
                        self.report({'WARNING'},line)
        except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as error:
            self.report({'ERROR'},str(error))
            return {'CANCELLED'}
        self.report({'INFO'},f'NoContent mod exported to {path}')
        return {'FINISHED'}


def menu(self, context):
    self.layout.operator(EXPORT_SCENE_OT_nocontent.bl_idname, text='NoContent Mod')


def register():
    bpy.utils.register_class(NC_ExportPreferences)
    bpy.utils.register_class(EXPORT_SCENE_OT_nocontent)
    bpy.types.TOPBAR_MT_file_export.append(menu)


def unregister():
    bpy.types.TOPBAR_MT_file_export.remove(menu)
    bpy.utils.unregister_class(EXPORT_SCENE_OT_nocontent)
    bpy.utils.unregister_class(NC_ExportPreferences)
