#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
RAW_LOG="${1:-winlator-launch-$(date +%Y%m%d-%H%M%S).log}"
OUTPUT_CSV="${2:-${RAW_LOG%.*}.csv}"
if ! command -v adb >/dev/null 2>&1; then echo "adb was not found in PATH." >&2; exit 1; fi
if ! command -v python3 >/dev/null 2>&1; then echo "python3 was not found in PATH." >&2; exit 1; fi
if ! adb get-state >/dev/null 2>&1; then echo "No authorized Android device is available through adb." >&2; exit 1; fi
mkdir -p "$(dirname -- "$RAW_LOG")"
echo "Capturing Winlator launch timing events to: $RAW_LOG"
echo "Launch the test shortcut and repeat trials; press Ctrl-C when finished."
echo "The device log buffer will not be cleared."
if [[ -n "${ANDROID_SERIAL:-}" ]]; then
    adb -s "$ANDROID_SERIAL" logcat -v epoch -s WinlatorLaunchPerf:I WinlatorStartupPerf:I > "$RAW_LOG" &
else
    adb logcat -v epoch -s WinlatorLaunchPerf:I WinlatorStartupPerf:I > "$RAW_LOG" &
fi
LOGCAT_PID=$!
cleanup() { kill "$LOGCAT_PID" 2>/dev/null || true; wait "$LOGCAT_PID" 2>/dev/null || true; }
trap cleanup EXIT INT TERM
wait "$LOGCAT_PID" || true
trap - EXIT INT TERM
python3 "$SCRIPT_DIR/parse_winlator_logcat.py" "$RAW_LOG" "$OUTPUT_CSV"
