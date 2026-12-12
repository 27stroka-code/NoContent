"""Build an installable Blender add-on zip from the bridge sources."""
from pathlib import Path
import sys
import zipfile

source = Path(__file__).resolve().parent
target = Path(sys.argv[1]).resolve()
target.parent.mkdir(parents=True, exist_ok=True)
with zipfile.ZipFile(target,'w',compression=zipfile.ZIP_DEFLATED) as bundle:
    bundle.write(source/'addon_init.py','nocontent_export/__init__.py')
    for path in ('blender_export.py','nc_import.py','gltf.py','measure.py','runtime.lua'):
        bundle.write(source/path,'nocontent_export/'+path)
print(target)
