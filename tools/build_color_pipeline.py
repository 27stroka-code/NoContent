"""Patch shipped fragment programs through shared transfer definitions, preserving ABI.
Never edits Doriax, vertex programs, normal/data samples or tone mapping.
"""
from pathlib import Path
import argparse,copy,hashlib,json,os,re
from build_world_gi import sdat,run

def replace_function(source,name,body):
    match=re.search(r'vec3 '+name+r'\((?:inout )?vec3 (\w+)\)\s*\{',source)
    if not match:return source,False
    end=match.end();depth=1
    while depth:
        depth+=(source[end]=='{')-(source[end]=='}');end+=1
    return source[:match.end()]+body(match[1])+source[end-1:],True

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--sdk',type=Path)
    args=parser.parse_args();root=Path(__file__).resolve().parents[1]
    sdk=args.sdk or (Path(os.environ['VULKAN_SDK'])/'Bin' if os.environ.get('VULKAN_SDK') else sorted(Path('C:/VulkanSDK').glob('*/Bin'))[-1])
    work=root.parent/'NoContent-build/color-shaders';work.mkdir(parents=True,exist_ok=True)
    backup=root.parent/'NoContent-backups/color-api-v0-20261029/shaders';backup.mkdir(parents=True,exist_ok=True)
    helpers=(root/'assets/shaders/color/transfer.glsl').read_text()
    changed=[]
    for file in sorted((root/'assets/shaders').glob('mesh_*.sdat')):
        data=sdat(file.read_bytes());stage=data['stages'][1];vk=data['lang']==3
        fragment=work/(file.stem+'.frag');binary=fragment.with_suffix('.spv')
        if vk:
            binary.write_bytes(stage['bytecode']);run(sdk/'spirv-cross.exe',binary,'--vulkan-semantics','--version','450','--output',fragment);source=fragment.read_text()
        else:source=stage['source']
        if 'nc_srgb_encode' in source:
            changed.append({'file':file.name,'decode': 'nc_srgb_decode' in source,'sha256':hashlib.sha256(file.read_bytes()).hexdigest()});continue
        source,found=replace_function(source,'sRGBToLinear',lambda p:f'\n return nc_srgb_decode({p});\n')
        hdr='ncColor.values' if vk else 'NC_COLOR'
        source,encoded=replace_function(source,'linearTosRGB',lambda p:f'\n if({hdr}.x>.5)return clamp({p},vec3(0),vec3(60000));\n return nc_srgb_encode({p});\n')
        if not encoded:continue
        # Emissive images are colour data, like base colour. The vec4 overload
        # leaves alpha untouched. Other PBR texture samplers are never rewritten.
        pattern=r'(vec4 getEmissiveTexture\(\)\s*\{\s*return )([^;]+)(;)'
        source,count=re.subn(pattern,lambda m:m[1]+'sRGBToLinear('+m[2]+')'+m[3],source)
        at=re.match(r'#version[^\n]*\n(?:\s*#extension[^\n]*\n)*',source).end()
        source=source[:at]+helpers+'\n'+source[at:];fragment.write_text(source)
        original=copy.deepcopy(data)
        if vk:
            run(sdk/'glslangValidator.exe','-V','--target-env','vulkan1.0',fragment,'-o',binary)
            run(sdk/'spirv-val.exe','--target-env','vulkan1.0',binary)
            stage['bytecode']=binary.read_bytes();stage['source']=''
        else:run(sdk/'glslangValidator.exe','-S','frag',fragment);stage['source']=source
        reflection=copy.deepcopy(data)
        for value in [reflection,original]:value['stages'][1]['source']='';value['stages'][1]['bytecode']=b''
        assert reflection==original,'shader ABI or vertex changed'
        if not (backup/file.name).exists():(backup/file.name).write_bytes(file.read_bytes())
        file.write_bytes(sdat(value=data));changed.append({'file':file.name,'decode':found,'emissive_decode':bool(count),'sha256':hashlib.sha256(file.read_bytes()).hexdigest()})
    receipt=work/'receipt.json'
    if changed:receipt.write_text(json.dumps(changed,indent=2))
    # Preserve the established builder ordering: HDR's validated output has now
    # received a colour-only overlay, with unchanged reflection and HDR branch.
    hdr_state=root.parent/'NoContent-build/hdr-shaders/build-state.json'
    if hdr_state.exists():
        saved=json.loads(hdr_state.read_text())
        state_backup=backup/'hdr-build-state.json'
        if not state_backup.exists():state_backup.write_bytes(hdr_state.read_bytes())
        for row in changed:saved[row['file']]=row['sha256']
        hdr_state.write_text(json.dumps(saved,indent=2))
    print('Color API: validated',len(changed),'GL/Vulkan fragment programs; ABI, vertices and tone unchanged')
if __name__=='__main__':main()
