import json
import time
from pathlib import Path
from zlib import crc32

import bpy
from bpy.props import BoolProperty, CollectionProperty, EnumProperty, FloatProperty, FloatVectorProperty, IntProperty, PointerProperty, StringProperty

from . import format as schema, space

_catalogs={}
_items={}


def catalog(scene):
    root=bpy.path.abspath(scene.physicanim_mod_catalog) if scene.physicanim_mod_catalog else ""
    if root not in _catalogs:
        events,base=schema.load_catalog()
        extra,metrics=schema.load_catalog(schema.ROOT/"space_catalog.json")
        providers,external,warnings=space.discover(root)
        events.update(extra)
        base.update(metrics)
        for key,metric in external.items():
            if key in base:
                warnings.append(f"Duplicate metric ID {key}.")
            else:
                base[key]=metric
        events.update({key:event for key,event in providers.items() if key not in events})
        base["angle"]=dict(base["angle"],field="angle_vertical")
        _catalogs[root]=(events,base,warnings)
    return _catalogs[root]


def enum(key, rows):
    return _items.setdefault((key,tuple(rows)),[
        (identifier,label,detail,(crc32(identifier.encode())&0x7fffffff) or 1)
        for identifier,label,detail in rows])


def event_items(_self,context):
    return enum("event",[(key,e["label"],"") for key,e in catalog(context.scene)[0].items()
                         if e["mode"]=="event" or key=="thermal"])


def available(settings,scene):
    return [(id,m) for id,m in catalog(scene)[1].items() if settings.event in m["events"]
            and (settings.method=="MAPPING" or m.get("source")!="live")]


def metric_items(settings,context):
    used={i.name for i in settings.inputs}
    return enum("input",[("unset","Select a metric","")]+[
        (id,f"{m.get('group','Contact')} / {m['label']}",m["unit"])
        for id,m in available(settings,context.scene) if id not in used])


def category_items(item,context):
    desc=catalog(context.scene)[1].get(item.name,{})
    return enum("category",[(label,label,"") for label in desc.get("categories",[])])


def category_gate_items(binding,context):
    desc=catalog(context.scene)[1].get(binding.space_gate,{})
    return enum("gate",[(label,label,"") for label in desc.get("categories",[])])


def publisher_items(settings,context):
    metrics=catalog(context.scene)[1]
    ids={metrics.get(i.name,{}).get("provider") for i in settings.inputs}
    return [("local","This mod","",0)]+enum("publisher",[(id,id,"") for id in sorted(ids-{None})])


def selected_inputs(settings,scene):
    selected=[]
    all_metrics=dict(available(settings,scene))
    for item in settings.inputs:
        m=all_metrics.get(item.name)
        if not m:
            raise ValueError(f"Missing registered metric {item.name}.")
        kind=m.get("type","scalar")
        n=dict(id=item.name,type=kind,field=m["field"],source=m.get("source","event"))
        if kind=="category":
            n["categories"]=m["categories"]
        else:
            n["min"],n["max"]=m["min"],m["max"]
        if m.get("provider"):
            n["provider"]=m["provider"]
        selected.append(n)
    return selected


def input_value(item, desc):
    if desc["type"]=="category":
        return item.category
    if desc["type"]=="vector":
        return list(item.vector)
    return item.scalar


def author_model(context):
    model=context.scene.physicanim_model or context.object
    return model if model and model.type=="MESH" else None


def valid_envelope(t):
    return 0<=t[0]<=2 and 0<=t[1]<=2 and .03<=t[2]<=8 and .25<=t[3]<=4


def make_recipe(context, model, mod_id):
    from . import find_curve, target_for
    settings=model.physicanim_space
    mapping=settings.method=="MAPPING"
    inputs=selected_inputs(settings,context.scene)
    if not settings.neutral or not inputs:
        raise ValueError("Record a neutral model and add the physical inputs.")
    if not mapping and not settings.states:
        raise ValueError("Add metrics and capture at least one pose.")
    records=settings.states if not mapping or settings.pose_layer else ()
    if len(records)*(sum(3 if i["type"]=="vector" else 1 for i in inputs))>8192:
        raise ValueError("Reduce the number of captured states to fit the runtime budget.")
    states=[json.loads(state.data) for state in records]
    slots={key for s in states for key in s["pose"]}
    channels=[]
    bounds={}
    indices={d["id"]:i for i,d in enumerate(inputs,1)}
    for channel in model.physicanim.channels:
        idx=indices.get(channel.metric)
        if idx is None or inputs[idx-1]["type"]=="category":
            raise ValueError(f"Add {channel.metric} to the space before exporting its curve.")
        if target_for(model,channel) is None:
            raise ValueError("A curve refers to a missing pose target.")
        curve=find_curve(model,channel)
        if curve is None:
            raise ValueError("A reaction is missing its F-Curve.")
        kind=channel.kind
        if kind in {"rotation","dust"} and not mapping:
            raise ValueError("This curve target is available in Mapping mode.")
        axis,sign=("x",1) if kind in {"morph","dust"} else schema.GLTF_AXES[channel.axis]
        kind="morph_offset" if kind=="morph" else kind
        slot=space.key_for(kind,channel.target if kind in {"morph_offset","bone","bone_translation"} else "",axis)
        slots.add(slot)
        if channel.space_mix=="multiply":
            keys=schema.bake(curve,"mapping_factor" if mapping else "factor",mapping)
        else:
            keys=[(x,y*sign) for x,y in schema.bake(curve,kind,mapping)]
        row=dict(input=idx,keys=keys,mix=channel.space_mix,interpolation="linear")
        if mapping:
            row["extrapolate"]=curve.extrapolation=="LINEAR"
            if channel.mapping_bound:
                lo,hi=channel.mapping_min,channel.mapping_max
                lim_lo,lim_hi=schema.BOUNDS[kind]
                if not lim_lo<=lo<=hi<=lim_hi:
                    raise ValueError(f"{kind}: output limits must be ordered within {lim_lo}…{lim_hi}.")
                pair=(lo,hi) if sign>0 else (-hi,-lo)
                if slot in bounds and bounds[slot]!=pair:
                    raise ValueError("Use matching output limits on curves driving the same target.")
                bounds[slot]=pair
        if inputs[idx-1]["type"]=="vector":
            row["component"]="XYZ".index(channel.space_component)+1
        if channel.space_gate:
            gate=indices.get(channel.space_gate)
            if not gate or inputs[gate-1]["type"]=="vector":
                raise ValueError("Choose a scalar or categorical condition from the space.")
            if inputs[gate-1]["type"]=="category":
                if channel.space_category not in inputs[gate-1]["categories"]:
                    raise ValueError("Choose a category for the curve condition.")
                row["threshold"]=channel.space_category
            else:
                row["threshold"]=channel.space_threshold
            row["gate"]=gate
        channels.append((slot,row))
    if not slots:
        raise ValueError("Capture at least one visible change or effect.")
    keys=sorted(slots)
    target_indices={key:i for i,key in enumerate(keys,1)}
    rows=[dict(row,target=target_indices[key]) for key,row in channels]
    if len(states)*(sum(3 if i["type"]=="vector" else 1 for i in inputs)+len(keys))+12*len(rows)>8192:
        raise ValueError("Pose interpolation exceeds the runtime work budget. Use fewer captured states or animated targets.")
    samples=[]
    for record,raw in zip(records,states):
        if not mapping and not valid_envelope(record.envelope):
            raise ValueError(f"{record.name}: use attack/hold 0–2 s, decay 0.03–8 s and falloff 0.25–4.")
        samples.append(dict(at=[raw["at"][i["id"]] for i in inputs],
                            pose=[raw["pose"].get(key,0) for key in keys],
                            timing=[0,0,.03,1] if mapping else list(record.envelope)))
    targets=[space.target(k) for k in keys]
    for k,target in zip(keys,targets):
        if k in bounds:
            target["bounds"]=bounds[k]
    recipe=dict(version=3 if mapping else 2,nocontent_api=1,doriax="0.8.5",id=mod_id,event=settings.event,
                mode=catalog(context.scene)[0][settings.event]["mode"],domain="clamp",inputs=inputs,
                targets=targets,states=samples,curves=rows)
    if mapping and any(target["kind"]=="dust" for target in targets):
        recipe["fx_duration"]=settings.fx_duration
    if recipe["mode"]=="state" and any(i.get("provider") for i in inputs):
        raise ValueError("This state recipe can only read local body metrics.")
    if settings.publisher and settings.publisher!="local":
        if settings.publisher not in {i.get("provider") for i in inputs}:
            raise ValueError("Choose a publisher registered by a selected metric.")
        recipe["publisher"]=settings.publisher
    for key in ("material","other_material"):
        value=getattr(model.physicanim,key)
        if value:
            if not schema.token(value):
                raise ValueError("Use a NoContent material ID.")
            recipe[key]=value
    return recipe,catalog(context.scene)[1]


def preview(context,model):
    settings=model.physicanim_space
    settings.coverage=""
    recipe,_=make_recipe(context,model,"preview")
    values=[input_value(i,d) for i,d in zip(settings.inputs,recipe["inputs"])]
    try:
        pose,timing,coverage=space.evaluate(recipe,values)
    except space.UnrecordedCategory:
        space.restore(model,json.loads(settings.neutral))
        raise
    settings.coverage=json.dumps(coverage)
    mapping=recipe["version"]==3
    gain=space.envelope(settings.seconds,timing) if not mapping and recipe["mode"]=="event" else 1
    space.apply(model,json.loads(settings.neutral),recipe["targets"],[p*gain for p in pose])
    return sum(timing[:3])


def update(item,context):
    model=item.id_data
    settings=model.physicanim_space
    if settings.enabled and settings.previewing and context:
        try:
            preview(context,model)
            settings.message=""
        except (ValueError, KeyError) as error:
            settings.message=str(error)


def enable_space(settings,_context):
    if settings.enabled and not settings.is_property_set("method") and not settings.states:
        settings.method="MAPPING"


class PA_SpaceInput(bpy.types.PropertyGroup):
    scalar:FloatProperty(update=update)
    vector:FloatVectorProperty(size=3,update=update)
    category:EnumProperty(items=category_items,update=update)
    component:EnumProperty(name="Capture component",items=[(a,a,"") for a in "XYZ"],default="X")


class PA_SpaceState(bpy.types.PropertyGroup):
    data:StringProperty(options={'HIDDEN'})
    envelope:FloatVectorProperty(size=4,default=(.025,.04,.5,1.3),min=0,max=8,update=update)


class PA_SpaceSettings(bpy.types.PropertyGroup):
    enabled:BoolProperty(name="PhysicAnim controls",update=enable_space)
    method:EnumProperty(name="Method",items=[
        ("POSE","Pose Space","Blend recorded shapes and their envelopes"),
        ("MAPPING","Metric Mapping","Drive visuals from measured physical values")],default="POSE")
    pose_layer:BoolProperty(name="Add Pose Space layer",update=update)
    inputs:CollectionProperty(type=PA_SpaceInput)
    states:CollectionProperty(type=PA_SpaceState)
    input_index:IntProperty(min=0)
    state_index:IntProperty(min=0)
    candidate:EnumProperty(name="Metric",items=metric_items)
    event:EnumProperty(name="Physical event",items=event_items)
    publisher:EnumProperty(name="Event provider",items=publisher_items)
    neutral:StringProperty(options={'HIDDEN'})
    reference:StringProperty(options={'HIDDEN'})
    previewing:BoolProperty(options={'HIDDEN'})
    seconds:FloatProperty(name="Preview time (s)",min=0,max=12,default=.1,update=update)
    dust:FloatProperty(name="Dust burst",min=0,max=1)
    fx_duration:FloatProperty(name="Dust lifetime (s)",min=.03,max=8,default=.5)
    envelope:FloatVectorProperty(size=4,default=(.025,.04,.5,1.3),min=0,max=8)
    message:StringProperty(options={'SKIP_SAVE'})
    coverage:StringProperty(options={'SKIP_SAVE'})


def add_metric(context, model, metric):
    settings=model.physicanim_space
    desc=dict(available(settings,context.scene)).get(metric)
    if not desc or any(item.name==metric for item in settings.inputs):
        raise ValueError("Choose an available metric.")
    item=settings.inputs.add()
    item.name=metric
    if desc.get("type")=="category":
        item.category=desc["categories"][0]
    else:
        item.scalar=desc["min"]
        item.vector=(desc["min"],)*3
    if settings.neutral:
        references=json.loads(settings.reference or "{}")
        references.setdefault(metric,input_value(item,dict(type=desc.get("type","scalar"))))
        settings.reference=json.dumps(references)
    for state in settings.states:
        data=json.loads(state.data)
        data["at"].setdefault(metric,input_value(item,dict(type=desc.get("type","scalar"))))
        state.data=json.dumps(data,ensure_ascii=False)
    settings.input_index=len(settings.inputs)-1
    return item


def capture_mapping(context,model):
    from . import find_curve, seed_curve
    s=model.physicanim_space
    if not s.neutral or not s.inputs:
        raise ValueError("Record a neutral model and add the physical inputs.")
    item=s.inputs[s.input_index]
    metric=catalog(context.scene)[1][item.name]
    kind=metric.get("type","scalar")
    if kind=="category":
        raise ValueError("Select a numeric input for Capture Pose. Use categories as curve conditions.")
    reference=json.loads(s.reference or "{}").get(item.name)
    if reference is None:
        raise ValueError("Set the input reference before capturing its pose.")
    x=input_value(item,dict(type=kind))
    component=item.component
    if kind=="vector":
        i="XYZ".index(component)
        reference,x=reference[i],x[i]
    if abs(x-reference)<1e-7*max(1,abs(x),abs(reference)):
        raise ValueError("Set the selected metric to a different value from its neutral reference.")
    recorded=space.capture(model,json.loads(s.neutral),s.dust)
    settings=model.physicanim
    captured={}
    for index,channel in enumerate(settings.channels):
        if (not channel.mapping_captured or channel.metric!=item.name or channel.space_mix!="add" or channel.space_gate or
                (kind=="vector" and channel.space_component!=component)):
            continue
        axis="x" if channel.kind in {"morph","dust"} else schema.GLTF_AXES[channel.axis][0]
        target="morph_offset" if channel.kind=="morph" else channel.kind
        captured[space.key_for(target,channel.target,axis)]=index
    if not recorded and not captured:
        raise ValueError("Change the model or the dust response before capturing the reference.")
    ordered=list(dict.fromkeys([*recorded,*captured]))
    for slot in ordered:
        target=space.target(slot)
        output=target["kind"]
        axis,sign=next((a,sign) for a,(gl,sign) in schema.GLTF_AXES.items() if gl==target["axis"])
        index=captured.get(slot)
        value=recorded.get(slot,0)*sign
        if index is None:
            channel=settings.channels.add()
            channel.metric=item.name
            channel.kind="morph" if output=="morph_offset" else output
            channel.target=target.get("name","")
            channel.axis=axis
            channel.space_component=component
            channel.mapping_captured=True
            curve=seed_curve(context.scene,model,channel,metric)
            curve.keyframe_points.clear()
            curve.keyframe_points.insert(reference,0).interpolation='LINEAR'
            curve.extrapolation='LINEAR'
        else:
            curve=find_curve(model,settings.channels[index])
        existing=next((key for key in curve.keyframe_points if abs(key.co.x-x)<1e-6*max(1,abs(x))),None)
        if existing:
            existing.co.y=value
        else:
            curve.keyframe_points.insert(x,value).interpolation='LINEAR'
        curve.update()
    settings.active_metric=len(settings.channels)-1


def capture(context, model):
    settings=model.physicanim_space
    if not settings.neutral:
        raise ValueError("Record the neutral pose first.")
    inputs=selected_inputs(settings,context.scene)
    if not inputs:
        raise ValueError("Add at least one metric.")
    t=settings.envelope
    if not valid_envelope(t):
        raise ValueError("Use attack/hold 0–2 s, decay 0.03–8 s and falloff 0.25–4.")
    at={d["id"]:input_value(i,d) for i,d in zip(settings.inputs,inputs)}
    pose=space.capture(model,json.loads(settings.neutral),settings.dust)
    index=next((i for i,s in enumerate(settings.states) if
                all(json.loads(s.data)["at"].get(k)==v for k,v in at.items())),len(settings.states))
    state=settings.states.add() if index==len(settings.states) else settings.states[index]
    if not state.name:
        state.name=f"Pose {index+1}"
    state.data=json.dumps(dict(at=at,pose=pose),ensure_ascii=False)
    state.envelope=settings.envelope
    settings.state_index=index


class PA_OT_space(bpy.types.Operator):
    bl_idname="physicanim.space_edit"
    bl_label="Edit PhysicAnim pose space"
    bl_options={'UNDO'}
    operation:StringProperty()

    def execute(self,context):
        model=author_model(context)
        if not model:
            return {'CANCELLED'}
        context.scene.physicanim_model=model
        s=model.physicanim_space
        try:
            if self.operation=="refresh":
                _catalogs.clear()
            elif self.operation=="neutral":
                if s.states or (s.method=="MAPPING" and model.physicanim.channels):
                    raise ValueError("Clear saved poses before replacing the neutral reference.")
                s.neutral=json.dumps(space.snapshot(model),ensure_ascii=False)
                s.reference=json.dumps({d["id"]:input_value(i,d) for i,d in zip(s.inputs,selected_inputs(s,context.scene))})
            elif self.operation=="add":
                add_metric(context,model,s.candidate)
            elif self.operation=="remove":
                s.inputs.remove(s.input_index)
                s.input_index=max(0,min(s.input_index,len(s.inputs)-1))
            elif self.operation=="capture":
                if s.method=="MAPPING":
                    capture_mapping(context,model)
                else:
                    capture(context,model)
            elif self.operation=="shape_sample":
                capture(context,model)
            elif self.operation=="input_reference":
                item=s.inputs[s.input_index]
                desc=selected_inputs(s,context.scene)[s.input_index]
                refs=json.loads(s.reference or "{}")
                refs[item.name]=input_value(item,desc)
                s.reference=json.dumps(refs)
            elif self.operation=="load_state":
                s.previewing=False
                state=s.states[s.state_index]
                raw=json.loads(state.data)
                s.envelope=state.envelope
                s.dust=raw["pose"].get(space.key_for("dust","","x"),0)
                for item,desc in zip(s.inputs,selected_inputs(s,context.scene)):
                    setattr(item,desc["type"],raw["at"][item.name])
                keys=sorted(raw["pose"])
                space.apply(model,json.loads(s.neutral),[space.target(k) for k in keys],[raw["pose"][k] for k in keys])
            elif self.operation=="remove_state":
                s.states.remove(s.state_index)
                s.state_index=max(0,min(s.state_index,len(s.states)-1))
            elif self.operation=="preview":
                preview(context,model)
                s.previewing=True
            elif self.operation=="stop":
                s.previewing=False
            elif self.operation=="restore":
                s.previewing=False
                space.restore(model,json.loads(s.neutral))
            s.message=""
        except (ValueError,KeyError,IndexError) as error:
            s.message=str(error)
            self.report({'ERROR'},str(error))
            return {'CANCELLED'}
        return {'FINISHED'}


class PA_OT_space_play(bpy.types.Operator):
    bl_idname="physicanim.space_play"
    bl_label="Play reaction"

    def invoke(self,context,event):
        model=author_model(context)
        try:
            self.duration=preview(context,model)
        except (ValueError,KeyError) as error:
            self.report({'ERROR'},str(error))
            return {'CANCELLED'}
        self.model=model
        self.model.physicanim_space.previewing=True
        self.start=time.perf_counter()
        self.timer=context.window_manager.event_timer_add(1/30,window=context.window)
        context.window_manager.modal_handler_add(self)
        return {'RUNNING_MODAL'}

    def modal(self,context,event):
        seconds=time.perf_counter()-self.start
        if event.type=='ESC' or seconds>=self.duration:
            self.model.physicanim_space.seconds=self.duration
            context.window_manager.event_timer_remove(self.timer)
            return {'FINISHED'}
        if event.type=='TIMER':
            self.model.physicanim_space.seconds=seconds
        return {'PASS_THROUGH'}


class PA_UL_space(bpy.types.UIList):
    def draw_item(self,context,layout,data,item,icon,active_data,active_propname,index):
        metrics=catalog(context.scene)[1]
        layout.label(text=metrics.get(item.name,{}).get("label",item.name))


def draw(layout,context,model):
    s=model.physicanim_space
    mapping=s.method=="MAPPING"
    layout.prop(context.scene,"physicanim_mod_catalog")
    layout.operator("physicanim.space_edit",text="Refresh catalog").operation="refresh"
    for warning in catalog(context.scene)[2][:3]:
        layout.label(text=warning,icon="ERROR")
    setup=layout.column()
    setup.enabled=not s.previewing
    setup.prop(s,"method")
    setup.prop(s,"event")
    is_event=catalog(context.scene)[0].get(s.event,{}).get("mode")=="event"
    if any(catalog(context.scene)[1].get(i.name,{}).get("provider") for i in s.inputs):
        setup.prop(s,"publisher")
    filters=setup.row(align=True)
    filters.prop(model.physicanim,"material")
    filters.prop(model.physicanim,"other_material")
    metrics=layout.column(align=True)
    row=metrics.row(align=True)
    row.enabled=not s.previewing
    row.prop(s,"candidate",text="")
    row.operator("physicanim.space_edit",text="Add Metric",icon="ADD").operation="add"
    if s.inputs:
        metrics.template_list("PA_UL_space","inputs",s,"inputs",s,"input_index",rows=min(4,len(s.inputs)))
        item=s.inputs[min(s.input_index,len(s.inputs)-1)]
        desc=catalog(context.scene)[1].get(item.name)
        if desc:
            kind=desc.get("type","scalar")
            metrics.prop(item,kind if kind!="scalar" else "scalar",text=desc["unit"])
            if mapping and kind=="vector":
                metrics.prop(item,"component")
            if mapping and kind!="category" and s.neutral and not s.previewing:
                metrics.operator("physicanim.space_edit",text="Set Input Reference").operation="input_reference"
        remove=metrics.row()
        remove.enabled=not s.previewing
        remove.operator("physicanim.space_edit",text="Remove Metric",icon="X").operation="remove"
    poses=layout.box()
    poses.label(text="Visual references" if mapping else "Control poses")
    if not s.neutral:
        poses.operator("physicanim.space_edit",text="Record Neutral").operation="neutral"
    else:
        row=poses.row(align=True)
        row.enabled=not s.previewing
        row.operator("physicanim.space_edit",text="Capture Pose").operation="capture"
        if is_event:
            row.prop(s,"dust")
        if mapping and is_event:
            poses.prop(s,"fx_duration")
        if not mapping and is_event and not s.previewing:
            for i,label in enumerate(("Capture attack (s)","Capture hold (s)","Capture decay (s)","Capture falloff")):
                poses.prop(s,"envelope",index=i,text=label)
        if mapping:
            poses.prop(s,"pose_layer")
            if s.pose_layer:
                row=poses.row()
                row.enabled=not s.previewing
                row.operator("physicanim.space_edit",text="Capture Shape Sample").operation="shape_sample"
        if s.states and (not mapping or s.pose_layer):
            poses.template_list("UI_UL_list","poses",s,"states",s,"state_index",rows=min(4,len(s.states)))
            chosen=s.states[min(s.state_index,len(s.states)-1)]
            timing=poses.row(align=True)
            timing.prop(chosen,"name",text="")
            timing.operator("physicanim.space_edit",text="Load Pose").operation="load_state"
            remove=timing.row()
            remove.enabled=not s.previewing
            remove.operator("physicanim.space_edit",text="",icon="X").operation="remove_state"
            if is_event and not mapping:
                for i,label in enumerate(("Attack (s)","Hold (s)","Decay (s)","Falloff")):
                    poses.prop(chosen,"envelope",index=i,text=label)
                poses.prop(s,"seconds",slider=True)
        if s.states or (mapping and model.physicanim.channels):
            row=poses.row(align=True)
            if is_event and not mapping:
                row.operator("physicanim.space_play")
            row.operator("physicanim.space_edit",text="Edit Pose" if s.previewing else "Preview Pose").operation="stop" if s.previewing else "preview"
        poses.operator("physicanim.space_edit",text="Restore Neutral").operation="restore"
    if s.previewing and s.coverage and not s.message and (not mapping or s.pose_layer):
        coverage=json.loads(s.coverage)
        info=layout.box()
        clipped=coverage["clipped"]
        if clipped:
            info.label(text="Pose layer outside sample range" if mapping else "Outside recorded range",icon="INFO")
            all_metrics=catalog(context.scene)[1]
            def format_value(v):
                return ", ".join(f"{n:.3g}" for n in v) if isinstance(v,list) else f"{v:.4g}"
            for id,source,value in clipped[:4]:
                desc=all_metrics[id]
                info.label(text=desc["label"])
                info.label(text=f"{format_value(source)} → {format_value(value)} {desc['unit']}")
            if len(clipped)>4:
                info.label(text=f"{len(clipped)-4} more metrics outside range")
        elif coverage["weights"]:
            info.label(text="Recorded sample" if coverage["exact"] else "Blend of control poses")
        else:
            info.label(text="Mapping curves active for this combination")
        weights=coverage["weights"]
        for index,weight in weights[:3]:
            info.label(text=f"{weight:.1%}  {s.states[index].name}")
        if len(weights)>3:
            other=sum(w for _,w in weights[3:])
            info.label(text=f"{other:.1%}  Other poses")
    if s.message:
        layout.label(text=s.message,icon="ERROR")


CLASSES=(PA_SpaceInput,PA_SpaceState,PA_SpaceSettings,PA_OT_space,PA_OT_space_play,PA_UL_space)


def register():
    for cls in CLASSES:
        bpy.utils.register_class(cls)
    bpy.types.Object.physicanim_space=PointerProperty(type=PA_SpaceSettings)
    bpy.types.Scene.physicanim_mod_catalog=StringProperty(name="NoContent mods",subtype="DIR_PATH")


def unregister():
    del bpy.types.Scene.physicanim_mod_catalog
    del bpy.types.Object.physicanim_space
    for cls in reversed(CLASSES):
        bpy.utils.unregister_class(cls)
    _catalogs.clear()
    _items.clear()
