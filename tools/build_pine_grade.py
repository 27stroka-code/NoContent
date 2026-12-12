"""Build the Pine SDR display pass for OpenGL and Vulkan."""
from pathlib import Path
import subprocess

from build_world_gi import sdat

root = Path(__file__).resolve().parents[1]
assets = root / 'assets/shaders'
sdk = Path('C:/VulkanSDK/1.4.357.0/Bin')
work = root.parent / 'NoContent-build/pine-grade-shaders'
work.mkdir(exist_ok=True)
fragment = (assets / 'atmosphere/pine_grade.glsl').read_text(encoding='utf-8')

def build(backend, glass):
    name = 'workspace_glass' if glass else 'pine_grade'
    vulkan = backend == 'spirv10'
    template = sdat((assets / f'blit_{backend}.sdat').read_bytes())
    template['key'] = 0x4e434757 if glass else 0x4e435047
    stage = template['stages'][1]
    stage['name'] = name
    stage['uniformBlocks'] = []
    stage['textures'] = [dict(name='u_source', set=int(vulkan), binding=16 if vulkan else 0,
                              slot=0, type=0, samplerType=2)]
    stage['samplers'] = [dict(name='u_source_smp', set=int(vulkan), binding=48 if vulkan else 0,
                              slot=0, type=2)]
    stage['textureSamplerPairs'] = [dict(name='u_source_u_source_smp',
        textureName='u_source', samplerName='u_source_smp', slot=0)]
    declarations = ('#version 450\nlayout(set=1,binding=16) uniform texture2D u_source;\n'
                    'layout(set=1,binding=48) uniform sampler u_source_smp;\n'
                    '#define SOURCE sampler2D(u_source,u_source_smp)\n' if vulkan else
                    '#version 410\nuniform sampler2D u_source_u_source_smp;\n'
                    '#define SOURCE u_source_u_source_smp\n')
    source = declarations + ('layout(location=0) in vec2 v_texcoord;\n'
                              'layout(location=0) out vec4 frag_color;\n') + fragment
    if glass:
        stage['uniformBlocks'] = [dict(name='u_workspace',instanceName='pane',set=0,binding=0,
            slot=0,sizeBytes=336,flattened=1,uniforms=[dict(name='pane.values',type=3,arrayCount=21,offset=0)])]
        params = ('#define NC_VK\nlayout(set=0,binding=0,std140) uniform u_workspace {vec4 values[21];} pane;\n#define GLASS pane.values\n'
                  if vulkan else 'uniform vec4 u_workspace[21];\n#define GLASS u_workspace\n')
        fn = (assets/'atmosphere/workspace_glass.glsl').read_text(encoding='utf-8')
        source = source.replace('void main()',params+fn+'\nvoid main()').replace('vec3 linearColor = pow',
            'source.rgb = workspaceGlass(source.rgb, v_texcoord);\n    vec3 linearColor = pow')
    path = work / f'{name}_{backend}.frag'
    path.write_text(source, encoding='utf-8')
    compiler = sdk / 'glslangValidator.exe'
    if vulkan:
        binary = path.with_suffix('.spv')
        subprocess.run([compiler, '-V', '--target-env', 'vulkan1.0', path, '-o', binary], check=True)
        subprocess.run([sdk / 'spirv-val.exe', '--target-env', 'vulkan1.0', binary], check=True)
        stage.update(source='', bytecode=binary.read_bytes())
    else:
        subprocess.run([compiler, '-S', 'frag', path], check=True)
        stage.update(source=source, bytecode=b'')
    (assets / f'{name}_{backend}.sdat').write_bytes(sdat(value=template))

for backend in ('glsl410','spirv10'):
    build(backend,False)
    build(backend,True)
