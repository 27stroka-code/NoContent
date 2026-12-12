"""Verify NoContent definitions using a real Lua Language Server executable."""
import json
from pathlib import Path
from queue import Queue
import subprocess
import sys
import tempfile
from threading import Thread
import time


ROOT = Path(__file__).resolve().parents[1]


def responses(stream, queue):
    while True:
        headers = {}
        while (line := stream.readline()).strip():
            name, value = line.split(b":", 1)
            headers[name.lower()] = value.strip()
        if not line:
            return
        queue.put(json.loads(stream.read(int(headers[b"content-length"]))))


def check(executable, root):
    subprocess.run(["pwsh", "-NoProfile", "-File", str(ROOT / "tools/Install-ModdingKit.ps1"),
                    "-Destination", str(root)], check=True)
    kit = root / "tools/ModdingKit.ps1"
    subprocess.run(["pwsh", "-NoProfile", "-File", str(kit), "-Action", "Create", "-ModId", "lua_probe"],
                   check=True)
    mod = root / "mods/lua_probe"
    config = mod / ".luarc.json"
    assert (mod / json.loads(config.read_text())["workspace.library"][0] / "nocontent.d.lua").is_file()
    before = config.read_bytes()
    assert subprocess.run(["pwsh", "-NoProfile", "-File", str(kit), "-Action", "Editor", "-ModId", "lua_probe"],
                          capture_output=True).returncode
    assert config.read_bytes() == before
    config.unlink()
    subprocess.run(["pwsh", "-NoProfile", "-File", str(kit), "-Action", "Editor", "-ModId", "lua_probe"], check=True)
    assert config.read_bytes() == before

    doc = mod / "client/probe.lua"
    code = "nc.sp\nnc.workspace.wi\nlocal entity = assert(nc.get_entity(1))\nprint(entity.pre)\n"
    doc.write_text(code, encoding="utf-8")
    uri = doc.as_uri()
    server = subprocess.Popen([str(executable), f"--logpath={root / 'logs'}", f"--metapath={root / 'meta'}"],
                              stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    queue = Queue()
    Thread(target=responses, args=(server.stdout, queue), daemon=True).start()
    serial = 0

    def send(message):
        body = json.dumps(dict(jsonrpc="2.0", **message)).encode()
        server.stdin.write(f"Content-Length: {len(body)}\r\n\r\n".encode() + body)
        server.stdin.flush()

    def request(method, params=None):
        nonlocal serial
        serial += 1
        send(dict(id=serial, method=method, params=params))
        deadline = time.monotonic() + 10
        while time.monotonic() < deadline:
            reply = queue.get(timeout=max(0.01, deadline - time.monotonic()))
            if reply.get("id") == serial and "method" not in reply:
                assert "error" not in reply, reply
                return reply.get("result")
            if "id" in reply and "method" in reply:
                result = [None] * len(reply["params"]["items"]) if reply["method"] == "workspace/configuration" else None
                send(dict(id=reply["id"], result=result))
        raise AssertionError(f"No response to {method}")

    try:
        workspace = mod.as_uri()
        request("initialize", dict(processId=None, rootUri=workspace, capabilities={},
                                   workspaceFolders=[dict(uri=workspace, name=mod.name)]))
        send(dict(method="initialized", params={}))
        send(dict(method="textDocument/didOpen", params=dict(textDocument=dict(
            uri=uri, languageId="lua", version=1, text=code))))
        for line, char, expected in ((0, 5, "spawn"), (1, 15, "widget"), (3, 16, "prefabId")):
            for attempt in range(25):
                result = request("textDocument/completion",
                    dict(textDocument=dict(uri=uri), position=dict(line=line, character=char)))
                items = result.get("items", []) if isinstance(result, dict) else (result or [])
                if expected in {item["label"].split("(", 1)[0] for item in items}:
                    break
                time.sleep(.15)
            else:
                raise AssertionError(f"LuaLS did not suggest {expected}: {[i['label'] for i in items]}")
        request("shutdown")
        send(dict(method="exit"))
        assert server.wait(timeout=10) == 0
    finally:
        if server.poll() is None:
            server.terminate()
            server.wait(timeout=5)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="nocontent-luals-test-") as directory:
        check(Path(sys.argv[1]).resolve(strict=True), Path(directory))
    print("PASS LuaLS: generated and existing mod configs, nc.spawn, workspace.widget and prefabId")
