"""Summarize actual motion correction diagnostics, not IPC delivery latency."""
import csv
import json
import sys
from pathlib import Path


def summarize(path):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        rows = [r for r in csv.DictReader(stream) if all(v is not None for v in r.values())]
    spans, span = [], []
    for row in rows:
        if row["attached"] == "true":
            span.append(row)
        elif span:
            spans.append(span)
            span = []
    if span:
        spans.append(span)
    rows = spans[-1] if spans else []
    active = [r for r in rows if r["attached"] == "true" and r["playing"] == "true"
              and int(r["pending_moves"]) > 0]
    if not active:
        raise ValueError("No active predicted movement in this profile")
    return {
        "scope": "Actual Java client reconciliation; frame-sampled errors, not monitor latency",
        "samples": len(active),
        "max_reconciliation_error_m": max(float(r["prediction_max_error_m"]) for r in active),
        "hard_corrections": max(int(r["prediction_hard_corrections"]) for r in active),
        "max_pending_moves": max(int(r["pending_moves"]) for r in active),
    }


if __name__ == "__main__":
    result = summarize(Path(sys.argv[1]))
    print(json.dumps(result, indent=2))
