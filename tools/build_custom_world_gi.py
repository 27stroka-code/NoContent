"""Add diffuse GI to current custom-world PBR variants without regenerating them."""
from pathlib import Path
import json,re
from build_world_gi import sdat,run


def build():
    root=Path(__file__).resolve().parents[1];sdk=Path('C:/VulkanSDK/1.4.357.0/Bin')
    work=root.parent/'NoContent-build/custom-world-gi-shaders';work.mkdir(exist_ok=True)
    backup=root.parent/'NoContent-backups/custom-world-gi-20261025/source/assets/shaders';backup.mkdir(parents=True,exist_ok=True)
    body=(root/'assets/shaders/world-gi/sample.glsl').read_text()+'\n'+(root/'assets/shaders/world-gi/screen.glsl').read_text()
    paths=[p for p in (root/'assets/shaders').glob('mesh_*.sdat') if 'Puc' in p.name and 'Nor' in p.name]
    changed=[]
    for path in sorted(paths):
        j=sdat(path.read_bytes());st=j['stages'][1];vk=j['lang']==3
        if not (backup/path.name).exists():(backup/path.name).write_bytes(path.read_bytes())
        if any(x['name']=='u_fs_worldGI' for x in st['uniformBlocks']):
            if vk:
                temp=work/(path.stem+'.spv');temp.write_bytes(st['bytecode']);out=work/(path.stem+'.frag')
                run(sdk/'spirv-cross.exe',temp,'--vulkan-semantics','--version','450','--output',out);source=out.read_text()
            else:source=st['source']
            start=source.index('vec3 ncWorldIrradiance(');brace=source.index('{',start);end=brace+1;level=1
            while level:level+=(source[end]=='{')-(source[end]=='}');end+=1
            # Refresh only this shared function, preserving material effects,
            # HDR bindings, shadow receivers and the existing reflected ABI.
            function=body[body.index('vec3 ncWorldIrradiance('):body.index('// Screen buffers')].strip()
            source=source[:start]+function+source[end:]
            if '#define GI_PARAMS' not in source:
                instance=re.search(r'uniform u_fs_worldGI\s*\{[^}]*\}\s*(\w+)\s*;',source,re.S).group(1)
                source=source[:source.index('\n')+1]+'#define GI_PARAMS '+instance+'.values\n'+source[source.index('\n')+1:]
            if vk:
                out.write_text(source);run(sdk/'glslangValidator.exe','-V','--target-env','vulkan1.0',out,'-o',temp);run(sdk/'spirv-val.exe','--target-env','vulkan1.0',temp);st['bytecode']=temp.read_bytes();st['source']=''
            else:
                out=work/(path.stem+'.frag');out.write_text(source);run(sdk/'glslangValidator.exe','-S','frag',out);st['source']=source
            path.write_bytes(sdat(value=j));changed.append(path.name);continue
        inject(root,work,sdk,path,j,st,vk,body)
        changed.append(path.name)
    (work/'patched.json').write_text(json.dumps(changed,indent=2))
    print('Custom-world GI shader variants:',len(changed))


def inject(root,work,sdk,path,j,st,vk,body):
    slot=max(ub['slot'] for stage in j['stages'] for ub in stage['uniformBlocks'])+1
    binding=max(x['binding'] for x in st['uniformBlocks'])+1
    ts=max([x['slot'] for stage in j['stages'] for x in stage['textures']]+[-1])+1
    ss=max([x['slot'] for stage in j['stages'] for x in stage['samplers']]+[-1])+1
    ps=max([x['slot'] for stage in j['stages'] for x in stage['textureSamplerPairs']]+[-1])+1
    tb=max([x['binding'] for x in st['textures']]+[15 if vk else -1])+1;sb=max([x['binding'] for x in st['samplers']]+[47 if vk else -1])+1
    assert slot<16 and ts<16 and ss<16
    st['uniformBlocks'].append(dict(name='u_fs_worldGI',instanceName='giData',set=0,binding=binding,slot=slot,sizeBytes=272,flattened=1,uniforms=[dict(name='giData.values',type=3,arrayCount=17,offset=0)]))
    st['textures'].append(dict(name='u_worldGI',set=1 if vk else 0,binding=tb,slot=ts,type=0,samplerType=2))
    st['samplers'].append(dict(name='u_worldGI_smp',set=1 if vk else 0,binding=sb,slot=ss,type=2))
    st['textureSamplerPairs'].append(dict(name='u_worldGI_u_worldGI_smp',textureName='u_worldGI',samplerName='u_worldGI_smp',slot=ps))
    if vk:
        temp=work/(path.stem+'.spv');temp.write_bytes(st['bytecode']);out=work/(path.stem+'.frag')
        run(sdk/'spirv-cross.exe',temp,'--vulkan-semantics','--version','450','--output',out)
        source=out.read_text();declarations=f'layout(set=0,binding={binding},std140) uniform u_fs_worldGI {{vec4 values[17];}} giData;\n#define GI_PARAMS giData.values\nlayout(set=1,binding={tb}) uniform texture2D u_worldGI;\nlayout(set=1,binding={sb}) uniform sampler u_worldGI_smp;\n#define GI_ATLAS sampler2D(u_worldGI,u_worldGI_smp)\n'
    else:
        source=st['source'];declarations='uniform vec4 u_fs_worldGI[17];\n#define GI_PARAMS u_fs_worldGI\nuniform sampler2D u_worldGI_u_worldGI_smp;\n#define GI_ATLAS u_worldGI_u_worldGI_smp\n'
    for i,(name,macro) in enumerate([('u_giDepth','GI_DEPTH'),('u_giNormal','GI_NORMAL'),('u_giFiltered','GI_FILTERED')],1):
        assert ts+i<16 and ss+i<16 and ps+i<16
        sampler=name+'_smp';pair=name+'_'+sampler
        st['textures'].append(dict(name=name,set=1 if vk else 0,binding=tb+i,slot=ts+i,type=0,samplerType=2))
        st['samplers'].append(dict(name=sampler,set=1 if vk else 0,binding=sb+i,slot=ss+i,type=2))
        st['textureSamplerPairs'].append(dict(name=pair,textureName=name,samplerName=sampler,slot=ps+i))
        declarations+=(f'layout(set=1,binding={tb+i}) uniform texture2D {name};\nlayout(set=1,binding={sb+i}) uniform sampler {sampler};\n#define {macro} sampler2D({name},{sampler})\n' if vk else f'uniform sampler2D {pair};\n#define {macro} {pair}\n')
    assert source.count('void main()')==1 and 'vec3 f_diffuse = vec3(0.0);' in source
    source=source.replace('void main()',declarations+body+'\nvoid main()').replace('vec3 f_diffuse = vec3(0.0);','vec3 f_diffuse = ncGIFilteredIrradiance(v_position,n) * materialInfo.albedoColor / 3.14159265359;')
    outputs=re.findall(r'g_finalColor = vec4\(linearTosRGB\([A-Za-z0-9_]+\), baseColor\.w\);',source)
    assert len(outputs)==1,'Review the PBR output contract before adding quantization dither'
    output=outputs[0]
    source=source.replace(output,output+'\n    g_finalColor.rgb=clamp(g_finalColor.rgb+vec3(ncGIQuantizationDither(gl_FragCoord.xy)),vec3(0.0),vec3(1.0));')
    if vk:
        out.write_text(source);run(sdk/'glslangValidator.exe','-V','--target-env','vulkan1.0',out,'-o',temp);run(sdk/'spirv-val.exe','--target-env','vulkan1.0',temp);st['bytecode']=temp.read_bytes()
    else:st['source']=source
    path.write_bytes(sdat(value=j))

if __name__=='__main__':build()
