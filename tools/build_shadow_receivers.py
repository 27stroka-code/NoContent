"""Patch the existing shadow receiver function without changing engine or GI ABI."""
from pathlib import Path
import argparse
import re
import subprocess
from build_world_gi import sdat

def run(*args):
    subprocess.run([str(a) for a in args],check=True,capture_output=True)

def build(root, sdk, paths=None, work=None):
    root=Path(root);sdk=Path(sdk)
    work=work or root.parent/'NoContent-build'/'shadow-receivers';work.mkdir(exist_ok=True)
    replacement=(root/'assets/shaders/shadows/receiver.glsl').read_text()
    count=0
    for path in sorted(paths if paths is not None else (root/'assets/shaders').glob('*Shw*.sdat')):
        data=sdat(path.read_bytes());stage=data['stages'][1];vk=data['lang']==3
        text=stage['source'];source=work/(path.stem+'.frag');binary=source.with_suffix('.spv')
        if vk:
            binary.write_bytes(stage['bytecode'])
            run(sdk/'spirv-cross.exe',binary,'--vulkan-semantics','--version','450','--output',source)
            text=source.read_text()
        start=text.index('float shadowCalculationAux(');brace=text.index('{',start);level=1;end=brace+1
        while level:
            level+=(text[end]=='{')-(text[end]=='}');end+=1
        body=text[start:end]
        # Both original and already-patched shaders are accepted (idempotent rebuild).
        quality=re.search(r'int\s+(?:pcfRadius|radius)\s*=\s*(?:clamp\()?int\(([^)]*)\)',body)
        if not quality: raise RuntimeError('Review shadow quality uniform: '+path.name)
        quality=quality.group(1)
        text=text[:start]+replacement.replace('NC_PCF_QUALITY',quality)+text[end:]
        source.write_text(text)
        if vk:
            run(sdk/'glslangValidator.exe','-V','--target-env','vulkan1.0',source,'-o',binary)
            run(sdk/'spirv-val.exe','--target-env','vulkan1.0',binary)
            stage['bytecode']=binary.read_bytes();stage['source']=''
        else:
            run(sdk/'glslangValidator.exe','-S','frag',source);stage['source']=text
        path.write_bytes(sdat(value=data));count+=1
    if not count: raise RuntimeError('No shadow shaders found')
    print('Built receiver-plane shadow shaders:',count)

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('--root',type=Path,default=Path(__file__).resolve().parents[1]);p.add_argument('--sdk',type=Path,default=Path('C:/VulkanSDK/1.4.357.0/Bin'))
    a=p.parse_args();build(a.root,a.sdk)
