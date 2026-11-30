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

### Drawable copy-area overlap safety patch
- File: `app/src/main/cpp/winlator/drawable.c`, JNI `Drawable_copyArea`.
- Source inspection identified use of `memcpy` for pixel-region copies, including same-buffer rectangles. X drawable copy operations can have overlapping source/destination rectangles; overlapping `memcpy` is undefined behavior and may corrupt pixels.
- Patch commit `e0d1c47eeb4ded8d74ac388849eec4195166941f`: switches row copies to `memmove`, and reverses row iteration for same-buffer downward copies to avoid overwriting source rows before they are read. Whole-buffer copy also uses `memmove`.
- This is a correctness hardening, not a performance claim. The JNI routine has no runtime tests yet; buffer geometry, clipping and other copy paths remain unvalidated. No build/device test.

### EGLImage-backed texture allocation hardening
- File: `app/src/main/cpp/winlator/renderer/egl.cpp`, `EGLRenderer::allocateTextureDirect()`.
- Commit `7c0281a8be8ad43845b09075c0ae7042561ae5f9`: drains pre-existing GLES errors before allocation so unrelated stale GL errors do not masquerade as texture creation failures; checks texture name generation and binding; checks the EGLImage attachment operation; and explicitly cleans up texture/image resources on failure.
- Scope is allocation-path robustness only. This does not claim that the Android Mali blob supports all EGLImage/GL extension paths; existing extension availability and device validation remain required. No build or device test has run.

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

### Follow-up inspection — copy and process paths
- `ContainerManager.duplicateContainer()` is the identified call site for the recursive File-to-File copy; it supplies a callback that chmods every copied destination node to 0771. That permission policy is part of duplication behavior and should not be casually changed.
- Duplication runs via `duplicateContainerAsync()` on an executor and posts completion to a Handler; it's user-facing container duplication, not guest launch.
- `FileUtils.copy(File,File,Callback)` has a concerning error contract: on a file IOException it logs the failure but returns true; directory recursion logs child failures and continues. This may yield partial copies that are treated as successful. Before changing it, inspect all usages and the UI/error expectations.
- `ProcessHelper.exec()` uses ProcessBuilder, sets environment and working directory, redirects streams to /dev/null when debug callbacks are absent, and reflectively reads PID. It already logs command/env extensively; do not add sensitive environment logging.
- `GuestProgramLauncherComponent.checkDependencies()` executes `ldd` on `usr/lib/libXau.so` on each start and reads stdout then stderr sequentially before waitFor. This merits separate investigation for launch overhead and pipe-blocking risk, but removing it or changing behavior needs validation.
- Search tool code-search returned no matches on this fork for literal FileUtils.copy searches (search index limitation); direct source inspection confirmed the duplication call site.
- Decision: no FileUtils behavior change yet. Build/device test and benchmark access are not established.

### Build-system reconnaissance
- `app/build.gradle` specifies Android Gradle Plugin 8.8.0, compile SDK 34, build tools 35.0.0, NDK 29.0.14206865, Java 17, arm64-v8a only, and three product flavors (standard, ludashi, antutu).
- `preBuild` depends on a `downloadAssets` task which downloads the large `imagefs.tzst` asset if absent. This is a build prerequisite and may prevent an offline/local build; do not remove or bypass it in a user-facing build without confirming packaging expectations.
- Repository top-level Gradle configuration is conventional; no GitHub workflow files at the two probed paths (`.github/workflows/android.yml`, `.github/workflows/build.yml`) were found. This is not proof that no workflow exists under other filenames.
- No build was run; build environment/toolchain and required assets are not available through the source-only inspection.
- Build metadata recorded to guide future validation; no Gradle or native configuration modified.

### Native Vulkan JNI audit — expanded

- Full inspection of `app/src/main/cpp/winlator/vulkan.c` confirms a cluster of native robustness issues in the Vulkan-information JNI helpers. These affect the diagnostic queries (version, vendor, renderer, extensions), not proven game-rendering failures.
- In `init_vulkan()`, `tmpdir`, `library_name`, and `native_library_dir` are not initialized before conditional setup; if the driver directory is absent or helper lookup fails, the call to `adrenotools_open_libvulkan()` can receive indeterminate pointers. `driver_path` is declared const at the call site but helper return values are not consistently checked.
- JNI helper functions (`get_native_library_dir`, `get_driver_path`, `get_library_name`) have missing error/exception checks and inconsistent ownership of UTF chars and allocated paths. Some acquired UTF strings are not released, and `get_driver_path()` does not free its allocated path. This is a resource-lifetime/robustness finding based on source inspection, not runtime evidence.
- The JNI query functions share global instance/physical-device/loader state and have incomplete cleanup on intermediate failures. For example, physical-device enumeration allocates its array but doesn't free it, and extension enumeration has incomplete error/cleanup handling. A targeted rewrite must avoid changing observable driver-selection behavior and must release the Vulkan instance/loader and JNI resources consistently.
- Native path audit is incomplete: the adrenotools implementation/header was not retrieved through the available GitHub file endpoint, so behavior of its custom-driver arguments is not independently confirmed.
- No native patch has been applied; this is a high-priority, scoped hardening candidate. The System loader path remains the intended non-custom-driver fallback, but custom driver failure fallback behavior must be checked in Java callsites before implementing.

### Native graphics reconnaissance
- Native CMake links EGL, GLESv2/GLESv3, Vulkan, adrenotools and ZeroFG, and includes renderer/post-processing and Mali counter sources. The build has GPU-facing paths worth reviewing separately.
- `GPUInformation.java` exposes JNI renderer/version/vendor/extensions, but its Java driver-support predicate only recognizes Adreno for non-System drivers. This is an existing selection guard; do not change it without understanding the app's driver choices and installed content.
- `winlator/vulkan.c` uses adrenotools to open custom driver paths, while the System path opens `/system/lib64/libvulkan.so`. This warrants robustness review: several native helper pointers/temporary path variables are not initialized before conditional use, and JNI string lifetime handling deserves scrutiny. No patch applied; path use and caller assumptions need fuller audit.
- `mali_counters.cpp` directly reads Mali KBASE hardware counters via `/dev/mali0`, with version/layout assumptions and ioctl protocol checks; Java disables permanently after unavailable/failure. Treat driver ABI sensitivity as a compatibility risk, not as a proven issue on this target. No changes.
- `postfx.cpp` initializes its SGSR shader only if GLES version parsing reports GLES 3.1 or newer, and drops the shader if compilation fails. It retains other paths, including copy and Lanczos. This is a fallback pattern; extension/driver behavior still requires on-device validation.
- These findings establish native graphics audit targets only. No graphics changes, extension claims, performance measurements or device tests have been made.


### EGL surface failure cleanup
- File: `app/src/main/cpp/winlator/renderer/egl.cpp`, `EGLRenderer::createEGLSurface()`.
- Source audit of the render-loop confirmed surface creation is serialized on the renderer thread and the loop skips drawing when no EGL surface is available. On `eglMakeCurrent()` failure, the function previously retained the newly created surface without a cleanup/reset path, leaving stale surface state and leaking the EGL surface.
- Commit `e35289fa3f45eae0cc5f073f680fa9ca8f812c95` now captures/logs the EGL error code, destroys the failed surface, and resets the member to `EGL_NO_SURFACE`.
- No automatic retry loop was added to avoid spinning on persistent OEM-driver/window failures. A later render request can re-enter surface creation.
- This is a lifecycle cleanup, not a driver compatibility fix or performance claim. No build or device validation.


### Follow-up EGL/JNI ownership audit
- Render-loop review: renderer commands are serialized through the event/state loop, but `nativeCreateSurface()` obtains an `ANativeWindow*` via `ANativeWindow_fromSurface()` and passes it into `EGLRenderer::createSurface()`. That API returns a retained native-window reference; the JNI path does not itself release it.
- `EGLRenderer::destroySurface()` currently nulls the stored pointer and requests EGL surface destruction via state, without an explicit `ANativeWindow_release()`. This is a probable native-window reference leak over surface recreation. Patch deferred: ownership must be handled on the render thread and must account for ordering of CREATE/DESTROY state requests and surface/context invalidation; do not release the pointer while EGL still references its window.
- Context init also ignores the result of surfaceless `eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context)` before constructing `DrawableShader`. This is a compatibility risk if surfaceless contexts are unavailable. Fallback design needs to avoid shader/buffer creation until a valid current context exists; requires tracing startup and drawable shader/postFX initialization.
- Shader constructor audit: compile/link failures are logged and `valid` is recorded, but buffer allocation and attribute lookup still proceed. This is a robustness candidate, not yet patched; callers should be audited for `isValid()` and GL state assumptions.
- AHB EGLImage texture reallocation path currently destroys the previous EGLImage before proving replacement succeeds, and on attachment failure destroys the GL texture. This can drop a drawable's GPU resource rather than retain old content. Consider a transactional replacement (new image/texture attachment checked before replacing) after ownership/GL context constraints are verified.
- No code change or device/build validation in this follow-up audit.


### Transactional EGLImage resize replacement
- Commit `9c7b5bbba1be0ac89aa6fcb9f0391a143e4f3047` modifies `EGLRenderer::reallocateTextureDirect()` in `app/src/main/cpp/winlator/renderer/egl.cpp`.
- The resize path now creates a candidate EGLImage first, clears stale GL errors, attempts attachment to the existing GL texture, and checks the attachment error. On failure it destroys only the candidate image and retains the existing texture/EGLImage resource; on success it swaps the stored EGLImage and destroys the previous image.
- This reduces destructive failure handling during AHardwareBuffer resize, assuming the EGLImage attachment API leaves the previous attachment intact when it reports failure; OEM behavior still needs device validation. No extension support was independently queried and no build/runtime test was performed.


### Vulkan physical-device enumeration leak fix
- Commit `2538cc772477e04a3cea3d7f5e4b9f2c1e1eb001` in `app/src/main/cpp/winlator/vulkan.c` frees the temporary `VkPhysicalDevice` array after successful enumeration, and frees it before returning on enumeration failure.
- The diagnostic JNI helpers share global Vulkan state and still have broader error-path/JNI string lifetime issues noted above; this isolated fix does not resolve them.
- No build or device validation was performed.


### ANativeWindow reference lifecycle fix
- Commits `a05ba40842e50005f0bc3cde0a9c419a4d2a28b7` and `49969b89a69e9f367cdcbddfa1903c049968b9bc` add render-thread-owned `surfaceWindow` tracking in `egl.hpp`/`egl.cpp`.
- The acquired reference from `ANativeWindow_fromSurface()` is retained by renderer state and released when the surface is destroyed or replaced, after EGL surface teardown. This addresses the source-visible path where JNI obtained a native-window reference but no release was visible.
- Lifecycle sequencing still needs Android surface recreation testing; no build or device validation was performed. This patch does not address unrelated renderer shutdown/context teardown ownership.


### Vulkan diagnostic-loader hardening
- `app/src/main/cpp/winlator/vulkan.c`: initialized custom-driver setup pointers before conditional path setup, only invokes adrenotools when the required paths/library metadata are available, and releases heap-owned temporary/path allocations.
- Custom-driver loader failure now falls back to the System Vulkan loader for diagnostic queries rather than passing uninitialized values into adrenotools. This preserves the existing custom-driver selection intent while improving failure handling.
- Fixed extension enumeration to check the result of the second Vulkan extension query (previously checked the stale first-query result), and frees the allocated extension list on success/failure. Also closes loader resources on that failure path and on missing Vulkan entry points.
- These are source-level robustness changes to the diagnostic JNI API, not fixes to game rendering or evidence of Mali blob compatibility. No build or device test has been run; helper JNI-string lifetime and broader query error-path cleanup remain outstanding.


### Vulkan JNI ownership and query lifecycle rewrite
- Commits `8d8fa7660073cfea5d86a15cc79919df73b879a2` and `9ecdcf97e0471b05340796247eb6c15faa829c29` update `app/src/main/cpp/winlator/vulkan.c`.
- JNI helper paths now check class/method/object/string failures, clear pending JNI exceptions on handled failure paths, copy UTF strings into owned native allocations, release JNI UTF chars immediately, and delete local references.
- Custom-driver path/library/native-library metadata is now owned and freed by the loader setup function. Custom-loader initialization is attempted only when all required metadata and the temporary directory are available; otherwise diagnostic queries fall back to the Android system Vulkan loader.
- Added a mutex around the shared global Vulkan diagnostic state, serializing concurrent version/vendor/renderer/extension requests.
- Added centralized instance/loader teardown and routed every query through cleanup on success and failure. The physical-device array and extension-property array are freed on all paths.
- Vulkan instance entry points are validated before queries. Instance API version now uses `vkEnumerateInstanceVersion` when the loader exposes it and otherwise requests Vulkan 1.0; the query does not infer Mali feature support from the API version.
- Extension enumeration now checks both Vulkan calls, handles allocation failure, and handles JNI array/string creation failures. Diagnostic failures return the existing Unknown/zero/empty-array style values.
- Build-system inspection confirms `app/src/main/cpp/CMakeLists.txt` builds `vulkan.c` into `winlator` and links Android system libraries plus adrenotools. pthread mutexes are provided by Android's libc; no separate pthread library addition was made.
- The adrenotools header could not be retrieved at the guessed path via the GitHub file endpoint, so its exact implementation/argument semantics were not independently re-audited in this step. The include path in `vulkan.c` was preserved from the pre-existing source and `stdio.h` was added for `snprintf`/formatted allocation declarations.
- Important: this is a broad source rewrite of diagnostic JNI code. It has NOT been compiled, run, or tested on Android/Mali. In particular, custom-driver path selection, JNI failure behavior, Vulkan loader fallback, and concurrency need build/device validation before treating this as release-ready. This does not change game Vulkan rendering or enable unsupported Mali extensions.


### EGL native-window teardown ordering correction
- Commit `84d8c3ac94c3d3e93d3f5c7ad212b72724c4408c` corrects the previous surface-window lifecycle patch in `app/src/main/cpp/winlator/renderer/egl.cpp`.
- Reinspection showed the prior `DESTROY_SURFACE` path released the renderer's `ANativeWindow` reference before setting `badSurface`; actual EGL surface destruction occurred on the next render-loop iteration. This contradicted the intended ownership ordering documented in the earlier entry.
- The destroy-state handler now unbinds and destroys the EGL surface synchronously on the renderer thread before releasing `surfaceWindow`. The delayed `badSurface` teardown is disabled for this already-destroyed surface. The CREATE_SURFACE replacement path continues to destroy the previous EGL surface before releasing its previous native-window reference.
- This ordering is based on source-level lifetime analysis; Android surface recreation still needs runtime testing.

### EGL surfaceless-context compatibility fallback
- Commit `12ff1a99d0fc3d853ae782fc634e5b1f765a74c1` changes `app/src/main/cpp/winlator/renderer/egl.cpp`.
- `EGLRenderer::init()` previously called `eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context)` without checking whether the vendor EGL implementation supports surfaceless contexts, then immediately constructed `DrawableShader` (which performs GLES object creation and shader compilation).
- The renderer no longer assumes surfaceless-context support. It defers `DrawableShader` construction until `createEGLSurface()` has successfully made a real Android window surface current. This avoids requiring `EGL_KHR_surfaceless_context` for startup and uses the already-required window-surface path as the fallback; no extension claim is made.
- Other GL initialization remains on the render thread after successful `eglMakeCurrent`. No build or Mali-device test has been run.

### JNI native-window acquisition guard
- Commit `3eace9e17a1449c39b3d28828d1cecd586719546` changes `app/src/main/cpp/winlator/renderer/renderer_jni.cpp`.
- `nativeCreateSurface()` now checks the result of `ANativeWindow_fromSurface()` and returns with a diagnostic log if it is null, rather than enqueueing a CREATE_SURFACE state with a null window and marking the renderer as having a surface.
- No build or device test has been run.


### EGL renderer shutdown resource cleanup
- Commit `ffbc48fa0fe4278ec39795313e93d3bd18e77c52` updates the renderer stop path in `app/src/main/cpp/winlator/renderer/egl.cpp`.
- Source inspection found shutdown previously unbound the EGL context and destroyed the context, but did not destroy the EGL window surface, release the retained `surfaceWindow` reference, or terminate the EGL display. This could leak EGL/native-window resources when the renderer stopped with a live surface.
- Shutdown now invokes `destroyEGLContext()` while the renderer context is still current so GL-owned objects can be deleted in their owning context, then unbinds, destroys the EGL surface, releases the retained ANativeWindow reference, terminates the display, and resets display/config state.
- The context-destroy call occurs before unbinding; EGL defers final destruction of a current context until it is unbound. The subsequent unbind uses `EGL_NO_CONTEXT`, then surface/display teardown proceeds.
- This is a source-level lifecycle correction. It has not been compiled or exercised through renderer stop/restart, Android surface recreation, pause/resume, or context-loss testing. In particular, stop/restart support should be tested because the rendering thread is detached and renderer state is shared.


### EGL initialization retry and shutdown wakeup hardening
- Commit `7d4bb67b0d7f4f0fb22955e3e524597c83a26ffe` updates `app/src/main/cpp/winlator/renderer/egl.cpp`.
- `EGLRenderer::init()` now refuses duplicate initialization when a display/context is already present, initializes the config/context-version state before selection, checks `eglBindAPI()`, logs EGL errors, and terminates/resets the display after initialization, API-bind, or context-creation failure.
- This fixes a retry hazard: the previous init path could leave a non-null display after `eglInitialize()` or context creation failed; the next render request would call init again and overwrite that display handle.
- Commit `f1a121232007304e15da7d8f1087e799062416c8` initializes the `EGLConfig` member to `nullptr` in `egl.hpp`, avoiding an indeterminate config member before successful selection.
- Commit `aea600c3b6e401e32464962bfbdeb3fb9bda3cfc` updates `EGLRenderer::stop()` to set the atomic stop flag while holding the render condition-variable mutex before notifying. This closes a lost-wakeup window where the render thread could evaluate its wait predicate before the stop store and enter the wait after an unsynchronized notification.
- These are source-level corrections only. No NDK build or Mali-device test has been performed. Remaining lifecycle risks include detached-thread restart/duplicate-start behavior, context-loss recovery, and surface creation failure retry behavior.


### EGL renderer thread startup and context-loss recovery
- Commit `ec5e7818e027f897a9826e79068f2f40db894de5` hardens `app/src/main/cpp/winlator/renderer/egl.cpp`:
  - The surface-creation call now uses the renderer-thread-owned retained `surfaceWindow` pointer instead of the JNI-facing `window` handoff member. This avoids reading the handoff pointer after another lifecycle call may have changed it.
  - On `EGL_CONTEXT_LOST`, the renderer now unbinds the invalid context (existing path), destroys the old context and EGL surface, and re-arms `requestUpdate`. The existing initialization path can then create a new context and window surface before drawing again. Previously the old surface could remain while a new context was created, leaving the new context non-current.
- Commit `b24196c70a796003053e61d594c572c495367322` adds a mutex-protected one-shot `threadStarted` guard in `egl.hpp`/ `egl.cpp`, preventing duplicate detached renderer threads if `start()` is called more than once.
- This guard intentionally does not implement renderer restart after `stop()`; the current JNI lifecycle starts one renderer and treats stop as terminal. A future restart feature must join the old thread and reset EGL/JNI state before allowing another start.
- Surface-creation failures still clean up the failed EGL surface and leave it eligible for a later explicit render/surface update; no immediate retry loop was introduced because that could spin indefinitely on a persistent OEM EGL/window failure.
- These are source-level changes only. No NDK build, Android runtime, Mali-G720 device test, or context-loss injection was performed.

### Remaining EGL audit items
- Inspect BGRA texture allocation/upload compatibility. Current renderer allocation and subimage upload paths use `GL_BGRA_EXT`; actual extension exposure on the target Mali blob has not been measured. Any fallback must preserve X11 channel ordering and avoid GLES3-only texture swizzles on a GLES2 context.
- Review failed `eglCreateWindowSurface` / `eglMakeCurrent` recovery under actual Android Surface recreation. The existing path cleans the failed EGL surface and relies on a later explicit render/update to retry; this avoids busy looping but can leave rendering idle if no later update arrives.
- Detached-thread shutdown remains one-shot and is not joinable; verify Java `XServerView` initialization/teardown lifecycle before changing it to a joinable thread.


### Mali-safe BGRA texture upload fallback
- Commit `e1643678800c6c35ad3dec88e33875a13b788741` adds renderer state to track whether the active GLES context exposes `GL_EXT_texture_format_BGRA8888`.
- Commit `c1d9b10f4a5df42b1b18ee4e0a60fa96aad68c0d` updates `app/src/main/cpp/winlator/renderer/egl.cpp`:
  - Queries the extension only after a real EGL window surface is current. GLES 3 contexts use `glGetStringi(GL_EXTENSIONS, ...)`; GLES 2 contexts use token-boundary matching against `glGetString(GL_EXTENSIONS)`.
  - Uses the existing BGRA texture allocation/upload path only when the exact texture-format extension is exposed.
  - Otherwise allocates CPU-backed drawable textures as RGBA and converts incoming BGRA X11 pixel bytes to RGBA before upload. AHardwareBuffer/EGLImage imports remain on the direct path and do not incur this CPU conversion.
  - Applies the selected format consistently to initial allocation and resize reallocation.
- No claim is made that the Dimensity 8400 Mali blob exposes this extension; it is checked at runtime. This fallback is intended for GLES 2 and GLES 3 contexts without relying on GLES 3 texture-swizzle state.
- Performance note: the fallback adds a CPU channel-conversion pass for CPU-backed dirty drawables. The extension-supported path retains the prior direct BGRA upload. Device profiling is required to determine which path the target blob uses and the fallback cost.
- Source audit caveat: the existing upload API does not pass an explicit row stride, so this patch preserves the pre-existing tightly packed CPU-data assumption rather than changing stride semantics.
- No NDK build or Mali-device test was run. Verify both extension-present and extension-absent paths, channel order, resize, and dirty-buffer updates on-device.


### EGL context-loss reinitialization correction
- Commit `dcaf7a39a28e903573ddff967c349a59ab339f88` adjusts `EGLRenderer::init()` in `app/src/main/cpp/winlator/renderer/egl.cpp`.
- Follow-up review of the newly added context-loss recovery exposed an interaction with the earlier duplicate-init guard: it returned whenever the EGL display already existed, even if the context had been destroyed after `EGL_CONTEXT_LOST`. That prevented the renderer from recreating a context on the still-initialized display.
- Initialization now returns early only when a context already exists. It obtains and initializes the display only when no display is active, then binds the GLES API and selects/creates a fresh context on either a new or existing initialized display.
- This completes the intended source-level recovery sequence: unbind -> destroy old context and surface -> create a replacement context on the retained display -> create/make-current a new window surface -> resume drawing.
- The display is still terminated/reset on API-bind or context-creation failure, allowing a later request to start initialization from a clean display state.
- No build, EGL context-loss injection, Android runtime, or Mali-device validation was performed.


### Synchronous EGL renderer teardown
- Commit `a5155a8b6cc944d9fc3a1466a61aa3fad4405b81` adds a dedicated renderer-thread lifecycle mutex and an `EGLRenderer` destructor that calls `stop()`.
- Commit `7d82b653ee6e46d31419cad849a66acd0ff0667d` removes the detached-thread behavior and makes `stop()` signal shutdown, release the render mutex, and join the renderer thread before returning.
- The Java callsite was inspected: `XServerView.onDestroy()` removes listeners and calls `nativeStop()`. Synchronous joining makes that native teardown boundary wait until EGL surface/context/display and retained native-window cleanup have completed, rather than returning while the detached renderer may still be using them.
- A separate lifecycle mutex serializes concurrent `start()`/`stop()` calls and preserves consistent lock ordering with the render condition-variable mutex. Startup remains one-shot; restart is not enabled.
- The destructor also ensures a still-joinable renderer thread is stopped/joined during native object teardown.
- No build or device test was performed. Verify the Java lifecycle ordering around `surfaceDestroyed()` and `onDestroy()`, and ensure `nativeStop()` is not invoked from the renderer thread itself. The implementation avoids self-join, but callers should continue treating stop as a Java-side teardown operation.


### Stop-time waiter release
- Commit `8a012cd92592daefe744b8afec275b44998a9a25` updates `EGLRenderer::stop()` to reset the pending renderer state to `State::NONE` while holding the render mutex before notifying.
- This wakes JNI callers blocked in synchronous `createSurface()`, `destroySurface()`, `changeSurface()`, `pause()`, or `resume()` state waits if teardown races one of those transitions. Without resetting the state, the render thread could exit on `stopped` before processing the pending command, leaving the caller waiting forever.
- The state transition is cancelled at shutdown; it is not executed after stop has begun. The renderer thread is then joined by `stop()`.
- No build or Android lifecycle stress test was run.


### Drawable upload row-stride correctness
- Commit `f190433ff203ce529c3bacad4ba9308ed0198cd2` updates the `EGLRenderer::updateTextureDrawable()` declaration to receive the drawable's row stride.
- Commit `d09f5b051dbc9f2ec9523c962104530d2d0bf728` updates the callsite and upload implementation in `app/src/main/cpp/winlator/renderer/egl.cpp`:
  - Validates texture, dimensions, and `stride >= width`.
  - Uses the actual drawable stride in pixels to address each source row.
  - For padded rows, packs only visible pixels into a tight staging buffer. GLES2 has no core `GL_UNPACK_ROW_LENGTH`, so this avoids depending on `GL_EXT_unpack_subimage` or GLES3-only state.
  - With BGRA texture support, packed rows remain BGRA and upload through `GL_BGRA_EXT`. Without it, rows are packed and channel-converted to RGBA in the same pass.
  - Adds size-overflow guards before allocating the staging buffer and explicitly uses four-byte unpack alignment.
- This closes the prior assumption that every CPU-backed drawable was tightly packed. Standard Java-created CPU drawables default to `stride=width`; GPUImage-backed data can carry a larger stride.
- No build or device test was performed. Verify padded GPUImage rows and both BGRA extension branches on the target Mali blob.

### PostFX offscreen-target allocation hardening
- Commit `d8a7b364be2873191c2ca372deb12619e54176b2` updates `PostFX::ensureTargets()` and `PostFX::destroyTargets()` in `app/src/main/cpp/winlator/renderer/postfx.cpp`.
- Target dimensions are validated against the runtime `GL_MAX_TEXTURE_SIZE` before allocating; this avoids asking the Mali driver for impossible full-screen attachments.
- Both texture and framebuffer object names are checked after generation. Each texture allocation checks its own GL error, and each framebuffer checks completeness with the returned status included in the log.
- Cleanup now deletes each nonzero framebuffer and texture independently. The previous implementation gated deletion of both texture names on `framebuffers[0] != 0`, which could leak texture objects after partial GL allocation failure.
- The implementation remains GLES3-only by design: the renderer activates PostFX only for GLES 3 contexts, where `GL_RGBA8` is core. No optional Mali extension is assumed.
- No build, allocation-failure injection, or Mali-device test was performed.


### GLES shader failure-path hardening
- Commit `1d3b8b71e14b1519b439a28f55067ece99a9b643` updates `app/src/main/cpp/winlator/renderer/shader.cpp`:
  - Checks program and shader object creation before attaching/linking.
  - Does not link after a stage compilation failure; deletes partial objects and resets the program handle.
  - Requires an active `position` attribute before creating the vertex buffer.
  - Checks vertex-buffer creation and initialization errors, deleting the program/buffer on failure.
  - Destructor only deletes nonzero GL handles; `use()` and `disable()` become no-ops for an invalid shader.
- Commit `8176d6d2a09fb3e9737311e1c580288e6ab6de55` makes uniform/attribute lookups return `-1` for invalid programs and uses a non-inserting attribute lookup.
- Mali rationale: vendor shader compiler failures or resource pressure should not cascade into invalid GL object calls, negative attribute enables, or repeated invalid program use. No extension is assumed.
- This is defensive behavior only; it does not fix a shader that fails to compile. A failed drawable shader still means the renderer cannot composite windows, and a runtime diagnostic plus a clear fallback is still needed. No build or target-device test was run.


### Post-stop JNI surface safety and event-queue teardown
- Commit `8aea0f68be28926c71b58214754f97726252777c` guards `EGLRenderer::createSurface()`, `destroySurface()`, `changeSurface()`, `pause()`, and `resume()` against calls after the renderer has stopped.
  - A late `createSurface()` releases the newly acquired `ANativeWindow` reference immediately instead of waiting for a renderer thread that no longer exists.
  - Late destroy/resize/pause/resume calls return without entering a condition-variable wait. This protects the Java `SurfaceHolder.Callback` path if surface teardown callbacks arrive after `XServerView.onDestroy()` called `nativeStop()`.
- Commit `addefda87ceccee395f9697ad28955e4698b0add` changes `queueEvent()` to report whether the event was accepted.
- Commit `9c9db96f334d8889c9e36c4740416b5595653495` makes the render thread drain already-queued events before EGL teardown, while rejecting new events once `stopped` is set. This ensures accepted resource-release/update events are not silently skipped during shutdown and closes the race where an event could be queued after the render thread had decided to exit.
- Commit `191e18e869fd32a6f9ca6d7b17d966120102daf0` handles the two event paths in `renderer_jni.cpp` that transfer newly acquired resources:
  - If a resize event carrying a new `AHardwareBuffer` is rejected, its acquired reference is released immediately.
  - If a new direct-content drawable event is rejected, its drawable's AHardwareBuffer/global JNI reference is released and its native allocation is destroyed.
- Other non-owning event callsites may ignore the boolean result. Audit any future event that captures an acquired native resource and release that resource if enqueue fails.
- No Android lifecycle stress test or build was performed. The renderer remains one-shot; reinitializing a new `XServerView` after `nativeStop()` in the same process is not enabled and must be checked against the Java activity/session lifecycle before release.


### Cursor GL texture and EGLImage invalidation on context teardown
- Commit `2da8af45feb4600e7adffd63cb5afa33c9e71867` adds a render-thread-safe cursor drawable iteration API to `cursor.hpp`; commit `3e45fd2e2de0a7ec35d37b4bd1bdf51158529c98` implements it under the cursor-manager mutex.
- Commit `19d31bf8edfd1e906eb68b923d6f0d8f031e1860` declares centralized drawable texture invalidation in `egl.hpp`.
- Commit `1ab9866bd69151b1c33153eef413cc545a8b75b6` updates `EGLRenderer::destroyEGLContext()`:
  - Window and direct-content drawable textures are invalidated through one helper.
  - Root and per-window cursor drawables are now invalidated too. Before this, cursor drawables retained stale GL texture IDs across EGL context loss and would not reliably reallocate on the replacement context.
  - EGLImage handles are explicitly destroyed through the still-live EGLDisplay before the owning `GLTexture` wrapper is reset. EGLImage lifetime is display-owned and is not reclaimed merely by destroying the GLES context.
  - BGRA extension capability state is reset so it is queried again after the replacement context becomes current.
- GL texture names are not explicitly deleted in this helper because the context is immediately being destroyed (or is already lost); context teardown reclaims that namespace. EGLImage destruction remains explicit.
- No context-loss injection, Android build, or target-device test was performed. Validate cursor rendering, AHardwareBuffer-backed cursor images, direct-content imports, and repeated context loss/recreation on Mali.


### Pending ANativeWindow reference release during shutdown
- Commit `32157f9e03806939e8f41ab42052b53d59746d6e` and follow-up `22d2a675163551a4dc7941aba8b4c38b3ebe3cd8` harden the EGL renderer stop path in `egl.cpp`.
- A race existed when `nativeCreateSurface()` had acquired an `ANativeWindow` and entered `createSurface()`, but `stop()` cancelled the pending state before the render thread adopted the reference into `surfaceWindow`. The caller was released by the stop-time state reset, but the unadopted `window` reference was not released.
- Shutdown now snapshots and releases both the renderer-retained `surfaceWindow` and the pending JNI handoff `window`, avoiding a double release when both pointers refer to the same acquired reference.
- The native-window releases are outside the `display != EGL_NO_DISPLAY` block, so a surface request cancelled before EGL initialization is also cleaned up.
- No Android Surface lifecycle stress test or native build was run.


### Reusable texture-upload staging buffer
- Commit `62856400416c4babef963035f69f985d4d482949` adds a renderer-owned CPU upload scratch vector.
- Commit `a982dd67aefe24ddcf2a4364987791fc5cb5c48a` reuses that storage in `updateTextureDrawable()` for padded-row packing and BGRA-to-RGBA conversion.
- The staging allocation now grows only when a larger dirty drawable requires it, rather than allocating/freeing a temporary vector on every upload. The vector is only accessed by the EGL render thread, matching the existing upload ownership model.
- This reduces allocator churn on the Mali fallback path; it does not remove the required CPU channel conversion when the BGRA extension is absent. Memory remains retained at the largest upload size until renderer destruction.
- No profiling or device validation was performed.


### Vulkan adrenotools API contract re-audit
- Revisited the earlier unresolved header concern using the pinned Git submodule commit `8483dfdaa2abf97ee89ad0e5f337e7b508550c6b` from `.gitmodules` (`Pipetto-crypto/libadrenotools`).
- Confirmed the exact header exists at `app/src/main/cpp/adrenotools/include/adrenotools/driver.h`, so the include in `app/src/main/cpp/winlator/vulkan.c` is valid relative to that source file.
- Confirmed the declaration of `adrenotools_open_libvulkan` takes the eight arguments currently supplied: dlopen mode, feature flags, temp library directory, hook library directory, custom driver directory, custom driver soname, file redirect directory, and user mapping handle.
- Verified the JNI metadata calls against Java source:
  - `AppUtils.getNativeLibDir(Context)` is static and returns `String`.
  - `AdrenotoolsManager(Context)` is the public constructor.
  - `AdrenotoolsManager.getLibraryName(String)` returns the soname from the selected driver's `meta.json`.
  - Driver extraction uses `filesDir/contents/adrenotools/<driver-id>/`, matching the native path builder.
- The selected custom-driver directory and temp directory are under app-internal `filesDir`, matching the adrenotools requirement that custom driver libraries not be loaded from shared/external storage. The hook directory is `ApplicationInfo.nativeLibraryDir`, matching the header's required hook location.
- This resolves the previous source-inspection uncertainty about the adrenotools API and JNI signatures. It does not establish that a given custom driver is compatible with Mali; the feature is intended for driver packages explicitly selected by the app and remains diagnostic-loader code. No native build or device test was performed.


### Drawable compositor shader failure handling
- Commit `820cd6362d8ce97e0035ff6a41599634b134b54e` fixes a derived-constructor failure path in `DrawableShader`: uniform locations are queried only after the base `Shader` has compiled, linked, and created its vertex buffer successfully. Previously, a failed base constructor left `programId == 0`, but the derived constructor still called `glGetUniformLocation(0, ...)`.
- Commit `74924fbba71b96d28153a94409ff4e09d13cc318` guards the compositor's frame and drawable entry points against a null or invalid `DrawableShader`. This prevents follow-on uniform updates and `glDrawArrays` calls when the Mali GLES compiler rejects the compositor program.
- This is a safe-failure guard, not a rendering fallback: if the core compositor shader fails, the frame is skipped. A CPU compositor is not appropriate as an implicit fallback because it would be a substantial architecture and performance regression. Runtime shader diagnostics should be collected on the target driver if this occurs.
- No NDK build or Mali-device shader compiler test has been run.

### Branch-push APK CI
- Commit `45d4240c6e24a7e80be2a928219361fda56aa164` updates `.github/workflows/build-apk.yml`.
- The existing workflow was limited to `workflow_dispatch`; it now also runs on pushes to `winlator-mali-1.2-baseline`.
- Push builds default to the `standard` flavor and `debug` build type. Manual workflow dispatch retains its flavor/build-type choices, including `all`.
- The workflow uses the repository's configured Java 17, Android SDK 34, build-tools 35.0.0, CMake 3.22.1, and NDK 29.0.14206865.
- No workflow run was present before enabling the push trigger. The next push should create the first CI run; check its result before treating any native change as build-verified.


### Compositor shader guard and automatic APK CI follow-up
- Commit `820cd6362d8ce97e0035ff6a41599634b134b54e`: derived `DrawableShader` now skips uniform lookup if base shader construction failed.
- Commit `74924fbba71b96d28153a94409ff4e09d13cc318`: `drawFrame()` and the low-level drawable draw function reject a null/invalid compositor program before issuing GL calls.
- Commit `45d4240c6e24a7e80be2a928219361fda56aa164`: the APK workflow now listens for pushes to this baseline branch and defaults to standard/debug on push.
- Commit `6648079e3d9d38ff8637146169bfd8008d90c8a2`: records the above in this handoff.
- GitHub Actions did not report a run after the workflow change. The workflow is configured, but this branch's current push path has not produced a run visible through the Actions API; do not infer build success from the configuration alone. The connector does not expose a workflow-dispatch write action.

### CPU drawable GL texture allocation validation
- Commit `e711adbdb66a965c93a22d1acd5d99c754ab51a0` hardens `EGLRenderer::allocateTexture()`:
  - Rejects non-positive dimensions and dimensions exceeding the current context's `GL_MAX_TEXTURE_SIZE`.
  - Checks texture-name generation and binding before defining storage.
  - Checks `glTexImage2D` and sampler-parameter initialization for GL errors.
  - Deletes partially allocated texture names on failure and returns `nullptr`.
  - The drawable render path now handles a null allocation rather than dereferencing it immediately.
- This matters on Mali because allocation failure can occur under memory pressure even when dimensions are legal; the renderer now skips that drawable cleanly rather than proceeding with texture name zero or invalid storage.
- The allocation path does not assume any optional Mali extension. No build or device test has been performed.


### CI validation trigger
- A dedicated handoff-only commit was pushed after enabling the branch-push trigger to cause GitHub Actions to run the standard/debug APK build on the current baseline. This changes no application source; it is solely a CI trigger.


### Vulkan probe JNI and instance-version hardening
- Commits: `0248b89610aed28e5a82096da0c6156c12e47c47` and `f503fee4c251423b128785754f44f68770e69213`.
- File: `app/src/main/cpp/winlator/vulkan.c`.
- `get_library_name()` now checks each JNI method lookup and object/string allocation immediately, so it does not issue further JNI calls while an exception is pending.
- Vulkan instance probing now deliberately requests Vulkan 1.0. This probe only needs core instance creation, physical-device properties, and device-extension enumeration; requesting the loader's maximum API version was unnecessary and could exceed the API contract expected by this build.
- Extension-array creation checks the JNI `jsize` upper bound and clears allocation exceptions before falling back to an empty Java string array.
- Source was re-fetched after the commits and the intended edits were verified textually. No Android/NDK build, CI run on this branch, or Mali device test has yet been verified; do not treat this as compile validation.


### Drawable upload staging allocation failure handling
- Commit: `813fcc19407c4853e5e941214c39f45dff15c0fc`.
- File: `app/src/main/cpp/winlator/renderer/egl.cpp`.
- The CPU upload path reuses a persistent staging vector when row packing or BGRA-to-RGBA conversion is required. Its `resize()` could throw `std::bad_alloc` or `std::length_error` and terminate the native render thread/process.
- Added exception handling around the resize. On allocation failure the drawable update is skipped and a diagnostic is logged instead of allowing an uncaught C++ exception to escape the render thread. The existing direct upload path is unchanged when staging is unnecessary.
- Source commit recorded; no Android/NDK build or Mali device test has been run.


### EGL context-loss teardown safety
- Commits: `2ce7374d4bf983b137b157ae4568a01d1ef27204`, `7d8959e09456a0f53c101ce413f1c05ae5c0e82d`, `0fa1f8640b628ba300e19cc3f1c8add177e70424`, `14d45717ef5e9bd0ba1f1a9b913685f3862176dc`, `38d62e18a31399e844a751614ab4a189e7ab280a`, `3d0f77e849009b5d3141f8a8616012efc13a51fa`, `f94f37f3d0a29ecd4be67690ff7985f3165905b2`, `5f3c99823936fa2a8d4052d368631a4b2b3a7c4f`.
- Files: renderer `shader.{hpp,cpp}`, `postfx.{hpp,cpp}`, `frame_gen.{hpp,cpp}`, and `egl.{hpp,cpp}`.
- Root cause: the bad-context path unbound the EGL context before destroying PostFX, FrameGen and DrawableShader. Their destructors could still issue GL deletion calls with no current context; EGLImage and Vulkan resources still require their own explicit cleanup.
- Added `Shader::abandon()` to clear GL object names and cached locations without issuing GL calls. PostFX and FrameGen teardown now accept a context-lost flag and skip GL deletion in that case, while still releasing EGLImage, AHardwareBuffer, Vulkan and CPU resources where valid. The EGL renderer passes the flag only from the bad-context recovery path; normal shutdown retains regular GL deletion.
- Source was re-fetched and checked for the context-lost branches and signatures. No Android/NDK build or device test has been run; compile validation remains outstanding.


### FrameGen Vulkan partial-initialization cleanup
- Commit `13e9ec6f5ea61065c4f22919152c99a7f3363965` updates `app/src/main/cpp/winlator/renderer/frame_gen.cpp`.
- `initVulkan()` now routes failures after any Vulkan instance/device/resource acquisition through a centralized cleanup lambda invoking `destroy()`. This addresses leaked partially initialized instance/device objects, command pools/buffers, fences, semaphores, query pools and engine state on early failure.
- Device-extension enumeration now checks both Vulkan return codes instead of trusting the count/fill calls.
- This is defensive cleanup and keeps FrameGen failure isolated so normal renderer operation can continue without interpolation. No compile or Mali-device validation was performed. Additional audit remains necessary for physical-device selection, Vulkan feature/API compatibility, AHardwareBuffer memory-type validation, and synchronization failure behavior.


### FrameGen AHardwareBuffer memory-import guard
- Commit `bf1b074dd60d94074c208775dd3658d6dfe88d4c` updates `frame_gen.cpp` to reject AHardwareBuffer Vulkan import-property results with zero memoryTypeBits or zero allocationSize before invoking `__builtin_ctz` or allocating Vulkan memory.
- This avoids undefined behavior from a zero-bit mask and rejects invalid import metadata early; resize failure continues to tear down shared allocations and disable FrameGen for that resolution.
- No build or device validation performed.


### FrameGen command submission error-path validation
- Commit `5277490d8516c1af8aa104bdb321fd7d9f9476f3` updates `app/src/main/cpp/winlator/renderer/frame_gen.cpp`.
- `record()` now checks the results of fence reset, command-buffer reset, command-buffer begin and command-buffer end rather than proceeding with potentially invalid recording state.
- Each failure is logged and returns false so the caller disables interpolation for the failing session rather than issuing a queue submission with an invalid command buffer.
- These checks do not address device-loss recovery or validate ownership-barrier correctness. No build or Mali-device test has been run.


### FrameGen external ownership and semaphore-init fallback audit
- Commit `648bf244b8a5139779eb470f8a9bdbb18aedeb4` updates `frame_gen.cpp`: FrameGen now requires `VK_EXT_queue_family_foreign` rather than falling back to the generic EXTERNAL family. This is conservative for Android HardwareBuffer import/ownership barriers; unsupported devices cleanly disable FrameGen instead of attempting potentially mismatched ownership transfers.
- Commit `660b28e44e8aa706e571b0c86e6a20d89670bceb` separates sync-FD semaphore creation into explicit steps. If function pointers or either semaphore creation fail, any semaphore created so far is destroyed, handles are reset, and the existing CPU synchronization fallback remains active. This avoids retaining partially initialized semaphore state when GPU sync-file mode is unavailable.
- Extension/feature negotiation and barrier behavior still need deeper review, especially native EGL fence extension-string validation and device-loss paths. No build or device test was performed.


### Continued renderer audit (read-only review)
- Re-fetched `renderer/egl.cpp` and `renderer/postfx.cpp` on the baseline branch and reviewed the render-thread shutdown/event handling and PostFX target allocation/fallback paths.
- Existing shutdown code drains accepted events before EGL teardown and releases pending/retained ANativeWindow references; no new change was made during this read-only pass.
- Existing PostFX target allocation checks GLES texture limits, object allocation, GL errors and framebuffer completeness, and cleans up partial allocations; no new change was made during this read-only pass.
- Remaining FrameGen audit priority: query external semaphore sync-FD import/export compatibility before enabling that path and validate EGL extension strings (native-fence sync and wait-sync) alongside entry points. No build or device validation has occurred.


### FrameGen synchronization capability validation
- Commit `e0e8cf3628a2b8c00d07ac7323fb3cb0e54cdda3` updates `app/src/main/cpp/winlator/renderer/frame_gen.cpp`.
- GPU sync-file mode now checks the EGL extension string for `EGL_ANDROID_native_fence_sync` and `EGL_KHR_wait_sync`, and checks the required EGL sync/native-fence entry points before enabling the optional path.
- Vulkan sync-FD mode now queries `VkExternalSemaphoreProperties` for `VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT` and requires both importable and exportable capabilities.
- Both semaphores are now created with the sync-FD export handle-type compatibility declaration, including the semaphore used for temporary GL fence imports.
- Unsupported capability combinations continue through the existing CPU synchronization fallback. This is source-level capability validation only; the Vulkan query, EGL extension behavior, compiler compatibility and sync correctness remain untested on the target Mali blob. No build/device test was performed.


### FrameGen fence-reset failure-path correction
- Commit `cdf0587f9ab8e5b415c94dfb5c0dde11c31fc942` updates `renderer/frame_gen.cpp`.
- Previously, `record()` reset its submission fence before command-buffer reset/begin, interpolation, and command-buffer end. Any subsequent early return left the fence unsignaled despite no submission, so a later attempt could wait on a fence that could never signal.
- Fence reset is now deferred until command recording and interpolation have completed successfully, immediately before submission setup. The existing signaled state is preserved on earlier failure exits.
- Submission failure after the reset remains a failure condition handled by the caller disabling generation. No build, fault-injection, or Mali-device validation was performed.


### FrameGen completion-wait error handling
- Commit `dc2377004a82d7de6db7bc697484ff96085bbd7c` updates `renderer/frame_gen.cpp`.
- EGL wait-sync completion is checked; if it fails, code falls back to a bounded Vulkan fence wait. The Vulkan fence waits in the remaining presentation fallback branches are now checked as well.
- A failed bounded wait disables frame generation for the session rather than returning a generated texture whose GPU work may still be in flight.
- No compile, driver test or timing/fault-injection validation has been performed.


### FrameGen foreign-queue image ownership barrier semantics
- Commit fb77f0f761f9b8a002780468ac2d151903046ec0 updates `app/src/main/cpp/winlator/renderer/frame_gen.cpp`.
- The ownership-barrier helper previously used non-zero source and destination access masks on both foreign-family acquire and release barriers. It now applies the conventional Vulkan ownership-transfer semantics: acquire barriers use a zero source access mask and TOP_OF_PIPE source stage, with destination access/stage covering the Vulkan work; release barriers use a zero destination access mask and BOTTOM_OF_PIPE destination stage, with source access/stage covering Vulkan work.
- This is paired with the existing EGL native-fence/glFinish synchronization contract; barriers themselves do not replace external GL synchronization. Layout transitions and family indices are retained.
- Source-only change. No validation-layer run, APK build, Mali-device test, or performance measurement has been performed. Confirm external ownership/layout sequencing with Vulkan validation before enabling FrameGen broadly.


### Follow-up FrameGen sync-FD audit (review-only)
- Re-reviewed `FrameGen::generate()` FD/semaphore import/export and EGL wait fallbacks in `frame_gen.cpp`; no additional change was made because current paths appear to close unconsumed descriptors and fall back to GL finish or bounded Vulkan fence waits, but this remains source-level review rather than runtime validation.
- Remaining audit focus: imported AHardwareBuffer image-format/usage compatibility and ZeroFG engine's actual output-write path, including fallback when storage-image usage is unavailable. Do not assume external-format query success alone proves all storage usage requirements without verifying the applicable Vulkan properties/features and engine contract.
- No target-device or validation-layer verification; this review is not a claim of confirmed correctness.


### FrameGen output AHardwareBuffer storage-usage compatibility
- Commit ce8c9273017d94492a42accf262e37b782cdfeb9 updates `app/src/main/cpp/winlator/renderer/frame_gen.cpp`.
- The output AHardwareBuffer previously requested GPU sampled-image and framebuffer usages only, while the Vulkan output image may also be created with `VK_IMAGE_USAGE_STORAGE_BIT`. The Vulkan AHardwareBuffer usage-equivalence contract maps storage-image usage to `AHARDWAREBUFFER_USAGE_GPU_DATA_BUFFER`; the allocation's usage must include that equivalent bit.
- The output allocation now adds `AHARDWAREBUFFER_USAGE_GPU_DATA_BUFFER` before allocation. Input slots retain their framebuffer+sampled usage because they are only read by Vulkan. The existing external-image-format query still determines whether the imported output VkImage itself includes storage usage; unsupported storage remains on the existing alternate engine path.
- This is grounded in the Vulkan AHardwareBuffer Usage Equivalence table and validation-layer checks. No Android build, Vulkan validation-layer run, or Mali-device test was performed.


### FrameGen external AHardwareBuffer image-format capability validation
- Commit 37e8d7235d24ed75ee61c4ff42741a3f26a56d83 updates `app/src/main/cpp/winlator/renderer/frame_gen.cpp`.
- Image-format checks now chain `VkExternalImageFormatProperties` into the query result and validate external-memory importability and compatible AHB handle types for the exact base image usage (sampled input; sampled+transfer destination output).
- The output storage-image usage is probed separately and enabled only when that expanded usage combination is also importable and compatible with the Android HardwareBuffer handle. Unsupported storage usage retains the prior non-storage fallback rather than assuming query success implies AHB compatibility.
- Source-only fix. No build, validation-layer check, or Mali-device test has been performed; the ZeroFG output path/fallback semantics remain to be inspected.


### FrameGen EGL extension-token parser correction
- Source review found the extension-token boundary test in `HasEGLExtension()` comparing against a two-character escaped backslash-plus-zero literal (`'\\0'`) instead of the C++ null character (`'\0'`). That can make extension token parsing incorrect and is a compile-time warning/error risk depending on compiler settings.
- Corrected the boundary comparison to the null character literal while preserving the space-token boundary check.
- Source inspection only; compilation and EGL/Mali runtime validation remain outstanding.


### FrameGen resize dimension guard
- `FrameGen::resize()` now rejects non-positive dimensions and dimensions above ZeroFG's 16384-pixel per-axis limit before clearing existing resources or converting dimensions into unsigned Vulkan/AHardwareBuffer fields.
- This prevents invalid dimensions from flowing into AHardwareBuffer allocation and Vulkan resource sizing; the caller's existing failure path disables generation for that failed size and cleans partial allocations.
- Source-only change; no APK build, validation-layer run, or device test.


### FrameGen submit/ownership audit continuation (review-only)
- Re-reviewed the current `frame_gen.cpp` implementation from Vulkan initialization through AHardwareBuffer import, resizing, frame capture, generation, recording, submission, and teardown.
- Confirmed source-level fallback/cleanup patterns: resize failures are handled by the caller and clear partial shared allocations; sync-FD import failure closes the unconsumed FD and falls back to `glFinish()`; EGL sync creation/wait failures fall back to a bounded Vulkan fence wait; recording failures occur before submission and the fence reset is deferred until successful recording; submission failure marks generation broken so the unsignaled fence is not reused for another generation attempt.
- The foreign-family acquire/release barriers are consistent with the intended external ownership contract at the code level, but the inter-API ownership/layout sequence still requires validation-layer and Mali-driver testing. No conclusion of runtime correctness is asserted.
- No source change was warranted by this pass. A follow-up should consider robust physical-device enumeration/selection (currently the code asks for one physical device and uses the first), and should prioritize actual build/validation evidence over speculative edits.
- No Android build, CI result, device test, or Vulkan validation-layer run was performed.


### FrameGen device selection and feature-chain audit (review-only)
- Reviewed the current physical-device enumeration, queue-family selection, feature negotiation chain, and ZeroFG image wrapping contract in `frame_gen.cpp` and `frame_gen.hpp`.
- The Vulkan enumeration currently requests a single physical-device handle and uses that first result. This is valid for obtaining one enumerated device, but is not a robust selection policy if a loader exposes multiple devices; a future improvement could enumerate all and explicitly score for Vulkan 1.3, compute queue availability, required AHB/foreign-family extensions, and required feature support before creating the device. This is recorded as a potential portability issue, not a confirmed Dimensity failure.
- Feature enablement appears conservative in the inspected chain: Vulkan 1.2 shaderFloat16 and Vulkan 1.3 synchronization2 are copied from queried support, and ZeroFG receives enabled capability flags; storage-image extended formats are likewise enabled only when queried. The implementation still depends on the engine's own compatibility checks.
- No source change was made: no evidence from runtime or validation currently justifies modifying this selection/feature logic. No compile, APK CI, device test, or validation-layer run was performed.


### PostFX texture-filter state cache (performance pass)
- Commits `1e0bea16f47d00ce25659d35fdaa6fc92898c5ba` and `b3742d4c80ea8a6f0fd294896855d50ccb3a860e` update `renderer/postfx.hpp` and `renderer/postfx.cpp`.
- Each PostFX pass/presentation previously called `glTexParameteri` for both filter parameters every time, including when the same texture already had the requested filter. The render chain repeatedly samples the two ping-pong textures, so this state churn is avoidable.
- Added a render-thread texture-name-to-filter cache. The current bound texture is queried, redundant MIN/MAG updates are skipped when the cached filter matches, and cache entries are invalidated whenever PostFX targets are destroyed/recreated (including context-loss cleanup).
- GLES2/GLES3 core functionality only; no sampler-object or optional Mali extension dependency. This is intended to reduce driver state-update overhead, not to claim a measured speedup. Texture filtering still changes correctly between nearest and linear modes.
- Source was re-fetched to verify the implementation. No APK build, CI confirmation, Mali-device validation, or benchmark has been performed; the cache's performance effect remains unmeasured.


### PostFX filter-cache refinement: remove GL binding query
- Commit `3c61ff499dd74ef3e97edd5183224078ffa571d3` replaces the cache lookup based on `glGetIntegerv(GL_TEXTURE_BINDING_2D)` with an explicit texture ID parameter to `setFilter`, and commit `f304c985a6b51ac5547f2081e892306cb2a0e072` updates the declaration in `postfx.hpp`.
- This avoids introducing a GL state-query call in the hot path: the existing PostFX callers already bind the texture being sampled immediately before setting its filter, so the texture name is passed directly. The cache still skips redundant MIN/MAG parameter writes and is invalidated when PostFX targets are destroyed.
- Re-fetched source confirms the implementation and three call sites use explicit texture IDs. This refinement is source-verified; build, CI, device runtime, validation, and benchmark remain unverified.


### EGL compositor: avoid redundant per-draw texture unbind
- Commit `530de552f52e7a88e42b3a92bb547dc2fa06d103` removes the trailing `glBindTexture(GL_TEXTURE_2D, 0)` from the EGLRenderer drawable draw helper after `glDrawArrays`.
- Each drawable call explicitly activates texture unit 0 and binds its own texture before drawing. Texture allocation and upload paths likewise explicitly bind the texture they operate on. Leaving the sampled texture bound therefore avoids one unnecessary bind-to-zero per drawable without changing which texture subsequent draws sample.
- This change is confined to the drawable compositor helper, not PostFX presentation or texture upload routines. Source-level reasoning only; no runtime GL state tracing, APK build, device test, or performance measurement yet.


### EGL drawable-upload bind churn reduction
- Commit `0aab4c55a9d56ddf295f05674fc9c85b5f10b0dc` updates `app/src/main/cpp/winlator/renderer/egl.cpp`.
- Removed the trailing `glBindTexture(GL_TEXTURE_2D, 0)` after `glTexSubImage2D` in the drawable upload path. This avoids an unnecessary binding-state transition on each upload; renderer drawing, allocation and upload operations explicitly bind their own texture before use.
- Kept `GL_UNPACK_ALIGNMENT` setup and upload format/stride packing unchanged. Source-only optimization; no build, GL tracing, device test, or performance measurement was performed.


### Drawable resize failure handling
- Commit `3ca2d46d23b16a9da045bef1588f06542c3391d4` changes `egl.cpp`; commit `85932def9ef136d329c865b0e8b8d39c2db381bb` updates `egl.hpp` signatures.
- CPU-backed texture reallocation now validates texture/dimensions and GL_MAX_TEXTURE_SIZE, drains stale GL errors before its allocation, checks the allocation error, and reports success/failure.
- Direct AHardwareBuffer resize now returns success only after creating and attaching the replacement EGLImage; failed replacements preserve the old attachment and are retried because `sizeChanged` is no longer cleared on failure. Drawable rendering skips the resize-failed texture for that frame.
- This is source-level robustness work. No APK build, Mali device test, GL trace or performance measurement has been run.


### EGL dirty-texture upload and resize-state audit (review-only)
- Re-fetched and reviewed `renderer/egl.cpp` upload, allocation, direct AHardwareBuffer attachment, resize and frame presentation paths.
- Row-stride packing and BGRA-to-RGBA fallback are guarded for size overflow and staging allocation failure. Texture allocation/resize paths explicitly bind the texture and retain texture parameters through storage reallocation; no additional change was justified in this pass.
- Potential robustness gap identified: `updateTextureDrawable()` returns `void` and the caller clears `isDirty` immediately afterward, even if upload staging fails or a GL upload error occurs. This can leave stale texture content without retry. A follow-up patch should change the upload contract to return success and only clear dirty state after confirmed upload; however, GL error handling needs careful isolation from unrelated renderer errors and must preserve the direct AHardwareBuffer path.
- Reviewed frame-generation cursor-only reuse, scene dirty flag handling, presentation scheduling, and scene texture reuse. No verified correctness/performance issue warranting a change in this pass.
- Source review only; no build, GL tracing, device test, or benchmark performed.


### EGL drawable upload failure retry
- Commit `c0fba92795ebe96db4659d4fd6a06f87792845f8` changes `renderer/egl.cpp`; `ad66a61049b33f38f5e98c451e5839a903296fec` updates `egl.hpp`.
- `updateTextureDrawable()` now returns a success flag, validates inputs/staging, isolates preceding GL errors before its upload, checks the `glTexSubImage2D` error, and reports failure. The caller retains `isDirty` and skips drawing the drawable when upload fails, allowing retry on the next render.
- Staging conversion and stride handling remain unchanged. The check is limited to the upload call's resulting GL error; no claim of runtime correctness or performance improvement.
- Re-fetched source to verify the signature and caller contract. No Android build, device test, GL tracing or benchmark performed.

### EGL generated-frame presentation failure propagation
- Commit 789d396119445c62fcbf87c35538e448f04231e6 updates `app/src/main/cpp/winlator/renderer/egl.cpp`.
- The frame-generation loop previously ignored the return value of `eglSwapBuffers()` for generated frames. A failed swap could therefore be followed by more generated-frame scheduling/presentation, while the outer render loop never received that failure to classify `EGL_BAD_SURFACE`, `EGL_BAD_NATIVE_WINDOW`, or `EGL_CONTEXT_LOST` and enter its existing recovery path.
- Generated-frame swaps now return `EGL_FALSE` immediately on failure, matching the final real-frame swap contract and allowing `renderingThreadLoop()` to process the EGL error.
- Source-level fix only. No Android build, EGL fault injection, Mali-device test, or performance measurement was performed.

### EGL render-loop recovery wake-up
- Commit 04a5f50f7a308e7ac2438da0c8056ec442275152 updates `app/src/main/cpp/winlator/renderer/egl.cpp`.
- The render loop's condition-variable predicate waits for stop/state/events/`requestUpdate`, but EGL draw failures previously only set the local `badSurface` or `badContext` flags. With no unrelated event, the next loop iteration could sleep before reaching the existing invalidation/recreation code.
- Classification of `EGL_BAD_SURFACE`, `EGL_BAD_NATIVE_WINDOW`, and `EGL_CONTEXT_LOST` now also sets `requestUpdate`. The same render thread therefore immediately re-enters the loop, processes the recovery flags, and attempts the existing surface/context recreation path.
- This complements commit 789d396119445c62fcbf87c35538e448f04231e6, which propagates generated-frame swap failures into this classifier. Source-level fix only; no build, EGL fault injection, Mali-device test, or performance measurement was performed.

### EGL surface-creation context-loss propagation
- Commit 287aa176107811efe0ca42e913202eb2d7a9028a changes `renderer/egl.cpp`; commit e7e68b6a69c01b185a76e3cb70737ee9296fb87b updates `renderer/egl.hpp`.
- `createEGLSurface()` now returns the EGL error from failed window-surface creation or `eglMakeCurrent()` instead of discarding it. On `EGL_CONTEXT_LOST`, the render loop marks the context invalid and schedules its existing context teardown/recreation path. Other surface-creation errors are logged and left for a later surface/lifecycle update to retry, avoiding a tight retry loop when a native window is permanently invalid.
- Invalid arguments return `EGL_BAD_PARAMETER`; successful surface creation and context binding return `EGL_SUCCESS`. A failed make-current still destroys the newly created surface before returning.
- Source-only change; no Android build, EGL fault injection, Mali-device test, or performance measurement was performed.


### EGL initialization and teardown lifecycle audit (review-only)
- Re-fetched the current `renderer/egl.cpp` and `renderer/egl.hpp` after the surface-creation error-propagation change.
- Reviewed `init()`, GLES 3-to-2 config/context fallback, EGL display initialization/termination, `createEGLSurface()`, context-loss teardown, EGLImage invalidation, and native-window ownership during stop/surface replacement.
- The inspected paths retain the GLES2 fallback when GLES3 config/context creation fails, do not assume surfaceless-context support, and defer GL-object initialization until a real surface is current. Context-loss teardown abandons context-bound shader state, destroys PostFX/FrameGen resources through their context-loss paths, invalidates drawable EGLImages, and resets context/version state. Surface replacement and stop release the retained/pending native-window references without double-releasing an identical pointer.
- No additional source change was made: the remaining retry behavior for non-context EGL initialization/surface errors is event-driven rather than a tight loop, and changing it without a bounded retry policy could create persistent failure churn on OEM drivers. The next useful validation is targeted EGL fault injection (initialize/config/context/window-surface/make-current failures), followed by Mali-device lifecycle testing.
- This was source-level review only. No Android build, CI run, EGL fault injection, device test, or performance measurement was performed.


### PostFX filter-cache lifetime fix for FrameGen-owned textures
- Commit 2180f9af1baf74528c9e9df650d088dc5daf7bf6 updates `app/src/main/cpp/winlator/renderer/postfx.cpp`.
- `PostFX::presentTexture()` temporarily presents a generated texture supplied by FrameGen. That GL name is externally owned and can be deleted/reused independently of the two PostFX ping-pong textures. Keeping its filter state in the PostFX GLuint-keyed cache across frames could therefore make a later, newly allocated object with the same recycled name inherit a stale cache hit and miss required MIN/MAG filter setup.
- The external name is now erased from the cache before presentation and again after restoring the PostFX scene texture. Its filter parameters are applied for each generated presentation, while the cache continues to optimize the stable PostFX-owned targets.
- This is a correctness/lifetime fix based on GL object-name reuse semantics, not a claimed Mali-specific driver workaround or measured speedup. Source-level change only; no build, GL tracing, FrameGen runtime test, or Mali-device validation was performed.


### FrameGen output-image layout tracking across foreign-queue ownership cycles
- Source review found that the output AHardwareBuffer was acquired from the foreign queue with old layout `UNDEFINED` on every interpolation, even though the previous successful generation releases it back in `GENERAL`. `UNDEFINED` is appropriate only for the first use of a newly allocated output image; repeating it on later ownership cycles makes the acquire barrier's old layout disagree with the preceding release barrier.
- Added render-thread state `outputLayoutInitialized`. The first generation acquires from `UNDEFINED`; after a successful `vkQueueSubmit`, later generations acquire from `GENERAL`, matching the previous release. The state resets in `destroySized()`, so resize, quality changes and teardown return newly allocated output buffers to first-use behavior. A failed recording/submission does not advance the state.
- This is a source-level Vulkan ownership/layout correction based on the paired acquire/release barriers in `FrameGen::record()`. It has not been checked with Vulkan validation layers, an Android build, or a Mali device; confirm the exact AHardwareBuffer external-ownership initial-state contract on target hardware before treating it as runtime-verified.


### FrameGen fatal Vulkan execution-state failures are no longer retried after resize
- Source audit found that `pushReal()` cleared the generic `broken` flag when a new resolution arrived, even after `generate()` had failed while waiting on the Vulkan fence or after a command submission/recording failure. In particular, `vkQueueSubmit()` failure occurs after the fence has been reset; retrying on the same device can wait forever on that unsignaled fence. A resolution change recreates sized images but does not recreate the device, command buffer, or fence.
- Added sticky `deviceBroken` state. Fence-wait failures and generation/recording failures set it, and `pushReal()` refuses further use until full `destroy()`/reinitialization instead of clearing the failure on a size change. Recoverable size/allocation failures retain the existing different-size retry behavior. Vulkan initialization/engine-creation failures remain blocked through the existing `noVulkan` flag.
- Full `destroy()` clears `deviceBroken` along with the other device state. This prevents reuse of potentially invalid command/fence state; it does not attempt unsafe in-place Vulkan device recovery.
- Source-level change only. No Android build, Vulkan validation-layer run, failure injection, or Dimensity 8400 device test has been performed.


- Follow-up verification refinement: ensured every fatal fence-wait branch in `FrameGen::generate()` (including the EGL wait-sync fallback branches) also sets the sticky `deviceBroken` flag. Allocation/resize failures outside `generate()` remain recoverable for a different size; the persistent device flag is reserved for failed execution/fence state.


### FrameGen global queue-priority capability gating
- Commit 22a76abece958f86de0d485597dc9ebf5d400364 updates `app/src/main/cpp/winlator/renderer/frame_gen.cpp`.
- The prior initialization path enabled `VK_KHR_global_priority` whenever the device advertised the extension, then unconditionally requested `VK_QUEUE_GLOBAL_PRIORITY_HIGH_KHR` on the first compute family. Extension presence does not establish that HIGH is supported for that particular queue family.
- Initialization now chains `VkQueueFamilyGlobalPriorityPropertiesKHR` into `VkQueueFamilyProperties2` for each family and enables the extension/request only when the selected compute family explicitly lists HIGH. Otherwise FrameGen uses the normal queue priority, preserving the optional scheduling fallback on OEM drivers.
- The existing `VK_ERROR_NOT_PERMITTED_KHR` retry remains as a runtime policy/permission fallback even when HIGH was advertised.
- Source-level change only. No NDK compile, Vulkan validation-layer run, Android device test, or GPU scheduling benchmark has been performed. The first-enumerated physical-device selection remains a documented portability limitation; do not assume it causes a failure on the Dimensity 8400 without device evidence.


### FrameGen timestamp-query queue capability guard
- Commit 110470e023acd2efa2ae391401776bf85ac22054 updates `app/src/main/cpp/winlator/renderer/frame_gen.cpp`.
- The previous code created a timestamp query pool and recorded `vkCmdWriteTimestamp` whenever query-pool creation succeeded, without checking whether the selected compute queue family supports timestamps. Query-pool creation alone does not make timestamp commands valid for a queue with `timestampValidBits == 0`, or when the device does not support timestamps on compute queues.
- Timestamp instrumentation is now enabled only when both `VkPhysicalDeviceLimits::timestampComputeAndGraphics` and the selected family's `timestampValidBits > 0` are true. Otherwise query creation and timestamp commands are skipped while FrameGen interpolation continues normally; GPU timing remains optional.
- Source-only correction. No NDK compile, validation-layer run, Android device test, or timing benchmark has been performed.


### FrameGen queue-properties query uses Vulkan instance dispatch
- Commit ba9e097f9fd72edd9b6a04016230b4eeb5616b79 updates `app/src/main/cpp/winlator/renderer/frame_gen.cpp`.
- Review of the preceding global-priority capability patch found that it called `vkGetPhysicalDeviceQueueFamilyProperties2` directly, despite the existing initialization code explicitly resolving Vulkan 1.1 entry points through `vkGetInstanceProcAddr` because Android's minimum-level Vulkan loader may not export every later core symbol as a direct linkable entry point.
- The queue-family-properties2 function is now resolved from the created instance and called through its function pointer. If the entry point is unavailable, HIGH priority probing is skipped and FrameGen uses default queue priority; the required compute path remains available.
- This preserves the optional scheduling fallback and avoids introducing a new direct-link dependency. Source-only correction; no NDK compile, loader/API-level test, validation-layer run, or Android device test has been performed.


### FrameGen external-semaphore capability query uses instance dispatch
- Commit 6e72129cfbc746fdf48550b3a22f72df3a2a6ffe updates `app/src/main/cpp/winlator/renderer/frame_gen.cpp`.
- A follow-up scan of every Vulkan call in the FrameGen translation unit found another Vulkan 1.1 physical-device query, `vkGetPhysicalDeviceExternalSemaphoreProperties`, still called directly even though this project already resolves Vulkan 1.1 entry points dynamically for compatibility with Android loaders at the minimum API level.
- The function is now loaded with `vkGetInstanceProcAddr`. Sync-FD interop is considered available only when that function pointer and the existing EGL/Vulkan extension/entry-point requirements are all present; otherwise FrameGen selects its existing `glFinish()`/fence CPU synchronization fallback without calling a missing function.
- The change does not weaken required AHardwareBuffer/foreign-queue support; it only gates the optional sync-file fast path. Source-only correction; no NDK link/API-level test, Android device test, or Vulkan validation run has been performed.


### FrameGen external-image extent and usage-limit validation
- Commit b7a73522ebef9847048a5e4fa0f4d0086814cf96 updates `app/src/main/cpp/winlator/renderer/frame_gen.cpp`.
- The external AHardwareBuffer image-format queries already checked importability and compatible handle types, but did not validate the returned `VkImageFormatProperties` against the requested dimensions and single-level/single-layer/single-sample image shape before attempting `vkCreateImage`.
- The mandatory sampled/transfer image path now checks max extent, mip levels, array layers and sample-count support before allocation. The optional output storage-image path performs the same shape checks and simply keeps the existing sampled/transfer fallback if storage usage is not compatible at the requested size.
- This makes size/format incompatibility fail at capability negotiation rather than later image creation, and preserves the non-storage fallback on restrictive OEM drivers. Partial resources are still released by the existing resize-failure cleanup path.
- Source-only change. No Android NDK build, Vulkan validation-layer run, AHardwareBuffer import test, or Dimensity 8400 device test has been performed.


### FrameGen enumerates all Vulkan physical devices before selecting a compatible candidate
- Commit 61e72eebd561e7b1ee2d0ec4b6d59851f837fd76 updates `app/src/main/cpp/winlator/renderer/frame_gen.cpp`.
- Replaced the prior one-handle enumeration (`count = 1`) which silently accepted the first physical device and did not inspect the remaining devices.
- The selector now enumerates the full device list and filters for Vulkan 1.3+, `VK_ANDROID_external_memory_android_hardware_buffer`, `VK_EXT_queue_family_foreign`, and a non-empty compute-capable queue family.
- Among compatible candidates it prefers a dedicated compute-only family, then the higher Vulkan API version; enumeration order breaks ties deterministically. The selected device's queue-family and extension properties are retained for the existing initialization and feature-negotiation path.
- If no candidate satisfies the hard requirements, FrameGen fails closed and leaves the renderer's normal non-FrameGen path available. No GPU-name assumptions or vendor-specific extensions were introduced.
- Source-only change. No NDK build, Vulkan validation layers, multi-device test, or Dimensity 8400 device test has been performed.

### FrameGen candidate selection filters ZeroFG's mandatory device features and formats
- Commit d1b9a256631ec66e0a7e6ae9452c7f421d53e3f1 updates `app/src/main/cpp/winlator/renderer/frame_gen.cpp`.
- The full-device selector previously filtered Vulkan 1.3, AHardwareBuffer/FOREIGN extensions and compute queues, but could still select a candidate that ZeroFG rejects later because its required `synchronization2`, `shaderStorageImageExtendedFormats`, or mandatory work-image format features are absent. That could prevent a later compatible physical device from being considered.
- Candidate qualification now queries Vulkan 1.3 and core features through the already-resolved `vkGetPhysicalDeviceFeatures2` entry point, requiring both mandatory features. It also checks optimal-tiling support for the engine's required R8 storage+sampled image and A2B10G10R10 storage+blit-source+linearly-sampled image before ranking the candidate; the latter is the FrameGen input format as well as its output/work format.
- Runtime input-format filtering and exact AHardwareBuffer importability checks remain in the existing per-image setup; this early filter covers only ZeroFG's fixed device-level floor.
- Source-level change only. No NDK build, Vulkan validation-layer run, multi-device test, or Dimensity 8400 device test has been performed.

### FrameGen sync-FD capability check validates compatible handle type
- Commit e017cefc128c8733bbfd6c70630004e9afc5361f updates `app/src/main/cpp/winlator/renderer/frame_gen.cpp`.
- The optional Vulkan sync-FD fast path already required importable and exportable semaphore feature bits, but did not explicitly verify that `VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT` appeared in the query's `compatibleHandleTypes`.
- The path now requires all three facts before enabling the extension and creating exportable semaphores. Otherwise the existing EGL/CPU synchronization fallback remains active.
- This is a defensive capability-contract check; it does not alter the mandatory AHardwareBuffer path. Source-only change; no NDK build, Vulkan validation, or Mali-device sync-FD test has been performed.

### FrameGen candidate selection filters exact AHardwareBuffer import usages
- Commit 53fdc736b664562ac272467406b16d17a5531959 updates `app/src/main/cpp/winlator/renderer/frame_gen.cpp`.
- Extension advertisement and compatible generic format features do not prove that a device can import the actual AHardwareBuffer-backed image usages FrameGen creates.
- Candidate qualification now calls the already-resolved `vkGetPhysicalDeviceImageFormatProperties2` for the packed A2B10 format with the Android HardwareBuffer external handle type. It requires importability and handle compatibility for both sampled input images and the output's sampled+transfer-destination base usage. Optional output storage remains a later capability probe with the existing transfer fallback.
- Runtime extent limits and the exact allocated AHardwareBuffer properties remain checked in `createShared()`; this early filter only prevents choosing a device that cannot satisfy the mandatory base import contracts at all.
- Source-level change only. No NDK build, Vulkan validation-layer run, AHardwareBuffer import test, or Dimensity 8400 device test has been performed.

### FrameGen queue-priority probe uses the selected candidate's retained family count
- Commit adc6633aa11ca1a0b2139fa2679049888526817b updates `app/src/main/cpp/winlator/renderer/frame_gen.cpp`.
- The multi-device selection refactor retained the selected candidate's queue-family properties in `familyProps`, but the optional global-priority probe still referenced the old local `families` count. That identifier no longer existed and would fail compilation.
- The probe now sizes its `VkQueueFamilyProperties2` and global-priority property arrays from `familyProps.size()`, and passes a local in/out count to the dynamically loaded query. The selected `family` index remains the same one chosen during candidate ranking.
- This is a compile-correctness fix. CI/build outcome is checked separately; no Android device or GPU-priority runtime test has been performed.

### FrameGen uses the Vulkan external-semaphore properties structure's direct fields
- Commit 92cb279f5e9e29b1e69570d1e741c427c1365f21 updates `app/src/main/cpp/winlator/renderer/frame_gen.cpp`.
- The first CI compile of the sync-FD compatibility guard reported that `VkExternalSemaphoreProperties` has no nested `externalSemaphoreProperties` member. Its `externalSemaphoreFeatures` and `compatibleHandleTypes` fields are direct members of the structure.
- Corrected both accesses while retaining the requirement for importable, exportable and compatible SYNC_FD support. The earlier CI run also reported the stale `families` identifier; that was corrected separately in commit adc6633aa11ca1a0b2139fa2679049888526817b.
- Await the build for this corrected branch head; no successful APK build or device test is claimed yet.

### FrameGen disables sync-FD reuse after a failed semaphore export
- Commit d88bcea7accd32d90220eb2fd810c6a425190fcb updates `app/src/main/cpp/winlator/renderer/frame_gen.cpp`.
- The output path exports the signaled `vkDone` binary semaphore as a SYNC_FD. If `vkGetSemaphoreFdKHR` fails (or reports an invalid FD), the previous code waited on the Vulkan fence but left `syncFiles` enabled. The semaphore may therefore remain signaled and be signaled again by a later submission without an intervening wait, which is invalid for a binary semaphore.
- After the fallback fence wait succeeds, the path now disables sync-FD synchronization for subsequent frames. The existing CPU `glFinish()`/Vulkan-fence path remains active, and the unused semaphores are reclaimed during normal FrameGen teardown.
- Source-level synchronization-state fix. No Android build, Vulkan validation-layer test, injected export failure, or Mali-device runtime test has been performed.

### FrameGen removes the duplicate GL finish from input capture
- Commit f07b60a11cd231c1a38446c5ffe3ca1551954e48 updates `app/src/main/cpp/winlator/renderer/frame_gen.cpp`.
- In the no-sync-FD fallback, `pushReal()` called `glFinish()` immediately after copying the real frame into its AHardwareBuffer slot. `generate()` already calls `glFinish()` before submitting Vulkan work when sync-FD synchronization is unavailable, so generated pairs paid for two full GL completion waits.
- Removed the earlier wait. The GL blit remains ordered in the same context, and `generate()` still completes all preceding GL work before Vulkan reads the input. When no generated pair is requested, the host no longer blocks the CPU merely to retain a frame for future history.
- This removes a redundant synchronization point from the CPU fallback path; no FPS or latency gain is claimed without device profiling. Source change requires CI confirmation and Mali runtime measurement.

### FrameGen queries AHardwareBuffer usage before optional storage allocation
- Commit 123b16c58b2232014a0f4ee1d0c83fb69b73b4c0 updates `app/src/main/cpp/winlator/renderer/frame_gen.cpp`.
- The previous path allocated every output AHardwareBuffer with `AHARDWAREBUFFER_USAGE_GPU_DATA_BUFFER` before probing whether the exact external storage-image usage was importable. A device without AHB storage-image support could therefore fail allocation before reaching the intended sampled+transfer fallback.
- `createShared()` now queries `VkAndroidHardwareBufferUsageANDROID` together with external-image properties for the mandatory base usage and, for the output, the optional storage usage. It retains driver-returned vendor usage bits, adds the GL framebuffer usage needed by the host, and requests GPU_DATA_BUFFER only when the storage query is importable, extent-compatible and explicitly returns both GPU_DATA_BUFFER and GPU_SAMPLED_IMAGE.
- If the optional storage allocation or AHardwareBuffer import-properties query fails, it retries with the previously validated sampled+transfer base usage and clears `VK_IMAGE_USAGE_STORAGE_BIT`. The ZeroFG internal-image/transfer fallback is therefore reachable even when an OEM allocator rejects the optional storage usage.
- The Vulkan specification's AHardwareBuffer usage-equivalence table maps GPU_DATA_BUFFER to VK_IMAGE_USAGE_STORAGE_BIT for non-BLOB image formats (footnote 4), and provides VkAndroidHardwareBufferUsageANDROID to query optimal usage flags. This does not imply that every Mali driver supports this storage path; the explicit fallback remains required.
- Source change only; CI build, validation layers, AHardwareBuffer allocation/import, and Dimensity 8400 runtime behavior remain to be checked.

### FrameGen candidate filtering checks the queried AHardwareBuffer sampled usage
- Commit 0ea0a67f97deab776e50adc94e42da8fba132312 updates `app/src/main/cpp/winlator/renderer/frame_gen.cpp`.
- Extended the per-candidate external-image query with `VkAndroidHardwareBufferUsageANDROID` and require the returned usage to include `AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE`. A candidate that advertises importable external memory but does not return the mandatory sampled-image allocation usage is no longer selected ahead of another candidate that can satisfy FrameGen's actual AHB requirements.
- Also mark optional storage support disabled immediately after either allocation/import fallback, so a failed storage attempt cannot trigger a redundant second base allocation.
- Source-only change; CI and device validation remain pending.

### FrameGen retries the transfer path if optional storage-image creation fails
- Commit 40ab86f28aff3f30583aa1d3a766fa5d23cd77ed updates `app/src/main/cpp/winlator/renderer/frame_gen.cpp`.
- The preceding AHardwareBuffer usage negotiation already fell back when the optional storage allocation or imported-buffer properties failed. A further OEM-driver failure could still occur later at `vkCreateImage`, `vkAllocateMemory`, `vkBindImageMemory`, or `vkCreateImageView`, after the storage usage had been accepted by the format query.
- Vulkan image/view/memory creation is now grouped in a cleanup-safe helper. If that sequence fails while storage is enabled, partial Vulkan objects are destroyed, the storage AHB is released, the buffer is reallocated with the queried sampled+framebuffer base usage, its import properties are queried again, and the image/view/memory sequence is retried without `VK_IMAGE_USAGE_STORAGE_BIT`.
- The normal sampled+transfer path still fails cleanly if its own allocation or Vulkan setup fails. This is a defensive fallback for inconsistent OEM capability reporting; no device runtime result is claimed.

### FrameGen storage-image fallback build verification
- Source commit: `40ab86f28aff3f30583aa1d3a766fa5d23cd77ed`.
- GitHub Actions run `46466018654` completed with conclusion `success`; the `Build APK(s)` and `Upload Built APK Artifacts` steps both succeeded.
- Artifact ID: `15399184601` (`winlator-mali--`, approximately 407 MB).
- This confirms the Android APK build for the source state above. It does not provide Vulkan validation-layer coverage, AHardwareBuffer runtime coverage, or a Dimensity 8400 performance measurement.

### FrameGen retries sampled AHardwareBuffer import if EGL rejects optional storage usage
- Commit 2ac06ad4ae19389451fb7c5c73206d033d8fe75f updates `app/src/main/cpp/winlator/renderer/frame_gen.cpp`.
- The optional storage allocation and Vulkan image setup now have a transfer fallback. The shared AHardwareBuffer is also imported into EGL/GLES, however, and an OEM EGL implementation may reject the storage-enabled allocation even when the Vulkan queries and image creation succeed.
- Added a single downgrade path that tears down any partial EGL image/texture and Vulkan view/image/memory, releases the storage AHardwareBuffer, reallocates with the queried sampled+framebuffer base usage, re-queries import properties, and recreates the Vulkan and EGL resources without storage usage.
- The retry is only available while the optional storage path is active; the mandatory sampled+transfer path still fails cleanly if EGL or Vulkan cannot import it. Source-only change; CI and device validation are pending.

### FrameGen logs EGL/GLES import failures and tears down in dependency order
- Commit 1feba1b15c344605e60f10aaed540225cc55d84e updates `app/src/main/cpp/winlator/renderer/frame_gen.cpp`.
- The storage-to-transfer retry now deletes the GL texture before destroying its EGLImage, matching the normal `destroyShared()` dependency order. EGL image creation and GLES texture binding failures also log their EGL/GL error codes before the optional storage retry is attempted.
- This improves OEM-driver failure diagnosis and avoids reversing the EGLImage/texture teardown order. Source-only; CI and device validation pending.

### FrameGen reports AHardwareBuffer framebuffer allocation and completeness failures
- Commit 0a86514d0d62370fd0a4b00091674572650f5ec5 updates `app/src/main/cpp/winlator/renderer/frame_gen.cpp`.
- Input-slot FBO creation now rejects a zero framebuffer name explicitly and logs the exact `glCheckFramebufferStatus` result when the imported AHardwareBuffer is not framebuffer-complete. EGL error formatting now casts `EGLint` to the matching unsigned type for the hexadecimal format.
- This makes Mali EGL/AHB renderability failures diagnosable instead of returning a generic resize failure. Source-only; CI and device validation pending.

### Latest EGL/framebuffer fallback source build verification
- Source commit: `0a86514d0d62370fd0a4b00091674572650f5ec5`.
- GitHub Actions run `46466873682` completed with conclusion `success`; both `Build APK(s)` and `Upload Built APK Artifacts` succeeded.
- Artifact ID: `15401631617` (`winlator-mali--`, approximately 407 MB).
- This source includes optional storage-to-transfer retries across AHardwareBuffer allocation/import, Vulkan image/view/memory creation, and EGL/GLES texture import, plus framebuffer completeness diagnostics. It confirms APK compilation/packaging only; no validation-layer or Dimensity 8400 runtime result is available.

### CPU affinity detection respects online/allowed CPU IDs and avoids guessing
- Commits 7ea557f540eceedb946aefd467977f7479bbb3f6 and 5b171f87da86176d4d2cef70600d8cf1b9fb6662 update `CpuTopology.java` and `ProcessHelper.java`.
- The previous topology detector assumed CPU IDs were contiguous from zero and, when frequency data was unavailable, pinned the upper half of CPU IDs. Android CPU numbering and cpuset restrictions do not guarantee that ordering; on a big.LITTLE device this fallback can select the efficiency cluster or CPUs outside the app's allowed set.
- Detection now parses `/sys/devices/system/cpu/online` and `Cpus_allowed_list` from `/proc/self/status`, intersects them, reads max-frequency sysfs values by actual CPU ID, and selects the top 90% frequency group. If no trustworthy frequency data exists, it returns an empty set and leaves affinity unchanged instead of guessing.
- The affinity mask builder ignores IDs outside the supported 32-bit mask range, and `ProcessHelper.setLinuxAffinity()` no longer truncates the mask to its lowest eight bits. This preserves correct CPU IDs for the 8-core Dimensity 8400 and avoids silent truncation on wider systems.
- Source change only; Android build, taskset availability/permission behavior, and actual Dimensity 8400 CPU placement remain to be validated.

### CPU affinity uses the guest root process's actual allowed CPU set
- Commit 799361fffe059113d823821a91a28265e1f910ba updates `CpuTopology.java`.
- The first topology fix read `Cpus_allowed_list` from the Android app process. The guest root can have a different allowed CPU set after Android/OEM game-mode placement or cgroup changes.
- `applyBigCoreAffinity(guestRootPid)` now derives its candidate CPUs from `/proc/<guestRootPid>/status`, intersected with the system online list. It falls back to the app's allowed list only if the guest status cannot be read. The public topology display helpers continue to use the app process.
- This avoids asking `taskset` to assign guest processes to CPUs outside their own cpuset. Source-only; Android build and target-device affinity behavior remain pending.

### CPU affinity requires broad enough frequency-data coverage
- Commit d1e099dd166801ffb9093c9d6339c154e674ea32 updates `CpuTopology.java`.
- Added a 75% per-CPU frequency-data coverage requirement (rounded up) before affinity is applied. This prevents a partially readable cpufreq sysfs tree from making a single readable CPU appear to be the entire fast cluster.
- If coverage is insufficient, the detector logs the sample count and leaves the guest's inherited affinity unchanged. Detection logs now identify the guest PID whose allowed CPU set was inspected.
- Source-only; build and device validation pending.

### CPU affinity skips topology scans for invalid guest PIDs
- Commit b91d344bdf735db2c739776619aff001635a5f07 updates `CpuTopology.java`.
- `applyBigCoreAffinity()` now rejects a non-positive guest PID before reading sysfs or scanning CPU topology, avoiding needless work and ensuring the allowed-CPU query is always tied to a real guest process.
- Source-only; the latest CPU-affinity Android build is pending.

### Performance manager restores boosted priorities when a game pauses
- Commit b3dfd1f6b914febe84da62d68777015a232756db updates `PerformanceManager.java`.
- `onGamePause()` previously exited Android Game Mode and disabled sustained/Samsung boosts but left any thread nice values changed by `PerfPriority.boost()` in place until the full game stop.
- It now calls `PerfPriority.restore()` on pause. `onGameResume()` already reapplies the configured boost, so the priority lifecycle is symmetric and background guest workers do not retain the foreground boost.
- Source-only; Android build and pause/resume runtime validation pending.

### CPU topology reads cpufreq policy directories before disabling affinity
- Commit d17ec82bdd695a1f9eef7ac532abb5dfb31f5dae updates `CpuTopology.java`.
- Tightened the frequency-data rule from partial coverage to full coverage of the guest's allowed online CPUs, preventing incomplete sysfs data from pinning the guest to only a subset of a fast cluster.
- Added support for Android kernels that expose frequencies at `/sys/devices/system/cpu/cpufreq/policyN` rather than through every `cpuN/cpufreq` path. The detector expands each policy's `related_cpus` (or `affected_cpus`) list using its max frequency, then requires every allowed CPU to have a value before applying affinity.
- Source-only; Android build and Dimensity 8400 sysfs validation pending.

### CPU affinity is restored on pause, stop, and live preference disable
- Commits ce34e89f160091eb92b5a6b7b8a5743198494ece and 0f6e674fda8f291ec5028756026d18a33c6c8d25 update `CpuTopology.java` and `PerformanceManager.java`.
- Big-core affinity previously had no restoration path: the process remained pinned after pause or when the user disabled the preference live. The topology manager now saves the guest root's original allowed CPU mask once per active affinity session, applies the fast-core mask to the guest subtree, and restores the saved mask to the root and current children.
- `PerformanceManager` restores affinity on game pause and stop, and when the live big-core preference is disabled. Resume/start can then save the restored cpuset again before applying the performance mask. If a process cannot be restored completely, the saved mask remains available for a later retry.
- Source-only; Android build, taskset behavior, and pause/resume CPU placement need validation.

### Game resume retries affinity restoration when big-core mode is disabled
- Commit 20edcd4ca40c83dc4d9bbc05ce50df8530d957c6 updates `PerformanceManager.java`.
- `onGameResume()` now retries `restoreGuestAffinity()` when the big-core preference is disabled. This covers a prior pause restoration that could not reach every guest process; the saved original mask remains cached until restoration succeeds.
- Source-only; CI and pause/resume runtime validation pending.

### CPU affinity restoration preserves each existing guest process mask
- Commit c79959ebf070a0e0fde1c6e26b059c4d7b4e649f updates `CpuTopology.java`.
- Refined the affinity-session snapshot from one root mask to per-process original masks. Existing guest children retain their own pre-boost masks when restored; children created after the boost inherit the root's saved mask and are restored to that mask.
- Restoration removes exited child entries and retains masks for processes that could not yet be restored, allowing pause/resume to retry without overwriting the original snapshot with the temporary big-core mask.
- Source-only; build and runtime validation pending.

### CPU affinity restore keeps all snapshots until the whole guest tree is restored
- Commit 60074256a2918c18d3bf1f300179bc3c62071c18 updates `CpuTopology.java`.
- Corrected the per-process restoration retry semantics: successful child restores no longer discard their saved mask while another process remains unrestored. The entire session snapshot is removed only after the root and every current child are restored; exited child entries are pruned individually.
- Also avoids eagerly reading the current affinity mask when a saved root mask already exists.
- Source-only; Android build and runtime validation pending.

### Guest PID replacement restores the previous process tuning
- Commit fa67197a3030967cc6db9b1a8a734953a2675b82 updates `PerformanceManager.java`.
- When a new guest root PID replaces an active one, the manager now restores tracked thread priorities and the previous guest's saved CPU affinity before switching `currentGuestPid`. This prevents stale tuning state from being left on a still-running previous guest subtree.
- Source-only; Android build and multi-session runtime validation pending.

### CPU affinity restoration stays within the live guest subtree
- Commit 1cd412fc114569196afbcf8e0f3d8fa33242f91f updates `CpuTopology.java`.
- Restoration intentionally enumerates the current guest process subtree rather than blindly targeting every saved PID. A reparented process could exit and have its PID reused by an unrelated process before pause/stop; applying a saved mask by PID alone could then affect the wrong process.
- Current descendants are restored with their saved per-process masks, and exited descendants are pruned. The session snapshot remains until all current descendants are restored.
- This prioritizes process-identity safety over attempting to restore a daemonized/reparented guest child without a stable process handle. Source-only; build and runtime validation pending.

### CPU affinity lifecycle APK build verification
- Source commit: `fa67197a3030967cc6db9b1a8a734953a2675b82`.
- GitHub Actions run `46468671654` completed with conclusion `success`; `Build APK(s)` and `Upload Built APK Artifacts` both succeeded.
- Artifact ID: `15403045324` (`winlator-mali--`, approximately 407 MB).
- The built source blobs for `CpuTopology.java`, `ProcessHelper.java`, and `PerformanceManager.java` match the current branch. This verifies Android compilation/packaging of the cpuset-aware detector, per-process affinity snapshots/restoration, full mask handling, and pause/resume/live-toggle lifecycle. No device-level CPU placement or thermal benchmark has been run.

### Box64/FEX custom preset storage and import validation
- Commits: `2649b6365fca3eb63ea68fae5d6acd601880d508`, `e0e2f0dfdb90cfde24c55352640423836a07242f`.
- Both preset managers parse saved records with a bounded three-field split, skip malformed records, and use the validated iterator for lookup, edit, removal, and export.
- Import splits metadata at the first colon, preserving colons inside values; requires a non-empty name and an EnvVars field; sanitizes record delimiters/newlines; and persists only a complete record. Imported IDs are regenerated.
- Export uses validated records and sanitizes filenames to keep them within the Presets directory.
- Source-only; Android build and import/export round-trip tests pending.

### EnvVars token parsing and preset field sanitation follow-up
- Commits: `f245fd6c5d440b9969f27a3b6f53517208f50c40`, `ffee38108ef1365bbae1a217b77870c7d42029ca`, `1ab7a657e957dbfb8d93216e7114446333c225e2`.
- `EnvVars.putAll(String)` now tokenizes on runs of whitespace, ignores entries without a non-empty key and equals sign, and preserves additional equals signs in values. This makes parsing malformed imported or persisted preset strings fail-soft rather than throwing from `substring(-1)`.
- Box64 and FEX preset field sanitizers now strip actual CR/LF characters, not only literal backslash-letter sequences.
- Source-only; Android build and preset import/export runtime tests pending.

### Box64/FEX preset hardening APK build verification
- Source commit: `bc738158a9f6d4c88485eb9f45c3ee72a89488fd`.
- GitHub Actions run `46472402316` completed successfully; both `Build APK(s)` and `Upload Built APK Artifacts` succeeded.
- Artifact ID: `15403218192` (`winlator-mali--`, 407,392,770 bytes).
- The built-source blob SHAs for `EnvVars.java`, `Box64PresetManager.java`, and `FEXCorePresetManager.java` exactly match the current branch. This confirms Android compilation/packaging of the malformed-token guard, bounded custom-preset parser, import/export validation, and delimiter/newline sanitation. Import/export behavior still needs runtime round-trip testing; no device test or performance benchmark is claimed.

### Game start restores tuning from a previous active guest PID
- Commit 5759cf28f7c768855b918b1895e1fccd0d6145a1 updates `PerformanceManager.java`.
- `onGameStart()` now mirrors `updateGuestPid()`: if a different guest root PID is already tracked, it restores tracked thread priorities and the old guest's saved CPU affinity before replacing the PID. This prevents a new start callback from silently abandoning the previous session's tuning snapshot.
- Source-only; Android build and overlapping-session runtime validation pending.

### Guest affinity no longer substitutes the app cpuset when guest status is unreadable
- Commit 10bfba014c2577566765801277d253f30ac20bb7 updates `CpuTopology.java`.
- The topology detector and original-mask snapshot previously fell back to `/proc/self/status` when `/proc/<guest-pid>/status` could not be read. That could pin a guest process using the app's cpuset or restore a child to the wrong mask.
- For a positive guest PID, the code now requires that process's own `Cpus_allowed_list`. If unavailable or empty, big-core detection returns no mask and affinity application is skipped. Original-mask capture likewise returns zero instead of guessing from the app or online CPU list.
- The self/online fallback remains available only for the public topology query that explicitly has no target PID. Source-only; Android build and device-specific /proc visibility validation pending.

### Guest PID replacement and game-start tuning lifecycle APK build verification
- Source commit: `5d5b0a5fcae1750abfc005359f910b4636c7f712`.
- GitHub Actions run `46472916412` completed successfully, including `Build APK(s)` and `Upload Built APK Artifacts`.
- Artifact ID: `15404032853` (`winlator-mali--`, 407,392,861 bytes).
- The built `PerformanceManager.java` blob SHA matches the current branch. This confirms compilation/packaging of restoration before PID replacement in both `onGameStart()` and `updateGuestPid()`. It does not validate overlapping sessions on a device.

### Strict guest cpuset affinity APK build verification
- Source commit: `9dc6f8408a08c20fe8180b50d23a952b6ca6bc25`.
- GitHub Actions run `46473095647` completed successfully; APK build and artifact upload both succeeded.
- Artifact ID: `15404985377` (`winlator-mali--`, 407,392,997 bytes).
- Built-source blob SHAs for `CpuTopology.java`, `PerformanceManager.java`, and `ProcessHelper.java` exactly match the current branch. This confirms compilation/packaging of guest-specific cpuset validation, frequency-policy fallback, affinity snapshot/restore, full-width taskset masks, and game-start/PID-replacement tuning cleanup.
- No Dimensity device test, taskset runtime test, or sustained thermal/performance benchmark has been run.

### Android Toybox taskset command compatibility check
- Reviewed the Android platform `external/toybox` implementation/help for `taskset`: the supported syntax is `taskset [-ap] [mask] [PID]`, and `-a` applies the affinity to all threads of the PID. This matches the argument order used by `ProcessHelper.setLinuxAffinity()` (`/system/bin/taskset -a -p <hex-mask> <pid>`).
- References: https://android.googlesource.com/platform/external/toybox/+/refs/heads/main/android/linux/generated/help.h and https://android.googlesource.com/platform/external/toybox/+/7a3f53b/toys/other/taskset.c
- This confirms upstream Android Toybox syntax, not the exact vendor binary shipped on the Dimensity device; runtime command exit status still needs device verification.

### CPU affinity and thread-priority snapshots validate Linux task identity
- Commits:
  - `b67e01aa1059d9cf079b424541dd6fedfe1a0b14` adds `app/src/main/java/com/winlator/cmod/perf/ProcIdentity.java`.
  - `0fcc1703357150050b7c79d33d4dabc648fde823` adds process start-time checks to `CpuTopology.java`.
  - `22b8056e661c553f082c4a467e55e1e9ade04fbc` adds thread start-time checks to `PerfPriority.java`.
  - `7815a8809672bf287b0cd673299df7f2954d1ecb` fixes stale-map cleanup in `CpuTopology.java`.
- PID/TID-only snapshots could be applied to unrelated processes or threads after Linux reused an identifier. `ProcIdentity.readStartTime()` parses field 22 from `/proc/<tid>/stat`, locating the end of the parenthesized command name first so spaces and ')' inside `comm` do not shift the fields.
- `CpuTopology` now stores a start-time identity beside each original affinity mask. It discards an entire stale root session when the root PID identity changes, removes stale child entries when a child PID is reused, and checks identity immediately before applying affinity to each process.
- `PerfPriority` stores start-time identity beside each original nice value and restores only when the current TID still has the captured identity. A reused TID is not boosted from or restored using a stale snapshot.
- The implementation narrows the PID/TID reuse race by rechecking identity immediately before the numeric-ID operation; Linux taskset and Android's Java priority API do not accept pidfds, so a very small check-to-operation race remains. Reparented descendants outside the current guest subtree are deliberately not targeted during restore.
- Source-only change at this point. APK build, Android procfs visibility, taskset behavior, and runtime PID/TID-reuse tests remain pending; no Dimensity device test or performance measurement is claimed.
- Follow-up commit `fa4c6b3a76a92ac838f70265080ae50315e67d2d` keeps a priority snapshot when `Process.setThreadPriority()` fails for a still-matching TID. A later pause/resume or stop can retry restoration; exited or identity-mismatched TIDs are discarded. This avoids clearing the only original-nice record after a transient restoration failure.
- Follow-up commit `9e843495c6ef2cc869b4d63d8ac976edee3e941b` captures the guest root start time before collecting guest TIDs and rechecks it while applying boosts. If the root identity cannot be read or changes during the pass, guest-thread boosting is skipped/stopped rather than continuing against a recycled root PID.
### Game resume restores tuning before switching to a replacement guest PID
- Commit `4d2e26ca502df66ef1e6e3809c5c3b9985f47554` updates `app/src/main/java/com/winlator/cmod/perf/PerformanceManager.java`.
- `onGameResume()` previously overwrote `currentGuestPid` whenever the resumed root PID was positive. If the guest process had restarted while paused, the old process could retain its saved big-core affinity and thread-priority boost.
- Resume now mirrors the PID-switch cleanup in `onGameStart()` and `updateGuestPid()`: restore tracked priorities and the previous guest's affinity before assigning a different positive PID. A non-positive PID does not replace the currently tracked PID.
- Source change; APK build and process-restart-during-pause runtime validation pending.
### Thread-priority boost failures retain a possibly necessary restoration snapshot
- Commit `e061749a4ea75836480364c2c742b54fda33f344` updates `PerfPriority.java`.
- `boostTid()` previously removed the original nice-value snapshot on any exception. If `Process.setThreadPriority()` changed the thread successfully but the following read-back failed, this discarded the only record needed to restore the original value.
- The catch path now retains the start-time-bound snapshot and stops attempting lower boost levels for that TID. A later pause/resume/stop restoration can safely set the saved original value; if the boost never took effect, that restoration is harmless.
- Source-only; APK build and device priority-permission behavior pending.
### Stop-time performance restoration remains retryable without stale descendant leaks
- Commits:
  - `ed4e3ee22e3e4d89dd3570b993521519f1d77887` updates `CpuTopology.java`.
  - `6237a097b41a242b6b9035a4e3349c85e89e0ef5` updates `PerfPriority.java`.
  - `dffde90fa36eff9738657242aa943361f97e63bb` updates `PerformanceManager.java`.
- `CpuTopology.restoreGuestAffinity()` now prunes saved child snapshots that are no longer in the current guest subtree (exited or reparented descendants). Such processes are deliberately not targeted; retaining their entries indefinitely would keep a session marked pending forever. Added `hasPendingAffinityRestore(pid)` to expose whether a root's snapshot still needs retry.
- Added `PerfPriority.hasPendingRestoration()` so the manager can distinguish a fully restored priority set from TIDs whose identity-safe restoration operation still fails.
- `onGameStop()` now clears `currentGuestPid` only when both restoration systems report no pending state. If restoration is incomplete, it retains the PID so the next start/resume/PID update can retry; those entry points now retry cleanup when a prior session is inactive, even if the numeric PID is unchanged.
- This preserves identity checks: stale process/thread identifiers are still discarded by start-time comparison. Source-only; APK build and Android taskset/priority permission runtime validation pending.
### Affinity restoration also reaches identity-verified reparented descendants
- Follow-up commit `921bcc022e4e2687db18a56dbb9eb62279391f9f` refines `CpuTopology.restoreGuestAffinity()` and supersedes the immediately preceding detached-child pruning behavior.
- A guest child may daemonize/reparent after it was pinned. Dropping its snapshot merely because it left the current subtree would leave that still-running process on the temporary big-core mask.
- Restoration now unions the saved per-process PID set with the current guest subtree. Previously saved detached descendants are restored only if their /proc/<pid>/stat start time still matches the captured identity; exited or PID-reused entries are discarded. New current descendants without a saved entry are restored to the root's original mask because they inherited the temporary mask.
- This restores tracked descendants without blindly applying a PID-only snapshot to a reused identifier. Source-only; build and runtime process-reparenting/PID-reuse tests pending.
### Pause/stop always restore process tuning even without an Activity reference
- Commit `c22851dc7fd258dcef400c243491c1b43f20b878` updates `PerformanceManager.java`.
- `onGamePause(null)` and `onGameStop(null)` previously returned before restoring thread priorities and guest affinity. These process-level operations do not require an Activity.
- Lifecycle callbacks now guard only Activity-dependent Game Mode signaling; sustained-performance handling already accepts null. Priority restoration, affinity restoration, Samsung boost teardown, and session-state cleanup still run.
- Source-only; APK build and null-Activity lifecycle testing pending.

### Guest affinity and thread-priority snapshot serialization
- Commits:
  - `3a3439bd5388c6807d4ad0684fa193f455eb18f9` updates `CpuTopology.java`.
  - `891d73d417251a89b1ab17184236ee6d73fa47cb` updates `PerfPriority.java`.
- The public guest-affinity apply/restore/pending-state operations and thread-priority boost/restore/pending-state operations are now synchronized. This prevents concurrent lifecycle callbacks from interleaving snapshot creation, mutation, and cleanup across their respective state maps.
- `PerformanceManager` lifecycle, live-settings, PID-update, initialization, and support-query entry points are also synchronized. This serializes callbacks from the UI lifecycle and the guest-launcher termination thread around `currentGuestPid` and `isSessionActive`, as well as the downstream tuning snapshot operations.
- Guest root affinity restoration now rechecks the captured `/proc/<pid>/stat` start-time identity immediately before invoking taskset, matching the existing identity check for child processes and narrowing the PID-reuse window.
- Stale-session cleanup now handles a missing per-process start-time map without passing a null value to `ConcurrentHashMap.remove(key, value)`, avoiding a cleanup-time `NullPointerException` if the two snapshot maps ever become inconsistent.
- Affinity application now also discards a saved mask when the root start-time map or root identity entry is missing. It no longer reuses an unverifiable old mask for a numeric PID that may have been recycled.
- This is source-level hardening. Android build, lifecycle concurrency stress, taskset permission behavior, and device runtime validation remain pending; no affinity or FPS improvement is claimed.

### Affinity snapshot synchronization APK build verification
- Guest-affinity serialization commit `3a3439bd5388c6807d4ad0684fa193f455eb18f9`: GitHub Actions run `46479795290` completed successfully; APK build and artifact upload both passed. Artifact `15405759344` (407,396,321 bytes).
- Thread-priority serialization commit `891d73d417251a89b1ab17184236ee6d73fa47cb`: run `46479813840` completed successfully; APK build and artifact upload both passed. Artifact `15405174902` (407,396,510 bytes).
- Combined affinity/priority snapshot hardening and handoff commit `9841be45d96f784b647eac558b2357bbc3da8699`: run `46479839662` completed successfully; APK build and artifact upload both passed. Artifact `15407017904` (407,396,510 bytes).
- These runs verify Android compilation/packaging of the synchronized affinity and priority code and the missing-identity-map cleanup guard present at the corresponding heads. They do not validate concurrent lifecycle behavior, device taskset permissions, or runtime PID-reuse races.

### Missing affinity identity-map cleanup APK build verification
- Source commit `8cce5fe828adfecec649509062b6f67df83c9869` completed GitHub Actions run `46479913437` successfully.
- Both `Build APK(s)` and `Upload Built APK Artifacts` succeeded; artifact `15406498420` (407,396,673 bytes).
- The built head includes the null-safe cleanup path for an absent per-process start-time map. This confirms compilation and packaging, not a reproduced inconsistent-map runtime test.

### Null-safe affinity identity-map cleanup APK build verification
- Source commit `79a355a0ed6f9f99f56972f492887f1572389a75` completed GitHub Actions run `46479933730` successfully.
- APK build and artifact upload both succeeded; artifact `15406939531` (407,396,674 bytes).
- This confirms compilation/packaging of the defensive cleanup path for a missing per-process identity map; no inconsistent-map runtime fault injection was performed.

### Serialized PerformanceManager lifecycle APK build verification
- Source commit `e78acf93c67368a1c2feca2b7b1c99159a17dcb6` completed GitHub Actions run `46480098928` successfully.
- Both APK build and artifact upload succeeded; artifact `15406709931` (407,397,099 bytes).
- This verifies compilation/packaging of synchronized game start/resume/pause/stop, live-settings, PID-update, initialization, and support-query entry points. It does not stress-test overlapping UI and launcher-termination callbacks on device.

### Combined performance lifecycle serialization APK build verification
- Handoff/source head `b90586121d27374009923ef4ce4c561fbb163b6b` completed GitHub Actions run `46480121806` successfully.
- APK build and artifact upload both succeeded; artifact `15407112395` (407,397,092 bytes).
- This build includes the synchronized affinity, thread-priority, and `PerformanceManager` lifecycle code. The subsequent fail-closed missing-root-identity change is tracked separately and has its own build run pending.

### Fail-closed missing root identity snapshot APK build verification
- Source commit `57d373bcb69c50a0369c2e3f16deb208d905799e` completed GitHub Actions run `46480395151` successfully; APK build and artifact upload both passed. Artifact `15407112601` (407,397,123 bytes).
- Handoff follow-up commit `3e612a547af8b8680b18abe0a97bd0fc60b20ff3` completed run `46480419572` successfully; APK build and artifact upload both passed. Artifact `15408870025` (407,397,123 bytes).
- Both built heads include fail-closed handling when the root affinity identity snapshot is missing. This confirms compilation/packaging, not PID-reuse fault injection or device affinity behavior.

### Restore tracked guest descendants when the root process exits or its PID is reused
- Commit `362df0d8ba56c84b18d5448b7ce09b922fcc1870` updates `CpuTopology.java`.
- Previously, if the guest root process exited before affinity restoration, or its numeric PID was reused, `restoreGuestAffinity()` discarded the entire session snapshot. A child that had daemonized/reparented and remained alive could therefore keep the temporary big-core affinity.
- The root-gone/root-identity-mismatch path now restores saved descendant masks only when each descendant's captured `/proc/<pid>/stat` start time still matches. Exited or reused descendant IDs are discarded; failed taskset restorations remain saved for retry. The vanished/reused root itself is never targeted.
- If the per-process identity map is absent, descendants are not touched because their identity cannot be verified; unverifiable snapshots are discarded rather than risking affinity changes to unrelated processes.
- Source-only at this point. APK build, orphaned-child runtime tests, PID-reuse fault injection, and Dimensity device validation remain pending.


### Continuation audit — 2026-11-30
- Re-opened this handoff from `winlator-mali-1.2-baseline`; the current log is substantially ahead of the earlier conversation summary. The latest recorded implementation is commit `362df0d8ba56c84b18d5448b7ce09b922fcc1870` ("Restore identity-verified guest descendants after root exit").
- Confirmed the repository is `ItDoTakeTime/WinlatorMali`, the target branch exists, and the linked GitHub connection currently reports admin/maintain/push permissions. This supersedes the earlier read-only access limitation; repository writes are available through the connected GitHub integration.
- Confirmed the target branch remains `winlator-mali-1.2-baseline`; the repository default branch is `bionic-mali-1.2`. Do not confuse or modify the default branch.
- Re-read `WineUtils.java`: `createDosdevicesSymlinks()` deletes existing drive-letter links, recreates C: and Z:, then iterates configured drives and creates links to absolute paths. This is a startup mapping operation; the A: shortcut proposal remains unimplemented and must not be mixed into the current CPU-affinity safety work.
- Re-read `app/build.gradle`: AGP 8.8.0, Kotlin plugin 1.9.0, compile SDK 34, build tools 35.0.0, NDK 29.0.14206865, Java 17, arm64-v8a, and standard/ludashi/antutu flavors. `preBuild` depends on `downloadAssets`, which downloads `imagefs.tzst` if absent. Do not remove this prerequisite or change dependency behavior without validating packaging requirements.
- Queried workflow runs associated with the latest source commit `362df0d8ba56c84b18d5448b7ce09b922fcc1870`; the connector returned no runs. Its workflow-run lookup is explicitly limited to PR-triggered runs, so an empty response does NOT establish that no push-triggered Actions run exists or that CI failed. The last positively recorded build validations remain those documented above (through run `46480419572`); the latest orphaned-descendant patch itself is still unverified by build.
- No source files were changed during this audit; no APK build, device test, benchmark, or performance claim was made.

### Immediate next step
1. Inspect the current GitHub Actions workflow definitions and the latest branch head, then trigger/observe the repository's standard Android build workflow for `winlator-mali-1.2-baseline` if the available Actions interface permits it. Confirm both APK build and artifact upload jobs, and record the exact run/artifact IDs.
2. If no workflow dispatch/read interface is exposed, document that limitation and use the existing build workflow from the repository UI; do not claim it was triggered.
3. After compilation is verified, review `restoreOrphanedGuestAffinity()` for taskset behavior and add focused tests where feasible. Runtime validation still needs to cover root exit, PID reuse, detached descendants, retry after taskset failure, and procfs visibility.
4. Keep the separate game-loading/C:-versus-D:/A:-drive work parked until the active CPU-affinity correctness changes are built and the project scope is explicitly switched back.


### Orphaned guest affinity retry snapshot fix
- Commit `3d3d949524295bdcf0c451611c77fc1efe99f7ff` updates `app/src/main/java/com/winlator/cmod/perf/CpuTopology.java`.
- Found a retry-state gap in `restoreGuestAffinity()`: a newly discovered descendant had its start-time identity saved before restoration, but its fallback original mask was not inserted into `sessionMasks`. If taskset restoration failed and that child later reparented, the orphaned-descendant pass iterated `sessionMasks.keySet()` and could miss the still-running child.
- The fallback root mask is now persisted with `computeIfAbsent()` before attempting taskset, so a failed restore remains discoverable if the child later leaves the root subtree.
- Added a second `/proc/<pid>/stat` start-time check immediately before taskset in both the live-subtree and orphaned-descendant restore paths. This narrows the PID-reuse window; it cannot eliminate the check-to-operation race because Toybox taskset accepts a numeric PID rather than a pidfd.
- Reviewed the patch diff after commit; only the intended two restoration blocks changed. This is a source-level correctness fix, not a performance optimization.
- The branch's push-triggered workflow is configured to run `.github/workflows/build-apk.yml` on every push. The GitHub connector exposed no workflow-dispatch or general workflow-run listing action; its commit-run lookup returns only PR-triggered runs and returned an empty list. Therefore the push-triggered build is expected to have started, but its run state and artifact are not verified here. Check the Actions page for commit `3d3d949524295bdcf0c451611c77fc1efe99f7ff`.
- Android build, taskset failure injection, detached-child restoration, PID-reuse testing, and Dimensity 8400 runtime validation remain pending.


### Newly discovered descendant identity null-check fix
- Commit `f5a16228895f5b60db011d1567291c73fa06af50` updates `app/src/main/java/com/winlator/cmod/perf/CpuTopology.java`.
- In `restoreGuestAffinity()`, a newly discovered current descendant had no saved `expectedStartTime`. The code inserted its current start time into `sessionStartTimes` but left the local `expectedStartTime` null, then compared the procfs value against that null boxed value. Java unboxing could throw `NullPointerException` and abort restoration.
- The local expected identity is now updated to the captured `currentStartTime` immediately after recording it. The existing second identity check and fallback-mask persistence remain in place.
- This is a narrowly scoped runtime correctness fix. No build, automated test, taskset fault injection, or Dimensity device test has yet been performed for this commit.


### Retry pending affinity snapshots across guest-session changes
- Commit `7e0a636569e577cb00c9d18282306200b5885f7c` adds `CpuTopology.restoreAllPendingGuestAffinities()`, which snapshots the tracked root-PID keys and retries each session through the existing identity-checked restoration path.
- Commit `9474e5d70686e443afcc8eb1578b74774c5ae98b` initially wired the retry helper into the lifecycle call sites; follow-up commit `3f0bbcd42d0953e5b880af9ad81bff7792295975` places the sweep at the start of game start, resume, pause, stop, and guest-PID update. This avoids losing the only retry handle when `currentGuestPid` moves to another session or is cleared while an older orphaned descendant snapshot remains pending.
- The sweep reuses `restoreGuestAffinity()`; it does not bypass the captured `/proc/<pid>/stat` start-time checks or target unverified recycled PIDs. The helper is synchronized and iterates a snapshot so successful restoration can remove entries safely.
- Source review only so far. Build validation for commits `7e0a636`, `9474e5d`, and `3f0bbcd`, lifecycle stress tests, taskset failure injection, and Dimensity device testing remain pending.

### Confirmed APK workflow evidence
- GitHub Actions run `46481955922` (run #210, push event, source/documentation head `98c6e3d8290989a0c5eade7e5f6b87d10e7ee58c`) completed with conclusion `success`. The `Build APK(s)` and `Upload Built APK Artifacts` steps both completed successfully.
- Artifact `15408206863` (`winlator-mali--`, 407,398,147 bytes) was present and unexpired when checked on 2026-11-30.
- Run `46482315159` (run #211, source commit `f5a16228895f5b60db011d1567291c73fa06af50`) was observed in progress during the continuation audit. It predates the later retry-sweep commits and does not validate them.


### CPU-affinity lifecycle retry build validation
- GitHub Actions run `46482827624` (run #218) built source commit `6484629c2cf54aa798f727b668698ec38e8f8e54` successfully on `winlator-mali-1.2-baseline`. Both `Build APK(s)` and `Upload Built APK Artifacts` completed successfully.
- APK artifact `15409046641` (`winlator-mali--`, 407,398,159 bytes) was present and unexpired when checked on 2026-11-30. This confirms Android compilation/packaging of the all-session affinity retry helper, lifecycle integration, and live-settings restoration behavior. It does not establish taskset runtime correctness or device performance.

### Procfs identity parser regression coverage
- Commit `23d94832e9083d27788c9739ffa542b44d80375b` extracts `ProcIdentity.parseStartTime(String)` from the procfs file reader. The parser still uses the final closing parenthesis to tolerate spaces and ')' in Linux comm values, and returns `-1` for malformed, truncated, nonnumeric, or negative start-time fields.
- Commit `a9b3ae18cfb3c091633a6c15bad2aa1ad764a452` adds `app/src/test/java/com/winlator/cmod/perf/ProcIdentityTest.java`, covering ordinary comm values, embedded spaces/closing parentheses, null/truncated input, and invalid start-time values.
- Commit `d195932bcf6cc032d314cc5075959dc70e7eb803` adds JUnit 4.13.2 as a test dependency. Commit `81563a5ee4b30026cdb07aa587bb22167e4f8a52` updates `.github/workflows/build-apk.yml` to run `:app:testStandardDebugUnitTest` before building the selected APK flavor/type.
- These unit tests have not yet been executed at the time of this handoff update. The next push-triggered run must show the new test step passing before the parser regression coverage is considered validated. Existing runtime gaps remain: taskset failure injection, detached-descendant restoration, PID reuse under load, and Dimensity 8400 device validation.


### Shortcut-specific A: drive mapping implementation
- Source baseline remains branch `winlator-mali-1.2-baseline`, head before this change `a757fc0ab3dd55f1a80c2148489e82b5b4662ce9`; repository default branch remains `bionic-mali-1.2`.
- `WineUtils.createDosdevicesSymlinks(container)` is called during container preparation in `XServerDisplayActivity`, before Wine starts. It rebuilds the standard drive links from the container configuration. The shortcut override is therefore applied immediately after that call.
- Added optional `driveAPath` shortcut metadata and an edit field in Shortcut Settings. A configured absolute Android filesystem directory is mapped to `<prefix>/.wine/dosdevices/a:` using `Os.symlink`; no game files are copied and no container drive configuration is modified. C:, D:, F:, Z:, and other drive letters are left as established by the existing container mapping pass.
- Empty shortcut field leaves the container's A: mapping intact. Invalid, relative, missing, unreadable, or non-directory paths are rejected. A non-symlink directory occupying the A: link path is not removed.
- Added a pure-Java path resolver with regression tests. CI build and test results for this batch are pending until the next push-triggered workflow completes.


### Superseding validation and launch-measurement update
- The shortcut A: implementation commit `0501562026114fb056923f86a869f148757de482` passed GitHub Actions run #224 (`46485721369`). The `Run CPU-affinity unit tests`, `Build APK(s)`, and `Upload Built APK Artifacts` steps all succeeded. Artifact `15410136537` was uploaded (407,398,718 bytes; SHA-256 `44cf6480876816026822b7cc15d854493c22c9b760c90d356d4284369e821dd0`).
- This supersedes the earlier statements above that the procfs tests had not yet run. Run #224 confirms both the existing ProcIdentity tests and the new ShortcutDriveMapping path-validation tests compile and pass, and that the APK packages successfully. It does not test symlink creation on-device or Android scoped-storage access.
- Added structured `WinlatorStartupPerf` events for the first application window mapped and first application-window content update, measured from XServerDisplayActivity creation. These are launch-stage milestones, not a claim that the game is fully playable or that FPS has been measured. Existing `WinlatorLaunchPerf` still reports emulator setup, dependency check, guest exec, and total launcher time.
- Restored CRLF line endings in the three pre-existing Java files touched by the A: change so their Git diffs remain reviewable. The next CI run validates the combined formatting correction and startup instrumentation.


### Repeatable launch-log capture harness
- Branch head before this batch: `bdf2cff09f1433b4a3bbd69f31e3a7bfe93409d1`.
- Added `tools/benchmark/capture_launch_metrics.sh` to capture only `WinlatorLaunchPerf` and `WinlatorStartupPerf` through ADB without clearing the device log buffer. It stops capture on Ctrl-C and converts the raw log to CSV.
- Added `tools/benchmark/parse_winlator_logcat.py`, which emits one CSV row per launch-complete or startup milestone event, preserving host timestamp, Android app PID, guest PID, container/shortcut labels, and timing fields. It deliberately does not infer game-ready time or FPS.
- Added parser unit tests and wired them into GitHub Actions alongside the Java unit tests.
- Added a repeatable comparison protocol in `tools/benchmark/README.md`: same device/game/prefix/graphics configuration, separate cold and warm launches, repeated trials, medians, and independent in-game frame-pacing measurements. No benchmark numbers are claimed until logs from actual device runs are supplied.
- Latest CI run before this batch: #226 (`46486888330`) completed successfully on `bdf2cff09f1433b4a3bbd69f31e3a7bfe93409d1`; unit tests, APK build, and artifact upload all passed.
