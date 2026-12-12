"""Shared PhysicAnim JSON and data-only validation."""
import json
import math
import re
import struct
from pathlib import Path


ROOT = Path(__file__).parent
TOKEN = re.compile(r"[A-Za-z0-9_.:/-]{1,80}\Z")
MOD_ID = re.compile(r"[a-z][a-z0-9_]{0,40}\Z")
BOUNDS = {"morph": (0, 1), "morph_offset": (-1, 1), "bone": (-180, 180),
          "bone_translation": (-2, 2), "translation": (-2, 2), "rotation": (-180, 180),
          "dust": (0, 1), "factor": (0, 2), "mapping_factor": (0, 16)}
# Local Blender XYZ expressed in glTF (+Y up).
GLTF_AXES = {"X": ("x", 1), "Y": ("z", -1), "Z": ("y", 1)}


def token(value):
    return isinstance(value, str) and TOKEN.fullmatch(value) is not None


def target_name(value):
    return isinstance(value, str) and 1 <= len(value.encode("utf-8")) <= 80 and all(ord(c) >= 32 for c in value)


def finite(value):
    return type(value) in (float, int) and math.isfinite(value) and abs(value) <= 1e9


def load_catalog(path=None):
    path = Path(path) if path else ROOT / "metrics.json"
    if path.stat().st_size > 64 * 1024:
        raise ValueError("Metric catalog exceeds 64 KiB.")
    return parse_catalog(path.read_bytes())


def parse_catalog(raw):
    if len(raw)>64*1024:
        raise ValueError("Metric catalog exceeds 64 KiB.")
    data = json.loads(raw.decode("utf-8-sig"))
    if not isinstance(data, dict) or data.get("version") != 1:
        raise ValueError("Use a version 1 metric catalog.")
    events, metrics = data.get("events"), data.get("metrics")
    if not isinstance(events, list) or not isinstance(metrics, list) or not events or not metrics:
        raise ValueError("Catalog needs events and metrics.")
    for event in events:
        if (not isinstance(event, dict) or not token(event.get("id")) or
                not isinstance(event.get("label"), str) or event.get("mode") not in {"event", "state"}):
            raise ValueError("Invalid event in metric catalog.")
    event_ids = {event["id"] for event in events}
    for metric in metrics:
        if (not isinstance(metric, dict) or not token(metric.get("id")) or
                not isinstance(metric.get("label"), str) or not isinstance(metric.get("unit"), str) or
                not metric["unit"].isascii() or any(ord(char) < 32 for char in metric["unit"]) or len(metric["unit"]) > 16 or
                not isinstance(metric.get("events"), list) or not metric["events"] or
                any(not token(event) or event not in event_ids for event in metric["events"]) or
                metric.get("type","scalar") not in {"scalar","vector","category"} or
                metric.get("source","event") not in {"event","damage","event_meta","live"} or
                (metric["id"] != "angle" and not token(metric.get("field")))):
            raise ValueError("Invalid metric in catalog.")
        if metric.get("type")=="category":
            categories=metric.get("categories")
            if not isinstance(categories,list) or not categories or not all(token(item) for item in categories) or len(set(categories))!=len(categories):
                raise ValueError("Invalid categories in metric catalog.")
        elif not finite(metric.get("min")) or not finite(metric.get("max")) or metric["min"]>=metric["max"]:
            raise ValueError("Invalid metric range.")
    if len(event_ids) != len(events) or len({metric["id"] for metric in metrics}) != len(metrics):
        raise ValueError("Duplicate event or metric ID.")
    return {event["id"]: event for event in events}, {metric["id"]: metric for metric in metrics}


def bake(fcurve, kind, mapping=False):
    """Keep authored points and sample non-linear segments into the linear-key budget."""
    low, high = BOUNDS[kind]
    points = sorted((float(key.co.x), float(key.co.y)) for key in fcurve.keyframe_points)
    if not 2 <= len(points) <= 12 or any(not finite(x) or not finite(y) or not low <= y <= high for x, y in points):
        raise ValueError(f"{kind}: use 2–12 keys with outputs between {low} and {high}.")
    if any(a[0] >= b[0] for a, b in zip(points, points[1:])):
        raise ValueError("Two keys use the same input.")
    if fcurve.modifiers or (not mapping and fcurve.extrapolation!="CONSTANT"):
        raise ValueError("Remove modifiers and use supported F-Curve extrapolation.")
    if any(key.interpolation == "CONSTANT" for key in fcurve.keyframe_points[:-1]):
        raise ValueError("Use linear or smooth segments for a PhysicAnim curve.")
    if any(key.interpolation != "LINEAR" for key in fcurve.keyframe_points[:-1]):
        tolerance = (high - low) * .0075
        while True:
            samples = []
            for a, b in zip(points, points[1:]):
                for step in (1, 2, 3):
                    fraction = step / 4
                    x = a[0] + (b[0] - a[0]) * fraction
                    y = float(fcurve.evaluate(x))
                    if not finite(y) or not low <= y <= high:
                        raise ValueError(f"Curve overshoots the {kind} range. Use Auto Clamped handles.")
                    samples.append((abs(y - (a[1] + (b[1] - a[1]) * fraction)), x, y))
            error, x, y = max(samples)
            if error <= tolerance:
                break
            if len(points) >= 12:
                raise ValueError("This curve needs more than 12 samples. Simplify the handles or use Linear.")
            points.append((x, y))
            points.sort()
    return points


def glb_document(path):
    with Path(path).open("rb") as file:
        magic, version, length, json_length, kind = struct.unpack("<4sIII4s", file.read(20))
        if (magic, version, kind) != (b"glTF", 2, b"JSON") or length > 16 * 1024 * 1024 or json_length > 2 * 1024 * 1024:
            raise ValueError("Model exceeds the NoContent GLB limits.")
        return json.loads(file.read(json_length))


def verify_targets(document, recipe):
    nodes = document.get("nodes", [])
    bone_names = {nodes[joint].get("name") for skin in document.get("skins", []) for joint in skin["joints"]}
    morph_names = {name for mesh in document.get("meshes", []) for name in mesh.get("extras", {}).get("targetNames", [])}
    if any(len(skin["joints"]) > 64 for skin in document.get("skins", [])):
        raise ValueError("NoContent accepts up to 64 joints in each skin.")
    for mesh in document.get("meshes", []):
        for primitive in mesh.get("primitives", []):
            targets = primitive.get("targets", [])
            normals = any("NORMAL" in target for target in targets)
            if len(targets) > (4 if normals else 8):
                raise ValueError("Too many morph targets for NoContent. Disable morph normals for up to eight targets.")
    if any(image.get("mimeType") != "image/png" for image in document.get("images", [])):
        raise ValueError("NoContent needs embedded PNG textures. Convert or bake textures to PNG in Blender.")
    if any(material.get("alphaMode", "OPAQUE") != "OPAQUE" or material.get("extensions") or
           material.get("normalTexture") for material in document.get("materials", [])):
        raise ValueError("Use opaque Principled materials without normal maps for the current PhysicAnim shader package.")
    for mesh in document.get("meshes", []):
        for primitive in mesh.get("primitives", []):
            attributes = primitive["attributes"]
            if "NORMAL" not in attributes or any(key.startswith(("COLOR_", "TEXCOORD_1"))
                                                  or key == "TANGENT" for key in attributes):
                raise ValueError("Use normals and one UV set. Bake vertex colours into a PNG texture.")
    targets = recipe["targets"] if recipe["version"]>=2 else [curve["target"] for curve in recipe["curves"]]
    for target in targets:
        if target["kind"] in {"morph","morph_offset"} and target["name"] not in morph_names:
            raise ValueError(f"GLB is missing morph {target['name']}.")
        if target["kind"] in {"bone", "bone_translation"} and target["name"] not in bone_names:
            raise ValueError(f"GLB is missing joint {target['name']}.")
