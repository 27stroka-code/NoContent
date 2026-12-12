"""Verify Ctrl+F9 against a disposable Windows session with the modding template."""
import ctypes
from ctypes import wintypes
import json
import os
import shutil
import subprocess
import sys

from test_diagnostics_native import content, drain, event_rows, game_log, save, wait_for
from test_modding_native import PROJECT, package


def press(process, key, ctrl=False):
    user = ctypes.windll.user32
    user.FindWindowW.restype = wintypes.HWND
    user.GetForegroundWindow.restype = wintypes.HWND
    handle = user.FindWindowW("DoriaxGameWindow", None)
    owner = wintypes.DWORD()
    user.GetWindowThreadProcessId(wintypes.HWND(handle), ctypes.byref(owner))
    assert handle and owner.value == process.pid, "Unexpected game window"
    user.SetForegroundWindow(wintypes.HWND(handle))
    wait_for(lambda: user.GetForegroundWindow() == handle, seconds=4)
    if ctrl:
        user.keybd_event(0x11, 0, 0, 0)
    user.keybd_event(key, 0, 0, 0)
    user.keybd_event(key, 0, 2, 0)
    if ctrl:
        user.keybd_event(0x11, 0, 2, 0)


def check(backend):
    root, runtime = package(backend, "Release", "lua-reload-native")
    print(root, flush=True)
    folder = root / "mods/lab_block"
    shutil.copytree(PROJECT / "docs/examples/modding/lab_block", folder)
    script = folder / "client/main.lua"
    original = script.read_bytes()
    state = root / "profile/sessions/reload_room/session.json"
    save(state, dict(version=1, id="reload_room", name="Reload room", world_type="standard",
                     room=dict(x=16, y=5, z=16, ceiling=True), mods=["lab_block"], autosave_minutes=5,
                     updated="2026-12-03 12:00", has_snapshot=False, entities=[],
                     player=dict(position=[0, .95, 2.4], yaw=0, pitch=0, crouched=False)))
    logs = root / "profile/logs"
    process = subprocess.Popen([str(runtime / "NoContent.exe"), "--session", "reload_room", "--dev-lua-reload"],
                              cwd=runtime, env=dict(os.environ, NC_USERDATA=str(root / "profile"),
                                                    NC_NATIVE_SESSION_QA="1", NC_DIAGNOSTICS_QUIET="1"))
    try:
        wait_for(lambda: "[BOOT] game ready" in content(logs / "nocontent.log"))
        press(process, ord("G"))
        wait_for(lambda: "[SPAWN] accepted entity=1" in content(logs / "nocontent.log"))
        script.write_bytes(b"return {")
        press(process, 0x78, ctrl=True)  # F9
        wait_for(lambda: '"stage":"hot_reload"' in content(logs / "mod-diagnostics.jsonl"))
        edited = original.replace(b'    local lift =',
            b'    assert(nc.set_color(block, .25, .625, .75))\n    print("RELOAD TOUCH")\n    local lift =')
        assert edited != original
        script.write_bytes(edited)
        press(process, 0x78, ctrl=True)
        wait_for(lambda: any(r["operation"] == "hot_reload_applied" for r in event_rows(game_log(root))))
        press(process, ord("G"))
        wait_for(lambda: "RELOAD TOUCH" in content(logs / "nocontent.log"))
        drain(process, runtime)
        entities = json.loads(content(state))["entities"]
        assert len(entities) == 1 and entities[0]["id"] == 1 and entities[0]["color"] == [.25, .625, .75], entities
        print(f"PASS {backend}: rejected syntax error, reloaded new Lua, recolored existing ID 1", flush=True)
    finally:
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=5)


if __name__ == "__main__":
    for selected in sys.argv[1:] or ("gl", "vk"):
        check(selected)
