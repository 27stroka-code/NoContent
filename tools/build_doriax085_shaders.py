"""Rebuild the paired NoContent shader pack from the Doriax 0.8.5 compiler."""

import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re
import shutil
import subprocess
from tempfile import TemporaryDirectory

from build_hdr import patch_color_pipeline
from build_reflections import blur, change_pbr, composite, march, set_color_transfer
from build_shadow_receivers import build as build_receivers
from build_shadow_size import build as build_shadow_size
from build_water_surface import patch_water_surface
from build_world_gi import build_mesh, sdat, run


def spec(name):
    kind, _, flags = name.removesuffix('_glsl410.sdat').partition('_')
    return kind + (':' + ','.join(re.findall(r'[A-Z][a-z0-9]+', flags)) if flags else '')


def rewrite_fragment(path, sdk, work, transform):
    shader = sdat(path.read_bytes())
    stage = shader['stages'][1]
    vulkan = shader['lang'] == 3
    fragment = work / (path.stem + '.frag')
    binary = fragment.with_suffix('.spv')
    if vulkan:
        binary.write_bytes(stage['bytecode'])
        run(sdk / 'spirv-cross.exe', binary, '--vulkan-semantics', '--version', '450', '--output', fragment)
        source = fragment.read_text()
    else:
        source = stage['source']
    source = transform(source, shader, vulkan)
    fragment.write_text(source, encoding='utf-8')
    if vulkan:
        run(sdk / 'glslangValidator.exe', '-V', '--target-env', 'vulkan1.0', fragment, '-o', binary)
        run(sdk / 'spirv-val.exe', '--target-env', 'vulkan1.0', binary)
        stage['bytecode'], stage['source'] = binary.read_bytes(), ''
    else:
        run(sdk / 'glslangValidator.exe', '-S', 'frag', fragment)
        stage['source'] = source
    path.write_bytes(sdat(value=shader))


def build(args):
    assets = args.assets.resolve()
    args.output.mkdir(parents=True, exist_ok=True)
    procedural = {'cloud_projection', 'gi_filter', 'gi_resolve', 'hdr_chromatic',
                  'hdr_tone', 'sun_shafts', 'sun_shafts_hdr', 'taa'}
    with TemporaryDirectory(prefix='nc-doriax085-') as temporary:
        root = Path(temporary)
        stage = root / 'assets/shaders'
        shutil.copytree(assets, stage, ignore=shutil.ignore_patterns('*.sdat'))
        work = root / 'work'
        work.mkdir()
        if args.stock:
            for path in args.stock.glob('*.sdat'):
                shutil.copy2(path, stage)
        else:
            starts = ('mesh_', 'depth_', 'gbuffer_', 'ui_', 'sky_', 'blit_', 'ssr_', 'ssrblur_', 'composite_')
            specs = {spec(path.name) for path in assets.glob('*_glsl410.sdat') if path.name.startswith(starts)}
            specs.update(args.shader)
            for index in range(0, len(specs), 40):
                batch = sorted(specs)[index:index+40]
                run(args.cli, 'shaders', '--out', stage, '--backend', 'opengl,vulkan',
                    *(word for item in batch for word in ('--shader', item)))

        for kind in procedural:
            for backend in ('glsl410', 'spirv10'):
                name = f'{kind}_{backend}.sdat'
                shutil.copy2(assets / name, stage / name)

        meshes = sorted(stage.glob('mesh_*.sdat'))
        lit = [path for path in meshes if 'Puc' in path.name]
        with ThreadPoolExecutor(max_workers=6) as pool:
            list(pool.map(lambda path: build_mesh(root, work, args.sdk, [path]), lit))

        # Receiver slope bias relies on the stock backend's depth comparison and atlas slots.
        build_receivers(root, args.sdk, [path for path in lit if 'Shw' in path.name], work)
        build_shadow_size(root, args.sdk, work)
        srgb = (assets / 'color/srgb.glsl').read_text()
        rough_blur = (assets / 'reflections/rough_blur.glsl').read_text()
        water = (assets / 'surfaces/water.glsl').read_text()

        def apply(path):
            def transform(source, shader, vulkan):
                if path.name.startswith('ssrblur_'):
                    return blur(source, vulkan, rough_blur)
                if path.name.startswith('ssr_'):
                    return march(set_color_transfer(source, srgb))
                if path.name.startswith('composite_'):
                    return composite(set_color_transfer(source, srgb), probe_composite=True)
                if path.name.startswith('mesh_Uv1PucNor') and 'getBaseColorUV(' in source:
                    source = patch_water_surface(source, shader, vulkan, water)
                return patch_color_pipeline(change_pbr(source), shader, vulkan, path.name.startswith('sky_'))
            try:
                rewrite_fragment(path, args.sdk, work, transform)
            except (ValueError, AssertionError, subprocess.CalledProcessError) as error:
                raise RuntimeError(f'{path.name}: {error}') from error

        variants = [*meshes, *stage.glob('sky_*.sdat'), *stage.glob('ssr*.sdat'), *stage.glob('composite_*.sdat')]
        with ThreadPoolExecutor(max_workers=6) as pool:
            list(pool.map(apply, variants))

        for path in stage.glob('*.sdat'):
            shutil.copy2(path, args.output / path.name)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--assets', type=Path, default=Path(__file__).resolve().parents[1] / 'assets/shaders')
    parser.add_argument('--output', type=Path, required=True)
    compiler = parser.add_mutually_exclusive_group(required=True)
    compiler.add_argument('--cli', type=Path)
    compiler.add_argument('--stock', type=Path)
    parser.add_argument('--sdk', type=Path, default=Path('C:/VulkanSDK/1.4.357.0/Bin'))
    parser.add_argument('--shader', action='append', default=[])
    try:
        build(parser.parse_args())
    except subprocess.CalledProcessError as error:
        raise SystemExit(error.stdout.decode(errors='replace') + error.stderr.decode(errors='replace')) from error
