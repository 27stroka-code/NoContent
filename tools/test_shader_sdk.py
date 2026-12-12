"""Integration test of the real SDK compiler and atomic last-good publication."""
import argparse
import hashlib
import json
from pathlib import Path
import tempfile
from shader_sdk import build, inside, inject
from build_world_gi import sdat

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--sdk',type=Path)
    args=parser.parse_args()
    root=Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory(prefix='nc-sdk-test-') as work:
        mod=Path(work)
        (mod/'shaders').mkdir()
        hook=mod/'shaders/test.glsl'
        hook.write_text('vec3 nc_surface_color_v0(vec3 c,vec3 p){return c*vec3(0.8,1,0.9);}')
        count=build(mod,'shaders/test.glsl',root/'assets/shaders',args.sdk)
        package=mod/'shaders/generated/package.json'
        first=package.read_bytes()
        data=json.loads(first)
        assert count==len(data['variants']) and count>=2
        for name,entry in data['variants'].items():
            shader=sdat((mod/entry['file']).read_bytes())
            baseline=sdat((root/'assets/shaders'/name).read_bytes())
            assert shader['stages'][0]==baseline['stages'][0]
        build(mod,'shaders/test.glsl',root/'assets/shaders',args.sdk)
        assert package.read_bytes()==first,'rebuild is not deterministic'
        hook.write_text('vec3 nc_surface_color_v0(vec3 c,vec3 p){invalid syntax;}')
        try:build(mod,'shaders/test.glsl',root/'assets/shaders',args.sdk)
        except ValueError:pass
        else:raise AssertionError('invalid GLSL compiled')
        assert package.read_bytes()==first,'failed build replaced last good package'
        for bad in ('../x','shaders/../x','/tmp/x','shaders\\x','shaders/x:stream'):
            try:inside(mod,bad)
            except ValueError:pass
            else:raise AssertionError('unsafe output admitted')
    print(f'Surface SDK compiler: {count} real GL/SPIR-V variants, deterministic rebuild, failed compilation preserves package, traversal checks PASS')

if __name__=='__main__':main()
