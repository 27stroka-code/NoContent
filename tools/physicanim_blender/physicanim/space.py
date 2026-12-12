"""Sparse authored poses and data-only discovery. Mirrored by PhysicAnimSpace.lua."""
import json
import math
from pathlib import Path
from zipfile import ZipFile, BadZipFile

from mathutils import Euler, Quaternion, Vector

from . import format as schema

from .space_math import LIMITS, UnrecordedCategory, evaluate
BASIS = Quaternion((1, 0, 0), -math.pi/2)
AXES = "xyz"


def discover(folder):
    """Compatible mods register a catalog through a physics-metrics.json resource."""
    events, metrics = {}, {}
    if not folder:
        return events, metrics, []
    root = Path(folder)
    if not root.is_dir():
        return events, metrics, ["NoContent mods folder could not be opened."]
    warnings = []
    for path in sorted(root.iterdir()):
        raw = None
        manifest = None
        try:
            if path.is_dir() and (path/"manifest.json").is_file():
                file = path/"physics-metrics.json"
                if file.is_file():
                    if file.stat().st_size>64*1024:
                        raise ValueError("metric catalog exceeds 64 KiB")
                    if (path/"manifest.json").stat().st_size>64*1024:
                        raise ValueError("manifest exceeds 64 KiB")
                    raw = file.read_bytes()
                    manifest=json.loads((path/"manifest.json").read_text(encoding="utf-8-sig"))
            elif path.suffix.lower()==".zip" and path.is_file():
                with ZipFile(path) as archive:
                    members = set(archive.namelist())
                    names = [name for name in sorted(members) if name.count("/")<=1 and
                             name.rsplit("/",1)[-1]=="physics-metrics.json" and
                             name.removesuffix("physics-metrics.json")+"manifest.json" in members]
                    if len(names)>1:
                        raise ValueError("ambiguous metric catalog")
                    if names:
                        item = archive.getinfo(names[0])
                        if item.file_size>64*1024:
                            raise ValueError("metric catalog exceeds 64 KiB")
                        raw = archive.read(item)
                        entry=archive.getinfo(names[0].removesuffix("physics-metrics.json")+"manifest.json")
                        if entry.file_size>64*1024:
                            raise ValueError("manifest exceeds 64 KiB")
                        manifest=json.loads(archive.read(entry).decode("utf-8-sig"))
            if raw:
                more_events, more_metrics = schema.parse_catalog(raw)
                owner=manifest.get("id") if isinstance(manifest,dict) else None
                if not isinstance(owner,str) or not schema.MOD_ID.fullmatch(owner):
                    raise ValueError("invalid metric provider ID")
                if any(not key.startswith(owner+":") for key in more_metrics):
                    raise ValueError("external metric IDs need the provider's namespace")
                for metric in more_metrics.values():
                    metric["provider"]=owner
                if any(key in metrics for key in more_metrics):
                    raise ValueError("duplicate registered metric ID")
                metrics.update(more_metrics)
                for key, event in more_events.items():
                    events.setdefault(key, event)
        except (OSError, ValueError, BadZipFile) as error:
            warnings.append(f"{path.name}: {error}")
    return events, metrics, warnings


def rotation(obj):
    if obj.rotation_mode=="QUATERNION":
        return obj.rotation_quaternion.copy()
    if obj.rotation_mode=="AXIS_ANGLE":
        angle, *axis = obj.rotation_axis_angle
        return Quaternion(axis, angle)
    return obj.rotation_euler.to_quaternion()


def set_rotation(obj, q):
    if obj.rotation_mode=="QUATERNION":
        obj.rotation_quaternion = q
    elif obj.rotation_mode=="AXIS_ANGLE":
        axis, angle = q.to_axis_angle()
        obj.rotation_axis_angle = (angle, *axis)
    else:
        obj.rotation_euler = q.to_euler(obj.rotation_mode, obj.rotation_euler)


def shape_keys(model):
    keys = model.data.shape_keys
    return {k.name:k for k in keys.key_blocks if k!=keys.reference_key} if keys else {}


def bones(model):
    rig = model.find_armature()
    return rig.pose.bones if rig else {}


def snapshot(model):
    return {"location":list(model.location), "rotation":list(rotation(model)),
            "morphs":{name:key.value for name,key in shape_keys(model).items()},
            "bones":{bone.name:{"location":list(bone.location),"rotation":list(rotation(bone))}
                     for bone in bones(model).values()}}


def restore(model, base):
    model.location = base["location"]
    set_rotation(model, Quaternion(base["rotation"]))
    for name,key in shape_keys(model).items():
        if name in base["morphs"]:
            key.value = base["morphs"][name]
    for bone in bones(model).values():
        if bone.name in base["bones"]:
            saved = base["bones"][bone.name]
            bone.location = saved["location"]
            set_rotation(bone, Quaternion(saved["rotation"]))


def capture(model, base, dust=0):
    recorded = {}

    def store(kind, name, vector):
        for axis, value in zip(AXES, vector):
            if abs(value)>1e-6:
                if not schema.finite(value) or abs(value)>LIMITS[kind]+1e-6:
                    raise ValueError(f"{name or kind} exceeds the supported pose range.")
                recorded[key_for(kind, name, axis)] = float(value)

    def transforms(obj, origin, r_kind, p_kind, name):
        store(p_kind, name, BASIS @ (obj.location-Vector(origin["location"])))
        q = BASIS @ (Quaternion(origin["rotation"]).inverted() @ rotation(obj)) @ BASIS.inverted()
        store(r_kind, name, (math.degrees(v) for v in q.to_euler("XYZ")))

    transforms(model, base, "rotation", "translation", "")
    for name,key in shape_keys(model).items():
        if name in base["morphs"]:
            store("morph_offset", name, [key.value-base["morphs"][name]])
    for bone in bones(model).values():
        if bone.name in base["bones"]:
            transforms(bone, base["bones"][bone.name], "bone", "bone_translation", bone.name)
    if dust:
        store("dust", "", [dust])
    return recorded


def key_for(kind, name, axis):
    if name and not schema.target_name(name):
        raise ValueError("Pose target names must fit in 80 UTF-8 bytes and contain no control characters.")
    return "\t".join((kind,name,axis))


def target(key):
    kind, name, axis = key.split("\t")
    return dict(kind=kind,axis=axis,**({"name":name} if name else {}))


def apply(model, base, targets, pose):
    restore(model,base)
    grouped={}
    keys=shape_keys(model)
    rig=bones(model)
    for t,value in zip(targets,pose):
        kind,name=t["kind"],t.get("name","")
        if kind=="morph_offset":
            keys[name].value=min(1,max(0,base["morphs"][name]+value))
        elif kind!="dust":
            grouped.setdefault((kind,name),[0,0,0])[AXES.index(t["axis"])]=value
    for (kind,name),vec in grouped.items():
        obj = rig[name] if name else model
        origin = base["bones"][name] if name else base
        if kind in {"translation","bone_translation"}:
            obj.location = Vector(origin["location"]) + BASIS.inverted() @ Vector(vec)
        else:
            q = Euler(tuple(math.radians(v) for v in vec),"XYZ").to_quaternion()
            set_rotation(obj, Quaternion(origin["rotation"]) @ BASIS.inverted() @ q @ BASIS)


def envelope(age,t):
    attack,hold,decay,power=t
    if age<attack:
        return age/attack
    if age<attack+hold:
        return 1
    return max(0,1-(age-attack-hold)/decay)**power
