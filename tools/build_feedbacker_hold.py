"""Bake the end of the strike into a separate mod viewmodel; no engine-specific hold code."""
import bisect
import copy
import json
import math
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def bake(time=.18):
    source = ROOT / "mods/ultrakill/models/leftarm.glb"
    data = source.read_bytes()
    size = struct.unpack_from("<I", data, 12)[0]
    model = json.loads(data[20:20 + size])
    binary_offset = 20 + size
    binary_size = struct.unpack_from("<I", data, binary_offset)[0]
    binary = data[binary_offset + 8:binary_offset + 8 + binary_size]

    def values(index):
        accessor = model["accessors"][index]
        view = model["bufferViews"][accessor["bufferView"]]
        count = {"SCALAR": 1, "VEC3": 3, "VEC4": 4}[accessor["type"]]
        assert accessor["componentType"] == 5126
        start = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
        return [struct.unpack_from("<" + "f" * count, binary, start + i * count * 4)
                for i in range(accessor["count"])]

    animation = next(a for a in model["animations"] if a["name"] == "punch")
    def accessor(rows, kind):
        nonlocal binary
        binary += b"\0" * (-len(binary) % 4)
        offset = len(binary)
        for row in rows:
            binary += struct.pack("<" + "f" * len(row), *row)
        view = len(model["bufferViews"])
        model["bufferViews"].append({"buffer": 0, "byteOffset": offset, "byteLength": len(binary)-offset})
        result = len(model["accessors"])
        model["accessors"].append({"bufferView": view, "componentType": 5126, "count": len(rows), "type": kind,
                                   "min": [min(row[i] for row in rows) for i in range(len(rows[0]))],
                                   "max": [max(row[i] for row in rows) for i in range(len(rows[0]))]})
        return result
    idle = {"name": "idle", "channels": [], "samplers": []}
    hold_time_accessor = accessor([[0.], [1.]], "SCALAR")
    def track(clip, node, kind, value):
        clip["channels"].append({"sampler": len(clip["samplers"]), "target": {"node": node, "path": kind}})
        clip["samplers"].append({"input": hold_time_accessor, "output": accessor([value, value], "VEC4" if kind == "rotation" else "VEC3"), "interpolation": "LINEAR"})
    for channel in animation["channels"]:
        sampler = animation["samplers"][channel["sampler"]]
        times = [v[0] for v in values(sampler["input"])]
        samples = values(sampler["output"])
        assert sampler.get("interpolation", "LINEAR") in ("LINEAR", "STEP")
        i = min(max(0, bisect.bisect_right(times, time) - 1), len(times) - 1)
        j = min(i + 1, len(times) - 1)
        factor = 0 if i == j else (time - times[i]) / (times[j] - times[i])
        if sampler.get("interpolation") == "STEP":
            factor = 0
        a, b = samples[i], samples[j]
        kind = channel["target"]["path"]
        if kind == "rotation" and sum(x*y for x, y in zip(a, b)) < 0:
            b = [-v for v in b]
        value = [x + (y - x) * factor for x, y in zip(a, b)]
        if kind == "rotation":
            norm = math.sqrt(sum(v*v for v in value))
            value = [v/norm for v in value]
        track(idle, channel["target"]["node"], kind, value)
    # Doriax rebuilds a skin's bind pose from inverse-bind matrices at import.
    # A real constant clip preserves the authored strike instead of that bind pose.
    placement = model["scenes"][0]["nodes"][0]
    track(idle, placement, "translation", [1., -1.6, .5])
    track(animation, placement, "translation", [0., 0., 0.])
    model["animations"] = [animation, idle]
    model["buffers"][0]["byteLength"] = len(binary)
    model.setdefault("asset", {})["extras"] = {"hold_pose": "Feedbacker strike", "source_seconds": time}
    header = json.dumps(model, separators=(",", ":")).encode()
    header += b" " * (-len(header) % 4)
    binary += b"\0" * (-len(binary) % 4)
    result = struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(header) + 8 + len(binary))
    result += struct.pack("<II", len(header), 0x4E4F534A) + header
    result += struct.pack("<II", len(binary), 0x004E4942) + binary
    (source.parent / "leftarm-hold.glb").write_bytes(result)
    prefabs_path = ROOT / "mods/ultrakill/server/prefabs.json"
    prefabs = json.loads(prefabs_path.read_text(encoding="utf-8"))
    held = copy.deepcopy(prefabs["ultrakill.feedbacker"])
    held["label"] = "Feedbacker holding offhand item"
    held["view_model"] = "models/leftarm-hold.glb"
    prefabs["ultrakill.feedbacker_hold"] = held
    prefabs_path.write_text(json.dumps(prefabs, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    manifest_path = ROOT / "mods/ultrakill/manifest.json"
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    if "ultrakill.feedbacker_hold" not in manifest["content"]:
        manifest["content"].append("ultrakill.feedbacker_hold")
    manifest_path.write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"Baked strike hold at {time:.2f} s: {len(result)} bytes")


if __name__ == "__main__":
    bake()
