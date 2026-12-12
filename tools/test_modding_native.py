"""Run the modding guide's actual packages in a disposable native installation."""
from argparse import ArgumentParser
import json
from pathlib import Path
import os
import shutil
import subprocess

from test_diagnostics_native import BUILD, PROJECT, make_package, game_log, event_rows

ENGINE_BUILD = BUILD / "doriax085"

def package(backend, config, name):
    return make_package(backend, name, assets=ENGINE_BUILD / backend / config / "assets",
                        config=config, build=ENGINE_BUILD)


def smoke(backend, config):
    cases = {
        "core": (),
        "Physics": (),
        "Events": ("event_demo",),
        "Sandbox": ("collision", "interaction", "playground"),
        "Ultrakill": ("playground", "ultrakill"),
    }
    failed = []
    for case, mods in cases.items():
        root, runtime = package(backend, config, f"smoke-{case.lower()}")
        for mod in ("physics", *mods):
            shutil.copytree(PROJECT / "mods" / mod, root / "mods" / mod)
        args = ["pwsh", "-NoProfile", "-File", str(PROJECT / "tests" / "smoke.ps1"),
                "-Backend", backend, "-Config", config, "-Runtime", str(runtime)]
        if case != "core":
            args.append("-" + case)
        env = dict(os.environ, NC_USERDATA=str(root / "profile"), NC_DIAGNOSTICS_QUIET="1")
        print(f"SMOKE {backend} {case} ({root})", flush=True)
        if subprocess.run(args, env=env).returncode:
            failed.append(case)
    return failed


def launch(root, runtime, key):
    env = dict(os.environ, NC_USERDATA=str(root / "profile"), NC_DIAGNOSTICS_QUIET="1")
    subprocess.run([str(runtime / "NoContent.exe"), "--session-smoke", "--session-smoke-frames", "140",
                    "--graphics-capture", "--preview-key", key],
                   cwd=runtime, env=env, check=True, timeout=45)
    marker = runtime / "session-smoke.ok"
    session = root / "profile" / "sessions" / marker.read_text(encoding="utf-8").strip()
    events = event_rows(game_log(root))
    failures = [event for event in events if event.get("level") in {"ERROR", "FATAL"}]
    assert not failures, failures
    runtime_log = (root / "profile" / "logs" / "nocontent.log")
    if not runtime_log.is_file():
        runtime_log = root / "nocontent.log"
    active = runtime_log.read_text(encoding="utf-8", errors="replace")
    entities = json.loads((session / "session.json").read_text(encoding="utf-8"))["entities"]
    return active, entities


def check(backend, config, reference):
    root, runtime = package(backend, config, "modding-guide")
    packages = PROJECT / "docs" / "examples" / "modding"
    expected = {"lab_block", "quiet_mod", "wall_notice", "event_demo"}
    for name in sorted(expected - {"event_demo"}):
        shutil.copy2(packages / (name + ".zip"), root / "mods")
    shutil.copytree(PROJECT / "mods" / "event_demo", root / "mods" / "event_demo")
    active, entities = launch(root, runtime, "G")
    for name in expected:
        assert f"[MOD] active {name} " in active, f"{name} did not initialize in {root}"
    assert {item["prefab"] for item in entities} == {"lab_block.block", "event_demo.orb"}, entities
    preview = PROJECT / "tests" / "preview.ps1"
    args = ["pwsh", "-NoProfile", "-File", str(preview), "-Image", str(root / "room-preview.png")]
    if reference:
        args.extend(["-Reference", str(Path(reference).resolve())])
    subprocess.run(args, check=True, timeout=15)
    print(f"PASS {backend}: 4 packages initialized, G spawned published prefabs, preview in {root}")


def sessions(backend, config):
    root, runtime = package(backend, config, "modding-sessions")
    for mod in ("physics", "event_demo"):
        shutil.copytree(PROJECT / "mods" / mod, root / "mods" / mod)
    subprocess.run(["pwsh", "-NoProfile", "-File", str(PROJECT / "tests" / "sessions.ps1"),
                    "-Backend", backend, "-Config", config, "-Runtime", str(runtime)], check=True)


def conway(backend, config):
    root, runtime = package(backend, config, "modding-conway")
    # CTest generates this exact fixture before the native suite. Use the same package on both backends.
    fixture = ENGINE_BUILD / backend / "nc-accessibility-fixtures" / "GameOfLife"
    shutil.copytree(fixture, root / "mods" / fixture.name)
    active, entities = launch(root, runtime, "L")
    assert active.count("Game of Life: four cells updated") == 2, active
    assert sorted(item["id"] for item in entities) == list(range(1, 26)), entities
    print(f"PASS {backend}: Game of Life ran two generations and saved the same 25 entity IDs in {root}")


if __name__ == "__main__":
    cli = ArgumentParser(description=__doc__)
    cli.add_argument("backend", choices=("gl", "vk"))
    cli.add_argument("config", choices=("Debug", "Release"))
    cli.add_argument("reference", nargs="?")
    cli.add_argument("--sessions", action="store_true")
    cli.add_argument("--smoke", action="store_true")
    cli.add_argument("--smoke-only", action="store_true")
    options = cli.parse_args()
    failed = smoke(options.backend, options.config) if options.smoke or options.smoke_only else []
    if not options.smoke_only:
        check(options.backend, options.config, options.reference)
    if options.sessions:
        conway(options.backend, options.config)
        sessions(options.backend, options.config)
    if failed:
        cli.exit(1, "Failed smoke scenarios: " + ", ".join(failed) + "\n")
