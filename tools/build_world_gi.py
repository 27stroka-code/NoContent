"""Extend Doriax SDAT shaders without editing engine sources or guessing resource slots.
Requires installed Doriax CLI and Vulkan SDK (SPIRV-Cross, glslang, spirv-val).
Original reflection and all direct-light/shadow code are retained.
"""
import argparse, copy, pathlib, re, struct, subprocess

class Stream:
    def __init__(self,data=b''): self.data=bytearray(data); self.offset=0
    def n(self,fmt,value=None):
        if value is not None: self.data+=struct.pack('<'+fmt,value); return
        v=struct.unpack_from('<'+fmt,self.data,self.offset)[0];self.offset+=struct.calcsize(fmt);return v
    def string(self,value=None):
        if value is not None:
            value=value.encode();self.n('I',len(value));self.data+=value;return
        n=self.n('I');v=self.data[self.offset:self.offset+n].decode();self.offset+=n;return v
    def blob(self,value=None):
        if value is not None:self.n('I',len(value));self.data+=value;return
        n=self.n('I');v=bytes(self.data[self.offset:self.offset+n]);self.offset+=n;return v
    def record(self,fields,value=None):
        def part(t,v=None):return self.string(v) if t=='s' else self.n(t,v)
        if value is None:return {k:part(t) for k,t in fields}
        for k,t in fields:part(t,value[k])
    def records(self,fields,values=None):
        if values is None:return[self.record(fields) for _ in range(self.n('I'))]
        self.n('I',len(values))
        for v in values:self.record(fields,v)

ATTR=[('name','s'),('semanticName','s'),('semanticIndex','I'),('location','i'),('type','I')]
UB=[('name','s'),('instanceName','s'),('set','i'),('binding','i'),('slot','I'),('sizeBytes','I'),('flattened','B')]
UN=[('name','s'),('type','I'),('arrayCount','I'),('offset','I')]
SB=UB[:-1]+[('readonly','B'),('type','I')]
TEX=[('name','s'),('set','i'),('binding','i'),('slot','I'),('type','I'),('samplerType','I')]
SMP=TEX[:-1]
PAIR=[('name','s'),('textureName','s'),('samplerName','s'),('slot','I')]

def sdat(data=None,value=None):
    s=Stream(data or b'');read=value is None
    if read:
        assert s.n('I')==0x54414453
        format_version=s.n('I');assert format_version in (1,2)
        j=s.record([('key','Q'),('lang','I'),('version','I'),('es','B')]);j['stages']=[]
        for _ in range(s.n('I')):
            st=s.record([('type','I'),('name','s'),('source','s')]);st['bytecode']=s.blob();st['attributes']=s.records(ATTR);st['uniformBlocks']=[]
            for _ in range(s.n('I')):
                ub=s.record(UB);ub['uniforms']=s.records(UN);st['uniformBlocks'].append(ub)
            for k,f in [('storageBuffers',SB),('textures',TEX),('samplers',SMP),('textureSamplerPairs',PAIR)]:st[k]=s.records(f)
            j['stages'].append(st)
        if format_version>=2:
            j['parameters']=s.records([('stage','I'),('member','s'),('scope','I'),('collection','s'),('name','s'),('type','I'),('x','f'),('y','f'),('z','f'),('w','f')])
        assert s.offset==len(data);return j
    s.n('I',0x54414453);s.n('I',2 if 'parameters' in value else 1);s.record([('key','Q'),('lang','I'),('version','I'),('es','B')],value);s.n('I',len(value['stages']))
    for st in value['stages']:
        s.record([('type','I'),('name','s'),('source','s')],st);s.blob(st['bytecode']);s.records(ATTR,st['attributes']);s.n('I',len(st['uniformBlocks']))
        for ub in st['uniformBlocks']:s.record(UB,ub);s.records(UN,ub['uniforms'])
        for k,f in [('storageBuffers',SB),('textures',TEX),('samplers',SMP),('textureSamplerPairs',PAIR)]:s.records(f,st[k])
    if 'parameters' in value:
        s.records([('stage','I'),('member','s'),('scope','I'),('collection','s'),('name','s'),('type','I'),('x','f'),('y','f'),('z','f'),('w','f')],value['parameters'])
    return bytes(s.data)

def run(*args):subprocess.run([str(a) for a in args],check=True,capture_output=True)
def main():
    p=argparse.ArgumentParser();p.add_argument('--root',default=str(pathlib.Path(__file__).resolve().parents[1]));p.add_argument('--sdk',default='C:/VulkanSDK/1.4.357.0');a=p.parse_args()
    root=pathlib.Path(a.root);work=root.parent/'NoContent-build'/'world-gi-shaders';work.mkdir(parents=True,exist_ok=True);sdk=pathlib.Path(a.sdk)/'Bin'
    specs=['mesh:Uv1,Puc,Shw,Nor,Vc4','mesh:Puc,Shw,Nor,Vc4','mesh:Uv1,Puc,Nor,Vc4','mesh:Puc,Nor,Vc4']
    run('C:/Doriax/doriax-editor-cmd.exe','shaders','--out',work,'--backend','opengl,vulkan',*[x for s in specs for x in ['--shader',s]])
    build_mesh(root,work,sdk,work.glob("*.sdat"))
    build_screen(root,work,sdk)
    from build_shadow_receivers import build as build_receivers
    build_receivers(root,sdk)

def build_mesh(root,work,sdk,paths):
    from build_ambient_shading import shade_ambient
    ambient=(root/'assets/shaders/shadows/ambient.glsl').read_text(encoding='utf8')
    body=(root/'assets/shaders/world-gi/sample.glsl').read_text()+'\n'+(root/'assets/shaders/world-gi/screen.glsl').read_text()
    for path in paths:
        j=sdat(path.read_bytes());st=j['stages'][1];vk=j['lang']==3
        assert not any(x['name']=='u_fs_worldGI' for x in st['uniformBlocks'])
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
        source=shade_ambient(source,ambient)
        if vk:
            out.write_text(source);run(sdk/'glslangValidator.exe','-V','--target-env','vulkan1.0',out,'-o',temp);run(sdk/'spirv-val.exe','--target-env','vulkan1.0',temp);st['bytecode']=temp.read_bytes()
        else:st['source']=source
        target=root/'assets/shaders'/path.name;target.write_bytes(sdat(value=j));assert sdat(target.read_bytes())==j
        print('World GI compiled:',target.name)

def build_screen(root,work,sdk):
    run('C:/Doriax/doriax-editor-cmd.exe','shaders','--out',root/'assets/shaders','--backend','opengl,vulkan','--shader','gbuffer','--shader','gbuffer:Nor','--shader','gbuffer:Bct','--shader','gbuffer:Bct,Nor')
    common=(root/'assets/shaders/world-gi/sample.glsl').read_text()+'\n'+(root/'assets/shaders/world-gi/screen.glsl').read_text()
    for backend in ['glsl410','spirv10']:
        vk=backend=='spirv10'
        for index,name in enumerate(['resolve','filter']):
            j=sdat((root/'assets/shaders'/f'blit_{backend}.sdat').read_bytes());j['key']=0x4e434701+index
            st=j['stages'][1];st['name']='gi_'+name;st['uniformBlocks']=[dict(name='u_fs_worldGI',instanceName='giData',set=0,binding=0,slot=0,sizeBytes=272,flattened=1,uniforms=[dict(name='giData.values',type=3,arrayCount=17,offset=0)])]
            st['textures']=[];st['samplers']=[];st['textureSamplerPairs']=[]
            declarations=('layout(set=0,binding=0,std140) uniform u_fs_worldGI {vec4 values[17];} giData;\n#define GI_PARAMS giData.values\n' if vk else 'uniform vec4 u_fs_worldGI[17];\n#define GI_PARAMS u_fs_worldGI\n')
            for slot,(tex,macro) in enumerate([('u_worldGI','GI_ATLAS'),('u_giDepth','GI_DEPTH'),('u_giNormal','GI_NORMAL'),('u_giFiltered','GI_FILTERED')]):
                smp=tex+'_smp';pair=tex+'_'+smp;tb=16+slot if vk else slot;sb=48+slot if vk else slot
                st['textures'].append(dict(name=tex,set=1 if vk else 0,binding=tb,slot=slot,type=0,samplerType=2));st['samplers'].append(dict(name=smp,set=1 if vk else 0,binding=sb,slot=slot,type=2));st['textureSamplerPairs'].append(dict(name=pair,textureName=tex,samplerName=smp,slot=slot))
                declarations+=(f'layout(set=1,binding={tb}) uniform texture2D {tex};\nlayout(set=1,binding={sb}) uniform sampler {smp};\n#define {macro} sampler2D({tex},{smp})\n' if vk else f'uniform sampler2D {pair};\n#define {macro} {pair}\n')
            source=('#version 450\n' if vk else '#version 410\n')+declarations+'layout(location=0) in vec2 v_texcoord;\nlayout(location=0) out vec4 frag_color;\n'+common+'\n'+(root/f'assets/shaders/world-gi/{name}.glsl').read_text()
            out=work/f'gi_{name}_{backend}.frag';out.write_text(source)
            if vk:
                temp=out.with_suffix('.spv');run(sdk/'glslangValidator.exe','-V','--target-env','vulkan1.0',out,'-o',temp);run(sdk/'spirv-val.exe','--target-env','vulkan1.0',temp);st['source']='';st['bytecode']=temp.read_bytes()
            else:
                run(sdk/'glslangValidator.exe','-S','frag',out);st['source']=source;st['bytecode']=b''
            target=root/'assets/shaders'/f'gi_{name}_{backend}.sdat';target.write_bytes(sdat(value=j));assert sdat(target.read_bytes())==j
            print('GPU GI filter compiled:',target.name)
if __name__=='__main__':main()
