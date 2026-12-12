"""Build the shared OpenGL/Vulkan cloud projection pass."""
from pathlib import Path
import subprocess

from build_world_gi import sdat


ROOT = Path(__file__).resolve().parents[1]
SDK = Path("C:/VulkanSDK/1.4.357.0/Bin")
WORK = ROOT.parent / "NoContent-build/cloud-projection"
SHADERS = ROOT / "assets/shaders"
KEY = 0x4E43434C


def build(backend):
    vulkan = backend == "spirv10"
    program = sdat((SHADERS / f"blit_{backend}.sdat").read_bytes())
    program["key"] = KEY
    stage = program["stages"][1]
    stage["name"] = "cloud_projection"
    stage["uniformBlocks"] = [
        dict(name="u_cloudProjection", instanceName="cloudProjection", set=0,
             binding=0, slot=0, sizeBytes=192, flattened=1,
             uniforms=[dict(name="cloudProjection.values", type=3, arrayCount=12, offset=0)])
    ]
    for field in ("textures", "samplers", "textureSamplerPairs"):
        stage[field] = []
    if vulkan:
        declarations = (
            "#version 450\n"
            "layout(set=0,binding=0,std140) uniform u_cloudProjection {vec4 values[12];} cloudProjection;\n"
            "#define PARAMS cloudProjection.values\n#define IS_VULKAN\n"
        )
    else:
        declarations = "#version 410\nuniform vec4 u_cloudProjection[12];\n#define PARAMS u_cloudProjection\n"

    for slot, macro in enumerate(("CURRENT", "DEPTH", "SHADOW")):
        texture = "u_" + macro.lower()
        sampler = texture + "_smp"
        pair = texture + "_" + sampler
        comparison = macro == "SHADOW"
        texture_binding = 16 + slot if vulkan else slot
        sampler_binding = 48 + slot if vulkan else slot
        stage["textures"].append(dict(name=texture, set=int(vulkan), binding=texture_binding,
                                      slot=slot, type=0, samplerType=3 if comparison else 2))
        stage["samplers"].append(dict(name=sampler, set=int(vulkan), binding=sampler_binding,
                                     slot=slot, type=0 if comparison else 2))
        stage["textureSamplerPairs"].append(dict(name=pair, textureName=texture, samplerName=sampler, slot=slot))
        sampler_type = "sampler2DShadow" if comparison else "sampler2D"
        if vulkan:
            separate = "samplerShadow" if comparison else "sampler"
            declarations += (
                f"layout(set=1,binding={texture_binding}) uniform texture2D {texture};\n"
                f"layout(set=1,binding={sampler_binding}) uniform {separate} {sampler};\n"
                f"#define {macro} {sampler_type}({texture},{sampler})\n"
            )
        else:
            declarations += f"uniform {sampler_type} {pair};\n#define {macro} {pair}\n"

    source = (declarations + "layout(location=0) in vec2 v_texcoord;\nlayout(location=0) out vec4 frag_color;\n"
              + (SHADERS / "atmosphere/cloud_projection.glsl").read_text(encoding="utf-8"))
    fragment = WORK / f"cloud_projection_{backend}.frag"
    fragment.write_text(source, encoding="utf-8")
    compiler = str(SDK / "glslangValidator.exe")
    if vulkan:
        binary = fragment.with_suffix(".spv")
        subprocess.run([compiler, "-V", "--target-env", "vulkan1.0", str(fragment), "-o", str(binary)], check=True)
        subprocess.run([str(SDK / "spirv-val.exe"), "--target-env", "vulkan1.0", str(binary)], check=True)
        stage["bytecode"], stage["source"] = binary.read_bytes(), ""
    else:
        subprocess.run([compiler, "-S", "frag", str(fragment)], check=True)
        stage["bytecode"], stage["source"] = b"", source
    (SHADERS / f"cloud_projection_{backend}.sdat").write_bytes(sdat(value=program))


if __name__ == "__main__":
    WORK.mkdir(exist_ok=True)
    for variant in ("glsl410", "spirv10"):
        build(variant)

