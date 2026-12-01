#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
CAPTURE_SCRIPT="$SCRIPT_DIR/capture_launch_metrics.sh"
TEMP_DIR="$(mktemp -d)"
CAPTURE_PID=""

cleanup() {
    if [[ -n "$CAPTURE_PID" ]]; then
        kill -TERM "$CAPTURE_PID" 2>/dev/null || true
        wait "$CAPTURE_PID" 2>/dev/null || true
    fi
    rm -rf "$TEMP_DIR"
}
trap cleanup EXIT

FAIL_BIN="$TEMP_DIR/fail-bin"
mkdir -p "$FAIL_BIN"
cat > "$FAIL_BIN/adb" <<'ADB'
#!/usr/bin/env bash
if [[ "$1" == "get-state" ]]; then
    exit 0
fi
if [[ "$1" == "logcat" ]]; then
    exit 7
fi
exit 1
ADB
chmod +x "$FAIL_BIN/adb"

if PATH="$FAIL_BIN:$PATH" bash "$CAPTURE_SCRIPT" "$TEMP_DIR/fail.log" "$TEMP_DIR/fail.csv" >"$TEMP_DIR/fail.out" 2>"$TEMP_DIR/fail.err"; then
    echo "capture unexpectedly accepted an adb logcat failure" >&2
    exit 1
fi
grep -q "capture is incomplete" "$TEMP_DIR/fail.err"

RUN_BIN="$TEMP_DIR/run-bin"
mkdir -p "$RUN_BIN"
cat > "$RUN_BIN/adb" <<'ADB'
#!/usr/bin/env bash
if [[ "$1" == "get-state" ]]; then
    exit 0
fi
if [[ "$1" == "shell" ]]; then
    if [[ "$2" == "dumpsys" && "$3" == "SurfaceFlinger" ]]; then
        echo "GLES: ARM, Mali-G720 MC7"
    elif [[ "$2" == "dumpsys" && "$3" == "thermalservice" ]]; then
        echo "Thermal Status: 0"
        echo "Temperature{mValue=34.0 mType=CPU mName=cpu0}"
    else
        echo "ro.product.model=FakeModel"
        echo "ro.hardware.egl=mali"
        echo "ro.hardware.vulkan=mali"
        echo "cpu_online=0-7"
        echo "[policy0]"
        echo "related_cpus=0-7"
    fi
    exit 0
fi
if [[ "$1" == "logcat" ]]; then
    echo "1796061601.250 3210 3210 I WinlatorStartupPerf: event=first_glx_present elapsed_ms=123 pid=99 window_class=GameWindow"
    trap 'exit 0' INT TERM
    while true; do sleep 1; done
fi
exit 1
ADB
chmod +x "$RUN_BIN/adb"

PATH="$RUN_BIN:$PATH" bash "$CAPTURE_SCRIPT" "$TEMP_DIR/stop.log" "$TEMP_DIR/stop.csv" >"$TEMP_DIR/stop.out" 2>"$TEMP_DIR/stop.err" &
CAPTURE_PID=$!
for attempt in {1..100}; do
    if grep -q "WinlatorStartupPerf" "$TEMP_DIR/stop.log" 2>/dev/null; then
        break
    fi
    sleep 0.05
done
if ! grep -q "WinlatorStartupPerf" "$TEMP_DIR/stop.log" 2>/dev/null; then
    echo "fake adb logcat did not start" >&2
    exit 1
fi

kill -TERM "$CAPTURE_PID"
wait "$CAPTURE_PID"
CAPTURE_PID=""
grep -q "first_glx_present" "$TEMP_DIR/stop.csv"
grep -q "FakeModel" "$TEMP_DIR/stop.metadata.txt"
grep -q "ro.hardware.egl=mali" "$TEMP_DIR/stop.metadata.txt"
grep -q "Mali-G720 MC7" "$TEMP_DIR/stop.metadata.txt"
grep -q "\[gpu_service_diagnostics\]" "$TEMP_DIR/stop.metadata.txt"
grep -q "Thermal Status: 0" "$TEMP_DIR/stop.metadata.txt"
echo "benchmark capture shell tests passed"
