import argparse
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile


HERE = Path(__file__).resolve().parent
RUNTIME = HERE.parents[1] / "examples/physic-anim-editor"


def addon(path):
    with ZipFile(path, "w", ZIP_DEFLATED) as archive:
        for name in ("__init__.py", "format.py", "pack.py", "metrics.json","space.py","space_math.py","space_ui.py","space_catalog.json"):
            archive.write(HERE / "physicanim" / name, f"physicanim/{name}")
        archive.write(RUNTIME / "PhysicAnim.lua", "physicanim/runtime/PhysicAnim.lua")
        archive.write(RUNTIME / "PhysicAnimSpace.lua", "physicanim/runtime/PhysicAnimSpace.lua")
        for name in ("client.lua", "manifest.json", "clay.json", "server/prefabs.json"):
            archive.write(RUNTIME / "demo" / name, f"physicanim/runtime/{Path(name).name}")
        for name in ("space_lab.lua","space_fixture.json"):
            archive.write(HERE/name,f"physicanim/runtime/{name}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Build the installable Blender add-on.")
    parser.add_argument("archive", type=Path)
    args = parser.parse_args()
    addon(args.archive)
