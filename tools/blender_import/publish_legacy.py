"""Assemble a separate Doriax 0.7.x install, with isolated saves and test map."""
import argparse
from pathlib import Path
import shutil

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--output',type=Path,required=True)
p.add_argument('--gl',type=Path,required=True)
p.add_argument('--vk',type=Path,required=True)
p.add_argument('--assets',type=Path,required=True)
p.add_argument('--mod',type=Path,required=True)
args=p.parse_args()

out=args.output.resolve()
if out.exists():
    p.error(f'use an empty new target directory: {out}')
root=out/'NoContent'
for file in (args.gl/'NoContent.exe',args.vk/'NoContent.exe',args.gl/'NoContentDiagnostics.exe',
             args.assets/'shaders/blit_glsl410.sdat',args.assets/'shaders/blit_spirv10.sdat',
             args.mod/'manifest.json'):
    if not file.is_file():
        p.error(f'missing package resource {file}')
(root/'renderers/vulkan').mkdir(parents=True)
shutil.copy2(args.gl/'NoContent.exe',root)
shutil.copy2(args.gl/'NoContentDiagnostics.exe',root)
for script in ('Open Logs.cmd', 'NoContent_Debug.cmd'):
    shutil.copy2(Path(__file__).resolve().parents[2]/script,root)
shutil.copy2(args.vk/'NoContent.exe',root/'renderers/vulkan')
shutil.copytree(args.assets,root/'assets')
shutil.copytree(args.mod,root/'mods'/args.mod.name)
(root/'nocontent.portable').write_text('NoContent legacy Blender Import portable\n',encoding='ascii')
engine=Path('C:/Doriax/engine/libs')
licenses=root/'licenses'
licenses.mkdir()
for name in ('joltphysics','soloud','sokol','sheenbidi','box2d','harfbuzz','tinyxml2','luabridge3'):
    for basename in ('LICENSE','LICENSE.txt','COPYING'):
        file=engine/name/basename
        if file.is_file():
            shutil.copy2(file,licenses/f'{name}-{basename}')
title=out/'Play Legacy NoContent.cmd'
title.write_text('@echo off\nsetlocal\nset "NC_USERDATA=%~dp0userdata"\nstart "" "%~dp0NoContent\\NoContent.exe"\n',
                 encoding='ascii')
print(out)
