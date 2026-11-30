#!/usr/bin/env python3
"""Summarize repeated Winlator launch event samples from one or more CSV captures."""
import argparse
import csv
import math
import statistics
import sys
from collections import defaultdict
from pathlib import Path

METRICS = {
    "launch_complete": ("emulator_setup_ms", "dependency_check_ms", "exec_guest_ms", "total_ms"),
    "first_application_window_mapped": ("elapsed_ms",),
    "first_application_content": ("elapsed_ms",),
    "first_dri3_present": ("elapsed_ms",),
    "first_glx_present": ("elapsed_ms",),
}
OUTPUT_COLUMNS = ("event", "metric", "samples", "median_ms", "min_ms", "max_ms", "p90_ms")


def summarize(paths):
    samples = defaultdict(list)
    for path in paths:
        with path.open("r", newline="", encoding="utf-8-sig") as source:
            reader = csv.DictReader(source)
            if not reader.fieldnames or not {"event", "elapsed_ms"}.issubset(reader.fieldnames):
                raise ValueError(f"{path}: missing required event/elapsed_ms columns")
            for line_number, row in enumerate(reader, start=2):
                event = (row.get("event") or "").strip()
                for metric in METRICS.get(event, ()):
                    raw = (row.get(metric) or "").strip()
                    if not raw:
                        continue
                    try:
                        value = float(raw)
                    except ValueError as exc:
                        raise ValueError(f"{path}:{line_number}: invalid {metric} value {raw!r}") from exc
                    if not math.isfinite(value) or value < 0:
                        raise ValueError(f"{path}:{line_number}: {metric} must be a finite non-negative number")
                    samples[(event, metric)].append(value)
    result = []
    for (event, metric), values in sorted(samples.items()):
        ordered = sorted(values)
        p90_index = max(0, math.ceil(0.90 * len(ordered)) - 1)
        result.append({
            "event": event,
            "metric": metric,
            "samples": len(ordered),
            "median_ms": f"{statistics.median(ordered):.3f}",
            "min_ms": f"{ordered[0]:.3f}",
            "max_ms": f"{ordered[-1]:.3f}",
            "p90_ms": f"{ordered[p90_index]:.3f}",
        })
    return result


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("captures", nargs="+", type=Path, help="CSV captures from the same cohort (e.g. cold only)")
    parser.add_argument("-o", "--output", type=Path, default=Path("launch-summary.csv"), help="summary CSV destination")
    args = parser.parse_args(argv)
    try:
        rows = summarize(args.captures)
    except (OSError, ValueError) as error:
        print(error, file=sys.stderr)
        return 2
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("w", newline="", encoding="utf-8") as destination:
        writer = csv.DictWriter(destination, fieldnames=OUTPUT_COLUMNS)
        writer.writeheader()
        writer.writerows(rows)
    print(f"Wrote {len(rows)} event/metric summaries to {args.output}")
    if not rows:
        print("No recognized timing samples found.", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
