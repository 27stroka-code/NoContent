"""Run Phase Relay and intentionally broken mods in disposable native sessions."""
from argparse import ArgumentParser
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import time
from zipfile import ZIP_DEFLATED, ZipFile

from test_diagnostics_native import event_rows, game_log
from test_modding_native import PROJECT, package

FIXTURES = PROJECT / "tests" / "fixtures" / "modding-stress"
FAULTS = {
    "ambiguous_return": ("return false", []),
    "missing_link": ("error('missing dependency was ignored')", ["absent_provider"]),
    "zpressure": ("""
        assert(nc.materials.register({id="zpressure:temporary"}))
        local count=0
        for i=1,96 do
            local id=assert(nc.spawn("phase_relay.pad",((i-1)%8)-3.5,0.5,3+math.floor((i-1)/8)*0.4))
            if count==0 then assert(nc.entity.set_material(id,"zpressure:temporary")) end
            count=count+1
        end
        print("PRESSURE temporary="..count)
        error({reason="intentional rollback after bulk creation"})
    """, ["phase_relay"]),
    "ztrip": ("""
        local id
        assert(nc.events.on("custom:phase_relay.phase",function(event)
            assert(not nc.materials.exists("zpressure:temporary"), "failed mod leaked its material")
            local ok,why=nc.set_position(event.data.id,0,0,0)
            assert(ok==nil and why=="forbidden",why or "foreign mutation accepted")
            ok,why=nc.set_position(id,0/0,0,0)
            assert(ok==nil and why=="invalid_position",why or "NaN accepted")
            print("TRIP no material leak, ownership and NaN rejected")
            error("intentional runtime trip")
        end))
        return {on_start=function() id=assert(nc.spawn("phase_relay.pad",0,0.08,1)) end}
    """, ["phase_relay"]),
    "zzsubscriber": ("""
        return {on_start=function() assert(nc.spawn("phase_relay.pad",0,0.08,2)) end}
    """, ["ztrip"]),
}


def run(root, runtime, session_id=None, key="Y"):
    logs = root / "profile" / "logs"
    args = [str(runtime / "NoContent.exe"), "--session-smoke", "--session-smoke-frames", "140",
            "--graphics-capture", "--preview-key", key]
    if session_id:
        args.extend(["--session", session_id])
    subprocess.run(args, cwd=runtime, check=True, timeout=35,
                   env=dict(os.environ, NC_USERDATA=str(root / "profile"), NC_DIAGNOSTICS_QUIET="1"))
    active = (logs / "nocontent.log").read_text(encoding="utf-8", errors="replace")
    result = (runtime / "session-smoke.ok").read_text(encoding="utf-8").strip()
    session = root / "profile" / "sessions" / result
    return session, active, json.loads((session / "session.json").read_text(encoding="utf-8"))["entities"]


def check(backend, resume):
    start = time.monotonic()
    root, runtime = package(backend, "Release", "modding-stress")
    print(f"STRESS {backend}: {root}", flush=True)
    shutil.copytree(FIXTURES, root / "mods", dirs_exist_ok=True)
    for mod, (code, dependencies) in FAULTS.items():
        folder = root / "mods" / mod
        (folder / "client").mkdir(parents=True)
        (folder / "manifest.json").write_text(json.dumps(
            dict(id=mod, version="1.0.0", apiVersion=1, dependencies=dependencies)), encoding="utf-8")
        (folder / "client" / "main.lua").write_text(code, encoding="utf-8")

    session, log, entities = run(root, runtime)
    rows = (root / "profile" / "logs" / "mod-diagnostics.jsonl").read_text(encoding="utf-8").splitlines()
    faults = {row["mod_id"]: row for row in map(json.loads, rows)}
    expected = {
        "ambiguous_return": "mod_must_return_table",
        "zpressure": "lua_error_non_string",
        "ztrip": "intentional runtime trip",
        "zzsubscriber": "ztrip",
    }
    assert set(faults) == set(expected), faults
    for mod, reason in expected.items():
        assert reason in faults[mod]["message"], faults[mod]
    errors = [row for row in event_rows(game_log(root)) if row["level"] in {"ERROR", "FATAL"}]
    assert {row.get("mod_id") for row in errors} == set(expected) | {"missing_link"}, errors
    assert any(row.get("mod_id") == "missing_link" and "absent_provider" in row["message"] for row in errors), errors

    assert "PRESSURE temporary=96" in log, log[-4000:]
    assert log.count("TRIP no material leak, ownership and NaN rejected") == 1, log[-4000:]
    phases = re.findall(r"PHASE count=(\d+) id=(\d+) mass=(\d+) vy=([\d.]+)", log)
    assert len(phases) == 2 and phases[0][1] == phases[1][1], (phases, log[-5000:])
    assert [(step, mass, velocity) for step, _, mass, velocity in phases] == [
        ("1", "300", "0.167"), ("2", "50", "1.000")], phases
    payload = [item for item in entities if item["prefab"] == "phase_relay.payload"]
    assert len(entities) == 3 and len(payload) == 1, entities
    entity = payload[0]
    assert str(entity["id"]) == phases[0][1] and entity["material"]["id"] == "phase_relay:light", entity
    assert abs(entity["position"][0] + 2) < 0.05, entity
    assert f"WATCH count=2 id={entity['id']}" in log, log[-4000:]
    journal = session / "phase_relay" / "phase.txt"
    assert journal.read_text(encoding="utf-8") == "2"
    print(f"PASS {backend}: 5 isolated faults, 96 temporary objects reclaimed, two phase switches, journal saved")

    if resume:
        # Use only the playable packages for the reload scenario.
        saved = session / "session.json"
        state = json.loads(saved.read_text(encoding="utf-8"))
        state["mods"] = ["phase_relay", "phase_watch"]
        saved.write_text(json.dumps(state), encoding="utf-8")
        _, log, restored = run(root, runtime, session.name)
        assert f"PHASE count=3 id={entity['id']}" in log and f"WATCH count=4 id={entity['id']}" in log, log[-5000:]
        assert journal.read_text(encoding="utf-8") == "4"
        assert sorted(item["id"] for item in restored) == sorted(item["id"] for item in entities), restored
        print(f"PASS {backend}: reopened session, original IDs retained, phase journal continued at 3")
    print(f"{backend}: {time.monotonic()-start:.1f} s")


def startup_recovery(backend, config):
    root, runtime = package(backend, config, "modding-startup-recovery")
    print(f"STARTUP RECOVERY {backend}: {root}", flush=True)
    shutil.copytree(FIXTURES, root / "mods", dirs_exist_ok=True)
    survivor = root / "mods" / "survivor"
    (survivor / "client").mkdir(parents=True)
    (survivor / "server").mkdir()
    (survivor / "manifest.json").write_text(json.dumps(dict(id="survivor", version="1.0.0",
        apiVersion=1, content=["survivor.marker"])), encoding="utf-8")
    (survivor / "server/prefabs.json").write_text(json.dumps({"survivor.marker": {
        "label": "Marker", "parts": [{"size": [0.5, 0.5, 0.5]}],
        "physics": {"type": "static"}}}), encoding="utf-8")
    (survivor / "client/main.lua").write_text("""
        local id
        local action=assert(nc.input.register_action("marker",{default_key="O"}))
        assert(nc.events.on(action,function(e)
            if e.data.phase=="pressed" and not id then id=assert(nc.spawn("survivor.marker",0,0.25,3)) end
        end))
    """, encoding="utf-8")
    script = root / "mods" / "Phase Relay" / "client" / "main.lua"
    healthy = script.read_text(encoding="utf-8").replace("\nend}", """
    assert(nc.physics.add_model(payload,"core:rigid_body",{gravity_factor=0.5}))
end}""")
    script.write_text(healthy, encoding="utf-8")
    session, _, _ = run(root, runtime)
    saved = session / "session.json"
    state = json.loads(saved.read_text(encoding="utf-8"))
    payload = next(e for e in state["entities"] if e["prefab"] == "phase_relay.payload")
    payload.update(health=73, angular_velocity=[0.2, 0.3, 0.4])
    original = state["entities"]
    models = state["physics"]["models"]
    assert len(models) == 1 and models[0]["entity"] == payload["id"], models
    saved.write_text(json.dumps(state), encoding="utf-8")
    script.write_text(healthy.replace("    local session=nc.session.get_state()", """
    assert(nc.spawn("phase_relay.pad",0,0.08,1))
    error("intentional on_start failure")
    local session=nc.session.get_state()"""), encoding="utf-8")
    _, log, failed = run(root, runtime, session.name, key="O")
    assert '"stage":"on_start"' in log and "intentional on_start failure" in log, log[-4000:]
    assert "[SESSION_TEST] restored=0" in log, log[-4000:]
    assert [e for e in failed if e["owner"] == "phase_relay"] == original, (
        "Broken mod changed or deleted the last saved entity state")
    assert json.loads(saved.read_text(encoding="utf-8"))["physics"]["models"] == models
    markers = [e for e in failed if e["owner"] == "survivor"]
    assert len(failed) == 4 and len(markers) == 1 and markers[0]["id"] > max(e["id"] for e in original), failed

    script.write_text(healthy, encoding="utf-8")
    _, log, recovered = run(root, runtime, session.name)
    assert "[SESSION_TEST] restored=4" in log and "WATCH count=4" in log, log[-4000:]
    assert [(e["id"], e["owner"], e["prefab"]) for e in recovered] == [
        (e["id"], e["owner"], e["prefab"]) for e in failed], recovered
    assert next(e for e in recovered if e["id"] == payload["id"])["health"] == 73
    restored_models = json.loads(saved.read_text(encoding="utf-8"))["physics"]["models"]
    assert [(m["entity"], m["model"], m["parameters"]) for m in restored_models] == [
        (m["entity"], m["model"], m["parameters"]) for m in models], restored_models
    assert [e for e in recovered if e["prefab"] == "phase_relay.pad"] == [
        e for e in original if e["prefab"] == "phase_relay.pad"], recovered
    print(f"PASS {backend}: failed on_start left the snapshot intact and all IDs restored after the fix")


if __name__ == "__main__":
    cli = ArgumentParser(description=__doc__)
    cli.add_argument("backends", nargs="+", choices=("gl", "vk"))
    cli.add_argument("--resume", action="store_true")
    cli.add_argument("--startup-recovery", action="store_true")
    cli.add_argument("--config", default="Release", choices=("Debug", "Release"))
    cli.add_argument("--zip", type=Path)
    options = cli.parse_args()
    for selected in options.backends:
        if options.startup_recovery:
            startup_recovery(selected, options.config)
        else:
            check(selected, options.resume)
    if options.zip:
        options.zip.parent.mkdir(parents=True, exist_ok=True)
        with ZipFile(options.zip, "w", ZIP_DEFLATED) as archive:
            for path in sorted(FIXTURES.rglob("*")):
                if path.is_file():
                    archive.write(path, path.relative_to(FIXTURES).as_posix())
