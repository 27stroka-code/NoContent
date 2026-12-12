"""Run the ordinary Physics Lib Demo in an isolated native game session."""
import argparse
import json
import os
import shutil
import subprocess
import zipfile
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--backend', choices=('gl', 'vk'), required=True)
    parser.add_argument('--zip', action='store_true')
    parser.add_argument('--package-root', type=Path, help='Verify shipped executable, mod ZIP and assets')
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    case = args.backend + ('-zip' if args.zip else '-folder') + ('-installed' if args.package_root else '')
    qa = root.parent / 'NoContent-build/physics-lib-native' / case
    qa.mkdir(parents=True, exist_ok=True)
    (qa / 'nocontent.portable').write_text('Isolated Physics Lib acceptance\n')
    if not (qa / 'assets').exists():
        subprocess.run(['cmd', '/c', 'mklink', '/J', str(qa / 'assets'), str((args.package_root or root) / 'assets')],
                       check=True, capture_output=True)
    executable = root.parent / f'NoContent-build/{args.backend}/Release/NoContent.exe'
    if args.package_root:
        executable = args.package_root / ('NoContent.exe' if args.backend == 'gl' else 'renderers/vulkan/NoContent.exe')
    shutil.copyfile(executable, qa / 'NoContent.exe')
    source = root / 'examples/physics_lib_demo'
    mods = qa / 'mods'
    mods.mkdir(exist_ok=True)
    if args.package_root:
        assert args.zip, 'Installed acceptance uses the shipped ZIP mod'
        shutil.copyfile(args.package_root / 'mods/physics_lib_demo.zip', mods / 'physics_lib_demo.zip')
    elif args.zip:
        with zipfile.ZipFile(mods / 'physics_lib_demo.zip', 'w', zipfile.ZIP_DEFLATED) as archive:
            for file in sorted(source.rglob('*')):
                if file.is_file():
                    archive.write(file, file.relative_to(source).as_posix())
    else:
        shutil.copytree(source, mods / 'physics_lib_demo', dirs_exist_ok=True)
    user = qa / 'userdata'
    session = user / 'sessions/physicsqa'
    session.mkdir(parents=True, exist_ok=True)
    record = {
        'version': 1, 'id': 'physicsqa', 'name': 'Physics Lib native QA', 'world_type': 'mod',
        'world_preset': 'physics_lib_demo.lab',
        'room': {'x': 24, 'y': 12, 'z': 24, 'ceiling': True, 'sun_preset': 1},
        'mods': ['physics_lib_demo'], 'mod_options': {}, 'autosave_minutes': 5,
        'updated': '2026-10-28 16:00', 'has_snapshot': False,
        'player': {'position': [0, .95, 9], 'yaw': 3.14159265, 'pitch': -.12, 'crouched': False},
        'entities': []}
    (session / 'session.json').write_text(json.dumps(record))
    (user / 'settings.json').write_text(json.dumps({
        'version': 1, 'volume': 0, 'sensitivity': 1, 'backend': args.backend, 'language': 'ru',
        'width': 1280, 'height': 720, 'fullscreen': False, 'vsync': True,
        'world_gi': 1, 'gi_execution': 'cpu', 'gi_light_rays': 16, 'taa': False}))
    env = dict(os.environ, NC_USERDATA=str(user), NC_TEST_SIZE='1280x720')
    # Existing session smoke only supplies lifetime/save/capture. The regular Lua mod
    # performs all setup/measurements through public APIs, without a private QA hook.
    command = [str(qa / 'NoContent.exe'), '--session', 'physicsqa', '--session-smoke',
               '--session-smoke-frames', '1200']
    if args.backend == 'gl':
        command.append('--graphics-capture')
    startup = subprocess.STARTUPINFO()
    startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = 0
    process = subprocess.Popen(command, cwd=qa, env=env, startupinfo=startup)
    try:
        status = process.wait(timeout=110)
    except subprocess.TimeoutExpired:
        process.kill()  # Only this script's isolated acceptance process.
        process.wait()
        raise RuntimeError('Owned Physics Lib acceptance process timed out')
    log = (qa / 'nocontent.log').read_text(encoding='utf-8', errors='replace')
    errors = (qa / 'nocontent-errors.log').read_text(encoding='utf-8', errors='replace')
    (qa / 'result.log').write_text(log, encoding='utf-8')
    reports = list(session.rglob('report.txt'))
    if status or '[MOD_ERROR]' in log or '[ERROR]' in errors or len(reports) != 1 or 'PHYSICS_LIB_DEMO completed' not in log:
        raise RuntimeError(f'{case}: exit={status}, reports={reports}\n{log[-9000:]}\n{errors[-4000:]}')
    metrics = dict(line.split('=', 1) for line in reports[0].read_text().splitlines() if '=' in line)
    assert metrics['completed'] == 'true' and metrics['authority'] == 'server', metrics
    assert metrics.get('wall_fractured') == '1' and metrics.get('joint_broken') == '1', metrics
    assert float(metrics['submerged_volume']) > .05, metrics
    assert float(metrics['cube_speed']) > 22, metrics
    saved = json.loads((session / 'session.json').read_text())
    assert saved['physics']['models'] and saved['physics']['experimental_version'] == 0
    if args.backend == 'gl':
        shutil.copyfile(qa / 'room-preview.png', qa / 'first-run.png')
    # Reopen the exact server snapshot; Lua must not replace restored bodies.
    before = len(saved['entities'])
    command[command.index('1200')] = '120'
    process = subprocess.Popen(command, cwd=qa, env=env, startupinfo=startup)
    try:
        restored_status = process.wait(timeout=60)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait()
        raise RuntimeError('Owned restore acceptance process timed out')
    restored = json.loads((session / 'session.json').read_text())
    restore_log = (qa / 'nocontent.log').read_text(encoding='utf-8', errors='replace')
    (qa / 'restore.log').write_text(restore_log, encoding='utf-8')
    assert restored_status == 0 and restored['physics']['models'], restore_log[-6000:]
    assert len(restored['entities']) >= before - 1  # One TTL-managed detached fragment may expire.
    result = {'backend': args.backend, 'package': 'zip' if args.zip else 'folder',
              'first_run_exit': status, 'restore_exit': restored_status,
              'restored_entities': len(restored['entities']), 'metrics': metrics}
    (qa / 'acceptance.json').write_text(json.dumps(result, indent=2))
    print(json.dumps(result, indent=2))
    print(qa)


if __name__ == '__main__':
    main()
