"""Opt-in floating scene output and display transform; legacy branch is retained."""
from pathlib import Path
import re,json,hashlib,os
from build_world_gi import sdat,run

def patch_color_pipeline(source, shader, vulkan, sky):
    j, vk = shader, vulkan
    st = j['stages'][1]
    slot=max((u['slot'] for stage in j['stages'] for u in stage['uniformBlocks']),default=-1)+1
    binding=max((u['binding'] for stage in j['stages'] for u in stage['uniformBlocks']),default=-1)+1
    assert slot<16
    st['uniformBlocks'].append(dict(name='u_nc_colorPipeline',instanceName='ncColor',set=0,binding=binding,slot=slot,sizeBytes=16,flattened=1,uniforms=[dict(name='ncColor.values',type=3,arrayCount=1,offset=0)]))
    declaration=(f'layout(set=0,binding={binding},std140) uniform u_nc_colorPipeline {{vec4 values;}} ncColor;\n#define NC_COLOR ncColor.values\n' if vk else 'uniform vec4 u_nc_colorPipeline[1];\n#define NC_COLOR u_nc_colorPipeline[0]\n')
    at=re.match(r'#version[^\n]*\n(?:\s*#extension[^\n]*\n)*',source).end()
    source=source[:at]+declaration+source[at:]
    if sky:
        end=source.rfind('}')
        source=source[:end]+'''if(NC_COLOR.x>.5){vec3 c=max(frag_color.rgb,vec3(0));frag_color.rgb=mix(c/12.92,pow((c+.055)/1.055,vec3(2.4)),greaterThan(c,vec3(.04045)));}\n'''+source[end:]
    else:
        m=re.search(r'vec3 linearTosRGB\((?:inout )?vec3 (\w+)\)\s*\{',source);assert m
        source=source[:m.end()]+f'\n    if(NC_COLOR.x>.5)return clamp({m[1]},vec3(0),vec3(60000));'+source[m.end():]
        attenuation=re.search(r'float getRangeAttenuation\((?:inout )?float (\w+),\s*(?:inout )?float (\w+)\)\s*\{',source)
        if attenuation:
            range_name,distance=attenuation[1],attenuation[2]
            code=f'\n    if(NC_COLOR.x>.5)return ({range_name}>0.?max(1.-pow({distance}/{range_name},4.),0.):1.)/max(.01,{distance}*{distance});'
            source=source[:attenuation.end()]+code+source[attenuation.end():]
        # Exit before the legacy 8-bit dither/clamp. HDR dither belongs at display conversion.
        source,count=re.subn(r'(g_finalColor\s*=\s*vec4\(linearTosRGB\([^;]*?;)',r'\1\n    if(NC_COLOR.x>.5)return;',source)
        assert count==1
    return source

if __name__ == '__main__':
    root=Path(__file__).resolve().parents[1]
    sdk=Path('C:/VulkanSDK/1.4.357.0/Bin')
    work=root.parent/'NoContent-build/hdr-shaders';work.mkdir(parents=True,exist_ok=True)
    backup=root.parent/'NoContent-backups/hdr-20261026/source/assets/shaders';backup.mkdir(parents=True,exist_ok=True)
    paths=sorted(list((root/'assets/shaders').glob('mesh_*.sdat'))+list((root/'assets/shaders').glob('sky_*.sdat')))
    selected=set(json.loads(os.environ['NC_SHADER_FILTER'])) if os.environ.get('NC_SHADER_FILTER') else None
    if selected is not None:paths=[p for p in paths if p.name in selected]
    changed=[]
    state_path=work/'build-state.json'
    state=json.loads(state_path.read_text()) if state_path.exists() else {}
    next_state=dict(state) if selected is not None else {}
    for path in paths:
        j=sdat(path.read_bytes());st=j['stages'][1];vk=j['lang']==3
        if any(x['name']=='u_nc_colorPipeline' for x in st['uniformBlocks']):
            digest=hashlib.sha256(path.read_bytes()).hexdigest()
            if state.get(path.name)==digest:
                next_state[path.name]=digest;changed.append(path.name);continue
            cached=work/(path.stem+('.spv' if vk else '.frag'))
            assert cached.exists() and (st['bytecode']==cached.read_bytes() if vk else st['source']==cached.read_text()),f'{path}: HDR input changed; review before rebuilding'
            j=sdat((backup/path.name).read_bytes());st=j['stages'][1]
        if not (backup/path.name).exists():(backup/path.name).write_bytes(path.read_bytes())
        out=work/(path.stem+'.frag');binary=out.with_suffix('.spv')
        if vk:
            binary.write_bytes(st['bytecode']);run(sdk/'spirv-cross.exe',binary,'--vulkan-semantics','--version','450','--output',out);source=out.read_text()
        else:source=st['source']
        source=patch_color_pipeline(source,j,vk,path.name.startswith('sky_'))
        out.write_text(source)
        if vk:
            run(sdk/'glslangValidator.exe','-V','--target-env','vulkan1.0',out,'-o',binary);run(sdk/'spirv-val.exe','--target-env','vulkan1.0',binary);st['bytecode']=binary.read_bytes();st['source']=''
        else:run(sdk/'glslangValidator.exe','-S','frag',out);st['source']=source
        path.write_bytes(sdat(value=j));next_state[path.name]=hashlib.sha256(path.read_bytes()).hexdigest();changed.append(path.name)

    for backend in ['glsl410','spirv10']:
        vk=backend=='spirv10';j=sdat((root/'assets/shaders'/f'blit_{backend}.sdat').read_bytes());j['key']=0x4e434844;st=j['stages'][1];st['name']='hdr_tone'
        st['uniformBlocks']=[dict(name='u_hdr',instanceName='hdr',set=0,binding=0,slot=0,sizeBytes=16,flattened=1,uniforms=[dict(name='hdr.values',type=3,arrayCount=1,offset=0)])]
        st['textures']=[dict(name='u_source',set=1 if vk else 0,binding=16 if vk else 0,slot=0,type=0,samplerType=2)]
        st['samplers']=[dict(name='u_source_smp',set=1 if vk else 0,binding=48 if vk else 0,slot=0,type=2)]
        st['textureSamplerPairs']=[dict(name='u_source_u_source_smp',textureName='u_source',samplerName='u_source_smp',slot=0)]
        declaration=('layout(set=0,binding=0,std140) uniform u_hdr {vec4 values;} hdr;\n#define PARAMS hdr.values\nlayout(set=1,binding=16) uniform texture2D u_source;\nlayout(set=1,binding=48) uniform sampler u_source_smp;\n#define SOURCE sampler2D(u_source,u_source_smp)\n' if vk else 'uniform vec4 u_hdr[1];\n#define PARAMS u_hdr[0]\nuniform sampler2D u_source_u_source_smp;\n#define SOURCE u_source_u_source_smp\n')
        source=('#version 450\n' if vk else '#version 410\n')+declaration+'''layout(location=0) in vec2 v_texcoord;
    layout(location=0) out vec4 frag_color;
    void main(){vec4 sampleColor=texture(SOURCE,v_texcoord);vec3 c=max(sampleColor.rgb,vec3(0))*PARAMS.x;c=c/(vec3(1)+c);c=mix(c*12.92,1.055*pow(c,vec3(1./2.4))-.055,greaterThan(c,vec3(.0031308)));frag_color=vec4(c,sampleColor.a);}
    '''
        out=work/f'hdr_tone_{backend}.frag';out.write_text(source)
        if vk:
            binary=out.with_suffix('.spv');run(sdk/'glslangValidator.exe','-V','--target-env','vulkan1.0',out,'-o',binary);run(sdk/'spirv-val.exe','--target-env','vulkan1.0',binary);st['bytecode']=binary.read_bytes();st['source']=''
        else:run(sdk/'glslangValidator.exe','-S','frag',out);st['source']=source;st['bytecode']=b''
        path=root/'assets/shaders'/f'hdr_tone_{backend}.sdat';path.write_bytes(sdat(value=j));changed.append(path.name)
    (work/'patched.json').write_text(json.dumps(changed,indent=2));print('HDR shaders:',len(changed))
    state_path.write_text(json.dumps(next_state,indent=2))
