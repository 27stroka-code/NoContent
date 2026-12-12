"""Summarize real bridge runs; input ACK is not monitor or server latency."""
import csv
import json
import sys
from pathlib import Path


def rows(path):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        return [r for r in csv.DictReader(stream) if all(v is not None for v in r.values())]


def stats(values):
    values = sorted(values)
    return {name: round(values[int((len(values) - 1) * q)], 3)
            for name, q in [("p50", .5), ("p95", .95), ("p99", .99)]} if values else {}


def summarize(directory):
    host = rows(directory / "minecraft-host-profile.csv")
    active = [r for r in host if r["playing"] == "1" and r["ultrakill"] == "1"
              and int(r["received_frames"]) >= 80]
    if not active:
        raise ValueError(f"No active measurement in {directory}")
    elapsed = sum(float(r["frame_ms"]) for r in active) / 1000
    # Java CSV can include earlier attachments. Select the latest attached span.
    java = rows(directory / "java-profile.csv")
    spans, span = [], []
    for r in java:
        if r["attached"] == "true":
            span.append(r)
        elif span:
            spans.append(span)
            span = []
    if span:
        spans.append(span)
    last = spans[-1] if spans else []
    result = {
        "scope": "Local survival winterF, real Java + native bridge; input ACK excludes display and Minecraft server RTT",
        "active_seconds": round(elapsed, 3),
        "received_fps": round((int(active[-1]["received_frames"]) - int(active[0]["received_frames"])) / elapsed, 2),
        "resolution": sorted({f"{r['width']}x{r['height']}" for r in active if r["uploaded"] == "1"}),
        "upload_and_bridge_ms": stats([float(r["bridge_update_ms"]) for r in active if r["uploaded"] == "1"]),
        "input_application_ack_ms": stats([float(r["input_ack_ms"]) for r in active if float(r["input_ack_ms"]) > 0]),
        "host_frame_ms": stats([float(r["frame_ms"]) for r in active]),
        "java_capture_ms": stats([int(r["capture_ns"]) / 1e6 for r in last if int(r["capture_ns"]) > 0]),
        "java_frame_ms": stats([int(r["frame_ns"]) / 1e6 for r in last if int(r["frame_ns"]) > 0]),
        "gpu_upload_bytes_per_full_hd_frame": 1920 * 1080 * 4,
        "previous_float_upload_bytes_at_same_resolution": 1920 * 1080 * 16,
    }
    for column,key in [("input_frame_ms","input_to_received_frame_ms"),("input_upload_ms","input_to_texture_upload_ms")]:
        if active and column in active[0]:
            result[key]=stats([float(r[column]) for r in active if r["uploaded"]=="1" and float(r[column])>0])
    (directory / "summary.json").write_text(json.dumps(result, indent=2), encoding="utf-8")
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    summarize(Path(sys.argv[1]))
