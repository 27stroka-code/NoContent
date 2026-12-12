"""Add optional light-space geometry metadata; keep normal depth/alpha discard."""
from pathlib import Path
import re,subprocess
from build_world_gi import sdat

def build(root=Path(__file__).resolve().parents[1], sdk=Path('C:/VulkanSDK/1.4.357.0/Bin'), work=None):
    work=work or root.parent/'NoContent-build/shadow-size-shaders';work.mkdir(exist_ok=True)
    for path in sorted((root/'assets/shaders').glob('depth*.sdat')):
        j=sdat(path.read_bytes());st=j['stages'][1]
        existing=next((u for u in st['uniformBlocks'] if u['name']=='u_nc_shadowCaster'),None)
        slot=existing['slot'] if existing else max((u['slot'] for stage in j['stages'] for u in stage['uniformBlocks']),default=-1)+1
        assert slot<16
        vk=j['lang']==3;source=work/(path.stem+'.frag');binary=source.with_suffix('.spv')
        if vk:
            binary.write_bytes(st['bytecode'])
            subprocess.run([str(sdk/'spirv-cross.exe'),str(binary),'--vulkan-semantics','--version','450','--output',str(source)],check=True,capture_output=True)
            text=source.read_text(encoding='utf-8')
            declaration=f'layout(set=0,binding={slot},std140) uniform u_nc_shadowCaster {{vec4 value;}} ncShadowCaster;\n#define NC_CASTER ncShadowCaster.value\n'
        else:
            text=st['source'];declaration='uniform vec4 u_nc_shadowCaster[1];\n#define NC_CASTER u_nc_shadowCaster[0]\n'
        if 'ncPackLightDepth' in text:continue
        if existing:
            # Upgrade the old metadata wrapper without nesting another main or
            # changing the uniform ABI used by ordinary/third-party depth draws.
            start=re.search(r'\bvoid\s+main\s*\(\s*\)',text);assert start,path
            brace=text.index('{',start.end());end=brace+1;level=1
            while level:
                level+=(text[end]=='{')-(text[end]=='}');end+=1
            text=text[:start.start()]+text[end:]
            if vk:
                at=text.index('\n')+1;text=text[:at]+'#define NC_CASTER ncShadowCaster.value\n'+text[at:]
        else:
            text,count=re.subn(r'\bvoid\s+main\s*\(\s*\)', 'void ncDepthMain()',text)
            assert count==1,path
            at=text.index('\n')+1;text=text[:at]+declaration+text[at:]
        text+='''
vec2 ncPackLightDepth(float depth){
    vec2 encoded=fract(min(depth,1.-1./65535.)*vec2(1.,255.));
    encoded.x-=encoded.y/255.;return encoded;
}
void main(){
    ncDepthMain();
    if(NC_CASTER.w>2.5)frag_color=vec4(NC_CASTER.xyz,1.);
    else if(NC_CASTER.w>1.5)frag_color=vec4(NC_CASTER.x,ncPackLightDepth(gl_FragCoord.z),1.);
    else if(NC_CASTER.w>.5)frag_color=vec4(vec3(NC_CASTER.x),1.);
}
'''
        source.write_text(text,encoding='utf-8')
        if not existing:st['uniformBlocks'].append(dict(name='u_nc_shadowCaster',instanceName='ncShadowCaster',set=0,binding=slot,slot=slot,sizeBytes=16,flattened=1,uniforms=[dict(name='ncShadowCaster.value',type=3,arrayCount=1,offset=0)]))
        if vk:
            subprocess.run([str(sdk/'glslangValidator.exe'),'-V','--target-env','vulkan1.0',str(source),'-o',str(binary)],check=True,capture_output=True)
            subprocess.run([str(sdk/'spirv-val.exe'),'--target-env','vulkan1.0',str(binary)],check=True,capture_output=True)
            st['source']='';st['bytecode']=binary.read_bytes()
        else:
            subprocess.run([str(sdk/'glslangValidator.exe'),'-S','frag',str(source)],check=True,capture_output=True)
            st['source']=text
        path.write_bytes(sdat(value=j));print('Built caster size:',path.name,'uniform slot',slot)

if __name__=='__main__':build()
