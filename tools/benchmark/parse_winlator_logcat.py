#!/usr/bin/env python3
"""Normalize Winlator launch timing logcat events into a CSV event stream."""
import argparse
import csv
import re
import sys
from pathlib import Path

LOG_LINE = re.compile(
    r"^(?P<timestamp>\S+)\s+(?P<app_pid>\d+)\s+\d+\s+"
    r"[VDIWEF]\s+(?P<tag>WinlatorLaunchPerf|WinlatorStartupPerf):\s*(?P<message>.*)$"
)
FIELD = re.compile(r"(?P<key>[A-Za-z_][A-Za-z0-9_]*)=(?P<value>.*?)(?=\s+[A-Za-z_][A-Za-z0-9_]*=|$)")
COLUMNS = [
    "timestamp", "app_pid", "tag", "event", "elapsed_ms",
    "emulator_setup_ms", "dependency_check_ms", "exec_guest_ms",
    "total_ms", "event_pid", "container", "shortcut", "window_class",
]


def parse_lines(lines):
    """Yield normalized dictionaries for the two Winlator performance tags."""
    for line in lines:
        match = LOG_LINE.match(line.strip())
        if not match:
            continue
        fields = {item.group("key"): item.group("value").strip()
                  for item in FIELD.finditer(match.group("message"))}
        tag = match.group("tag")
        yield {
            "timestamp": match.group("timestamp"),
            "app_pid": match.group("app_pid"),
            "tag": tag,
            "event": "launch_complete" if tag == "WinlatorLaunchPerf"
                     else fields.get("event", "startup_event"),
            "elapsed_ms": fields.get("elapsed_ms", ""),
            "emulator_setup_ms": fields.get("emulator_setup_ms", ""),
            "dependency_check_ms": fields.get("dependency_check_ms", ""),
            "exec_guest_ms": fields.get("exec_guest_ms", ""),
            "total_ms": fields.get("total_ms", ""),
            "event_pid": fields.get("pid", ""),
            "container": fields.get("container", ""),
            "shortcut": fields.get("shortcut", ""),
            "window_class": fields.get("window_class", ""),
        }


def main(argv=None):
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("input_log", type=Path, help="raw output captured by capture_launch_metrics.sh")
    cli.add_argument("output_csv", type=Path, help="destination CSV path")
    args = cli.parse_args(argv)
    with args.input_log.open("r", encoding="utf-8", errors="replace") as source:
        rows = list(parse_lines(source))
    args.output_csv.parent.mkdir(parents=True, exist_ok=True)
    with args.output_csv.open("w", newline="", encoding="utf-8") as destination:
        writer = csv.DictWriter(destination, fieldnames=COLUMNS)
        writer.writeheader()
        writer.writerows(rows)
    print(f"Wrote {len(rows)} timing events to {args.output_csv}")
    if not rows:
        print("No Winlator performance events found; launch a shortcut while capture is active.", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
