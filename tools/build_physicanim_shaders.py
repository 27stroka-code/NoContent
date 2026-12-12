"""Build the supported skinned and morphing world-model variants for NoContent."""
import argparse
from itertools import product
from pathlib import Path
import json
import os
import shutil
import subprocess
import sys

from build_shadow_receivers import build as build_receivers
from build_world_gi import build_mesh


ROOT = Path(__file__).resolve().parents[1]


def build(cli, sdk, receipt):
    work = ROOT.parent / "NoContent-build/physicanim-shaders"
    source = work / "doriax"
    source.mkdir(parents=True, exist_ok=True)
    shaders = ROOT / "assets/shaders"
    deformation = [("Ski",), ("Mta",), ("Mta", "Mnr"), ("Ski", "Mta"), ("Ski", "Mta", "Mnr")]
    specs = []
    for flags, (uv, fog, shadow) in product(deformation, product((False, True), repeat=3)):
        base = (["Uv1"] if uv else []) + ["Puc", "Nor"]
        if fog:
            base.append("Fog")
        if shadow:
            base.append("Shw")
        specs.append("mesh:" + ",".join(base + list(flags) + ["Aop"]))
    specs.extend("depth:" + ",".join(flags) for flags in deformation)
    command = [str(cli), "shaders", "--out", str(source), "--backend", "opengl,vulkan"]
    subprocess.run(command + [argument for spec in specs for argument in ("--shader", spec)], check=True)
    files = sorted(source.glob("*.sdat"))
    new = [path for path in files if not (shaders/path.name).exists()]
    mesh = [path for path in new if path.name.startswith("mesh_")]
    if mesh:
        build_mesh(ROOT, work, sdk, mesh)
        receivers = [shaders/path.name for path in mesh if "Shw" in path.name]
        build_receivers(ROOT, sdk, receivers, work)
        subprocess.run([sys.executable, str(ROOT/"tools/build_hdr.py")], check=True,
                       env=dict(os.environ, NC_SHADER_FILTER=json.dumps([p.name for p in mesh])))
    for path in new:
        if path.name.startswith("depth_"):
            shutil.copyfile(path, shaders/path.name)
    receipt.write_text(json.dumps([path.name for path in files], indent=2), encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, required=True)
    parser.add_argument("--sdk", type=Path, required=True, help="Vulkan SDK Bin directory")
    parser.add_argument("--receipt", type=Path, required=True)
    args = parser.parse_args()
    build(args.cli, args.sdk, args.receipt)
