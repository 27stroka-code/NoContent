from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile
import argparse
import json


ROOT = Path(__file__).resolve().parent


def demo_files():
    template = (ROOT / "demo/client.lua").read_text(encoding="utf-8")
    runtime = (ROOT / "PhysicAnim.lua").read_text(encoding="utf-8")
    recipes = [(ROOT / "demo" / name).read_text(encoding="utf-8") for name in ("effect.json", "clay.json")]
    for recipe in recipes:
        json.loads(recipe)
    lua = "local Anim = (function()\n" + runtime + "\nend)()\n"
    lua += "local defaults = {\n" + ",\n".join(f"[==[{recipe}]==]" for recipe in recipes) + "\n}\n"
    lua += template
    return {
        "manifest.json": (ROOT / "demo/manifest.json").read_bytes(),
        "server/prefabs.json": (ROOT / "demo/server/prefabs.json").read_bytes(),
        "client/main.lua": lua.encode("utf-8"),
    }


def build(output):
    output.mkdir(parents=True, exist_ok=True)
    with ZipFile(output / "physicanim_demo.zip", "w", ZIP_DEFLATED) as archive:
        for name, data in demo_files().items():
            archive.writestr(f"physicanim_demo/{name}", data)
    with ZipFile(output / "PhysicAnimEditor.zip", "w", ZIP_DEFLATED) as archive:
        archive.write(ROOT / "README.md", "README.md")
        for name in ("PhysicAnim.lua", "PhysicAnimEditor.lua", "PhysicAnimComponent.lua", "preview.lua"):
            archive.write(ROOT / name, f"lua/{name}")
        for filename in (ROOT / "project").glob("*.yaml"):
            archive.write(filename, filename.name)
        for name in ("effect.json", "clay.json"):
            archive.write(ROOT / "demo" / name, f"recipes/{name}")


if __name__ == "__main__":
    cli = argparse.ArgumentParser()
    cli.add_argument("output", type=Path)
    build(cli.parse_args().output)
