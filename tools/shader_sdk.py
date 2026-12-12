"""Build the experimental NoContent surface-colour SDK from shipped shader variants.

Usage: python tools/shader_sdk.py --mod examples/surface_sdk_v0 --source shaders/tint.glsl
Requires glslangValidator, spirv-cross and spirv-val on PATH or --sdk <VulkanSDK/Bin>.
The game executes no compiler or OS commands. A failed build leaves the last package intact.
"""
import argparse
import copy
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
from build_world_gi import sdat

ABI = 'nc.surface_color.v0'

def fingerprint(data):
    h = 14695981039346656037
    for byte in data:
        h = ((h ^ byte) * 1099511628211) & ((1 << 64) - 1)
    return f'{h:016x}'

def inside(root, name):
    if not isinstance(name, str) or not name or '\\' in name or ':' in name or '\0' in name:
        raise ValueError('Use a relative resource path')
    if any(p in ('', '.', '..') for p in name.split('/')) or Path(name).is_absolute():
        raise ValueError('Resource path escapes its root')
    path = (root / name).resolve()
    if root not in path.parents:
        raise ValueError('Resource link escapes its root')
    return path

def executable(name, sdk):
    found = shutil.which(name)
    if sdk:
        candidate = sdk / (name + ('.exe' if os.name == 'nt' else ''))
        if candidate.is_file():
            return str(candidate)
    if not found:
        raise ValueError(f'Missing {name}; use --sdk or PATH')
    return found

def run(argv):
    result = subprocess.run([str(x) for x in argv], capture_output=True, text=True, timeout=45)
    if result.returncode:
        raise ValueError((result.stdout + result.stderr)[-6000:])

def inject(source, hook):
    # This extension executes after lighting/fog in linear RGB and before the
    # existing HDR/display conversion. It cannot change vertex/depth/shadow passes.
    match = re.search(r'vec3 linearTosRGB\((?:inout )?vec3 (\w+)\)\s*\{', source)
    if not match:
        raise ValueError('Baseline surface ABI changed: linearTosRGB missing')
    if 'v_position' not in source:
        raise ValueError('Baseline surface ABI changed: world position missing')
    return (source[:match.start()] + hook + '\n' + source[match.start():match.end()] +
            f'\n {match[1]} = max(nc_surface_color_v0({match[1]}, v_position),vec3(0));\n' + source[match.end():])

def build(mod, source, assets, sdk=None):
    mod, assets = Path(mod).resolve(), Path(assets).resolve()
    hook_path = inside(mod, source)
    if not source.startswith('shaders/') or hook_path.stat().st_size > 32 * 1024:
        raise ValueError('Hook must be a shaders/ UTF-8 file up to 32 KiB')
    hook = hook_path.read_text(encoding='utf-8-sig')
    if not re.search(r'vec3\s+nc_surface_color_v0\s*\(\s*vec3\s+\w+\s*,\s*vec3\s+\w+\s*\)', hook):
        raise ValueError('Define vec3 nc_surface_color_v0(vec3 linear_color, vec3 world_position)')
    if re.search(r'#\s*(include|version)|\b(uniform|buffer|layout|discard|gl_FragDepth)\b', hook):
        raise ValueError('Surface v0 does not allow resources, depth/coverage or preprocessor includes')
    sdk = Path(sdk) if sdk else (Path(os.environ['VULKAN_SDK'])/'Bin' if os.environ.get('VULKAN_SDK') else None)
    validator, cross, val = [executable(n, sdk) for n in ('glslangValidator', 'spirv-cross', 'spirv-val')]
    baselines = sorted(assets.glob('mesh_*.sdat'))
    if not baselines:
        raise ValueError('No shipped mesh baseline SDATs found')
    variants, products = {}, []
    with tempfile.TemporaryDirectory(prefix='nc-surface-sdk-') as temporary:
        work = Path(temporary)
        for baseline in baselines:
            if not baseline.name.endswith(('_glsl410.sdat', '_spirv10.sdat')):
                continue
            original = baseline.read_bytes()
            data = sdat(original)
            stage = data['stages'][1]
            vk = baseline.name.endswith('_spirv10.sdat')
            fragment = work/'surface.frag'
            binary = work/'surface.spv'
            if vk:
                binary.write_bytes(stage['bytecode'])
                run([cross, binary, '--vulkan-semantics', '--version', '450', '--output', fragment])
                text = fragment.read_text()
            else:
                text = stage['source']
            # Unlit variants have no world-space surface input. Leave them to
            # the mandatory PBR fallback rather than inventing coordinates.
            if 'v_position' not in text:
                continue
            fragment.write_text(inject(text, hook), encoding='utf-8')
            if vk:
                run([validator, '-V', '--target-env', 'vulkan1.0', fragment, '-o', binary])
                run([val, '--target-env', 'vulkan1.0', binary])
                stage['bytecode'], stage['source'] = binary.read_bytes(), ''
            else:
                run([validator, '-S', 'frag', fragment])
                stage['source'] = fragment.read_text()
            # Neither vertex stage nor reflection/resources may change.
            reflection = copy.deepcopy(data)
            before = sdat(original)
            for part in (reflection['stages'][1], before['stages'][1]):
                part['source'], part['bytecode'] = '', b''
            if reflection != before:
                raise ValueError('SDK changed a protected baseline interface')
            product = sdat(value=data)
            digest = hashlib.sha256(product).hexdigest()[:20]
            name = baseline.stem + '_' + digest + '.sdat'
            target = work/name
            target.write_bytes(product)
            products.append(target)
            variants[baseline.name] = {'file': 'shaders/generated/'+name, 'baseline_fnv64': fingerprint(original)}
        if not variants or not any('_spirv10' in k for k in variants) or not any('_glsl410' in k for k in variants):
            raise ValueError('Both OpenGL and Vulkan baselines are required')
        output = inside(mod, 'shaders/generated')
        output.mkdir(parents=True, exist_ok=True)
        for product in products:
            destination = inside(mod, 'shaders/generated/'+product.name)
            if destination.exists():
                if destination.read_bytes() != product.read_bytes():
                    raise ValueError('Existing hashed product was modified; choose a clean output folder')
            else:
                with destination.open('xb') as file:
                    file.write(product.read_bytes())
        manifest = {'experimental_version': 0, 'abi': ABI, 'variants': variants}
        # Publish the manifest last; hashed files never overwrite older packages.
        package = inside(mod, 'shaders/generated/package.json')
        with tempfile.NamedTemporaryFile(mode='w', encoding='utf-8', dir=output, prefix='package-', suffix='.tmp', delete=False) as file:
            temp = Path(file.name)
            file.write(json.dumps(manifest, indent=2)+'\n')
        try:
            os.replace(temp, package)
        finally:
            if temp.exists():
                temp.unlink()
    return len(variants)

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--mod', required=True, type=Path)
    parser.add_argument('--source', required=True)
    parser.add_argument('--assets', type=Path, default=Path(__file__).resolve().parents[1]/'assets/shaders')
    parser.add_argument('--sdk', type=Path)
    args = parser.parse_args()
    try:
        count = build(args.mod, args.source, args.assets, args.sdk)
    except (ValueError, OSError, subprocess.TimeoutExpired) as error:
        parser.exit(1, f'Surface SDK build failed; previous package preserved:\n{error}\n')
    print(f'Surface SDK: {count} OpenGL/Vulkan variants built; ABI {ABI}')

if __name__ == '__main__':
    main()
