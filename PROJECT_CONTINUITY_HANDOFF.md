# PROJECT_CONTINUITY_HANDOFF

## Project
Custom Winlator Mali fork targeting MediaTek Dimensity 8400 (Mali-G720 MC7, Cortex-A725, LPDDR5X).

## Scope / safety rails
- Work only on `winlator-mali-1.2-baseline` for the current 1.2 workstream.
- Base is the verified Winlator Mali 1.2 commit `e34f1e87f875fa143bf5bca6bd37fc2f781528d9`.
- Do NOT use 1.2.1 as the base; it was explicitly excluded.
- Do not alter `bionic-mali-1.2` or other branches.
- Never claim a build, device test, benchmark, or patch verification unless actually performed and recorded.
- Preserve Wine/Box64/FEXCore compatibility and permissions; prefer measurements before optimizations.
- Mali-specific work must verify actual exposed driver capabilities and include fallback paths.
- Update this document on each meaningful investigation, change, commit, measurement, limitation, or next-step decision.

## Repository / branch
- Repository: https://github.com/ItDoTakeTime/WinlatorMali
- Working branch: `winlator-mali-1.2-baseline`
- Branch URL: https://github.com/ItDoTakeTime/WinlatorMali/tree/winlator-mali-1.2-baseline

## Work log

### Baseline established
- Verified target release commit: `e34f1e87f875fa143bf5bca6bd37fc2f781528d9`.
- Working branch was created from that SHA.
- Other branches were left untouched.

### Source investigation
- `app/src/main/java/com/winlator/cmod/container/Container.java`: default mappings include C (prefix drive_c), D (Android Downloads), F (external/shared storage).
- `app/src/main/java/com/winlator/cmod/core/WineUtils.java`: recreates dosdevices symlinks for C/Z and configured drives. This is a potential metadata/path-cost investigation target; not yet measured.
- `app/src/main/java/com/winlator/cmod/core/ProcessHelper.java`: ProcessBuilder-based launch, environment/workdir handling, optional debug callbacks, reflective PID acquisition.
- `GuestProgramLauncherComponent.java`: startup extraction/update, dependency check, environment setup and process launch.
- `ContainerManager.java`: recursive container duplication, with chmod callback; duplication is not necessarily game launch time.
- Hypothesis only (not measured): shared-storage/FUSE paths may have different metadata and small-file behavior from app-private storage.

### Launch instrumentation commit
- Commit: `ccf944e6e0243382d0ce96f85cef2842194f0657`
- File: `app/src/main/java/com/winlator/cmod/xenvironment/components/GuestProgramLauncherComponent.java`
- Added monotonic `SystemClock.elapsedRealtimeNanos()` stage timing in `start()`.
- Emits `WinlatorLaunchPerf` log metrics: emulator_setup_ms, dependency_check_ms, exec_guest_ms, total_ms, pid.
- Scope is diagnostic only; no emulator configuration or optimization behavior intended.
- The commit/branch update was reported verified via GitHub.
- No Android build or on-device validation has been performed.

### FileUtils investigation (latest)
- File: `app/src/main/java/com/winlator/cmod/core/FileUtils.java`.
- `copy(File,File,Callback)` skips symbolic links, recursively lists directory names, creates directories, copies files via FileChannel.transferTo, invokes callback on destination entries.
- Its recursive copy currently logs failures yet continues; some file-copy IOException path returns true, which can conceal copy failures. This behavior must be considered carefully; avoid changing semantics without call-site analysis.
- The Context/File overload has a different failure policy and returns false for copy errors; it invokes callback for directories and files.
- Uri-copy methods use a 1 KiB buffer; not yet evaluated for performance.
- No benchmark has been run; do not assume transferTo is slower or faster on Android storage.

## Current status
- Instrumentation patch is committed to the target branch.
- This handoff file is being added now.
- No FileUtils optimizations have been committed.
- No APK build, device validation, or performance benchmark has been conducted.

## Next investigation steps
1. Map call sites of FileUtils recursive-copy methods, and understand failure/permission expectations.
2. Identify safe benchmark strategy and build/test availability before changing copy behavior.
3. Inspect launch path stages and ProcessHelper to identify measured costs; consider potential dependency-check overhead, but do not remove checks without establishing safety.
4. Design and implement low-risk, isolated improvements only when evidence supports them.
5. Continue graphics research focused on Mali-G720: validate Android Vulkan/GLES capabilities, identify bottleneck/compatibility paths and fallbacks.
6. Update this handoff after each meaningful step, commit, and verified outcome.
