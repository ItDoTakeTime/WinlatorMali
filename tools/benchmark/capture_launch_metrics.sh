#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
RAW_LOG="${1:-winlator-launch-$(date +%Y%m%d-%H%M%S).log}"
OUTPUT_CSV="${2:-${RAW_LOG%.*}.csv}"
METADATA_FILE="${RAW_LOG%.*}.metadata.txt"
if ! command -v adb >/dev/null 2>&1; then echo "adb was not found in PATH." >&2; exit 1; fi
if ! command -v python3 >/dev/null 2>&1; then echo "python3 was not found in PATH." >&2; exit 1; fi
if [[ -n "${ANDROID_SERIAL:-}" ]]; then
    ADB=(adb -s "$ANDROID_SERIAL")
else
    ADB=(adb)
fi
if ! "${ADB[@]}" get-state >/dev/null 2>&1; then
    echo "No authorized Android device is available through adb." >&2
    exit 1
fi
mkdir -p "$(dirname -- "$RAW_LOG")"
echo "Capturing Winlator launch timing events to: $RAW_LOG"
echo "Launch the test shortcut and repeat trials; press Ctrl-C when finished."
echo "The device log buffer will not be cleared."
{
    printf "[device_properties_and_cpu_topology]\n"
    "${ADB[@]}" shell '
for property in ro.product.manufacturer ro.product.model ro.product.device ro.soc.manufacturer ro.soc.model ro.hardware ro.hardware.egl ro.hardware.vulkan ro.gfx.driver.0 ro.gfx.driver.1 ro.board.platform ro.build.version.release ro.build.version.sdk ro.build.fingerprint ro.vendor.build.fingerprint; do
    printf "%s=" "$property"
    getprop "$property"
done
printf "cpu_online="
cat /sys/devices/system/cpu/online 2>/dev/null || true
for policy in /sys/devices/system/cpu/cpufreq/policy[0-9]*; do
    [ -d "$policy" ] || continue
    echo "[$policy]"
    for field in related_cpus affected_cpus cpuinfo_max_freq scaling_max_freq scaling_governor; do
        if [ -r "$policy/$field" ]; then
            printf "%s=" "$field"
            cat "$policy/$field"
        fi
    done
done
' 2>/dev/null | tr -d "\r" || true
    printf "[surfaceflinger_gles]\n"
    "${ADB[@]}" shell dumpsys SurfaceFlinger 2>/dev/null | grep -Ei "GLES:|GL_VENDOR|GL_RENDERER|GL_VERSION" | head -n 20 | tr -d "\r" || true
    printf "[gpu_service_diagnostics]\n"
    "${ADB[@]}" shell dumpsys gpu 2>/dev/null | grep -Ei "gpu|driver|vulkan|egl|render|version|device" | head -n 80 | tr -d "\r" || true
    printf "[thermalservice_at_capture_start]\n"
    "${ADB[@]}" shell dumpsys thermalservice 2>/dev/null | grep -Ei "Thermal Status|Temperature|mValue|mType|mName" | head -n 40 | tr -d "\r" || true
} > "$METADATA_FILE"
printf "logcat_capture_started_utc=%s\n" "$(date -u +%Y-%m-%dT%H:%M:%SZ)" >> "$METADATA_FILE"
echo "Device metadata saved to: $METADATA_FILE"
LOGCAT_PID=""
CAPTURE_INTERRUPTED=0
cleanup() {
    if [[ -n "$LOGCAT_PID" ]]; then
        kill "$LOGCAT_PID" 2>/dev/null || true
        wait "$LOGCAT_PID" 2>/dev/null || true
        LOGCAT_PID=""
    fi
}
handle_signal() {
    CAPTURE_INTERRUPTED=1
    cleanup
}
trap cleanup EXIT
trap handle_signal INT TERM

"${ADB[@]}" logcat -v epoch -s WinlatorLaunchPerf:I WinlatorStartupPerf:I > "$RAW_LOG" &
LOGCAT_PID=$!
if [[ "$CAPTURE_INTERRUPTED" -eq 1 ]]; then
    cleanup
    exit 130
fi

set +e
wait "$LOGCAT_PID"
LOGCAT_STATUS=$?
set -e
LOGCAT_PID=""
if [[ "$CAPTURE_INTERRUPTED" -eq 0 ]]; then
    echo "adb logcat exited before capture was stopped (status $LOGCAT_STATUS); capture is incomplete." >&2
    exit 1
fi

trap - INT TERM
python3 "$SCRIPT_DIR/parse_winlator_logcat.py" "$RAW_LOG" "$OUTPUT_CSV"
