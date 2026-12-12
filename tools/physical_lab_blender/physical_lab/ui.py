import json
import math
from functools import lru_cache
from pathlib import Path

import bpy
from bpy.props import (BoolProperty, CollectionProperty, EnumProperty, FloatProperty,
                       FloatVectorProperty, IntProperty, PointerProperty, StringProperty)
from mathutils import Vector

from . import bench


_choices = {}
_jobs = {}
_material_ids = ("core:concrete", "core:steel", "core:wood", "core:glass", "core:rubber")
_groups = {"rigid":"core:rigid_body","damage":"core:damage_accumulation","air":"core:aerodynamic_drag"}
_reserved = {"rigid":{"gravity_factor","ccd","category","mask","allowed_dofs"},
             "damage":{"cells_x","cells_y","supports","spall_threshold","border_fraction","spall_depth_fraction",
                       "spall_energy_fraction","debris_budget","debris_lifetime","fragment_pattern",
                       "young_modulus","fracture_energy","tensile_strength","compressive_strength"},
             "air":{"air_density"}}


@lru_cache(maxsize=3)
def decode_result(text):
    return json.loads(text)


def result(s):
    return decode_result(s.report.as_string()) if s.report else {}


def enum(values):
    return _choices.setdefault(tuple(values),[(v,v,"") for v in values])


def materials(_,context):
    s=context.scene.physical_lab
    available=result(s).get("catalog",{}).get("materials",[])
    return enum(tuple(dict.fromkeys((*_material_ids,*(m["id"] for m in available)))))


def available_parameters(s):
    model=result(s).get("catalog",{}).get("models",{}).get(_groups[s.group],{})
    return {k:v for k,v in model.get("parameters",{}).items() if k not in _reserved[s.group]
            and not k.endswith("_fragment") and type(v["default"]) in (bool,int,float)}


def parameter_items(s,_context):
    return enum(("unset",*sorted(available_parameters(s))))


class PhysicalLabParameter(bpy.types.PropertyGroup):
    group: StringProperty()
    key: StringProperty()
    units: StringProperty()
    kind: StringProperty()
    number: FloatProperty()
    flag: BoolProperty()
    lower: FloatProperty()
    upper: FloatProperty()


class PhysicalLabSettings(bpy.types.PropertyGroup):
    install: StringProperty(name="NoContent folder",subtype="DIR_PATH")
    backend: EnumProperty(name="Renderer",items=[("gl","OpenGL",""),("vk","Vulkan","")])
    projectile: PointerProperty(name="Projectile",type=bpy.types.Object)
    panel: PointerProperty(name="Panel",type=bpy.types.Object)
    projectile_material: EnumProperty(name="Projectile material",items=materials)
    wall_material: EnumProperty(name="Panel material",items=materials)
    projectile_shape: EnumProperty(name="Projectile collider",items=[
        ("box","Box",""),("sphere","Sphere","Requires equal world-aligned local dimensions"),
        ("cylinder","Cylinder","Requires a circular cross-section in Blender XY")])
    velocity: FloatVectorProperty(name="Velocity",unit='VELOCITY',size=3,default=(0,55,0))
    spin: FloatVectorProperty(name="Spin (rad/s)",size=3)
    gravity: FloatProperty(name="Projectile gravity scale",min=0,max=10,default=0)
    air_density: FloatProperty(name="Air density (kg/m³)",min=0,max=20,default=0)
    projectile_density: FloatProperty(name="Projectile density (kg/m³)",min=0,max=100000)
    projectile_mass: FloatProperty(name="Projectile mass override",unit='MASS',min=0,max=10000)
    wall_density: FloatProperty(name="Panel density (kg/m³)",min=0,max=100000)
    friction: FloatProperty(name="Projectile friction override",min=-1,max=1,default=-1)
    restitution: FloatProperty(name="Projectile restitution override",min=-1,max=1,default=-1)
    temperature: FloatProperty(name="Projectile temperature (K)",min=0,max=5000)
    specific_heat: FloatProperty(name="Specific heat (J/kg K)",min=1,max=1e5,default=880)
    tensile: FloatProperty(name="Tensile strength (MPa)",min=0,max=1e5)
    compressive: FloatProperty(name="Compressive strength (MPa)",min=0,max=1e5)
    stiffness: FloatProperty(name="Young’s modulus (GPa)",min=0,max=1e4)
    fracture_energy: FloatProperty(name="Fracture energy (J/m²)",min=0,max=1e9)
    support: EnumProperty(name="Support response",items=[
        ("clamped","Clamped",""),("simply_supported","Simply supported",""),("free","Free","")])
    mount: EnumProperty(name="Panel fixture",items=[
        ("fracture","Static · fracture enabled","Existing Physics Lib spall and fracture"),
        ("damage","Static · damage","Keep the rigid panel"),
        ("fixed","Fixed Jolt joint · damage","Physically attach a dynamic panel to a static anchor")])
    duration: FloatProperty(name="Run duration",unit='TIME',min=.1,max=12,default=.55)
    seed: IntProperty(name="Seed",min=0,default=173)
    batch_count: IntProperty(name="Batch runs",min=2,max=200,default=100)
    sampling: EnumProperty(name="Sampling",items=[
        ("mc","Monte Carlo","Independent uniform draws"),
        ("lhs","Latin Hypercube","Stratified uniform draws")])
    speed_spread: FloatProperty(name="Speed spread (%)",min=0,max=95,default=15,subtype='PERCENTAGE')
    strength_spread: FloatProperty(name="Strength spread (%)",min=0,max=95,default=25,subtype='PERCENTAGE')
    chance_enabled: BoolProperty(name="Gameplay fracture gate")
    chance: FloatProperty(name="Fracture allowed (%)",min=0,max=100,default=50,subtype='PERCENTAGE')
    show_material: BoolProperty(name="Material overrides")
    show_batch: BoolProperty(name="Batch and gameplay")
    show_more: BoolProperty(name="More model parameters")
    show_grid: BoolProperty(name="Opening frequency grid")
    group: EnumProperty(name="Model",items=[("rigid","Rigid body",""),("damage","Damage",""),("air","Air drag","")])
    candidate: EnumProperty(name="Parameter",items=parameter_items)
    options: CollectionProperty(type=PhysicalLabParameter)
    selected: IntProperty(name="Result trial",min=1,default=1)
    report: PointerProperty(type=bpy.types.Text)
    export_path: StringProperty(name="Output",subtype='DIR_PATH')
    status: StringProperty(options={'SKIP_SAVE'})


def coordinates(vector):
    return [float(vector.x),float(vector.z),-float(vector.y)]


def dimensions(obj,scale):
    corners=[Vector(v) for v in obj.bound_box]
    low,high=map(Vector,zip(*[(min(v[i] for v in corners),max(v[i] for v in corners)) for i in range(3)]))
    transform=obj.matrix_world
    rotation=transform.to_quaternion()
    object_scale=transform.to_scale()
    sizes=Vector(tuple((high[i]-low[i])*abs(object_scale[i])*scale for i in range(3)))
    size=[sizes.x,sizes.z,sizes.y]
    if any(not .025<=v<=10 for v in size):
        raise ValueError(f"{obj.name}: collider dimensions must be 0.025–10 m.")
    center=coordinates((transform@((low+high)*.5))*scale)
    if any(abs(v)>7.8 for v in center):
        raise ValueError(f"{obj.name}: keep the body centre inside the lab room.")
    q=[rotation.w,*coordinates(Vector((rotation.x,rotation.y,rotation.z)))]
    return dict(size=size,position=center,rotation=q,normal=coordinates(rotation@Vector((0,-1,0))),
                right=coordinates(rotation@Vector((1,0,0))),up=coordinates(rotation@Vector((0,0,1))))


def collect_settings(context, operation):
    s=context.scene.physical_lab
    run=bench.concrete()
    run["seed"]=s.seed
    if operation=="catalog":
        run["trials"]=[]
        return run
    if not s.projectile or not s.panel or s.projectile==s.panel or any(
            obj.type!="MESH" for obj in (s.projectile,s.panel)):
        raise ValueError("Choose two different mesh objects for projectile and panel.")
    scale=context.scene.unit_settings.scale_length
    shot,wall=dimensions(s.projectile,scale),dimensions(s.panel,scale)
    shape=s.projectile_shape
    if shape=="sphere" and max(shot["size"])-min(shot["size"])>.001:
        raise ValueError("A sphere collider requires equal dimensions.")
    if shape=="cylinder" and abs(shot["size"][0]-shot["size"][2])>.001:
        raise ValueError("A cylinder collider requires a circular cross-section in Blender XY.")
    velocity=coordinates(Vector(s.velocity)*scale)
    if math.hypot(*velocity)*(1+s.speed_spread/100 if operation=="batch" else 1)>150:
        raise ValueError("Keep the full projectile speed range within 150 m/s.")
    if s.projectile_mass and s.projectile_density:
        raise ValueError("Choose one projectile override: density or mass.")
    if s.mount=="fracture" and s.support=="free":
        raise ValueError("Brittle fracture requires a supported static panel. Choose a support or use Damage.")
    overrides={}
    for k,v in (("mass",s.projectile_mass),("density",s.projectile_density),
                ("friction",s.friction),("restitution",s.restitution)):
        if v>0 or (v==0 and k in {"friction","restitution"}):
            overrides[k]=v
    shot.update(shape=shape,material=bench.validate_id(s.projectile_material or "core:concrete"),
                velocity=velocity,spin=coordinates(Vector(s.spin)),overrides=overrides,
                temperature=s.temperature,specific_heat=s.specific_heat)
    wall.update(material=bench.validate_id(s.wall_material or "core:concrete"),
                overrides={"density":s.wall_density} if s.wall_density else {},
                fracture=s.mount=="fracture",fixed_joint=s.mount=="fixed",tensile_strength=s.tensile*1e6,
                compressive_strength=s.compressive*1e6,young_modulus=s.stiffness*1e9,
                fracture_energy=s.fracture_energy)
    run["damage"]["supports"]=s.support
    extra={}
    for p in s.options:
        if p.kind!="bool" and not p.lower<=p.number<=p.upper:
            raise ValueError(f"{p.key}: use {p.lower:g}–{p.upper:g} {p.units}.")
        extra.setdefault(p.group,{})[p.key]=p.flag if p.kind=="bool" else p.number
    count=s.batch_count if operation=="batch" else 1
    run.update(shot=shot,wall=wall,gravity=s.gravity,air_density=s.air_density,duration=s.duration,
               path_stride=max(1,math.ceil(s.duration*60/175)),extra=extra,chance_enabled=s.chance_enabled,
               chance=s.chance/100,sampling=s.sampling,
               trials=bench.samples(count,s.seed,s.speed_spread/100,s.strength_spread/100,s.sampling))
    run["sources"]={"projectile":s.projectile.name,"panel":s.panel.name}
    return run


def export_reference(context,path):
    s=context.scene.physical_lab
    selection=list(context.selected_objects)
    active=context.view_layer.objects.active
    try:
        for obj in selection:
            obj.select_set(False)
        for obj in (s.projectile,s.panel):
            obj.select_set(True)
        context.view_layer.objects.active=s.projectile
        if 'FINISHED' not in bpy.ops.export_scene.gltf(filepath=str(path),export_format='GLB',use_selection=True,
                                                       export_animations=False):
            raise ValueError("Blender did not finish GLB export.")
    finally:
        for obj in context.selected_objects:
            obj.select_set(False)
        for obj in selection:
            obj.select_set(True)
        context.view_layer.objects.active=active


def save_report(settings,job,data):
    report=settings.report or bpy.data.texts.new("Physical Lab Results")
    report.clear()
    report.write(json.dumps(data,ensure_ascii=False))
    settings.report=report
    settings.export_path=str(job.output)
    settings.selected=1


def trial(s):
    rows=result(s).get("trials",[])
    if not rows:
        raise ValueError("Run an experiment to see a trajectory.")
    return rows[min(s.selected,len(rows))-1]


def draw_path(context,row):
    scale=context.scene.unit_settings.scale_length
    curve=bpy.data.curves.new("Physical Lab Trajectory","CURVE")
    curve.dimensions="3D"
    curve.bevel_depth=.012/scale
    spline=curve.splines.new("POLY")
    positions=row["path"]
    spline.points.add(len(positions)-1)
    for point,(_,x,y,z) in zip(spline.points,positions):
        point.co=(x/scale,-z/scale,y/scale,1)
    object_name=context.scene.get("physical_lab_path")
    obj=bpy.data.objects.get(object_name or "")
    if obj and obj.type=="CURVE" and obj.get("physical_lab_trajectory"):
        previous=obj.data
        obj.data=curve
        if previous.users==0:
            bpy.data.curves.remove(previous)
    else:
        obj=bpy.data.objects.new("Physical Lab Trajectory",curve)
        obj["physical_lab_trajectory"]=True
        context.scene.collection.objects.link(obj)
        context.scene["physical_lab_path"]=obj.name
    obj.show_in_front=True


class PHYSICALLAB_OT_run(bpy.types.Operator):
    bl_idname="physical_lab.run"
    bl_label="Run Physical Lab"
    operation: StringProperty(default="single")

    def invoke(self,context,_event):
        scene=context.scene
        settings=scene.physical_lab
        key=scene.as_pointer()
        if key in _jobs:
            self.report({'WARNING'},"An experiment is already running.")
            return {'CANCELLED'}
        try:
            if not settings.install:
                raise ValueError("Choose the NoContent installation folder.")
            if context.mode!="OBJECT" and self.operation!="catalog":
                raise ValueError("Switch to Object Mode to export the scene.")
            scenario=collect_settings(context,self.operation)
            prepare=(lambda out: export_reference(context,out/"scene.glb")) if self.operation!="catalog" else None
            job=bench.Run(bpy.path.abspath(settings.install),settings.backend,scenario,prepare=prepare)
        except (ValueError,OSError,RuntimeError) as error:
            self.report({'ERROR'},str(error))
            return {'CANCELLED'}
        self.scene,self.key,self.job=scene,key,job
        _jobs[key]=job
        settings.status="Starting NoContent"
        manager=context.window_manager
        self.timer=manager.event_timer_add(.2,window=context.window)
        manager.modal_handler_add(self)
        return {'RUNNING_MODAL'}

    def modal(self,context,event):
        if event.type=="ESC":
            self.job.cancel()
            return self.finish(context,"Cancelled",False)
        if event.type!="TIMER":
            return {'PASS_THROUGH'}
        try:
            count,output=self.job.poll()
            self.scene.physical_lab.status=f"Trials {count} / {len(self.job.scenario['trials'])}"
            if not output:
                return {'PASS_THROUGH'}
            settings=self.scene.physical_lab
            if self.operation=="catalog" and settings.report:
                prior=dict(result(settings))
                prior["catalog"]=output["catalog"]
                settings.report.clear()
                settings.report.write(json.dumps(prior,ensure_ascii=False))
            else:
                save_report(settings,self.job,output)
            if output["trials"] and context.scene==self.scene:
                draw_path(context,output["trials"][0])
            return self.finish(context,"Catalog loaded" if self.operation=="catalog" else f"{count} trials completed",True)
        except (ValueError,OSError,RuntimeError) as error:
            self.job.cancel()
            return self.finish(context,str(error),False)

    def finish(self,context,message,success):
        _jobs.pop(self.key,None)
        context.window_manager.event_timer_remove(self.timer)
        self.scene.physical_lab.status=message.splitlines()[0]
        self.report({'INFO' if success else 'WARNING'}, message)
        return {'FINISHED'} if success else {'CANCELLED'}


class PHYSICALLAB_OT_edit(bpy.types.Operator):
    bl_idname="physical_lab.edit"
    bl_label="Edit Physical Lab"
    bl_options={'UNDO'}
    operation: StringProperty()
    index: IntProperty()

    def execute(self,context):
        s=context.scene.physical_lab
        try:
            if self.operation=="preset":
                make_preset(context)
            elif self.operation=="trajectory":
                draw_path(context,trial(s))
            elif self.operation=="mapping":
                feed_mapping(context,trial(s))
            elif self.operation=="add":
                spec=available_parameters(s).get(s.candidate)
                if not spec or any(p.group==s.group and p.key==s.candidate for p in s.options):
                    raise ValueError("Choose an unused parameter from the engine catalog.")
                row=s.options.add()
                row.group,row.key,row.units=s.group,s.candidate,spec["units"]
                row.lower,row.upper=spec["minimum"],spec["maximum"]
                row.kind="bool" if type(spec["default"]) is bool else "scalar"
                row.flag,row.number=bool(spec["default"]),float(spec["default"])
            elif self.operation=="remove":
                s.options.remove(self.index)
        except (KeyError,ValueError,RuntimeError) as error:
            self.report({'ERROR'},str(error))
            return {'CANCELLED'}
        return {'FINISHED'}


def make_preset(context):
    s=context.scene.physical_lab
    base=bench.concrete()
    scale=context.scene.unit_settings.scale_length
    for name,key in (("Projectile","shot"),("Panel · 30 cm","wall")):
        spec=base[key]
        x,y,z=spec["position"]
        sx,sy,sz=spec["size"]
        bpy.ops.mesh.primitive_cube_add(size=1,location=(x/scale,-z/scale,y/scale))
        obj=context.object
        obj.name=f"Physical Lab {name}"
        obj.scale=(sx/scale,sz/scale,sy/scale)
        if key=="shot":
            s.projectile=obj
        else:
            s.panel=obj
    s.projectile_material=s.wall_material="core:concrete"
    s.velocity=(0,55/scale,0)
    s.spin=(0,0,0)
    s.projectile_mass=2100
    s.projectile_density=s.wall_density=s.temperature=s.air_density=0
    s.gravity=0
    s.duration=.55
    s.mount="fracture"


def feed_mapping(context,row):
    try:
        from physicanim import space_ui
    except ImportError as error:
        raise ValueError("Install and enable PhysicAnim to preview its metric inputs.") from error
    model=space_ui.author_model(context)
    if not model or not model.physicanim_space.enabled:
        raise ValueError("Select the PhysicAnim model and enable its controls.")
    settings=model.physicanim_space
    impact=row.get("impact",{})
    damage=row.get("impact_damage",{}).get("values",{})
    velocity=row["final"]["velocity"]
    live={"wall_damage":row["damage"],"projectile_temperature":row.get("thermal",{}).get("temperature_k"),
          **{"projectile_velocity_"+axis:velocity[axis] for axis in "xyz"}}
    sources={"event":impact.get("values",{}),"event_meta":impact,"damage":damage,"live":live}
    changed=0
    for item,desc in zip(settings.inputs,space_ui.selected_inputs(settings,context.scene)):
        source=sources.get(desc["source"],{})
        name=desc["field"]
        kind=desc["type"]
        value=source.get(name)
        if kind=="vector":
            value=row.get("normal_inward") if name=="contact_normal" else None
            if value is None:
                value=[source.get(name+"_"+axis) for axis in "xyz"]
            if None in value:
                continue
        elif kind=="category" and isinstance(value,int):
            options=desc["categories"]
            value=options[value-1] if 1<=value<=len(options) else None
        if value is not None:
            setattr(item,kind,value)
            changed+=1
    if not changed:
        raise ValueError("No matching metrics were recorded for the selected PhysicAnim recipe.")


class PHYSICALLAB_PT_panel(bpy.types.Panel):
    bl_idname="PHYSICALLAB_PT_panel"
    bl_label="Physical Lab"
    bl_space_type="VIEW_3D"
    bl_region_type="UI"
    bl_category="Physical Lab"

    def draw(self,context):
        s=context.scene.physical_lab
        layout=self.layout
        controls=layout.column()
        controls.enabled=context.scene.as_pointer() not in _jobs
        controls.prop(s,"install")
        row=controls.row()
        row.prop(s,"backend")
        row.operator("physical_lab.run",text="Read Catalog").operation="catalog"
        controls.operator("physical_lab.edit",text="Concrete Cube and 30 cm Panel").operation="preset"
        for obj,mat in (("projectile","projectile_material"),("panel","wall_material")):
            row=controls.row()
            row.prop(s,obj)
            row.prop(s,mat,text="")
        for name in ("projectile_shape","mount","support","velocity","spin","gravity","air_density","duration"):
            controls.prop(s,name)
        controls.label(text="Panel thickness follows local Y.")
        controls.prop(s,"show_material")
        if s.show_material:
            box=controls.box()
            box.label(text="Zero strength or density uses the material preset.")
            for name in ("projectile_mass","projectile_density","wall_density","friction","restitution",
                         "temperature","specific_heat","tensile","compressive","stiffness","fracture_energy"):
                box.prop(s,name)
        controls.prop(s,"show_more")
        if s.show_more:
            box=controls.box()
            box.prop(s,"group")
            row=box.row()
            row.prop(s,"candidate",text="")
            row.operator("physical_lab.edit",text="",icon="ADD").operation="add"
            for i,p in enumerate(s.options):
                row=box.row()
                row.prop(p,"flag" if p.kind=="bool" else "number",text=f"{p.key} {p.units}".strip())
                op=row.operator("physical_lab.edit",text="",icon="X")
                op.operation,op.index="remove",i
        controls.prop(s,"show_batch")
        if s.show_batch:
            box=controls.box()
            for name in ("seed","batch_count","sampling","speed_spread","strength_spread","chance_enabled"):
                box.prop(s,name)
            if s.chance_enabled:
                box.prop(s,"chance")
        row=controls.row()
        row.operator("physical_lab.run",text="Run").operation="single"
        row.operator("physical_lab.run",text="Run Batch").operation="batch"
        if s.status:
            layout.label(text=s.status)
        output=result(s)
        if output.get("trials"):
            row=trial(s)
            box=layout.box()
            box.prop(s,"selected")
            box.label(text=f"{row['outcome'].replace('_',' ').title()} · Damage {row['damage']:.3f}")
            box.label(text="Passed rear plane" if row["passed"] else "Did not pass rear plane")
            if row.get("impact"):
                impact=row["impact"]["values"]
                box.label(text=f"{impact.get('normal_speed',0):.2f} m/s · {impact.get('relative_energy',0):.1f} J")
            if len(output["trials"])>1:
                for name in ("opening","passed"):
                    stat=output["summary"][name]
                    lo,hi=stat["interval95"]
                    qualifier="Approx. 95%" if output.get("sampling")=="lhs" else "95%"
                    box.label(text=f"{name.title()} {stat['count']}/{len(output['trials'])} · {qualifier} {lo:.0%}–{hi:.0%}")
                if output.get("grid"):
                    box.prop(s,"show_grid")
                    if s.show_grid:
                        box.label(text="Speed increases across columns.")
                        box.label(text="Strength increases down rows.")
                        for line in output["grid"]["rows"]:
                            grid=box.row()
                            for cell in line:
                                grid.label(text=f"{cell['opening']}/{cell['trials']}")
            box.operator("physical_lab.edit",text="Show Trajectory").operation="trajectory"
            if hasattr(context.scene,"physicanim_model"):
                box.operator("physical_lab.edit",text="Send Metrics to PhysicAnim").operation="mapping"
            box.prop(s,"export_path")


CLASSES=(PhysicalLabParameter,PhysicalLabSettings,PHYSICALLAB_OT_run,PHYSICALLAB_OT_edit,PHYSICALLAB_PT_panel)


def register():
    for cls in CLASSES:
        bpy.utils.register_class(cls)
    bpy.types.Scene.physical_lab=PointerProperty(type=PhysicalLabSettings)


def unregister():
    for job in _jobs.values():
        job.cancel()
    _jobs.clear()
    del bpy.types.Scene.physical_lab
    for cls in reversed(CLASSES):
        bpy.utils.unregister_class(cls)
