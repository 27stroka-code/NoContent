"""Exercise the real lamp mod, server saves and renderer in isolated sessions."""

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time


HARNESS_PREFIX = """local actions, sounds, emitted = {}, {}, {}
local host = nc
local nc = setmetatable({
    events = setmetatable({on = function(name, fn)
        actions[name] = fn
        return host.events.on(name, fn)
    end}, {__index = host.events}),
    ui = setmetatable({
        sound = function(path, volume)
            local ok, err = host.ui.sound(path, volume)
            if ok then sounds[path] = (sounds[path] or 0) + 1 end
            return ok, err
        end,
        particles = function(spec)
            local ok, err = host.ui.particles(spec)
            if ok then emitted[spec.kind] = (emitted[spec.kind] or 0) + spec.count end
            return ok, err
        end,
    }, {__index = host.ui}),
}, {__index = host})
local function loadMod()
"""

HARNESS_SUFFIX = r"""
end
local mod = loadMod()
local phase = "@PHASE@"
local expected = @TEMPERATURE@
local elapsed, cursor = 0, 0
local fractured, entered, immersionTemperature
local peakGlassStress, peakGlassDamage, peakGlassEnergy = 0, 0, 0
local startChecked, fired, done = false, false, false
local entities = {}
local function pass(info, temperature)
    assert(nc.files.write("lamp-native-pass.txt", string.format("%.7f\n%s", temperature, info)))
    done = true
end
return {
    on_start = function()
        mod.on_start()
        for _, body in ipairs(nc.physics.get_snapshot().bodies) do
            entities[body.prefab:sub(14)] = body.entity
        end
    end,
    on_update = mod.on_update,
    on_fixed_update = function(dt)
        if done then return end
        elapsed = elapsed + dt
        if elapsed < .09 then return end
        local thermal = assert(nc.physics.get_thermal(entities.filament))
        local coolant = assert(nc.physics.get_fluid(entities.filament))
        local supply = assert(nc.physics.get_circuit_edge(entities.filament, entities.mount))
        if not startChecked then
            assert(nc.physics.diagnostics().authority == "server")
            if phase == "cold" then
                assert(not entities.glass and supply.current_a == 0 and coolant.volume_entity == entities.water,
                    "restored_after_fracture_and_immersion")
                assert(math.abs(thermal.temperature_k - expected) < 1.2, "cold_temperature_restored")
            else
                local load = assert(nc.physics.get_circuit_edge(entities.glass, entities.filament))
                assert(load.closed and math.abs(math.abs(load.current_a) - 12) < .001
                    and math.abs(load.heat_w - 576) < .01, "lamp_dc_load")
                if phase == "impact" then
                    assert(math.abs(thermal.temperature_k - expected) < 1.5 and coolant.volume_entity == 0,
                        "energized_temperature_restored")
                end
            end
            startChecked = true
        end
        if phase == "warm" and elapsed >= 3.6 then
            assert(thermal.temperature_k > 317, "joule_heating")
            pass(string.format("warm: %.1f A / 576 W / %.2f K", math.abs(supply.current_a), thermal.temperature_k),
                thermal.temperature_k)
        elseif phase == "impact" then
            if not fired and elapsed >= .30 then
                actions["action:impact"]({data = {phase = "pressed"}})
                fired = true
            end
            for _, e in ipairs(assert(nc.physics.results(cursor))) do
                cursor = e.sequence
                if e.kind == "damage" and e.entity == entities.glass then
                    peakGlassStress = math.max(peakGlassStress, e.values.tensile_stress)
                    peakGlassDamage = math.max(peakGlassDamage, e.values.max_damage)
                    peakGlassEnergy = math.max(peakGlassEnergy, e.values.damage_allocation)
                elseif e.kind == "fracture" and e.entity == entities.glass then
                    assert(e.source == "server" and e.values.detached_fragments == 9, "server_fractured_glass")
                    assert(not fractured, "single_glass_fracture")
                    fractured = e.tick
                    assert(not nc.physics.get_circuit_edge(entities.glass, entities.filament), "glass_removed_branch")
                elseif e.kind == "fluid_enter" and e.entity == entities.filament and not entered then
                    assert(e.source == "server" and e.other == entities.water, "server_detected_immersion")
                    entered, immersionTemperature = e.tick, thermal.temperature_k
                end
            end
            if elapsed >= 5 then
                assert(fractured and entered and entered > fractured,
                    string.format("fracture_released_filament_into_water (fracture=%s, entry=%s, stress=%.2f MPa, damage=%.4f, energy=%.2f J)",
                        tostring(fractured), tostring(entered), peakGlassStress / 1e6, peakGlassDamage, peakGlassEnergy))
                assert(supply.current_a == 0 and supply.heat_w == 0, "fracture_cut_current")
                assert(coolant.volume_entity == entities.water and coolant.submerged_fraction > .4
                    and immersionTemperature - thermal.temperature_k > 16, "immersed_body_cooled")
                assert(sounds["audio/glass.wav"] == 1 and sounds["audio/hiss.wav"] == 1
                    and (emitted.spark or 0) > 0 and (emitted.dust or 0) > 0, "lamp_presentation")
                pass(string.format("impact tick %d -> water tick %d / %.2f -> %.2f K / 0 A / glass + hiss",
                    fractured, entered, immersionTemperature, thermal.temperature_k), thermal.temperature_k)
            end
        elseif phase == "cold" and elapsed >= 1.5 then
            assert(next(sounds) == nil and next(emitted) == nil, "no_old_fx_on_restore")
            pass(string.format("restored cooled lamp: %.2f K / 0 A / immersed", thermal.temperature_k),
                thermal.temperature_k)
        end
    end,
}
"""


def signal(path):
    pending = path.with_suffix(".pending")
    pending.touch()
    pending.replace(path)


def run_phase(qa, executable, backend, phase, temperature, capture, vsync):
    root = Path(__file__).resolve().parents[1]
    user = qa / "userdata"
    session = user / "sessions/lamp"
    entry = qa / "mods/physics_lamp/client/main.lua"
    source = (root / "mods/physics_lamp/client/main.lua").read_text(encoding="utf-8")
    entry.write_text(HARNESS_PREFIX + source + HARNESS_SUFFIX.replace("@PHASE@", phase)
                     .replace("@TEMPERATURE@", str(temperature)), encoding="utf-8")
    marker = session / "physics_lamp/lamp-native-pass.txt"
    metrics = qa / "native-qa-metrics.txt"
    saved = qa / "native-qa-saved.ok"
    preview = qa / "room-preview.png"
    log = qa / "nocontent.log"
    errors = qa / "nocontent-errors.log"
    for path in (marker, saved, metrics, log, errors, preview,
                 qa / "native-qa-exit.request", qa / "native-qa-capture.request"):
        path.unlink(missing_ok=True)
    (user / "settings.json").write_text(json.dumps(dict(
        version=1, volume=0, sensitivity=1, backend=backend, language="ru", width=1280, height=720,
        fullscreen=False, vsync=vsync, taa=True, world_gi=0)), encoding="utf-8")
    startup = subprocess.STARTUPINFO()
    if not capture or backend == "gl":
        startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow = 0
    game = subprocess.Popen([str(executable), "--session", "lamp"], cwd=qa, startupinfo=startup,
                            env=dict(os.environ, NC_NATIVE_SESSION_QA="1", NC_USERDATA=str(user)))
    try:
        deadline = time.monotonic() + 40
        while time.monotonic() < deadline:
            fault = errors.read_text(encoding="utf-8", errors="replace") if errors.exists() else ""
            output = log.read_text(encoding="utf-8", errors="replace") if log.exists() else ""
            if "[ERROR]" in fault or "[MOD_ERROR]" in output or game.poll() is not None:
                break
            if marker.exists() and "\n" in (result := marker.read_text(encoding="utf-8")):
                if capture:
                    signal(qa / "native-qa-capture.request")
                    end = time.monotonic() + 12
                    while not preview.exists() and time.monotonic() < end:
                        time.sleep(.02)
                    assert preview.exists(), "native_capture_missing"
                signal(qa / "native-qa-exit.request")
                assert game.wait(timeout=15) == 0 and saved.is_file() and metrics.is_file(), "native_save_and_metrics"
                _, detail = result.split("\n", 1)
                print(f"{backend} {detail}", flush=True)
                (qa / f"{phase}-metrics.txt").write_bytes(metrics.read_bytes())
                saved_session = (session / "session.json").read_bytes()
                (qa / f"{phase}-session.json").write_bytes(saved_session)
                (qa / f"{phase}-log.txt").write_bytes(log.read_bytes())
                if capture:
                    preview.replace(qa / f"{phase}.png")
                thermal = json.loads(saved_session)["physics"]["thermal_bodies"]
                assert len(thermal) == 1, "saved_lamp_thermal_node"
                return thermal[0][1]
            time.sleep(.02)
        output = log.read_text(encoding="utf-8", errors="replace") if log.exists() else ""
        raise RuntimeError(f"{backend}/{phase}: {game.poll()}\n{output[-4500:]}\n{fault[-2000:]}")
    finally:
        if game.poll() is None:
            game.kill()
        game.wait(timeout=10)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--backend", choices=("gl", "vk"), required=True)
    parser.add_argument("--capture", action="store_true")
    parser.add_argument("--vsync", action="store_true")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    builds = root.parent / "NoContent-build"
    runs = builds / "physics-lamp-native"
    runs.mkdir(exist_ok=True)
    qa = Path(tempfile.mkdtemp(prefix=f"{args.backend}-", dir=runs))
    print(qa, flush=True)
    subprocess.run(["cmd", "/c", "mklink", "/J", str(qa / "assets"), str(root / "assets")],
                   check=True, capture_output=True)
    executable = qa / "NoContent.exe"
    shutil.copyfile(builds / args.backend / "Release/NoContent.exe", executable)
    (qa / "nocontent.portable").touch()
    mod = qa / "mods/physics_lamp"
    shutil.copytree(root / "mods/physics_lamp", mod)
    manifest = mod / "manifest.json"
    metadata = json.loads(manifest.read_text(encoding="utf-8"))
    metadata["capabilities"].append("session_files")
    manifest.write_text(json.dumps(metadata, ensure_ascii=False), encoding="utf-8")
    session = qa / "userdata/sessions/lamp"
    session.mkdir(parents=True)
    shutil.copyfile(root / "tools/physics-lamp-session.json", session / "session.json")
    temperature = 0
    for phase in ("warm", "impact", "cold"):
        temperature = run_phase(qa, executable, args.backend, phase, temperature,
                                args.capture and phase != "cold", args.vsync)
    print((qa / "impact-metrics.txt").read_text(encoding="utf-8"), end="")


if __name__ == "__main__":
    main()
