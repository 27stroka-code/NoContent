"""Run Cardboard Lab and its real saves on either native renderer."""
import argparse
import json
import os
import shutil
import subprocess
import tempfile
import time
from pathlib import Path

from test_physics_lamp_native import signal


WRAPPER = r"""
local host = nc
local trial
local nc = setmetatable({events = setmetatable({on = function(name, callback)
    if name == "action:trial" then trial = callback end
    return host.events.on(name, callback)
end}, {__index=host.events})}, {__index=host})
local function loadMod()
@SOURCE@
end
local base = loadMod()
local elapsed, fired, done = 0, false, false
local oldRevision, oldMass, wall
local expected = @HOLES@
return {
    on_start = function()
        base.on_start()
        for _, b in ipairs(nc.physics.get_snapshot().bodies) do
            local s = assert(nc.physics.sheet_state(b.entity))
            if not s.detached then wall = b.entity; oldRevision, oldMass = s.revision, s.mass_kg end
        end
        assert(wall and oldRevision == expected, "restored_previous_sheet_revision")
    end,
    on_update = base.on_update,
    on_fixed_update = function(dt)
        base.on_fixed_update(dt)
        if done then return end
        elapsed = elapsed + dt
        if not fired and elapsed >= .15 then
            trial({data={phase="pressed"}})
            fired = true
        end
        if elapsed < 2.8 then return end
        local panel = assert(nc.physics.sheet_state(wall))
        local fragments, newestMass = 0, 0
        for _, b in ipairs(nc.physics.get_snapshot().bodies) do
            local s = assert(nc.physics.sheet_state(b.entity))
            if s.detached then
                assert(s.parent == wall, "sheet_fragment_parent")
                fragments = fragments + 1
                if s.revision == panel.revision then newestMass = newestMass + s.mass_kg end
            end
        end
        local loss
        local cursor = 0
        while true do
            local batch = nc.physics.results(cursor)
            if #batch == 0 then break end
            for _, event in ipairs(batch) do
                cursor = event.sequence
                if event.kind == "sheet_through_cut" then
                    assert(event.event_version == 1 and event.source == "server" and event.presentation_seed > 0)
                    loss = event.values.discarded_mass_kg
                elseif event.kind == "sheet_cut_rejected" then
                    error("sheet_rejected_stage=" .. event.values.reject_stage .. " segments=" .. event.values.segments)
                end
            end
        end
        assert(panel.holes == expected and panel.revision == oldRevision+1 and fragments == expected,
            string.format("sheet_geometry expected %d holes; got %d, rev %d, fragments %d",
                          expected, panel.holes, panel.revision, fragments))
        assert(loss and math.abs(oldMass-panel.mass_kg-newestMass-loss) < .00001, "sheet_kerf_mass")
        assert(nc.files.write("sheet-pass.txt", string.format("holes=%d pieces=%d kerf_kg=%.5f", expected, fragments, loss)))
        done = true
    end
}
"""


def run(qa, backend, source, expected):
    user = qa / "userdata"
    session = user / "sessions/sheet"
    marker = session / "physics_sheet_lab/sheet-pass.txt"
    for path in (marker, qa / "room-preview.png", qa / "nocontent.log", qa / "nocontent-errors.log",
                 qa / "native-qa-saved.ok", qa / "native-qa-capture.request", qa / "native-qa-exit.request"):
        path.unlink(missing_ok=True)
    entry = qa / "mods/physics_sheet_lab/client/main.lua"
    entry.write_text(WRAPPER.replace("@SOURCE@", source).replace("@HOLES@", str(expected)), encoding="utf-8")
    startup = subprocess.STARTUPINFO()
    if backend == "gl":
        startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow = 0
    process = subprocess.Popen([str(qa / "NoContent.exe"), "--session", "sheet"], cwd=qa, startupinfo=startup,
                               env=dict(os.environ, NC_USERDATA=str(user), NC_NATIVE_SESSION_QA="1"))
    try:
        limit = time.monotonic() + 35
        while time.monotonic() < limit and process.poll() is None:
            log = (qa / "nocontent.log").read_text(encoding="utf-8", errors="replace") if (qa / "nocontent.log").exists() else ""
            errors = (qa / "nocontent-errors.log").read_text(encoding="utf-8", errors="replace") if (qa / "nocontent-errors.log").exists() else ""
            if "[MOD_ERROR]" in log or "[ERROR]" in errors:
                raise RuntimeError(f"{log[-4000:]}\n{errors[-1000:]}")
            if marker.exists():
                image = qa / "room-preview.png"
                signal(qa / "native-qa-capture.request")
                until = time.monotonic() + 10
                while not image.exists() and time.monotonic() < until:
                    time.sleep(.02)
                assert image.exists(), "save_preview_missing"
                signal(qa / "native-qa-exit.request")
                assert process.wait(timeout=15) == 0 and (qa / "native-qa-saved.ok").exists(), "sheet_save_failed"
                image.replace(qa / f"cut-{expected}.png")
                snapshot = json.loads((session / "session.json").read_text(encoding="utf-8"))
                pieces = {e["id"]: e["sheet"] for e in snapshot["entities"] if e["sheet"]["detached"]}
                assert len(pieces) == expected
                print(f"{backend} {marker.read_text(encoding='utf-8')}", flush=True)
                (qa / f"cut-{expected}-metrics.txt").write_bytes((qa / "native-qa-metrics.txt").read_bytes())
                return pieces
            time.sleep(.02)
        raise RuntimeError(f"{backend} timed out before cut {expected}")
    finally:
        if process.poll() is None:
            process.kill()
        process.wait(timeout=10)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--backend", choices=("gl", "vk"), required=True)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    builds = root.parent / "NoContent-build"
    runs = builds / "sheet-native"
    runs.mkdir(exist_ok=True)
    qa = Path(tempfile.mkdtemp(prefix=f"{args.backend}-", dir=runs))
    print(qa, flush=True)
    subprocess.run(["cmd", "/c", "mklink", "/J", str(qa / "assets"), str(root / "assets")],
                   check=True, capture_output=True)
    shutil.copy2(builds / args.backend / "Release/NoContent.exe", qa / "NoContent.exe")
    (qa / "nocontent.portable").touch()
    mod = qa / "mods/physics_sheet_lab"
    shutil.copytree(root / "mods/physics_sheet_lab", mod)
    source = (mod / "client/main.lua").read_text(encoding="utf-8")
    manifest = mod / "manifest.json"
    metadata = json.loads(manifest.read_text(encoding="utf-8"))
    metadata["capabilities"].append("session_files")
    manifest.write_text(json.dumps(metadata), encoding="utf-8")
    session = qa / "userdata/sessions/sheet"
    session.mkdir(parents=True)
    shutil.copyfile(root / "tools/physics-sheet-session.json", session / "session.json")
    (qa / "userdata/settings.json").write_text(json.dumps(dict(
        version=1, volume=0, sensitivity=1, backend=args.backend, language="ru",
        width=1280, height=720, fullscreen=False, vsync=False, taa=True, world_gi=0)), encoding="utf-8")
    first = run(qa, args.backend, source, 1)
    second = run(qa, args.backend, source, 2)
    assert all(second.get(entity) == shape for entity, shape in first.items()), "saved_fragment_id_and_geometry"
    print((qa / "cut-2-metrics.txt").read_text(encoding="utf-8"), end="")


if __name__ == "__main__":
    main()
