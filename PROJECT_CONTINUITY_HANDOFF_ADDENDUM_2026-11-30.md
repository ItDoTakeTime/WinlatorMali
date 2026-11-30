# Winlator Mali continuity addendum — 2026-11-30

## Latest verified baseline
- Repository: https://github.com/ItDoTakeTime/WinlatorMali
- Work branch: `winlator-mali-1.2-baseline`; default branch `bionic-mali-1.2` remains untouched.
- Prior source head: `1e342d3481595e461f6dcb90a5d194bb82a8c10b`.
- GitHub Actions run #227 (`46488004220`) completed successfully on that head. CPU-affinity unit tests, benchmark parser tests, APK build and artifact upload all passed.
- Uploaded artifact: `winlator-mali--`, artifact ID `15410832743`, 407,399,249 bytes, SHA-256 `50abc4cb6e7f6e133c0f9d13b64935ed11ca8885f4f639a99a89cbe6b9dc0f7c`.
- CI confirms compile/package and automated tests only. No physical Dimensity 8400 runtime or GameNative comparison has been performed.

## Benchmark harness follow-up
- Fixed `tools/benchmark/capture_launch_metrics.sh` so `ANDROID_SERIAL` selects the same ADB device for both `get-state` preflight and filtered logcat capture. Previously the preflight used unqualified `adb get-state`, which failed when multiple devices were connected even if ANDROID_SERIAL was set.
- Added `tools/benchmark/summarize_launch_metrics.py` to aggregate repeated CSV captures from one cohort into per-event/per-metric sample count, median, min, max and nearest-rank p90. Launcher-stage metrics and XServer milestones remain separate; no cross-marker arithmetic is performed.
- Added four summary-tool unit tests. The existing GitHub Actions discovery command already runs all `test_*.py` files in `tools/benchmark`, so no workflow modification is required.
- Updated `tools/benchmark/README.md` with multi-device capture and separate cold/warm summary commands.
- Local verification before commit: `bash -n` passed and all eight Python benchmark tests passed (four parser + four summary tests). This is local script/test validation, not Android build validation; the next push-triggered CI run must confirm the combined branch.

## Next work
1. Confirm CI for the follow-up commit, including Java tests, all Python benchmark tests, APK build and artifact upload.
2. Use the capture harness on the actual Dimensity 8400 device to gather at least five cold and five warm trials per build, preserving raw logs and CSVs.
3. Compare GameNative and Winlator only with the same game/prefix/driver/DXVK/Box64/resolution/thermal conditions. Label any GameNative manual timing separately if equivalent app instrumentation is unavailable.
4. Measure in-game frame pacing independently; startup milestone timings are not FPS, 1% lows or game-ready proof.
5. Continue to distinguish CI compilation from device validation. Do not claim a speedup without the paired raw measurements.

## CI confirmation and direct-render milestone follow-up
- The consolidated benchmark-capture commit `455351bbbfcb7049876a0d9a4e1b3631d11db861` completed GitHub Actions run #228 (`46489224939`) successfully. Java CPU-affinity tests, all eight Python benchmark tests, APK build and artifact upload passed.
- Artifact: `winlator-mali--`, ID `15412555135`, 407,399,248 bytes, SHA-256 `d2b288e7f848364ba50ceb2314eea386128dd2c0557e18fbade500d142ee6bab`.
- Code review found that the XServer direct-drawable callback (used by GPU-rendered child windows) could start the splash-screen close timer without emitting a dedicated timing event. Added a one-shot `first_direct_window_content` event separate from `first_application_content`, and taught the parser summary/tests to retain it. This avoids silently dropping the first visible GPU child-surface milestone when it is not an application-window event.
- This follow-up is source/test work pending its own CI run. It does not change rendering behavior or claim a measured speed improvement.
