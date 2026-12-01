#!/usr/bin/env python3
"""Compare stable Android/device metadata from two benchmark capture sidecars."""
import argparse
import sys
from pathlib import Path

THERMAL_SECTION = "thermalservice_at_capture_start"
REQUIRED_STABLE_KEYS = {
    "device_properties_and_cpu_topology.ro.product.model",
    "device_properties_and_cpu_topology.ro.product.device",
    "device_properties_and_cpu_topology.ro.build.fingerprint",
    "device_properties_and_cpu_topology.ro.build.version.sdk",
    "device_properties_and_cpu_topology.cpu_online",
    "surfaceflinger_gles",
}


def missing_required_metadata(metadata):
    missing = sorted(key for key in REQUIRED_STABLE_KEYS if not metadata.get(key))
    if not any(key.startswith("policy") and key.endswith(".related_cpus") and value
               for key, value in metadata.items()):
        missing.append("CPU cpufreq policy related_cpus")
    return missing


def load_metadata(path):
    stable = {}
    thermal = []
    section = ""
    with path.open("r", encoding="utf-8", errors="replace") as source:
        for raw_line in source:
            line = raw_line.rstrip("\r\n")
            if not line:
                continue
            if line.startswith("[") and line.endswith("]"):
                section = line[1:-1]
                continue
            if "=" in line:
                key, value = line.split("=", 1)
                if key == "logcat_capture_started_utc":
                    continue
                if section == THERMAL_SECTION:
                    thermal.append(f"{key}={value.strip()}")
                else:
                    stable[f"{section}.{key}"] = value.strip()
            elif section == THERMAL_SECTION:
                thermal.append(line.strip())
            elif section == "surfaceflinger_gles":
                stable.setdefault(section, "")
                stable[section] += ("\n" if stable[section] else "") + line.strip()
    return stable, thermal


def compare_metadata(first_path, second_path):
    first, first_thermal = load_metadata(first_path)
    second, second_thermal = load_metadata(second_path)
    differences = []
    for key in sorted(set(first) | set(second)):
        left = first.get(key)
        right = second.get(key)
        if left != right:
            differences.append((key, left, right))
    return differences, first_thermal != second_thermal


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("first", type=Path, help="metadata sidecar for the first build/capture")
    parser.add_argument("second", type=Path, help="metadata sidecar for the second build/capture")
    args = parser.parse_args(argv)
    try:
        differences, thermal_changed = compare_metadata(args.first, args.second)
    except OSError as error:
        print(error, file=sys.stderr)
        return 2

    missing_first = missing_required_metadata(load_metadata(args.first)[0])
    missing_second = missing_required_metadata(load_metadata(args.second)[0])
    if missing_first or missing_second:
        print("Metadata completeness: INCOMPLETE")
        if missing_first:
            print("  first capture missing: " + ", ".join(missing_first))
        if missing_second:
            print("  second capture missing: " + ", ".join(missing_second))

    if missing_first or missing_second:
        if differences:
            print("Stable device/build/CPU/GLES metadata: MISMATCH (incomplete captures)")
            for key, first, second in differences:
                left = "<missing>" if first is None else first
                right = "<missing>" if second is None else second
                print(f"  {key}: {left} -> {right}")
        else:
            print("Stable device/build/CPU/GLES metadata: NOT EVALUATED (incomplete)")
    elif differences:
        print("Stable device/build/CPU/GLES metadata: MISMATCH")
        for key, first, second in differences:
            left = "<missing>" if first is None else first
            right = "<missing>" if second is None else second
            print(f"  {key}: {left} -> {right}")
    else:
        print("Stable device/build/CPU/GLES metadata: MATCH")

    if thermal_changed:
        print("Initial thermal snapshot: DIFFERENT (context only; not part of stable metadata match)")
    else:
        print("Initial thermal snapshot: MATCH")
    if missing_first or missing_second:
        return 2
    return 1 if differences else 0


if __name__ == "__main__":
    raise SystemExit(main())
