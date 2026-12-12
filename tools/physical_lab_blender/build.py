import argparse
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile


if __name__=="__main__":
    cli=argparse.ArgumentParser(description="Build the Blender 5.0 Physical Lab add-on.")
    cli.add_argument("archive",type=Path)
    target=cli.parse_args().archive
    package=Path(__file__).parent/"physical_lab"
    with ZipFile(target,"w",ZIP_DEFLATED) as out:
        for name in ("__init__.py","ui.py","bench.py","lab.lua"):
            out.write(package/name,f"physical_lab/{name}")
