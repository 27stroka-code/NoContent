bl_info = {
    "name": "PhysicAnim for NoContent",
    "author": "NoContent",
    "version": (0, 4, 0),
    "blender": (5, 0, 0),
    "location": "3D View > Sidebar > PhysicAnim",
    "category": "Animation",
}

import json
import math
import os
from pathlib import Path
from tempfile import TemporaryDirectory
from zlib import crc32

import bpy
from bpy.app.handlers import persistent
from bpy.props import BoolProperty, CollectionProperty, EnumProperty, FloatProperty, FloatVectorProperty, IntProperty, PointerProperty, StringProperty
from bpy_extras.anim_utils import action_ensure_channelbag_for_slot, animdata_get_channelbag_for_assigned_slot
from bpy_extras.io_utils import ExportHelper
from mathutils import Euler, Quaternion, Vector

from . import format as schema
from . import space, space_ui
from .pack import pack_demo


_catalog = {}
_choices = {}


def catalog(scene):
    source = scene.physicanim_catalog
    path = Path(bpy.path.abspath(source)) if source else schema.ROOT / "metrics.json"
    stamp = path.stat().st_mtime_ns
    cached = _catalog.get(path)
    if not cached or cached[0] != stamp:
        cached = (stamp, schema.load_catalog(path))
        _catalog[path] = cached
    return cached[1]


def object_to_author(context):
    return context.scene.physicanim_model or (
        context.object if context.object and context.object.type == 'MESH' else None)


def enum_items(key, labels):
    # RNA keeps pointers to the Python strings returned by dynamic enum callbacks.
    return _choices.setdefault((key, tuple(labels)), [("unset", "Select…", "", 0)] +
                               [(i, label, tip, (crc32(i.encode()) & 0x7fffffff) or 1)
                                for i, label, tip in labels])


def event_items(self, context):
    try:
        events, _ = catalog(context.scene)
        return enum_items("events", [(event["id"], event["label"], event["mode"]) for event in events.values()])
    except (OSError, ValueError):
        return []


def metric_items(self, context):
    try:
        settings=self.id_data.physicanim_space
        if settings.enabled:
            ids={item.name for item in settings.inputs}
            return enum_items("space-curves",[(i,m["label"],m["unit"]) for i,m in space_ui.available(settings,context.scene)
                                               if i in ids and m.get("type","scalar")!="category"])
        _, metrics = catalog(context.scene)
        settings = self.id_data.physicanim
        return enum_items("metrics", [(m["id"], m["label"], m["unit"])
                                     for m in metrics.values() if settings.event in m["events"]])
    except (OSError, ValueError):
        return []


def target_for(model, binding):
    if binding.kind == 'morph':
        keys = model.data.shape_keys
        block = keys.key_blocks.get(binding.target) if keys else None
        return block if block and block != keys.reference_key else None
    if binding.kind.startswith('bone'):
        rig = model.find_armature()
        return rig.pose.bones.get(binding.target) if rig else None
    return model


def read_base(model, binding):
    target = target_for(model, binding)
    if target is None:
        return False
    if binding.kind == 'morph':
        binding.base = (target.value, 0, 0, 0)
    elif binding.kind == 'bone':
        rotation = (target.rotation_quaternion if target.rotation_mode == 'QUATERNION'
                    else Quaternion(Vector(target.rotation_axis_angle[1:]), target.rotation_axis_angle[0])
                    if target.rotation_mode == 'AXIS_ANGLE' else target.rotation_euler.to_quaternion())
        binding.base = tuple(rotation)
    else:
        binding.base = (*target.location, 0)
    return True


def set_rotation(target, quaternion):
    if target.rotation_mode == 'QUATERNION':
        target.rotation_quaternion = quaternion
    elif target.rotation_mode == 'AXIS_ANGLE':
        axis, angle = quaternion.to_axis_angle()
        target.rotation_axis_angle = (angle, *axis)
    else:
        target.rotation_euler = quaternion.to_euler(target.rotation_mode, target.rotation_euler)


def restore(model):
    for binding in model.physicanim.channels:
        target = target_for(model, binding)
        if target is None:
            continue
        if binding.kind == 'morph':
            target.value = binding.base[0]
        elif binding.kind == 'bone':
            set_rotation(target, Quaternion(binding.base))
        else:
            target.location = binding.base[:3]


def find_curve(model, binding):
    carrier = model.physicanim.controls
    bag = animdata_get_channelbag_for_assigned_slot(carrier.animation_data) if carrier else None
    return bag.fcurves.find(f'["{binding.curve_id}"]') if bag else None


def evaluate_preview(model):
    settings = model.physicanim
    if not settings.preview:
        return
    groups = {}
    for binding in settings.channels:
        target = target_for(model, binding)
        fcurve = find_curve(model, binding)
        if target is None or fcurve is None or len(fcurve.keyframe_points) < 2:
            continue
        x = min(max(binding.input_value, fcurve.keyframe_points[0].co.x), fcurve.keyframe_points[-1].co.x)
        value = fcurve.evaluate(x)
        if not schema.finite(value):
            continue
        key = (binding.kind, binding.target if binding.kind != 'translation' else "")
        _, delta, _ = groups.setdefault(key, (target, [0.0, 0.0, 0.0], binding.base))
        delta[0 if binding.kind == 'morph' else "XYZ".index(binding.axis)] += value
    for (kind, _), (target, delta, base) in groups.items():
        low, high = schema.BOUNDS[kind]
        delta = [min(high, max(low, value)) for value in delta]
        if kind == 'morph':
            target.value = delta[0]
        elif kind == 'bone':
            set_rotation(target, Quaternion(base) @ Euler(tuple(math.radians(v) for v in delta)).to_quaternion())
        else:
            target.location = Vector(base[:3]) + Vector(delta)


def update_input(self, _context):
    evaluate_preview(self.id_data)


def slider_get(binding):
    curve = find_curve(binding.id_data, binding)
    if curve and len(curve.keyframe_points) >= 2:
        start, end = [curve.keyframe_points[i].co.x for i in (0, -1)]
        if end > start:
            return min(1.0, max(0.0, (binding.input_value-start)/(end-start)))
    return 0.0


def slider_set(binding, value):
    curve = find_curve(binding.id_data, binding)
    if curve and len(curve.keyframe_points) >= 2:
        start, end = [curve.keyframe_points[i].co.x for i in (0, -1)]
        binding.input_value = start + (end-start)*value


@persistent
def curve_edited(scene, depsgraph):
    model = scene.physicanim_model
    if model is None:
        return
    settings=model.physicanim_space
    if not (settings.previewing if settings.enabled else model.physicanim.preview):
        return
    controls=model.physicanim.controls
    action=controls.animation_data.action if controls and controls.animation_data else None
    if action and any(update.id.original==action for update in depsgraph.updates):
        if settings.enabled:
            space_ui.update(settings,bpy.context)
        else:
            evaluate_preview(model)


class PA_Channel(bpy.types.PropertyGroup):
    metric: EnumProperty(name="Metric", items=metric_items)
    kind: EnumProperty(name="Output", items=[
        ('morph', "Shape key", "Weight from 0 to 1"),
        ('bone', "Bone rotation", "Local rotation in degrees"),
        ('bone_translation', "Bone translation", "Local offset in metres"),
        ('translation', "Object translation", "Offset from the model origin in metres"),
        ('rotation', "Object rotation", "Object offset in degrees"),
        ('dust', "Dust (visual effect)", "Burst density"),
    ])
    target: StringProperty(name="Target")
    axis: EnumProperty(name="Local axis", items=[(a, a, "") for a in "XYZ"], default='Z')
    input_value: FloatProperty(name="Input value", update=update_input)
    input_slider: FloatProperty(name="Preview input", min=0, max=1, get=slider_get, set=slider_set)
    curve_id: StringProperty()
    base: FloatVectorProperty(size=4, options={'HIDDEN'})
    space_mix: EnumProperty(name="Blend", items=[
        ('add',"Add","Add the curve to the interpolated pose"),
        ('multiply',"Multiply","Scale the interpolated target, 1 keeps the original response")])
    space_gate: StringProperty(name="Only when")
    space_component: EnumProperty(name="Input component",items=[(a,a,"") for a in "XYZ"],default="X")
    space_threshold: FloatProperty(name="At least")
    space_category: EnumProperty(name="Equals",items=space_ui.category_gate_items)
    mapping_captured: BoolProperty(options={'HIDDEN'})
    mapping_bound: BoolProperty(name="Limit visual output")
    mapping_min: FloatProperty(name="Lower limit",default=-1)
    mapping_max: FloatProperty(name="Upper limit",default=1)


class PA_Reaction(bpy.types.PropertyGroup):
    event: EnumProperty(name="Event or state", items=event_items)
    duration: FloatProperty(name="Decay (s)", default=.55, min=.05, max=10)
    material: StringProperty(name="Material A")
    other_material: StringProperty(name="Material B")
    channels: CollectionProperty(type=PA_Channel)
    active_metric: IntProperty(default=0, min=0)
    controls: PointerProperty(type=bpy.types.Object)
    preview: BoolProperty(options={'HIDDEN'})
    serial: IntProperty(options={'HIDDEN'})


def seed_curve(scene, model, binding, metric):
    settings = model.physicanim
    if not settings.controls:
        controls = bpy.data.objects.new(f"PhysicAnim Curves - {model.name}", None)
        scene.collection.objects.link(controls)
        controls.empty_display_size = 0.02
        controls.hide_render = True
        settings.controls = controls
        action = bpy.data.actions.new(f"PhysicAnim - {model.name}")
        data = controls.animation_data_create()
        data.action = action
        data.action_slot = action.slots.new(id_type='OBJECT', name="PhysicAnim")
    data = settings.controls.animation_data
    bag = action_ensure_channelbag_for_slot(data.action, data.action_slot)
    settings.serial += 1
    binding.curve_id = f"metric_{settings.serial}"
    settings.controls[binding.curve_id] = 0.0
    curve = bag.fcurves.new(data_path=f'["{binding.curve_id}"]', index=0, group_name=metric["label"])
    low, high = metric["min"], metric["max"]
    for x, y in ((low, 0), (high, 1)):
        key = curve.keyframe_points.insert(x, y)
        key.interpolation = 'LINEAR'
    curve.extrapolation = 'LINEAR' if model.physicanim_space.enabled and model.physicanim_space.method=="MAPPING" else 'CONSTANT'
    curve.update()
    binding.input_value = low
    return curve


def add_channel(context, model):
    settings = model.physicanim
    if model.physicanim_space.enabled:
        space_settings=model.physicanim_space
        ids={item.name for item in space_settings.inputs}
        available=[m for i,m in space_ui.available(space_settings,context.scene) if i in ids and m.get("type","scalar")!="category"]
    else:
        events, metrics = catalog(context.scene)
        if settings.event not in events:
            settings.event = next(iter(events))
        available = [entry for entry in metrics.values() if settings.event in entry["events"]]
    if not available:
        raise ValueError("The chosen event has no metrics.")
    used = {channel.metric for channel in settings.channels}
    metric = next((entry for entry in available if entry["id"] not in used), available[0])
    binding = settings.channels.add()
    binding.metric = metric["id"]
    keys = model.data.shape_keys
    if keys and len(keys.key_blocks) > 1:
        binding.target = keys.key_blocks[1].name
    else:
        binding.kind = 'translation'
    context.scene.physicanim_model = model
    seed_curve(context.scene, model, binding, metric)
    settings.active_metric = len(settings.channels)-1
    return binding


class PA_OT_channel(bpy.types.Operator):
    bl_idname = "physicanim.channel"
    bl_label = "Edit reaction channels"
    bl_options = {'UNDO'}
    index: IntProperty(default=-1)

    def execute(self, context):
        model = object_to_author(context)
        try:
            if model.physicanim.preview:
                restore(model)
                model.physicanim.preview = False
            if self.index < 0:
                add_channel(context, model)
            else:
                binding = model.physicanim.channels[self.index]
                curve = find_curve(model, binding)
                if curve:
                    animdata_get_channelbag_for_assigned_slot(model.physicanim.controls.animation_data).fcurves.remove(curve)
                model.physicanim.channels.remove(self.index)
                model.physicanim.active_metric = max(0, min(self.index, len(model.physicanim.channels)-1))
        except (OSError, ValueError) as error:
            self.report({'ERROR'}, str(error))
            return {'CANCELLED'}
        return {'FINISHED'}


class PA_OT_graph(bpy.types.Operator):
    bl_idname = "physicanim.edit_curves"
    bl_label = "Open Graph Editor"
    bl_options = {'UNDO'}

    def execute(self, context):
        model = object_to_author(context)
        context.scene.physicanim_model = model
        for obj in context.selected_objects:
            obj.select_set(False)
        controls = model.physicanim.controls
        controls.select_set(True)
        context.view_layer.objects.active = controls
        area = next((area for area in context.screen.areas if area.type == 'DOPESHEET_EDITOR'), None)
        if area:
            area.type = 'GRAPH_EDITOR'
            region = next((item for item in area.regions if item.type == 'WINDOW'), None)
            if region:
                with context.temp_override(area=area, region=region):
                    if bpy.ops.graph.view_all.poll():
                        bpy.ops.graph.view_all()
        else:
            self.report({'INFO'}, "Switch a second area to Graph Editor. The curve object is selected.")
        return {'FINISHED'}


class PA_OT_preview(bpy.types.Operator):
    bl_idname = "physicanim.preview"
    bl_label = "Preview reaction"
    bl_options = {'UNDO'}
    stop: BoolProperty()

    def execute(self, context):
        model = object_to_author(context)
        settings = model.physicanim
        if self.stop:
            restore(model)
            settings.preview = False
        else:
            if not settings.preview:
                if not all(read_base(model, binding) for binding in settings.channels):
                    self.report({'ERROR'}, "Choose an existing shape key or bone for every channel.")
                    return {'CANCELLED'}
                settings.preview = True
            evaluate_preview(model)
        return {'FINISHED'}


def make_recipe(context, model, mod_id):
    events, metrics = catalog(context.scene)
    settings = model.physicanim
    event = events.get(settings.event)
    if not event or not settings.channels:
        raise ValueError("Select an event and add at least one metric.")
    recipe = {"version":1,"nocontent_api":1,"doriax":"0.8.5","id":mod_id,
              "mode":event["mode"],"event":event["id"],"duration":settings.duration,"curves":[]}
    for key in ("material", "other_material"):
        value = getattr(settings, key)
        if value:
            if not schema.token(value):
                raise ValueError("A material filter must be a NoContent material ID.")
            recipe[key] = value
    for binding in settings.channels:
        metric = metrics.get(binding.metric)
        if binding.kind in {"rotation","dust"}:
            raise ValueError("This curve target is available in Metric Mapping.")
        if not metric or settings.event not in metric["events"]:
            raise ValueError("A channel uses a metric unavailable for this event.")
        name = binding.target
        if target_for(model, binding) is None or (binding.kind != "translation" and not schema.target_name(name)):
            raise ValueError("Choose an existing shape key or bone with a name up to 80 UTF-8 bytes.")
        fcurve = find_curve(model, binding)
        if fcurve is None:
            raise ValueError("A reaction is missing its F-Curve.")
        keys = schema.bake(fcurve, binding.kind)
        axis, sign = ("x", 1) if binding.kind == "morph" else schema.GLTF_AXES[binding.axis]
        size = context.scene.unit_settings.scale_length if binding.kind.endswith("translation") else 1
        target = {"kind":binding.kind, "axis":axis}
        if binding.kind != "translation":
            target["name"] = name
        scaled = [[x, y*sign*size] for x, y in keys]
        low, high = schema.BOUNDS[binding.kind]
        if any(not low <= y <= high for _, y in scaled):
            raise ValueError(f"{binding.kind} exceeds the output range after conversion to metres.")
        recipe["curves"].append({"metric":binding.metric,"interpolation":"linear","target":target,"keys":scaled})
    return recipe, metrics


def export(context, model, path, mod_id, include_clip, normals, make_mod):
    if not schema.MOD_ID.fullmatch(mod_id):
        raise ValueError("Use lowercase Latin letters, digits and underscores for the mod ID.")
    is_space=model.physicanim_space.enabled
    recipe, metrics = (space_ui.make_recipe if is_space else make_recipe)(context,model,mod_id)
    if context.scene.unit_settings.scale_length != 1:
        raise ValueError("Apply scene units to the model first. The PhysicAnim GLB uses 1 Blender unit = 1 metre.")
    settings = model.physicanim
    selection = tuple(context.selected_objects)
    active = context.view_layer.objects.active
    rig = model.find_armature()
    before=space.snapshot(model) if is_space else None
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix="physicanim-", dir=path.parent) as temp:
        temp = Path(temp)
        glb = temp / "model.glb"
        try:
            if is_space:
                space.restore(model,json.loads(model.physicanim_space.neutral))
            elif settings.preview:
                restore(model)
            for obj in selection:
                obj.select_set(False)
            for obj in filter(None, (model, rig)):
                obj.select_set(True)
                if not obj.select_get():
                    raise ValueError("Make the model and its armature selectable in the current view layer.")
            context.view_layer.objects.active = model
            context.view_layer.update()
            status = bpy.ops.export_scene.gltf(
                filepath=str(glb), export_format='GLB', use_selection=True,
                export_skins=True, export_morph=True, export_morph_normal=normals,
                export_morph_tangent=False, export_apply=False, export_try_sparse_sk=False,
                export_try_omit_sparse_sk=False, export_animations=include_clip,
                export_animation_mode='ACTIVE_ACTIONS', export_force_sampling=True, export_extras=False)
            if 'FINISHED' not in status:
                raise ValueError("Blender glTF export did not finish.")
        finally:
            for obj in context.selected_objects:
                obj.select_set(False)
            for obj in selection:
                obj.select_set(True)
            context.view_layer.objects.active = active
            if before:
                space.restore(model,before)
            else:
                evaluate_preview(model)
        document = schema.glb_document(glb)
        schema.verify_targets(document, recipe)
        if is_space and include_clip and document.get("animations"):
            recipe["clip"]=document["animations"][0]["name"]
        encoded=json.dumps(recipe,separators=(",",":"),allow_nan=False,ensure_ascii=False)+"\n"
        if len(encoded.encode("utf-8"))>16*1024:
            raise ValueError("The recipe exceeds NoContent's 16 KiB resource budget.")
        sidecar = temp / "model.physics.json"
        sidecar.write_text(encoded, encoding="utf-8")
        archive = temp / f"{mod_id}.zip"
        if make_mod:
            pack_demo(archive, mod_id, glb, recipe, metrics)
        os.replace(glb, path)
        os.replace(sidecar, path.with_suffix(".physics.json"))
        if make_mod:
            os.replace(archive, path.parent / archive.name)
    return recipe


class PA_OT_export(bpy.types.Operator, ExportHelper):
    bl_idname = "export_scene.physicanim"
    bl_label = "Export GLB + PhysicJSON"
    filename_ext = ".glb"
    filter_glob: StringProperty(default="*.glb", options={'HIDDEN'})
    mod_id: StringProperty(name="Mod ID", default="physicanim_blender_demo")
    include_clip: BoolProperty(name="Include active animation", default=False)
    normals: BoolProperty(name="Export morph normals", default=True)
    make_mod: BoolProperty(name="Create playable NoContent ZIP", default=True)

    def execute(self, context):
        model = object_to_author(context)
        if not model or model.mode != 'OBJECT':
            self.report({'ERROR'}, "Select your mesh and switch to Object Mode.")
            return {'CANCELLED'}
        try:
            export(context, model, self.filepath, self.mod_id, self.include_clip, self.normals, self.make_mod)
        except (OSError, ValueError, RuntimeError) as error:
            self.report({'ERROR'}, str(error))
            return {'CANCELLED'}
        self.report({'INFO'}, "Exported GLB and PhysicAnim JSON.")
        return {'FINISHED'}


class PA_UL_metrics(bpy.types.UIList):
    def draw_item(self, context, layout, data, item, icon, active_data, active_propname, index):
        if data.id_data.physicanim_space.enabled:
            _, metrics, _ = space_ui.catalog(context.scene)
        else:
            _, metrics = catalog(context.scene)
        metric = metrics.get(item.metric)
        layout.label(text=metric["label"] if metric else "Select a metric", icon='FCURVE')


class PA_PT_panel(bpy.types.Panel):
    bl_label = "PhysicAnim"
    bl_idname = "PA_PT_physicanim"
    bl_space_type = 'VIEW_3D'
    bl_region_type = 'UI'
    bl_category = 'PhysicAnim'

    def draw(self, context):
        layout = self.layout
        layout.prop(context.scene, "physicanim_model", text="Mesh")
        layout.prop(context.scene, "physicanim_catalog", text="Metric catalog")
        model = object_to_author(context)
        if not model:
            layout.label(text="Select a mesh to author a reaction.")
            return
        try:
            _, metrics = catalog(context.scene)
        except (OSError, ValueError) as error:
            layout.label(text=str(error), icon='ERROR')
            return
        settings = model.physicanim
        is_space=model.physicanim_space.enabled
        layout.prop(model.physicanim_space,"enabled")
        if is_space:
            space_ui.draw(layout,context,model)
            metrics=space_ui.catalog(context.scene)[1]
        setup = layout.column()
        setup.enabled = not settings.preview
        if not is_space:
            setup.prop(settings, "event")
            setup.prop(settings, "duration")
            setup.prop(settings, "material")
            setup.prop(settings, "other_material")
        if settings.channels:
            layout.template_list("PA_UL_metrics", "", settings, "channels", settings, "active_metric",
                                 rows=min(5, len(settings.channels)))
            i = min(settings.active_metric, len(settings.channels)-1)
            binding = settings.channels[i]
            box = layout.box()
            controls = box.column()
            controls.enabled = not settings.preview
            controls.prop(binding, "metric")
            controls.prop(binding, "kind")
            if binding.kind == 'morph' and model.data.shape_keys:
                controls.prop_search(binding, "target", model.data.shape_keys, "key_blocks")
            elif binding.kind.startswith('bone') and model.find_armature():
                controls.prop_search(binding, "target", model.find_armature().data, "bones")
            elif binding.kind not in {'translation','rotation','dust'}:
                controls.prop(binding, "target")
            if binding.kind not in {'morph','dust'}:
                controls.prop(binding, "axis")
            metric = metrics.get(binding.metric)
            if is_space:
                controls.prop(binding,"space_mix")
                if metric and metric.get("type")=="vector":
                    controls.prop(binding,"space_component")
                controls.prop_search(binding,"space_gate",model.physicanim_space,"inputs")
                if binding.space_gate:
                    gate=metrics.get(binding.space_gate,{})
                    if gate.get("type")=="category":
                        controls.prop(binding,"space_category")
                    else:
                        controls.prop(binding,"space_threshold")
                if model.physicanim_space.method=="MAPPING":
                    fcurve=find_curve(model,binding)
                    if fcurve:
                        controls.prop(fcurve,"extrapolation")
                    controls.prop(binding,"mapping_bound")
                    if binding.mapping_bound:
                        row=controls.row(align=True)
                        row.prop(binding,"mapping_min")
                        row.prop(binding,"mapping_max")
            elif metric:
                box.prop(binding, "input_value", text=f"Input ({metric['unit']})")
                box.prop(binding, "input_slider", text="Scrub", slider=True)
            controls.operator("physicanim.channel", text="Remove channel", icon='X').index = i
        add = layout.row()
        add.enabled = not settings.preview
        add.operator("physicanim.channel", text="Add Curve" if is_space else "Add Metric", icon='ADD')
        if settings.channels:
            layout.operator("physicanim.edit_curves")
            if not is_space:
                layout.operator("physicanim.preview", text="Update preview" if settings.preview else "Start preview")
                if settings.preview:
                    layout.operator("physicanim.preview", text="Restore model").stop = True
        if settings.channels or (is_space and model.physicanim_space.states):
            layout.operator("export_scene.physicanim")


def menu_export(self, _context):
    self.layout.operator("export_scene.physicanim")


CLASSES = (PA_Channel, PA_Reaction, PA_OT_channel, PA_OT_graph, PA_OT_preview, PA_OT_export, PA_UL_metrics, PA_PT_panel)


def register():
    space_ui.register()
    for cls in CLASSES:
        bpy.utils.register_class(cls)
    bpy.types.Object.physicanim = PointerProperty(type=PA_Reaction)
    bpy.types.Scene.physicanim_model = PointerProperty(type=bpy.types.Object, poll=lambda _self, obj: obj.type == 'MESH')
    bpy.types.Scene.physicanim_catalog = StringProperty(subtype='FILE_PATH')
    bpy.app.handlers.depsgraph_update_post.append(curve_edited)
    bpy.types.TOPBAR_MT_file_export.append(menu_export)


def unregister():
    bpy.types.TOPBAR_MT_file_export.remove(menu_export)
    bpy.app.handlers.depsgraph_update_post.remove(curve_edited)
    del bpy.types.Scene.physicanim_catalog
    del bpy.types.Scene.physicanim_model
    del bpy.types.Object.physicanim
    for cls in reversed(CLASSES):
        bpy.utils.unregister_class(cls)
    space_ui.unregister()
    _catalog.clear()
    _choices.clear()
