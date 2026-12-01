# Winlator Mali pre-release test plan

## Build under test

The pre-release candidate is built from the `winlator-mali-1.2-baseline` branch by the
`Build Winlator Mali APK` GitHub Actions workflow. Push builds use the standard debug
flavor and upload the APK as a workflow artifact. The artifact is a test build, not a
production-signed release.

Record the exact workflow run URL and commit SHA alongside every test report. Do not
mix results from different APK artifacts.

## Automated checks

The workflow runs the native BC texture, PBO, decoder, DXT alpha, thread-pool and
ring-buffer regression tests; Android unit tests; benchmark capture shell syntax and
behavior tests; benchmark parser tests; and APK assembly.

A candidate is eligible for device testing only when the workflow for its exact commit
finishes successfully and the APK artifact is present.

## Dimensity 8400 / Mali-G720 MC7 device checks

Record Android build fingerprint, Mali driver version, Vulkan and GLES version strings,
available Vulkan/GLES extensions, Winlator container configuration, Wine version,
Box64 version and graphics wrapper selection.

Test at minimum:
- App install, first launch, container creation and clean shutdown.
- GLX context create/switch/destroy, multiple clients and client disconnect cleanup.
- Texture uploads: uncompressed, BC1/BC3/BC5/BC7, mipmaps, PBO-backed uploads and
  non-PBO uploads; verify fallback/transcode output and cache behavior.
- Buffer objects: array, element, pixel pack/unpack, copy, uniform, texture, transform
  feedback, indirect, shader-storage and atomic-counter targets where exposed by the
  guest GL profile.
- Framebuffer completeness, readback, synchronization and renderer recovery after
  context teardown.
- Benchmark capture repeatability: same workload, warm-up policy, run count, thermal
  state, resolution and capture metadata for each run.

Attach logcat, guest Wine/DXVK logs, benchmark JSON/CSV and screenshots only when they
are relevant to a failure or visual regression.

## Known limitations

- X Sync `TriggerFence` implements the protocol's explicit client-trigger operation;
  it is not a GPU-completion primitive. A separate renderer/GPU completion barrier would
  be required to prove that submitted GL work has completed across contexts.
- No Dimensity 8400 device validation is implied by a successful GitHub Actions build.
- Mali extension availability is device-driver-specific; do not infer support from the
  Android API level or from another Mali device.

## Result classification

- **CI pass:** automated checks and APK assembly succeeded for the exact commit.
- **Install pass:** the produced APK installs and launches on the target device.
- **Graphics pass:** the relevant GLX, buffer, texture, framebuffer and synchronization
  cases pass on the target Mali driver.
- **Benchmark pass:** repeated captures are complete and comparable with environment
  metadata recorded.

A pre-release should remain marked as testing-only until device graphics and benchmark
results have been reviewed.
