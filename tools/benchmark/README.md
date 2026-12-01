# Winlator launch timing capture

This harness captures existing diagnostic milestones. It does not inject a workload, alter CPU/GPU settings, clear shader caches, or claim an FPS measurement.

## Requirements

- ADB-authorized Android device with the Winlator Mali build installed
- adb and Python 3 on the host computer

## Capture

From the repository root:

    bash tools/benchmark/capture_launch_metrics.sh

The script starts filtered logcat capture without clearing the device log buffer. Before capture it writes a metadata sidecar (`*.metadata.txt`) containing the logcat capture start time, Android build/product properties, readable CPU online/cpufreq policy topology, available SurfaceFlinger GLES renderer lines, best-effort GPU-service diagnostics from `dumpsys gpu` when exposed by the Android build, and the initial thermal-service status/temperature readings when exposed by Android. Launch the test shortcut while capture is active, repeat trials, then press Ctrl-C. It writes a raw log, normalized CSV, and metadata sidecar. Set ANDROID_SERIAL when more than one device is connected:

    ANDROID_SERIAL=DEVICE_SERIAL bash tools/benchmark/capture_launch_metrics.sh run-a.log run-a.csv

The selected serial is now used for both the device preflight and logcat stream, so multi-device ADB setups do not fail the preflight with an ambiguous-device error. If logcat exits before you stop the capture with Ctrl-C or SIGTERM (for example, after an ADB/device disconnect), the script fails instead of silently treating a partial log as a complete capture.

Before combining captures from different builds, compare their stable device metadata:

    python3 tools/benchmark/compare_capture_metadata.py build-a.metadata.txt build-b.metadata.txt

The checker fails with exit code 1 when stable Android build/product, CPU, or SurfaceFlinger GLES metadata differs. It returns exit code 2 and labels the comparison `INCOMPLETE` if either sidecar lacks the required device identity (model, device, build fingerprint, SDK), online CPU list, at least one readable cpufreq policy CPU map, or SurfaceFlinger GLES renderer line; two captures with the same missing fields are not treated as a valid match. EGL/Vulkan driver properties are compared when exposed by the device, but are not mandatory because Android OEM builds do not consistently publish them through readable system properties. It reports initial thermal-service differences separately as context, since temperature is expected to vary between trials.

To parse an existing capture:

    python3 tools/benchmark/parse_winlator_logcat.py run-a.log run-a.csv

## Summarize repeated trials

Keep cold and warm captures separate. Pass all CSV files from one cohort to the summary tool:

    python3 tools/benchmark/summarize_launch_metrics.py cold-*.csv -o cold-summary.csv
    python3 tools/benchmark/summarize_launch_metrics.py warm-*.csv -o warm-summary.csv

The summary reports sample count, median, minimum, maximum and nearest-rank p90 for each event/metric. It keeps launcher-stage metrics separate from XServer milestones; it never adds or compares timings that have different start markers. Only recognized event/metric pairs are summarized, and malformed or non-finite numeric values are rejected.

## Event meanings

- launch_complete: emulator setup, dependency check, guest-launch preparation/spawn, and launcher total time from WinlatorLaunchPerf. `exec_guest_ms` measures the synchronous `execGuestProgram()` path (environment construction, helper-library preparation/copying, command setup, and `ProcessHelper.exec()` handoff/PID return); it is not Wine initialization, guest application readiness, or first-frame time. Its `event_pid` is the PID returned by the guest-launch handoff.
- first_application_window_mapped: first application window observed by XServer.
- first_application_content: first application-window content update observed by XServer.
- first_dri3_present: first qualifying DRI3 `PresentPixmap` submission for a direct hardware-buffer drawable from a non-root X window. This can capture GPU-rendered child surfaces that are not classified as application windows. It proves a DRI3 present request reached XServer, not that the submitted buffer contains visible/non-black pixels or that the game reached a stable first frame.
- first_glx_present: first GLX swap-buffer request for a non-root X window whose framebuffer readback completed successfully in Gladio. This is a GLX-path milestone; it does not prove that the frame contains visible/non-black pixels or that the game reached a stable first frame. GLX pixmap swaps without a matching X window are intentionally not attributed to a window.

The CSV `event_pid` column preserves the source log's `pid` value without assuming every event refers to the same process: launcher events report the PID returned by `ProcessHelper.exec()`, while XServer milestones report the window's process PID when available (falling back to the launcher PID). Do not use it as a cross-event launch-session key.

All XServer milestones are measured from XServerDisplayActivity creation. The DRI3-present and GLX-present markers are separate graphics-path signals, not substitutes for the application-window marker. They should be compared only within matching workloads and configurations; neither is equivalent to first input response, completed shader compilation, or stable gameplay.

## Comparison protocol

1. Use the same Dimensity 8400 device, OS build, game version/data, Wine prefix state, resolution, graphics driver/wrapper, DXVK version, Box64 configuration, and game settings for both builds.
2. Keep thermal state, refresh rate, and power mode consistent; record device temperature where possible.
3. Run at least five cold launches per build after force-stopping the app. Do not delete game data or shader caches between trials.
4. Run at least five warm launches per build without changing configuration. Keep cold and warm samples separate.
5. Capture Winlator events for each set. For GameNative, collect equivalent launch milestones if exposed; otherwise record the same externally defined start and ready points manually and label the method.
6. Compare medians and spread, not the fastest single run. Do not combine launcher total with first-window time as though they share a start marker.
7. Measure gameplay frame pacing separately with the same in-game benchmark/replay and a frame-timeline-capable capture method. Report average FPS, 1% low, frame-time percentiles, and thermal clock behavior only when raw measurements exist.

CSV rows are event records in capture order. Keep the raw log alongside the CSV so results remain auditable.
