"""Build both native SSR shader packs with NoContent's LDR color and roughness policy."""
import argparse
from itertools import product
from pathlib import Path
import re
from subprocess import CalledProcessError
from tempfile import TemporaryDirectory

from build_world_gi import sdat, run


def replace(source, old, new):
    if source.count(old) != 1:
        raise RuntimeError(f"Doriax shader interface changed near {old}")
    return source.replace(old, new)


def set_color_transfer(source, srgb):
    functions = (("sRGBToLinear", "ncSrgbToLinear"), ("linearTosRGB", "ncLinearToSrgb"))
    # Keep the reflected resource names and existing overloads.
    for name, implementation in functions:
        pattern = rf"(vec3 {name}\(vec3 (\w+)\)\s*\{{)[^}}]*\}}"
        source = re.sub(pattern, lambda match: f"{match[1]} return {implementation}({match[2]}); }}", source)
    return source.replace("\n", "\n" + srgb + "\n", 1)


def march(source):
    source = replace(source, "    vec3 R = normalize(reflect(V, n));", """
    // Broad reflection at high roughness is handled by lighting. The
    // screen-space layer adds progressively less resolved image detail.
    float reflectedDetail = 1.0 - smoothstep(0.50, 0.84, g.z);
    if (reflectedDetail <= 0.0) { frag_color = vec4(0.0); return; }
    vec3 R = normalize(reflect(V, n));""")
    source = replace(source, "float startOffset = (stepLen * ign) * jitterAmt;",
                     "float startOffset = (stepLen * ign) * jitterAmt * g.z;")
    source = replace(source, "            hitUV = uv;", """
            // An apparent hit at a depth discontinuity may just be the
            // edge of an intervening silhouette.
            if (!projectToUV(b, uv)) continue;
            float hitDepth = sampleDepth(uv);
            if (hitDepth >= 1.0) continue;
            vec3 contact = reconstructViewPos(uv, hitDepth);
            if (abs(contact.z - b.z) > thickness || length(contact - P) < 0.07) continue;
            hitUV = uv;""")
    return replace(source, "frag_color = vec4(reflColor, mask);",
                   "frag_color = vec4(ncSrgbToLinear(reflColor), mask * reflectedDetail);")


def blur(source, vulkan, body):
    declarations, _ = source.split("void main()", 1)
    if vulkan:
        macros = """
#define REFLECTION sampler2D(u_ssrTexture, u_ssr_smp)
#define SURFACE sampler2D(u_gbufferTexture, u_gbuffer_smp)
#define PARAMS blur.params
"""
    else:
        macros = """
#define REFLECTION u_ssrTexture_u_ssr_smp
#define SURFACE u_gbufferTexture_u_gbuffer_smp
#define PARAMS u_fs_ssrBlurParams[0]
"""
    return declarations + macros + body


def composite(source, probe_composite=False):
    source, count = re.subn(r'vec3 reflColorLin = sRGBToLinear\((\w+)\);', r'vec3 reflColorLin = \1;', source)
    if count != 1:
        raise RuntimeError("Doriax reflection color interface changed")
    source = replace(source, "vec3 ssrSpec = reflColorLin * FssEss;", """
    float visibleReflectance = clamp(max(max(f0.r, f0.g), f0.b) * 50.0, 0.0, 1.0);
    vec3 ssrSpec = reflColorLin * clamp(FssEss, 0.0, 1.0) * visibleReflectance;""")
    if not probe_composite:
        source = replace(source, "float w = mask * intensity;",
                         "float w = iblSource < 0.75 ? mask * intensity : 0.0;")
    return source.replace("vec4(refl.xyz * refl.w, 1.0)", "vec4(ncLinearToSrgb(refl.xyz), 1.0)")


def shader_specs():
    # Cover common untextured, textured, instanced, skinned, terrain and
    # morphing meshes. Exotic combinations may stay in the normal color pass.
    yield from ("ssr", "ssrblur", "composite")
    modifiers = ((), ("Ist",), ("Ter",), ("Ski",), ("Mta",), ("Mta","Mnr"),
                 ("Mta","Mtg"), ("Mta","Mnr","Mtg"), ("Ski","Mta"), ("Ski","Mta","Mnr"))
    for flags, (bct, normal, mrt) in product(modifiers, product((False, True), repeat=3)):
        properties = (("Bct",) if bct else ()) + (("Nor",) if normal else ()) + flags + (("Mrt",) if mrt else ())
        yield "gbuffer:" + ",".join(properties) if properties else "gbuffer"


def change_pbr(source):
    # A punctual-light GGX distribution must never evaluate 0/0 at a
    # perfect highlight. This floor is only for analytical light sources.
    source = source.replace(
        "materialInfo.alphaRoughness = materialInfo.perceptualRoughness * materialInfo.perceptualRoughness;",
        "materialInfo.alphaRoughness = max(0.0025, materialInfo.perceptualRoughness * materialInfo.perceptualRoughness);",
    )
    if "vec3 ncMaterialIrradiance =" in source:
        return source
    # At high roughness the normal-oriented diffuse probe can approximate
    # the broad specular lobe. This reuses the same sample and overlaps the
    # gradual SSR fade, so rough conductors receive indirect energy too.
    return re.sub(
        r"^( +)vec3 f_diffuse = ([^\n;]*?(ncGIFilteredIrradiance\([^()]*\))[^\n;]*);$",
        lambda m: f"{m[1]}vec3 ncMaterialIrradiance = {m[3]};\n"
                  f"{m[1]}vec3 f_diffuse = {m[2].replace(m[3], 'ncMaterialIrradiance')};\n"
                  f"{m[1]}f_specular += ncMaterialIrradiance * materialInfo.f0 * materialInfo.metallic * "
                  "smoothstep(0.58, 1.0, materialInfo.perceptualRoughness) * 0.11140846;",
        source, count=1, flags=re.M,
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, default=Path("C:/Doriax/doriax-editor-cmd.exe"))
    parser.add_argument("--sdk", type=Path, default=Path("C:/VulkanSDK/1.4.357.0/Bin"))
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--pbr-only", action="store_true", help="Update the prebuilt NoContent PBR variants in place")
    mode.add_argument("--passes-only", action="store_true", help="Rebuild the fullscreen effects without regenerating geometry variants")
    args = parser.parse_args()
    assets = Path(__file__).resolve().parents[1] / "assets/shaders"
    srgb = (assets / "color/srgb.glsl").read_text()
    blur_body = (assets / "reflections/rough_blur.glsl").read_text()
    with TemporaryDirectory() as tmp:
        staging = Path(tmp)
        if args.pbr_only:
            paths = sorted(assets.glob("mesh_*Puc*.sdat"))
        else:
            specs = ("ssr", "ssrblur", "composite") if args.passes_only else shader_specs()
            variants = [word for spec in specs for word in ("--shader", spec)]
            run(args.cli, "shaders", "--out", staging, "--backend", "opengl,vulkan", *variants)
            paths = sorted(staging.glob("*.sdat"))
            assert len(paths) == len(variants), "Some requested reflection variants are missing"
        output = []
        for path in paths:
            shader = sdat(path.read_bytes())
            stage = shader["stages"][1]
            vulkan = path.name.endswith("_spirv10.sdat")
            source_path = staging / (path.stem+".frag")
            binary_path = source_path.with_suffix(".spv")
            if vulkan:
                binary_path.write_bytes(stage["bytecode"])
                run(args.sdk / "spirv-cross.exe", binary_path, "--vulkan-semantics", "--version", "450", "--output", source_path)
                source = source_path.read_text()
            else:
                source = stage["source"]
            if args.pbr_only:
                updated = change_pbr(source)
                if updated == source:
                    continue
                source = updated
            elif path.name.startswith("ssrblur_"):
                source = blur(source, vulkan, blur_body)
            else:
                source = set_color_transfer(source, srgb)
                if path.name.startswith("ssr_"):
                    source = march(source)
                if path.name.startswith("composite_"):
                    source = composite(source)
            source_path.write_text(source)
            if vulkan:
                run(args.sdk / "glslangValidator.exe", "-V", "--target-env", "vulkan1.0", source_path, "-o", binary_path)
                run(args.sdk / "spirv-val.exe", "--target-env", "vulkan1.0", binary_path)
                stage["bytecode"] = binary_path.read_bytes()
            else:
                run(args.sdk / "glslangValidator.exe", "-S", "frag", source_path)
                stage["source"] = source
            result = staging / path.name
            result.write_bytes(sdat(value=shader))
            output.append(result)
        for path in output:
            (assets / path.name).write_bytes(path.read_bytes())
        print(f"Built and validated {len(output)} shader assets")


if __name__ == "__main__":
    try:
        main()
    except CalledProcessError as error:
        raise SystemExit(error.stdout.decode(errors="replace") + error.stderr.decode(errors="replace"))
