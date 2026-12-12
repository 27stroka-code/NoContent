"""Validate NoContent diagnostics in disposable Windows packages."""

import json
import os
from pathlib import Path
import shutil
import subprocess
import time
import uuid

PROJECT = Path(__file__).resolve().parents[1]
BUILD = PROJECT.parent / "NoContent-build"
BASE = BUILD / "ncds-qa"
SECRET = "ncdsSecretSyntheticOnly0123456"


def wait_for(predicate, seconds=28):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        value = predicate()
        if value:
            return value
        time.sleep(0.06)
    raise AssertionError("Condition not met within test deadline")


def content(path):
    try:
        return path.read_text(encoding="utf-8", errors="replace")
    except (FileNotFoundError, PermissionError):
        return ""


def save(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, ensure_ascii=False), encoding="utf-8")


def make_package(backend, label, baseline=False, assets=None, config="Release", build=BUILD):
    root = BASE / (label + "-" + backend + "-" + uuid.uuid4().hex[:8])
    runtime = root if backend == "gl" else root / "renderers" / "vulkan"
    runtime.mkdir(parents=True)
    (root / "mods").mkdir()
    (root / "nocontent.portable").write_text("isolated NCDS QA", encoding="ascii")
    subprocess.run(
        ["pwsh", "-NoProfile", "-Command",
         "New-Item -ItemType Junction -Path $env:NC_QA_LINK -Target $env:NC_QA_ASSETS | Out-Null"],
        env=dict(os.environ, NC_QA_LINK=str(root / "assets"), NC_QA_ASSETS=str(assets or PROJECT / "assets")),
        check=True,
    )
    source = (BASE / ("baseline-" + backend) /
              ("" if backend == "gl" else "renderers/vulkan")) if baseline else build / backend / config
    shutil.copy2(source / "NoContent.exe", runtime)
    if not baseline:
        shutil.copy2(build / "gl" / config / "NoContentDiagnostics.exe", root)
        shutil.copy2(PROJECT / "NoContent_Debug.cmd", root)
    save(root / "profile/settings.json", {
        "version": 1, "backend": backend, "fullscreen": False, "width": 1280, "height": 720,
        "volume": 0, "vsync": True, "language": "en", "sensitivity": 1,
        "world_gi": 0, "taa": True,
    })
    return root, runtime


def run_game(root, runtime, args=(), quiet=True, extra_env=None):
    env = dict(os.environ, NC_USERDATA=str(root / "profile"), NC_NATIVE_SESSION_QA="1",
               NC_TEST_SIZE="1280x720", NC_DIAGNOSTICS_QA="1")
    if quiet:
        env["NC_DIAGNOSTICS_QUIET"] = "1"
    if extra_env:
        env.update(extra_env)
    return subprocess.Popen(
        [str(runtime / "NoContent.exe"), "--session-smoke", "--session-smoke-frames", "2000", *args],
        cwd=runtime, env=env, creationflags=subprocess.CREATE_NO_WINDOW,
    )


def game_log(root):
    parent = root / "profile" / "logs"
    name = content(parent / "latest-game.txt").strip()
    return parent / name if name else None


def signal(runtime, filename):
    temporary = runtime / (filename + ".tmp")
    temporary.write_text("native QA", encoding="ascii")
    temporary.replace(runtime / filename)


def drain(process, runtime):
    signal(runtime, "native-qa-exit.request")
    assert process.wait(timeout=14) == 0
    assert (runtime / "native-qa-saved.ok").is_file()


def event_rows(directory):
    rows = []
    for filename in ("events-previous.jsonl", "events.jsonl"):
        for line in content(directory / filename).splitlines():
            rows.append(json.loads(line))
    return rows


def exercise_mods(root):
    def mod(name, source="", **extra):
        base = root / "mods" / name
        manifest = dict(id=name, version="1.0.0", name=name, apiVersion=1, dependencies=[],
                        clientEntry="client/main.lua", content=[], author="Diagnostics QA")
        manifest.update(extra)
        save(base / "manifest.json", manifest)
        script = base / manifest["clientEntry"]
        script.parent.mkdir(parents=True)
        script.write_text(source or "return {}", encoding="utf-8")
        return base

    live = mod("live_reporter", """
local check = nc.diagnostics
local bursts = 0
return {
    on_start = function()
        assert(check.set_context("lift:3"))
        check.log("INFO", "live mod started")
        check.log("DEBUG", "debug-only marker")
        check.log("WARN", "api_key=""" + SECRET + """")
        local id = assert(nc.spawn("live_reporter.ball", 0, 1.5, 1))
        local ok, reason = nc.set_velocity(id, 0, 100000, 0)
        assert(not ok and reason == "invalid_velocity")
    end,
    on_update = function()
        if bursts >= 12 then return end
        for i=1,72 do check.log("WARN", "dedupe-sample") end
        bursts = bursts + 1
        if bursts >= 8 then check.log("INFO", "live mod continued after the other mod failed") end
    end,
    on_unload = function() check.log("INFO", "live mod unloaded") end
}
""", content=["live_reporter.ball"])
    save(live / "server/prefabs.json", {
        "live_reporter.ball": {"label": "QA sphere", "parts": [{"shape": "sphere", "radius": 0.2, "color": [1, 1, 1]}],
                               "physics": {"type": "dynamic", "mass": 1}}
    })
    mod("broken_reporter", """
local function nested()
    local invalid = nil
    return invalid.x
end
return { on_update = function() local value = nested(); return value end }
""", optionalDependencies=["live_reporter"])
    mod("broken_dependency", dependencies=["absent_dependency"])
    mod("incorrect_api", apiVersion=735)


def integration(backend):
    root, runtime = make_package(backend, "integration")
    exercise_mods(root)
    process = run_game(root, runtime, ("--trace",))
    try:
        wait_for(lambda: "[BOOT] game ready" in content(root / "profile/logs/nocontent.log"))
        time.sleep(2.4)
        drain(process, runtime)
    finally:
        if process.poll() is None:
            process.kill()
    directory = game_log(root)
    rows = event_rows(directory)
    reports = [json.loads(content(path)) for path in directory.glob("report-*.json")]
    broken = next(report for report in reports if report["classification"]["code"] == "NC-LUA-001")
    assert broken["result"]["mod_disabled"] and broken["result"]["game_continues"]
    assert "nested" in broken["location"]["traceback"], broken["location"]
    assert "invalid.x" in broken["location"]["source_excerpt"], broken["location"]
    assert broken["location"]["line"] > 1
    assert any(report["classification"]["code"] == "NC-DEP-001" for report in reports)
    assert any(report["classification"]["code"] == "NC-DEP-003" for report in reports)
    assert any(event["message"] == "live mod continued after the other mod failed" for event in rows)
    assert any(event["message"] == "debug-only marker" for event in rows)
    assert any(event.get("repeat", 0) > 30 and event["message"] == "dedupe-sample" for event in rows)
    assert any(event.get("code") == "NC-PHY-001" and "100000" in event.get("object", "") for event in rows)
    assert any(event["level"] == "TRACE" and event["operation"] == "nc.set_velocity" for event in rows)
    assert all(SECRET not in content(path) for path in directory.glob("*") if path.suffix in (".json", ".jsonl", ".txt"))
    local_json = directory / ("report-" + broken["report_id"].rsplit("-", 1)[-1] + ".json")
    local_txt = local_json.with_suffix(".txt")
    assert broken["report_id"] in content(local_txt) and broken["result"]["status"] in content(local_txt)
    subprocess.run([str(root / "NoContentDiagnostics.exe"), "--export", str(local_json)],
                   check=True, creationflags=subprocess.CREATE_NO_WINDOW)
    exported = json.loads(content(local_json.with_stem(local_json.stem + "-public")))
    assert exported["public_export"] and exported["location"]["lua_frames"]
    assert "source_excerpt" not in exported["location"]
    print(f"{backend} integration OK: {directory}", flush=True)


def native_crash(backend):
    root, runtime = make_package(backend, "crash")
    process = run_game(root, runtime, ("--diagnostics-crash-test", "--dump"))
    try:
        assert process.wait(timeout=20) != 0
    finally:
        if process.poll() is None:
            process.kill()
    directory = wait_for(lambda: game_log(root))
    report_file = directory / "report-native.json"
    wait_for(report_file.is_file)
    report = json.loads(content(report_file))
    assert report["result"]["status"] == "ENGINE_CRASHED", report["classification"]
    assert report["classification"]["code"] == "NC-CORE-002"
    assert report["location"]["windows_status"] == "0xE04E4344"
    assert report["location"]["native_stack"]
    assert (directory / "native.dmp").stat().st_size > 0
    print(f"{backend} crash guard OK: {directory}", flush=True)


def benchmark(backend, mode):
    root, runtime = make_package(backend, mode, baseline=mode == "baseline")
    console_log = (runtime if mode == "baseline" else root / "profile/logs") / "nocontent.log"
    process = run_game(root, runtime, ("--debug",) if mode == "debug" else (), quiet=mode != "debug")
    try:
        wait_for(lambda: "[BOOT] game ready" in content(console_log))
        time.sleep(5)
        drain(process, runtime)
    finally:
        if process.poll() is None:
            process.kill()
    stats = dict((key, float(value)) for key, value in
                 (line.split("=", 1) for line in content(runtime / "native-qa-metrics.txt").splitlines()))
    assert stats["frames"] >= 80
    return stats


def bounded_journal():
    root, runtime = make_package("gl", "bounded-journal")
    logs = root / "profile" / "logs"
    logs.mkdir(parents=True)
    for i in range(17):
        old = logs / f"session-1600000000000-{i+10}"
        old.mkdir()
        (old / "complete").write_text("orderly exit", encoding="ascii")
        (old / "events.jsonl").write_text("old-event", encoding="ascii")
    mod = root / "mods" / "stress_batch"
    save(mod / "manifest.json", dict(id="stress_batch", version="1.0.0", name="Stress batch", apiVersion=1,
        clientEntry="client/main.lua", dependencies=[], content=[]))
    (mod / "client").mkdir()
    (mod / "client/main.lua").write_text("""
local d = nc.diagnostics
local seq = 0
local payload = string.rep("synthetic sample for log rotation ", 14)
return {on_update=function()
    for n=1,72 do
        seq=seq+1
        d.log("WARN", tostring(seq) .. " " .. payload)
    end
end}
""", encoding="ascii")
    process = run_game(root, runtime)
    try:
        directory = wait_for(lambda: game_log(root))
        wait_for(lambda: (directory / "events-previous.jsonl").exists(), 18)
        drain(process, runtime)
        files = list(directory.glob("events*.jsonl"))
        assert len(files) == 2 and all(p.stat().st_size <= 1024*1024 for p in files)
        assert len(list(logs.glob("session-*"))) == 12
        assert not list(directory.glob("report-*.json"))
        print("Disk rotation, retention and clean shutdown verified",
              [(p.name, p.stat().st_size) for p in files], flush=True)
    finally:
        if process.poll() is None:
            process.kill()


if __name__ == "__main__":
    bounded_journal()
    results = {}
    for renderer in ("gl", "vk"):
        integration(renderer)
        native_crash(renderer)
        results[renderer] = {mode: benchmark(renderer, mode) for mode in ("baseline", "standard", "debug")}
    save(BASE / "comparison.json", results)
    print(json.dumps(results, indent=2))
