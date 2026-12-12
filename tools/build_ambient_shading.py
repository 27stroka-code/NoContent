"""Update built-in PBR mesh shaders without changing their resource interface."""
import argparse
from pathlib import Path
import re
import tempfile


def shade_ambient(source, body):
    if "ncAmbientWeight" in source:
        return source
    match = re.search(r"vec3 ambientLight = ([^;]+);", source)
    if match is None:
        if "envRadianceLambertian(" in source and "ambientLight" in source:
            raise ValueError("Unrecognised legacy ambient shader")
        return source
    main = source.index("void main()")
    assert match.start() > main
    if "u_fs_lighting[32]" in match[1]:
        direction = "u_fs_lighting[ncLight]"
        intensity = "u_fs_lighting[ncLight + 6].w"
        kind = "u_fs_lighting[ncLight + 12].w"
    else:
        light = re.fullmatch(r"(\w+)\.globalIllum\.xyz \* \1\.globalIllum\.w", match[1])
        if not light:
            raise ValueError("Unknown lighting block: " + match[1])
        block = light[1]
        direction = f"{block}.direction_range[ncLight]"
        intensity = f"{block}.color_intensity[ncLight].w"
        kind = f"{block}.position_type[ncLight].w"
    # Doriax packs six normalized directions and uses type zero for directional lights.
    # Select the strongest directional source. Local lights still use the punctual BRDF.
    fill = f"""
    vec3 ncSunDirection = vec3(0.0);
    float ncSunIntensity = 0.0;
    for (int ncLight = 0; ncLight < 6; ++ncLight) {{
        if ({kind} == 0.0 && {intensity} > ncSunIntensity) {{
            ncSunDirection = {direction}.xyz;
            ncSunIntensity = {intensity};
        }}
    }}
    ambientLight *= ncAmbientWeight(n, ncSunDirection, smoothstep(0.0, 0.35, ncSunIntensity));
"""
    return source[:main] + body + "\n" + source[main:match.end()] + fill + source[match.end():]


def build(assets, output, sdk, body):
    from build_world_gi import run, sdat

    output.mkdir(parents=True, exist_ok=True)
    changed = 0
    with tempfile.TemporaryDirectory(prefix="nc-ambient-") as temp:
        fragment = Path(temp) / "mesh.frag"
        binary = fragment.with_suffix(".spv")
        for path in sorted(assets.glob("mesh_*.sdat")):
            original = path.read_bytes()
            data = sdat(original)
            stage = data["stages"][1]
            vulkan = data["lang"] == 3
            if vulkan:
                binary.write_bytes(stage["bytecode"])
                run(sdk/"spirv-cross.exe", binary, "--vulkan-semantics", "--version", "450", "--output", fragment)
                source = fragment.read_text(encoding="utf8")
            else:
                source = stage["source"]
            modified = shade_ambient(source, body)
            if modified == source:
                (output/path.name).write_bytes(original)
                continue
            fragment.write_text(modified, encoding="utf8")
            if vulkan:
                run(sdk/"glslangValidator.exe", "-V", "--target-env", "vulkan1.0", fragment, "-o", binary)
                run(sdk/"spirv-val.exe", "--target-env", "vulkan1.0", binary)
                stage["bytecode"] = binary.read_bytes()
            else:
                run(sdk/"glslangValidator.exe", "-S", "frag", fragment)
                stage["source"] = modified
            (output/path.name).write_bytes(sdat(value=data))
            changed += 1
    print(f"Updated {changed} PBR mesh shader variants")


if __name__ == "__main__":
    root = Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--sdk", type=Path, default=Path("C:/VulkanSDK/1.4.357.0/Bin"))
    args = parser.parse_args()
    assets = root/"assets/shaders"
    build(assets, args.output, args.sdk, (assets/"shadows/ambient.glsl").read_text(encoding="utf8"))
