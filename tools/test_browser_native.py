"""Exercise the optional Chromium window in disposable Windows installations."""

from argparse import ArgumentParser
from pathlib import Path
import json
import os
import re
import subprocess
from zipfile import ZipFile

from test_diagnostics_native import PROJECT, content, drain, run_game, signal, wait_for
from test_modding_native import package


def browser_processes(root):
    output = subprocess.check_output(
        ["pwsh", "-NoProfile", "-Command",
         "Get-CimInstance Win32_Process -Filter \"Name='YourBrowser.exe'\" | "
         "Select-Object ProcessId,ParentProcessId,ExecutablePath,CommandLine | ConvertTo-Json -Compress"],
        encoding="utf-8",
    )
    processes = json.loads(output or "[]") or []
    if isinstance(processes, dict):
        processes = [processes]
    return [proc for proc in processes if proc["ExecutablePath"] and
            root in Path(proc["ExecutablePath"]).parents]


def check(backend, component, missing_runtime=False):
    root, runtime = package(backend, "Release", "your-browser" if component else "browser-absent")
    if component or missing_runtime:
        source = PROJECT / "mods" / "your_browser"
        with ZipFile(root / "mods" / "your_browser.zip", "w") as archive:
            for path in sorted(source.rglob("*")):
                if path.is_file():
                    archive.write(path, path.relative_to(source).as_posix())
    if component:
        (root / "components").mkdir()
        subprocess.run(
            ["pwsh", "-NoProfile", "-Command",
             "New-Item -ItemType Junction -Path $env:NC_QA_BROWSER_LINK -Target $env:NC_QA_BROWSER_SOURCE | Out-Null"],
            env=dict(os.environ, NC_QA_BROWSER_LINK=str(root / "components" / "your-browser"),
                     NC_QA_BROWSER_SOURCE=str(component)),
            check=True,
        )
    process = run_game(root, runtime, extra_env={"NC_BROWSER_QA": "1",
                                               "NC_BROWSER_QA_ABSENT": "1" if not (component or missing_runtime) else "",
                                               **({"NC_BROWSER_QA_MISSING_RUNTIME": "1"} if missing_runtime else {})})
    log_path = root / "profile" / "logs" / "nocontent.log"
    def log():
        return content(log_path)

    try:
        if not component:
            expected = "runtime_notice_pass" if missing_runtime else "absent_pass"
            wait_for(lambda: expected in log())
            drain(process, runtime)
            assert "subprocess_started" not in log()
            print(f"{backend} {expected}: PASS", flush=True)
            return
        wait_for(lambda: "world_frame_uploaded" in log(), seconds=14)
        first_frame = re.search(r"world_frame_uploaded (\d+)x(\d+)", log())
        assert int(first_frame.group(1)) >= 1100 and int(first_frame.group(2)) >= 550, first_frame.group(0)
        signal(runtime, "native-qa-capture.request")
        wait_for(lambda: (root / "room-preview.png").is_file())
        wait_for(lambda: "history_pass" in log(), seconds=23)
        assert all(marker in log() for marker in ("dormant_pass", "world_frame_uploaded", "unicode_pass",
                                                 "world_toolbar_uploaded", "world_address_pass", "scroll_pass",
                                                 "resize_pass", "carry_pass", "q_only_input_pass", "dock_click_pass"))
        assert "limit_commit_bytes=2300000000 " in log()
        initial = browser_processes(root)
        renderers = [proc for proc in initial if "--type=renderer" in (proc["CommandLine"] or "")]
        assert renderers, initial
        assert all("--no-sandbox" not in (proc["CommandLine"] or "") for proc in initial)
        broker = re.search(r"subprocess_started .* pid=(\d+)", log()).group(1)
        subprocess.run(["taskkill", "/F", "/PID", broker], check=True, capture_output=True)
        wait_for(lambda: "recovery_pass" in log(), seconds=14)
        signal(root, "native-qa-browser-close.request")
        wait_for(lambda: "close_pass" in log() and log().count("peak_job_commit_bytes=") >= 2)
        drain(process, runtime)
        assert not browser_processes(root)
        peaks = re.findall(r"peak_job_commit_bytes=(\d+)", log())
        print(f"{backend} in-world toolbar, navigation, Unicode, scrolling, resize, carry, recovery, closure: PASS. "
              f"Chromium processes={len(initial)}, job peaks={peaks}, screenshot={root / 'room-preview.png'}",
              flush=True)
    finally:
        if process.poll() not in (None,0):
            print(log()[-2500:], content(log_path.with_name("nocontent-errors.log")), flush=True)
        if process.poll() is None:
            process.kill()
            process.wait()
            print(log()[-3000:], flush=True)


if __name__ == "__main__":
    parser = ArgumentParser()
    parser.add_argument("component", type=Path)
    parser.add_argument("--backend", choices=["gl", "vk"], action="append")
    args = parser.parse_args()
    for selected in args.backend or ["gl", "vk"]:
        check(selected, None)
        check(selected, None, missing_runtime=True)
        check(selected, args.component.resolve())
