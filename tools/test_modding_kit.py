"""Verify the clean updater and Windows mod kit in a disposable install."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

from test_diagnostics_native import BUILD, PROJECT


def hashes(root):
    return {f.relative_to(root): hashlib.sha256(f.read_bytes()).digest()
            for f in root.rglob("*") if f.is_file()}


def main():
    root = Path(tempfile.mkdtemp(prefix="nc-clean-kit-"))
    print(root, flush=True)
    script = root / "Manage-NoContent.ps1"
    shutil.copy2(PROJECT / "tools/Manage-NoContent.ps1", script)
    game = root / "NoContent"
    mods = game / "mods"
    (mods / "keep_folder").mkdir(parents=True)
    (mods / "keep_folder/keep.txt").write_bytes(b"edited mod bytes")
    shutil.copy2(PROJECT / "docs/examples/modding/quiet_mod.zip", mods)
    (game / "nocontent.portable").write_text("NoContent clean runtime v1", encoding="ascii")
    (game / "personal.txt").write_bytes(b"user supplied file")
    profile = root / "external-profile"
    (profile / "sessions/existing").mkdir(parents=True)
    (profile / "mod-profile.json").write_bytes(b"existing selection")
    (profile / "sessions/existing/session.json").write_bytes(b"existing saved world")
    existing_profile = hashes(profile)
    build = root / "build"
    build.mkdir()
    subprocess.run(["pwsh", "-NoProfile", "-Command",
                    "New-Item -ItemType Junction -Path $env:NC_KIT_LINK -Target $env:NC_KIT_TARGET | Out-Null"],
                   check=True, env=dict(os.environ, NC_KIT_LINK=str(build / "doriax085"),
                                        NC_KIT_TARGET=str(BUILD / "doriax085")))
    env = dict(os.environ, NC_USERDATA=str(profile), NC_DIAGNOSTICS_QUIET="1")
    # Match the CMD launcher's Windows PowerShell module search path.
    env.pop("PSMODULEPATH", None)
    env.pop("PSModulePath", None)

    def ps(file, *args, success=True):
        started = time.monotonic()
        result = subprocess.run(["powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass",
                                 "-File", str(file), *args], env=env, capture_output=True,
                                encoding="utf-8", errors="replace", timeout=60)
        assert (result.returncode == 0) == success, (result.stdout, result.stderr)
        print(f"{file.name} {args[:2]} {time.monotonic()-started:.1f} s", flush=True)
        return result.stdout

    expected = hashes(mods)
    ps(script, "-Action", "Update", "-BuildRoot", str(build))
    assert hashes(mods) == expected
    assert hashes(profile) == existing_profile
    assert len(list(root.glob(".nocontent-old-*/personal.txt"))) == 1
    assert (game / "MODDING_START.md").is_file()
    kit = game / "tools/ModdingKit.ps1"
    ps(kit, "-Action", "Create", "-ModId", "my_cube")
    ps(kit, "-Action", "Create", "-ModId", "my_cube", success=False)
    ps(kit, "-Action", "Create", "-ModId", "quiet_mod", success=False)
    manifest = mods / "my_cube/manifest.json"
    value = json.loads(manifest.read_text(encoding="utf-8"))
    value["dependencies"] = ["quiet_mod"]
    manifest.write_text(json.dumps(value), encoding="utf-8")
    profiles = set()
    for backend in ("gl", "vk"):
        if backend == "vk":
            script_file = mods / "my_cube/client/main.lua"
            original = script_file.read_text(encoding="utf-8")
            edited = original.replace("block = id", "block = id\n        assert(nc.set_color(block, 0.25, 0.625, 0.75))")
            assert edited != original
            script_file.write_text(edited, encoding="utf-8")
        output = ps(kit, "-Action", "Test", "-ModId", "my_cube", "-Backend", backend, "-Check")
        data = Path(output.split("Test data and logs: ", 1)[1].splitlines()[0].strip())
        profiles.add(data)
        log = (data / "logs/nocontent.log").read_text(encoding="utf-8", errors="replace")
        state = json.loads((data / "sessions" / data.name / "session.json").read_text(encoding="utf-8"))
        assert [e["prefab"] for e in state["entities"]] == ["my_cube.block"], state
        if backend == "vk":
            assert state["entities"][0]["color"] == [0.25, 0.625, 0.75], state
        assert "active quiet_mod " in log and "active my_cube " in log, log[-1200:]
        print(f"PASS {backend} G spawned my_cube.block; dependency active", flush=True)
    assert len(profiles) == 2 and profile not in profiles
    expected = hashes(mods)
    ps(script, "-Action", "Update", "-BuildRoot", str(build))
    assert hashes(mods) == expected
    assert hashes(profile) == existing_profile
    print("PASS two updates preserved the folder, ZIP and customized mod")


if __name__ == "__main__":
    main()
