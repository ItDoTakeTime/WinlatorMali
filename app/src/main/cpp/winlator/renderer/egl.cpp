#include "egl.hpp"
#include "readback.hpp"

#include <chrono>
#include <cstring>
#include <limits>
#include <exception>
#include <unistd.h>
#include <poll.h>
#include <cerrno>

#define LOG_TAG "EGLRenderer"
#define printf(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)

static constexpr int64_t PENDING_BUFFER_TIMEOUT_NS = 150000000; // 150 ms

// Smallest window that counts as a game when fitting it to the screen (skips dialogs and tooltips).
static constexpr int MIN_GAME_WINDOW_WIDTH = 320;
static constexpr int MIN_GAME_WINDOW_HEIGHT = 200;
static constexpr int MIN_GAME_WINDOW_AREA_DIVISOR = 5; // at least 1/5 of the X screen

static bool hasGLExtension(const char *name, int contextVersion) {
    if (contextVersion >= 3) {
        GLint count = 0;
        glGetIntegerv(GL_NUM_EXTENSIONS, &count);
        for (GLint i = 0; i < count; ++i) {
            const char *extension = reinterpret_cast<const char *>(glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(i)));
            if (extension && std::strcmp(extension, name) == 0)
                return true;
        }
        return false;
    }

    const char *extensions = reinterpret_cast<const char *>(glGetString(GL_EXTENSIONS));
    if (!extensions)
        return false;

    const size_t length = std::strlen(name);
    const char *current = extensions;
    while ((current = std::strstr(current, name)) != nullptr) {
        const bool leftBoundary = current == extensions || current[-1] == ' ';
        const char right = current[length];
        if (leftBoundary && (right == '\0' || right == ' '))
            return true;
        current += length;
    }
    return false;
}

static bool hasEGLExtension(EGLDisplay display, const char *name) {
    if (display == EGL_NO_DISPLAY || name == nullptr || *name == 0) return false;
    const char *extensions = eglQueryString(display, EGL_EXTENSIONS);
    if (!extensions) return false;
    const size_t length = std::strlen(name);
    const char *current = extensions;
    while ((current = std::strstr(current, name)) != nullptr) {
        const bool leftBoundary = current == extensions || current[-1] == ' ';
        const char right = current[length];
        if (leftBoundary && (right == 0 || right == ' ')) return true;
        current += length;
    }
    return false;
}

static bool drawableSupportsCpuRead(Drawable *drawable) {
    if (!drawable || !drawable->ahb || !drawable->isDirectContent) return false;
    AHardwareBuffer_Desc desc{};
    AHardwareBuffer_describe(drawable->ahb, &desc);
    return (desc.usage & AHARDWAREBUFFER_USAGE_CPU_READ_MASK) != AHARDWAREBUFFER_USAGE_CPU_READ_NEVER;
}

static void unlockDrawableCpuRead(Drawable *drawable) {
    if (!drawable || !drawable->cpuLocked || !drawable->ahb) return;
    AHardwareBuffer_unlock(drawable->ahb, nullptr);
    drawable->cpuLocked = false;
    drawable->cpuData = nullptr;
    drawable->data = nullptr;
}

static bool lockDrawableForCpuRead(Drawable *drawable) {
    if (!drawable || !drawable->ahb || !drawable->isDirectContent) return false;
    if (drawable->cpuLocked && drawable->cpuData) {
        drawable->data = drawable->cpuData;
        return true;
    }
    AHardwareBuffer_Desc desc{};
    AHardwareBuffer_describe(drawable->ahb, &desc);
    uint64_t usage = desc.usage & AHARDWAREBUFFER_USAGE_CPU_READ_MASK;
    if (usage == AHARDWAREBUFFER_USAGE_CPU_READ_NEVER) return false;
    void *pixels = nullptr;
    if (AHardwareBuffer_lock(drawable->ahb, usage, -1, nullptr, &pixels) != 0 || !pixels) return false;
    drawable->cpuData = pixels;
    drawable->cpuLocked = true;
    drawable->data = pixels;
    return true;
}

void EGLRenderer::start() {
    std::lock_guard<std::mutex> lifecycleLock(threadLifecycleLock);
    auto lock = renderLock.lock();
    if (threadStarted || stopped)
        return;

    renderingThread = std::thread(&EGLRenderer::renderingThreadLoop, this);
    threadStarted = true;
}

bool EGLRenderer::queueEvent(std::function<void()> func) {
    auto lock = renderLock.lock();
    if (stopped)
        return false;
    eventQueue.push(std::move(func));
    renderLock.notify();
    return true;
}

void EGLRenderer::requestRenderer() {
    auto lock = renderLock.lock();
    sceneDirty = true;
    requestUpdate = true;
    renderLock.notify();
}

// Only the cursor moved: the scene is drawn again from the last processed picture (see drawFrame).
void EGLRenderer::requestCursorRender() {
    auto lock = renderLock.lock();
    requestUpdate = true;
    renderLock.notify();
}

void EGLRenderer::createSurface(ANativeWindow *window) {
    auto lock = renderLock.lock();
    if (stopped) {
        if (window != nullptr)
            ANativeWindow_release(window);
        return;
    }
    this->window = window;
    state = State::CREATE_SURFACE;
    renderLock.notify();
    renderLock.wait(lock, [&]{ return state == State::NONE; });
}

void EGLRenderer::destroySurface() {
    auto lock = renderLock.lock();
    if (stopped)
        return;
    this->window = nullptr;
    state = State::DESTROY_SURFACE;
    renderLock.notify();
    renderLock.wait(lock, [&]{ return state == State::NONE; });
}

void EGLRenderer::changeSurface(int width, int height) {
    auto lock = renderLock.lock();
    if (stopped)
        return;
    this->surfaceWidth = width;
    this->surfaceHeight = height;
    state = State::CHANGE_SURFACE;
    renderLock.notify();
    renderLock.wait(lock, [&]{ return state == State::NONE; });
}

void EGLRenderer::stop() {
    std::lock_guard<std::mutex> lifecycleLock(threadLifecycleLock);
    {
        auto lock = renderLock.lock();
        stopped = true;
        // Release any JNI caller waiting for a surface/pause state transition.
        state = State::NONE;
        renderLock.notify();
    }

    // nativeStop() is a teardown boundary: do not return while the render thread
    // can still touch the EGL display, native window, or renderer-owned GL objects.
    if (renderingThread.joinable() && renderingThread.get_id() != std::this_thread::get_id())
        renderingThread.join();
}

void EGLRenderer::pause() {
    auto lock = renderLock.lock();
    if (stopped)
        return;
    state = State::PAUSE;
    renderLock.notify();
    renderLock.wait(lock, [&]{ return state == State::NONE; });
}

void EGLRenderer::resume() {
    auto lock = renderLock.lock();
    if (stopped)
        return;
    state = State::RESUME;
    renderLock.notify();
    renderLock.wait(lock, [&]{ return state == State::NONE; });
}

void EGLRenderer::setPostProcessing(const std::string& config) {
    postFX.setConfig(config);
    requestRenderer();
}

void EGLRenderer::renderingThreadLoop() {
    bool createEGLSurface = false;
    bool surfaceChanged = false;
    bool hasSurface = false;
    bool paused = false;
    bool badSurface = false;
    bool badContext = false;

    this->env = cache->getEnv();

    while (true) {
        std::function<void()> func = nullptr;
        bool requestRender = false;
        bool sizeChanged = false;

        auto lock = renderLock.lock();
        renderLock.wait(lock, [&]{
            if (paused) {
                return stopped || state != State::NONE || !eventQueue.empty();
            } else {
                return stopped || state != State::NONE || !eventQueue.empty() || requestUpdate;
            }
        });

        State currState = state;
        state = State::NONE;

        if (stopped) {
            if (!eventQueue.empty()) {
                func = std::move(eventQueue.front());
                eventQueue.pop();
                lock.unlock();
                func();
                continue;
            }

            printf("Stopping renderingThread");
            lock.unlock();

            // Delete GL-owned resources while the renderer context is still current.
            if (context != EGL_NO_CONTEXT)
                destroyEGLContext();

            if (display != EGL_NO_DISPLAY) {
                eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
                destroyEGLSurface();
                eglTerminate(display);
                display = EGL_NO_DISPLAY;
                config = nullptr;
            }

            // A CREATE_SURFACE request can be cancelled by stop before the render thread
            // adopts its window into surfaceWindow. Release both references exactly once.
            ANativeWindow *retainedWindow = surfaceWindow;
            ANativeWindow *pendingWindow = window;
            if (retainedWindow != nullptr)
                ANativeWindow_release(retainedWindow);
            if (pendingWindow != nullptr && pendingWindow != retainedWindow)
                ANativeWindow_release(pendingWindow);
            surfaceWindow = nullptr;
            window = nullptr;

            cache->detachEnv();
            return;
        }

        if (!eventQueue.empty()) {
            func = eventQueue.front();
            eventQueue.pop();
            state = currState;
            lock.unlock();
            func();
            continue;
        }

        if (currState == State::PAUSE) {
            printf("Received state PAUSE");
            paused = true;
            renderLock.notify();
        }

        if (currState == State::RESUME) {
            printf("Received state RESUME");
            paused = false;
            requestUpdate = true;
            renderLock.notify();
        }

        if (badSurface || badContext) {
            printf("Invalidating current context and surface");
            eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        }

        if (badContext) {
            printf("Destroying invalid context");
            destroyEGLContext(true);
            // An EGLSurface may outlive its context, but it is not current after context loss.
            // Recreate both together so the next frame never uses a fresh, non-current context.
            destroyEGLSurface();
            requestUpdate = true;
            badContext = false;
        }

        if (badSurface) {
            printf("Destroying invalid surface");
            destroyEGLSurface();
            badSurface = false;
        }

        if (currState == State::CREATE_SURFACE) {
            printf("Received state CREATE_SURFACE");
            if (surfaceWindow != nullptr) {
                if (surface != EGL_NO_SURFACE) {
                    badSurface = true;
                    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
                    destroyEGLSurface();
                }
                ANativeWindow_release(surfaceWindow);
            }
            surfaceWindow = window;
            hasSurface = true;
            renderLock.notify();
        }

        if (currState == State::CHANGE_SURFACE) {
            printf("Received state CHANGE_SURFACE");
            viewTransformation.update(surfaceWidth, surfaceHeight, windowManager->getRootWindow()->width, windowManager->getRootWindow()->height);
            surfaceChanged = true;
            sizeChanged = true;
            requestUpdate = true;
            renderLock.notify();
        }

        if (currState == State::DESTROY_SURFACE) {
            printf("Received state DESTROY_SURFACE");
            hasSurface = false;
            surfaceChanged = false;
            if (surface != EGL_NO_SURFACE) {
                eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
                destroyEGLSurface();
            }
            if (surfaceWindow != nullptr) {
                ANativeWindow_release(surfaceWindow);
                surfaceWindow = nullptr;
            }
            badSurface = false;
            renderLock.notify();
        }

        if (requestUpdate && hasSurface && surfaceChanged && !badSurface && !badContext && !paused) {
            if (context == EGL_NO_CONTEXT)
                init();

            if (surface == EGL_NO_SURFACE)
                createEGLSurface = true;

            requestRender = requestUpdate;
            requestUpdate = false;
        }

        lock.unlock();

        if (createEGLSurface) {
            EGLint error = this->createEGLSurface(this->surfaceWindow);
            createEGLSurface = false;
            if (error == EGL_CONTEXT_LOST) {
                badContext = true;
                requestUpdate = true;
            }
        }

        if (context == EGL_NO_CONTEXT || surface == EGL_NO_SURFACE)
            continue;

        if (sizeChanged || requestRender) {
            if (sizeChanged)
                sceneDirty = true;
            EGLBoolean ret = drawFrame();
            if (ret == EGL_FALSE) {
                printf("Failed to draw frame");

                int error = eglGetError();
                if (error == EGL_BAD_SURFACE || error == EGL_BAD_NATIVE_WINDOW) {
                    badSurface = true;
                    requestUpdate = true;
                } else if (error == EGL_CONTEXT_LOST) {
                    badContext = true;
                    requestUpdate = true;
                }
            }
        }
    }
}

// Debug capture of the frames as shown, for checking frame generation on real games: `adb shell run-as com.winlator.mali
// touch files/fgcap/trigger` saves the next six frames presented (real ones and generated ones, with their phase) as raw
// RGBA files in files/fgcap. Nothing but a file check once a second otherwise.
void EGLRenderer::captureFrame(const char* kind, float phase) {
    static const char* dir = "/data/user/0/com.winlator.mali/files/fgcap";
    auto now = std::chrono::steady_clock::now();
    if (captureLeft == 0) {
        if (now - captureCheckedAt < std::chrono::seconds(1))
            return;
        captureCheckedAt = now;
        std::string trigger = std::string(dir) + "/trigger";
        if (access(trigger.c_str(), F_OK) != 0)
            return;
        unlink(trigger.c_str());
        captureLeft = 6;
        captureIndex = 0;
        captured.clear();
    }
    // Kept in memory while capturing and written after the last one: writing 10 MB per frame in between slowed the game
    // and changed what frame generation did.
    CapturedFrame frame;
    frame.pixels.resize((size_t)surfaceWidth * surfaceHeight * 4);
    glReadPixels(0, 0, surfaceWidth, surfaceHeight, GL_RGBA, GL_UNSIGNED_BYTE, frame.pixels.data());
    char name[128];
    snprintf(name, sizeof(name), "%d_%s_%.2f_%dx%d.raw", captureIndex++, kind, phase, surfaceWidth, surfaceHeight);
    frame.name = name;
    captured.push_back(std::move(frame));
    if (--captureLeft > 0)
        return;
    for (auto& f : captured) {
        std::string path = std::string(dir) + "/" + f.name;
        if (FILE* file = fopen(path.c_str(), "wb")) {
            fwrite(f.pixels.data(), 1, f.pixels.size(), file);
            fclose(file);
        }
    }
    captured.clear();
}

// A new frame of a window. Only the game's count as real frames for frame generation: a taskbar clock, a launcher or
// a second window presenting at the same time would make the game look faster than it is and the pacing uneven.
void EGLRenderer::markContentUpdate(int windowId, bool direct) {
    int64_t source = int64_t(windowId) * 2 + (direct ? 1 : 0);
    {
        std::lock_guard<std::mutex> lock(contentLock);
        contentCounts[source]++;
    }
    int64_t chosen = contentSource.load();
    if (chosen != 0 && chosen != source)
        return;
    double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    {
        std::lock_guard<std::mutex> lock(realLock);
        lastRealGap = lastRealTime > 0 ? now - lastRealTime : 0;
        if (lastRealTime > 0)
            realIntervals[realIntervalCount++ % 8] = lastRealGap;
        lastRealTime = now;
    }
    contentSerial++;
}

// Once a second: the game is the window (and path) that updated the most in that second.
void EGLRenderer::chooseContentWindow() {
    auto now = std::chrono::steady_clock::now();
    if (now - contentCountsSince < std::chrono::seconds(1))
        return;
    contentCountsSince = now;

    int64_t best = 0;
    int bestCount = 0, all = 0;
    {
        std::lock_guard<std::mutex> lock(contentLock);
        for (auto& [source, count] : contentCounts) {
            all += count;
            if (count > bestCount) {
                best = source;
                bestCount = count;
            }
        }
        contentCounts.clear();
    }
    if (best == 0 || best == contentSource.load())
        return;
    contentSource = best;
    __android_log_print(ANDROID_LOG_INFO, "FrameGen", "game frames from window %d (%s, %d/s; other updates %d/s)", int(best / 2),
                        best % 2 ? "direct" : "window content", bestCount, all - bestCount);
}

// The game's frame interval: the mean of the last eight without the longest and the shortest (0 until there are eight).
double EGLRenderer::realInterval() {
    std::lock_guard<std::mutex> lock(realLock);
    if (realIntervalCount < 8)
        return 0;
    double sum = 0, low = realIntervals[0], high = realIntervals[0];
    for (double v : realIntervals) {
        sum += v;
        low = std::min(low, v);
        high = std::max(high, v);
    }
    return (sum - low - high) / 6.0;
}

void EGLRenderer::prepareSurfaceView(bool scissor) {
    if (fullscreen) {
        glViewport(0, 0, surfaceWidth, surfaceHeight);
    }
    else {
        glViewport(viewTransformation.viewOffsetX, viewTransformation.viewOffsetY, viewTransformation.viewWidth, viewTransformation.viewHeight);
    }

    glClear(GL_COLOR_BUFFER_BIT);

    if (magnifierEnabled) {
        float pointerX = 0;
        float pointerY = 0;
        float magnifierZoom = !screenOffsetYRelativeToCursor ? this->magnifierZoom : 1.0f;

        if (magnifierZoom != 1.0f) {
            pointerX = std::clamp(cursorManager->pointer.posX * magnifierZoom - windowManager->getRootWindow()->width * 0.5f, 0.0f, windowManager->getRootWindow()->width * std::abs(1.0f - magnifierZoom));
        }

        if (screenOffsetYRelativeToCursor || magnifierZoom != 1.0f) {
            float scaleY = magnifierZoom != 1.0f ? std::abs(1.0f - magnifierZoom) : 0.5f;
            float offsetY = windowManager->getRootWindow()->height * (screenOffsetYRelativeToCursor ? 0.25f : 0.5f);
            pointerY = std::clamp(cursorManager->pointer.posY * magnifierZoom - offsetY, 0.0f, windowManager->getRootWindow()->height * scaleY);
        }

        XForm::makeTransform(tmpXForm2, -pointerX, -pointerY, magnifierZoom, magnifierZoom, 0.0f);
    } else {
        if (!fullscreen) {
            int pointerY = 0;
            if (screenOffsetYRelativeToCursor) {
                uint16_t halfScreenHeight = (uint16_t)(windowManager->getRootWindow()->height / 2);
                pointerY = std::clamp<int>(cursorManager->pointer.posY - halfScreenHeight / 2, 0, halfScreenHeight);
            }

            XForm::makeTransform(tmpXForm2, viewTransformation.sceneOffsetX, viewTransformation.sceneOffsetY - pointerY, viewTransformation.sceneScaleX, viewTransformation.sceneScaleY, 0.0f);
            if (scissor) {
                glEnable(GL_SCISSOR_TEST);
                glScissor(viewTransformation.viewOffsetX, viewTransformation.viewOffsetY, viewTransformation.viewWidth, viewTransformation.viewHeight);
            }
        } else {
            XForm::identity(tmpXForm2);
        }
    }
}

EGLBoolean EGLRenderer::drawFrame() {
    // Shader compilation can fail on a vendor compiler or under resource pressure.
    // Never issue uniform updates/draw calls without a valid compositor program.
    if (drawableShader == nullptr || !drawableShader->isValid())
        return EGL_TRUE;

    if (toggleFullscreen) {
        fullscreen = !fullscreen;
        toggleFullscreen = false;
    }

    auto rootWindow = windowManager->getRootWindow();
    float rootWidth = rootWindow->width;
    float rootHeight = rootWindow->height;

    // The scene is the whole X screen, or only the game window when it is fitted to the screen or frame generation
    // runs on a game in a window.
    int sceneX = 0, sceneY = 0, sceneWidth = rootWindow->width, sceneHeight = rootWindow->height;
    bool postFXActive = contextVersion >= 3 && postFX.isActive();
    bool frameGenOn = contextVersion >= 3 && postFX.frameGeneration();
    if (!frameGenOn)
        fgStatMultiplier = 0;
    else
        chooseContentWindow();

    // A redraw for a cursor move only (touch controls, touchpad): nothing in the scene changed.
    bool cursorOnly = !sceneDirty.exchange(false);
    if (cursorOnly && frameGenOn && fgRatio > 0) {
        // Frame generation is showing frames at its own even pace and draws the cursor on each: a frame in between
        // would only break that pace.
        double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        std::lock_guard<std::mutex> lock(realLock);
        if (now - lastRealTime < 0.1)
            return EGL_TRUE;
    }

    bool fit = contextVersion >= 3 && postFX.fitGameWindow() && findGameWindow(sceneX, sceneY, sceneWidth, sceneHeight);
    // Frame generation on a game in a window (not fitted): only the game window is processed, in its place, and the
    // rest of the X screen is drawn as it is around it. Interpolating the still desktop would only cost GPU time.
    bool windowed = !fit && frameGenOn && findGameWindow(sceneX, sceneY, sceneWidth, sceneHeight);
    bool wantPostProcess = postFXActive || fit || frameGenOn;
    // For a cursor move the processed picture of the last frame is presented again, without compositing the windows
    // and running the effects once more (a full-screen pass each, at the touch rate).
    bool reuseScene = cursorOnly && wantPostProcess && lastSceneValid && sceneX == lastSceneX && sceneY == lastSceneY &&
                      sceneWidth == postFX.sceneWidth() && sceneHeight == postFX.sceneHeight();
    bool postProcess = wantPostProcess && (reuseScene || postFX.beginScene(sceneWidth, sceneHeight));
    lastSceneValid = postProcess;
    lastSceneX = sceneX;
    lastSceneY = sceneY;
    fit = fit && postProcess;
    windowed = windowed && postProcess;

    // Fitted area keeps the game's aspect ratio and is centered on the X screen.
    float scale = fit ? std::min(rootWidth / sceneWidth, rootHeight / sceneHeight) : 1.0f;
    float dstWidth = fit || windowed ? sceneWidth * scale : rootWidth;
    float dstHeight = fit || windowed ? sceneHeight * scale : rootHeight;
    float dstX = windowed ? sceneX : (rootWidth - dstWidth) * 0.5f;
    float dstY = windowed ? sceneY : (rootHeight - dstHeight) * 0.5f;
    setFitMapping(fit, scale, dstX - sceneX * scale, dstY - sceneY * scale);

    if (postProcess) {
        if (!reuseScene) {
            XForm::set(tmpXForm2, -sceneX, -sceneY, 1, 1);
            drawableShader->use();
            glUniform2f(drawableShader->getUniformLoc("viewSize"), sceneWidth, sceneHeight);
            renderWindows();
            drawableShader->disable();

            postFX.applyEffects();
        }

        // The scene (or a generated picture of it) on the surface, with the cursor over it.
        auto presentScene = [&](GLuint generated) {
            prepareSurfaceView(true);
            if (windowed) {
                drawableShader->use();
                glUniform2f(drawableShader->getUniformLoc("viewSize"), rootWidth, rootHeight);
                renderWindows();
                drawableShader->disable();
            }
            XForm::set(tmpXForm1, dstX, dstY, dstWidth, dstHeight);
            XForm::multiply(tmpXForm1, tmpXForm1, tmpXForm2);
            if (generated)
                postFX.presentTexture(generated, tmpXForm1, rootWidth, rootHeight);
            else
                postFX.present(tmpXForm1, rootWidth, rootHeight);

            drawableShader->use();
            glUniform2f(drawableShader->getUniformLoc("viewSize"), rootWidth, rootHeight);

            // The cursor follows the fitted game window.
            if (fit) {
                XForm::set(tmpXForm1, dstX - sceneX * scale, dstY - sceneY * scale, scale, scale);
                XForm::multiply(tmpXForm2, tmpXForm1, tmpXForm2);
            }
        };

        uint32_t serial = contentSerial.load();
        if (frameGenOn && serial != frameGenSerial) {
            frameGenSerial = serial;
            double gap;
            {
                std::lock_guard<std::mutex> lock(realLock);
                gap = lastRealGap;
            }
            // Frames shown per real one: 2 without a target; with one, target / game rate, fractional (a game at 24 with a
            // target of 60 shows 2.5 per real frame, so 60 exactly), at most 4. Generated only between frames of a running
            // game: over 10 fps (a stall, a menu or a loading screen is not motion to interpolate).
            double interval = realInterval();
            int target = postFX.frameGenerationTarget();
            double ratio = 0;
            if (interval > 0 && interval <= 0.100) {
                if (target > 0) {
                    ratio = std::min(target * interval, 4.0);
                    // On from 1.2x, off under 1.1x: a game wandering around the target does not switch it on and off.
                    if (ratio < (fgRatio > 0 ? 1.1 : 1.2))
                        ratio = 0;
                } else if (interval >= 0.020) {
                    ratio = 2;
                }
            }
            if (ratio == 0) {
                frameGen.reset();
                fgPhase = 0;
            }
            fgRatio = ratio;
            fgStatMultiplier = float(ratio);
            fgStatRealFps = interval > 0 ? float(1.0 / interval) : 0.0f;
            // A hitch (a shader compile, a streaming stall): this frame came far later than the game's pace. In-betweens across
            // it would be one smeared jump, then a wait anyway, so the real frame is shown as it is. It still becomes the start
            // of the next pair, so generation goes on with the next frame. Only a clear outlier counts: both well over the pace
            // (x1.75, a limiter wandering 29-31 or a game slowing down gradually never gets there) and by more than 15 ms (at
            // high frame rates a few ms of jitter is a big ratio but nothing to see). A lasting drop in frame rate enters the
            // pace within a few frames and stops counting as one; the multiplier and the engine's history are left as they are.
            bool hitch = interval > 0 && gap > interval * 1.75 && gap > interval + 0.015;
            frameGen.setQuality(postFX.frameGenerationQuality());
            if (frameGen.pushReal(display, postFX.sceneTexture(), postFX.sceneWidth(), postFX.sceneHeight()) && ratio > 0 && !hitch) {
                // Frames go out at an even rate, ratio of them per real frame. Each shows the point between the previous real
                // frame (phase 0) and this one (1) that its time stands for, carried on from one real frame to the next, so a
                // fractional ratio is as even as a whole one. A frame falling on this real frame (within 5 %) is the real frame
                // itself: at 2x every second one.
                using clock = std::chrono::steady_clock;
                const double r = 1.0 / ratio;
                const double snap = 0.05;
                const auto step = std::chrono::duration_cast<clock::duration>(std::chrono::duration<double>(interval * r));
                const auto margin = std::chrono::microseconds(1000);  // the present itself
                // Each frame carries the time it is meant for (EGL_ANDROID_presentation_time): the compositor shows it at the
                // first refresh at or after it, so the steps stay even whatever the scheduler does to the sleeps.
                static auto presentationTime = (PFNEGLPRESENTATIONTIMEANDROIDPROC)eglGetProcAddress("eglPresentationTimeANDROID");
                auto presentAt = [&](clock::time_point when) {
                    if (presentationTime)
                        presentationTime(display, surface, (EGLnsecsANDROID)std::chrono::duration_cast<std::chrono::nanoseconds>(when.time_since_epoch()).count());
                };
                // The next frame's time, ready at the earliest once its GPU work is done. Behind (a late real frame) or far
                // ahead (the game sped up), the cadence starts again from now.
                auto schedule = [&](float gpuMs) {
                    auto ready = clock::now() + std::chrono::microseconds(int64_t((gpuMs + 2.0f) * 1000.0f));
                    if (fgNextPresent < ready || fgNextPresent > ready + step * 2)
                        fgNextPresent = ready;
                    std::this_thread::sleep_until(fgNextPresent - (ready - clock::now()) - margin);
                };

                double p = fgPhase > 0 ? fgPhase : r;
                float gpuMs = 0;
                int generated = 0;
                bool failed = false, overtaken = false;
                for (; p < 1.0 - snap; p += r) {
                    // A whole real frame behind (two newer ones arrived): the rest of this pair is dropped and the next pair
                    // starts, rather than falling further behind the game. One newer frame is normal: the last frames of a
                    // pair are shown a little after the next real frame arrives (the one frame of latency).
                    if (generated > 0 && contentSerial.load() - frameGenSerial >= 2) {
                        overtaken = true;
                        break;
                    }
                    if (!frameGen.generate(float(p))) {
                        failed = true;
                        break;
                    }
                    gpuMs += frameGen.generateMs();
                    generated++;
                    schedule(frameGen.generateMs());
                    presentScene(frameGen.generatedTexture());
                    if (cursorVisible)
                        renderCursor();
                    drawableShader->disable();
                    glDisable(GL_SCISSOR_TEST);
                    captureFrame("gen", float(p));
                    presentAt(fgNextPresent);
                    if (eglSwapBuffers(display, surface) != EGL_TRUE)
                        return EGL_FALSE;
                    fgNextPresent += step;
                    fgShownFrames++;
                }
                if (generated > 0)
                    fgStatGenerateMs = gpuMs / float(generated);

                if (overtaken) {
                    fgPhase = r;
                    return EGL_TRUE;
                }
                if (failed || p <= 1.0 + snap) {
                    // This real frame's turn.
                    schedule(0);
                    realPresentAt = fgNextPresent;
                    fgNextPresent += step;
                    fgPhase = failed ? r : p + r - 1.0;
                } else {
                    // Its time fell between two generated frames: it is not shown, the cadence goes on with the next pair.
                    fgPhase = p - 1.0;
                    return EGL_TRUE;
                }
            }
        }
        presentScene(0);
        fgShownFrames++;
    }
    else {
        prepareSurfaceView(true);
        drawableShader->use();
        glUniform2f(drawableShader->getUniformLoc("viewSize"), rootWidth, rootHeight);
        renderWindows();
    }

    if (cursorVisible)
        renderCursor();

    drawableShader->disable();

    glDisable(GL_SCISSOR_TEST);

    if (realPresentAt.time_since_epoch().count() != 0) {
        static auto presentationTime = (PFNEGLPRESENTATIONTIMEANDROIDPROC)eglGetProcAddress("eglPresentationTimeANDROID");
        if (presentationTime)
            presentationTime(display, surface, (EGLnsecsANDROID)std::chrono::duration_cast<std::chrono::nanoseconds>(realPresentAt.time_since_epoch()).count());
        realPresentAt = {};
    }
    captureFrame("real", 1.0f);
    return eglSwapBuffers(display, surface);
}

void EGLRenderer::renderWindows() {
    for (const auto& renderableWindow : renderableWindows) {
        if (renderableWindow == nullptr)
            continue;

        auto window = renderableWindow->window;
        if (!window)
            continue;

        if (!window->hasContent && !window->hasExternalContents())
            continue;

        if (window->isHidden())
            continue;

        if (window->hasExternalContents())
            renderDrawable(window->externalContent, renderableWindow->rootX, renderableWindow->rootY, true);
        else
            renderDrawable(window->drawable.get(), renderableWindow->rootX, renderableWindow->rootY, true);
    }
}

void EGLRenderer::renderCursor() {
    Cursor *cursor = nullptr;
    jobject pointWindowObj = env->CallObjectMethod(xServer->inputDeviceManager, cache->getPointWindow);
    if (pointWindowObj != nullptr) {
        jint id = env->GetIntField(pointWindowObj, cache->windowID);
        env->DeleteLocalRef(pointWindowObj);
        auto pointWindow = windowManager->getWindow(id);
        cursor = (pointWindow != nullptr) ? pointWindow->cursor : nullptr;
    }

    int x = std::clamp(cursorManager->pointer.posX, 0, windowManager->getRootWindow()->width - 1);
    int y = std::clamp(cursorManager->pointer.posY, 0, windowManager->getRootWindow()->height - 1);

    if (cursor != nullptr) {
        if (cursor->visible)
            renderDrawable(cursor->image.get(), x - cursor->hotspotX, y - cursor->hotspotY, false);
    }
    else if (cursorManager->getRootCursor() != nullptr) {
        renderDrawable(cursorManager->getRootCursor()->image.get(), x, y, false);
    }
}

void EGLRenderer::renderDrawable(Drawable *drawable, int x, int y, bool isWindow) {
    if (drawable == nullptr) return;

    if (drawable->pendingAhb != nullptr) {
        int64_t now = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        if (now - drawable->pendingSince > PENDING_BUFFER_TIMEOUT_NS) applyPendingBuffer(drawable);
    }

    if (drawable->ahb != nullptr) waitReadbackFence(drawable->ahb);

    if (drawable->glTexture == nullptr) {
        if (drawable->ahb != nullptr && !drawable->directImportFailed) {
            if (nativeBufferImportSupported)
                drawable->glTexture = allocateTextureDirect(drawable->ahb);
            if (drawable->glTexture == nullptr) drawable->directImportFailed = true;
        }
        if (drawable->glTexture == nullptr && drawable->ahb != nullptr && !drawable->cpuReadbackFailed) {
            if (drawableSupportsCpuRead(drawable)) {
                drawable->glTexture = allocateTexture(drawable->width, drawable->height);
                if (drawable->glTexture != nullptr) drawable->glTexture->isDirty = true;
            }
            else {
                drawable->cpuReadbackFailed = true;
                printf("AHardwareBuffer has no CPU-read usage; direct EGLImage import also failed");
            }
        }
        else if (drawable->glTexture == nullptr && drawable->ahb == nullptr && drawable->data != nullptr) {
            drawable->glTexture = allocateTexture(drawable->width, drawable->height);
            if (drawable->glTexture != nullptr) drawable->glTexture->isDirty = true;
        }
        if (drawable->glTexture == nullptr) return;
    }
    else if (drawable->glTexture->sizeChanged) {
        bool resized = false;
        if (drawable->ahb != nullptr) {
            if (nativeBufferImportSupported && !drawable->directImportFailed)
                resized = reallocateTextureDirect(drawable->glTexture.get(), drawable->ahb);
            if (!resized) {
                drawable->directImportFailed = true;
                if (!drawableSupportsCpuRead(drawable)) {
                    drawable->cpuReadbackFailed = true;
                    printf("Resized AHardwareBuffer has no CPU-read usage for upload fallback");
                    return;
                }
                destroyTexture(drawable->glTexture.get());
                drawable->glTexture = allocateTexture(drawable->width, drawable->height);
                if (drawable->glTexture == nullptr) return;
                drawable->glTexture->isDirty = true;
                resized = true;
            }
        }
        else {
            resized = reallocateTexture(drawable->glTexture.get(), drawable->width, drawable->height);
            if (resized) drawable->glTexture->isDirty = true;
        }
        if (!resized) return;
        drawable->glTexture->sizeChanged = false;
    }

    if (drawable->glTexture == nullptr || drawable->glTexture->id == 0) return;
    if (drawable->glTexture->isDirty) {
        const bool cpuFallback = drawable->ahb != nullptr && drawable->glTexture->eglImage == EGL_NO_IMAGE_KHR;
        if (cpuFallback && (drawable->cpuReadbackFailed || !lockDrawableForCpuRead(drawable))) {
            drawable->cpuReadbackFailed = true;
            printf("Unable to lock AHardwareBuffer for CPU texture upload");
            return;
        }
        const bool uploaded = updateTextureDrawable(drawable->glTexture.get(), drawable->width, drawable->height, drawable->stride, drawable->data);
        if (cpuFallback) unlockDrawableCpuRead(drawable);
        if (!uploaded) return;
        drawable->glTexture->isDirty = false;
    }

    XForm::set(tmpXForm1, x, y, drawable->width, drawable->height);
    XForm::multiply(tmpXForm1, tmpXForm1, tmpXForm2);
    renderDrawable(drawable->glTexture.get(), 6, tmpXForm1, isWindow, drawable->swapRB);
}

// Makes this GPU queue wait (without blocking the CPU) for a pending GLX/Gladio copy into the buffer.
void EGLRenderer::waitReadbackFence(AHardwareBuffer *ahb) {
    int fd = takeReadbackFence(ahb);
    if (fd < 0) return;

    if (!nativeFenceWaitSupported) {
        pollfd descriptor{};
        descriptor.fd = fd;
        descriptor.events = POLLIN;
        int result;
        do {
            result = poll(&descriptor, 1, -1);
        } while (result < 0 && errno == EINTR);
        if (result < 0)
            printf("Failed waiting for sync-file fence (errno %d)", errno);
        close(fd);
        return;
    }

    const EGLint attribs[] = {EGL_SYNC_NATIVE_FENCE_FD_ANDROID, fd, EGL_NONE};
    EGLSyncKHR sync = eglCreateSyncKHR(display, EGL_SYNC_NATIVE_FENCE_ANDROID, attribs);
    if (sync == EGL_NO_SYNC_KHR) {
        EGLint error = eglGetError();
        printf("eglCreateSyncKHR failed (EGL error 0x%x); waiting on sync-file directly", error);
        pollfd descriptor{};
        descriptor.fd = fd;
        descriptor.events = POLLIN;
        int result;
        do {
            result = poll(&descriptor, 1, -1);
        } while (result < 0 && errno == EINTR);
        if (result < 0) printf("Failed waiting for sync-file fence (errno %d)", errno);
        close(fd);
        return;
    }

    eglWaitSyncKHR(display, sync, 0);
    eglDestroySyncKHR(display, sync);
}

void EGLRenderer::updateScene() {
    renderableWindows.clear();
    collectRenderableWindows(windowManager->getRootWindow(), windowManager->getRootWindow()->x, windowManager->getRootWindow()->y);
}

void EGLRenderer::collectRenderableWindows(Window *window, int x, int y) {
    if (!window->mapped || !window->inputOutput)
        return;

    if (window != windowManager->getRootWindow()) {
        bool viewable = env->CallBooleanMethod(window->attributes, cache->windowAttributesIsEnabled);
        bool renderable = window->width > 1 && window->height > 1;

        if (viewable && renderable) {
            auto renderableWindow = std::make_unique<struct RenderableWindow>();
            renderableWindow->rootX = x;
            renderableWindow->rootY = y;
            renderableWindow->window = window;
            renderableWindows.push_back(std::move(renderableWindow));
        }
    }

    for (const auto& child : window->children) {
        collectRenderableWindows(child, child->x + x, child->y + y);
    }
}

// Largest drawn window that is smaller than the X screen, e.g. an 800x600 game on a 1280x720 screen.
// Screen-sized windows (the Wine desktop, fullscreen games) and small dialogs are ignored.
bool EGLRenderer::findGameWindow(int& x, int& y, int& width, int& height) {
    auto rootWindow = windowManager->getRootWindow();
    int rootWidth = rootWindow->width;
    int rootHeight = rootWindow->height;
    int bestArea = 0;

    for (const auto& renderableWindow : renderableWindows) {
        if (renderableWindow == nullptr || renderableWindow->window == nullptr)
            continue;

        auto window = renderableWindow->window;
        if ((!window->hasContent && !window->hasExternalContents()) || window->isHidden())
            continue;

        int x0 = std::max(renderableWindow->rootX, 0);
        int y0 = std::max(renderableWindow->rootY, 0);
        int x1 = std::min(renderableWindow->rootX + window->width, rootWidth);
        int y1 = std::min(renderableWindow->rootY + window->height, rootHeight);
        int w = x1 - x0;
        int h = y1 - y0;

        if (w >= rootWidth && h >= rootHeight)
            continue;

        if (w < MIN_GAME_WINDOW_WIDTH || h < MIN_GAME_WINDOW_HEIGHT || w * h * MIN_GAME_WINDOW_AREA_DIVISOR < rootWidth * rootHeight)
            continue;

        if (w * h > bestArea) {
            bestArea = w * h;
            x = x0;
            y = y0;
            width = w;
            height = h;
        }
    }

    return bestArea > 0;
}

void EGLRenderer::setFitMapping(bool active, float scale, float offsetX, float offsetY) {
    std::lock_guard<std::mutex> lock(fitLock);
    fitActive = active;
    fitScale = scale;
    fitOffsetX = offsetX;
    fitOffsetY = offsetY;
}

bool EGLRenderer::getFitMapping(float *scale, float *offsetX, float *offsetY) {
    std::lock_guard<std::mutex> lock(fitLock);
    *scale = fitScale;
    *offsetX = fitOffsetX;
    *offsetY = fitOffsetY;
    return fitActive;
}

void EGLRenderer::updateWindowPosition(Window* window) {
    for (auto& renderableWindow : renderableWindows) {
        if (renderableWindow->window == window) {
            renderableWindow->rootX = window->getRootX();
            renderableWindow->rootY = window->getRootY();
            break;
        }
    }
}

void EGLRenderer::init() {
    EGLBoolean result;

    if (context != EGL_NO_CONTEXT)
        return;

    if (display == EGL_NO_DISPLAY) {
        display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (display == EGL_NO_DISPLAY) {
            printf("Failed to get default display (EGL error 0x%x)", eglGetError());
            return;
        }

        EGLint major = 0, minor = 0;
        result = eglInitialize(display, &major, &minor);
        if (result != EGL_TRUE) {
            EGLint error = eglGetError();
            printf("Failed to initialize EGL (error 0x%x)", error);
            eglTerminate(display);
            display = EGL_NO_DISPLAY;
            return;
        }

        printf("Initialized egl major %d minor %d", major, minor);
    }

    result = eglBindAPI(EGL_OPENGL_ES_API);
    if (result != EGL_TRUE) {
        EGLint error = eglGetError();
        printf("Failed to bind OpenGL ES API (error 0x%x)", error);
        eglTerminate(display);
        display = EGL_NO_DISPLAY;
        return;
    }

    config = nullptr;
    contextVersion = 0;
    int num_configs = 0;

    for (int version = 3; version >= 2 && context == EGL_NO_CONTEXT; version--) {
        const EGLint attrib_list[] = {
            EGL_RENDERABLE_TYPE, version == 3 ? EGL_OPENGL_ES3_BIT_KHR : EGL_OPENGL_ES2_BIT,
            EGL_RED_SIZE, 8,
            EGL_BLUE_SIZE, 8,
            EGL_GREEN_SIZE, 8,
            EGL_ALPHA_SIZE, 8,
            EGL_DEPTH_SIZE, 0,
            EGL_STENCIL_SIZE, 0,
            EGL_NONE
        };

        num_configs = 0;
        config = nullptr;
        result = eglChooseConfig(display, attrib_list, &config, 1, &num_configs);
        if (result != EGL_TRUE || num_configs < 1 || config == nullptr)
            continue;

        const EGLint ctx_attrib_list[] = {
            EGL_CONTEXT_CLIENT_VERSION, version,
            EGL_NONE
        };

        context = eglCreateContext(display, config, EGL_NO_CONTEXT, ctx_attrib_list);
        if (context != EGL_NO_CONTEXT)
            contextVersion = version;
        else
            printf("Failed to create GLES %d context (EGL error 0x%x)", version, eglGetError());
    }

    if (context == EGL_NO_CONTEXT) {
        printf("Failed to create EGL context");
        eglTerminate(display);
        display = EGL_NO_DISPLAY;
        config = nullptr;
        contextVersion = 0;
        return;
    }

    printf("Created GLES %d context", contextVersion);

    // Do not assume EGL_KHR_surfaceless_context on the Android vendor driver.
    // GL objects are initialized after a real window surface has been made current.
}

EGLint EGLRenderer::createEGLSurface(ANativeWindow *window) {
    if (window == nullptr || context == EGL_NO_CONTEXT)
        return EGL_BAD_PARAMETER;

    surface = eglCreateWindowSurface(display, config, window, nullptr);
    if (surface == EGL_NO_SURFACE) {
        EGLint error = eglGetError();
        printf("Failed to create window surface (EGL error 0x%x)", error);
        return error;
    }

    if (eglMakeCurrent(display, surface, surface, context) != EGL_TRUE) {
        EGLint error = eglGetError();
        printf("Failed to make context current (EGL error 0x%x)", error);
        eglDestroySurface(display, surface);
        surface = EGL_NO_SURFACE;
        return error;
    }

    const bool hasNativeClientBuffer = hasEGLExtension(display, "EGL_ANDROID_get_native_client_buffer");
    const bool hasNativeBufferTarget = hasEGLExtension(display, "EGL_ANDROID_image_native_buffer");
    const bool hasEGLImageBase = hasEGLExtension(display, "EGL_KHR_image_base");
    const bool hasGLImageTarget = hasGLExtension("GL_OES_EGL_image", contextVersion);
    const bool hasNativeFence = hasEGLExtension(display, "EGL_ANDROID_native_fence_sync");
    const bool hasWaitSync = hasEGLExtension(display, "EGL_KHR_wait_sync");
    nativeFenceWaitSupported = hasNativeFence && hasWaitSync;
    nativeBufferImportSupported = hasNativeClientBuffer && hasNativeBufferTarget && hasEGLImageBase && hasGLImageTarget;
    printf("AHardwareBuffer EGLImage import: %s (client-buffer=%d, native-buffer-target=%d, image-base=%d, GL_OES_EGL_image=%d)",
           nativeBufferImportSupported ? "available" : "unavailable; CPU upload fallback enabled",
           hasNativeClientBuffer, hasNativeBufferTarget, hasEGLImageBase, hasGLImageTarget);
    printf("Native fence EGL wait: %s", nativeFenceWaitSupported ? "available" : "unavailable; sync-file poll fallback enabled");

    bgraTextureFormatSupported = hasGLExtension("GL_EXT_texture_format_BGRA8888", contextVersion);
    printf("GL_EXT_texture_format_BGRA8888: %s", bgraTextureFormatSupported ? "available" : "unavailable; using RGBA upload fallback");

    if (drawableShader == nullptr)
        drawableShader = new DrawableShader();

    glFrontFace(GL_CCW);
    glDisable(GL_CULL_FACE);

    glDisable(GL_DEPTH_TEST);
    glDepthMask(false);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    return EGL_SUCCESS;
}

void EGLRenderer::renderDrawable(GLTexture *texture, int length, float xform[], bool isFromWindow, bool swapColors) {
    if (drawableShader == nullptr || !drawableShader->isValid() || texture == nullptr || texture->id == 0)
        return;

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture->id);
    glUniform1i(drawableShader->getUniformLoc("texture"), 0);
    glUniform1fv(drawableShader->getUniformLoc("xform"), length, xform);
    glUniform1i(drawableShader->getUniformLoc("is_cursor"), isFromWindow ? 0 : 1);
    glUniform1i(drawableShader->getUniformLoc("swap_colors"), swapColors ? 1 : 0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    // Keep the sampled texture bound: the next drawable explicitly binds its own texture,
    // and GLTexture uploads/allocation also bind explicitly. Avoid an extra state change per drawable.
}

std::unique_ptr<GLTexture> EGLRenderer::allocateTextureDirect(AHardwareBuffer* hardwareBuffer) {
    if (!nativeBufferImportSupported || !hardwareBuffer || display == EGL_NO_DISPLAY)
        return nullptr;

    std::unique_ptr<GLTexture> texture = std::make_unique<GLTexture>();

    const EGLint attribList[] = {EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE};

    EGLClientBuffer clientBuffer = eglGetNativeClientBufferANDROID(hardwareBuffer);
    if (!clientBuffer)
        return nullptr;

    texture->eglImage = eglCreateImageKHR(display, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_ANDROID, clientBuffer, attribList);
    if (!texture->eglImage)
        return nullptr;

    // Discard errors from unrelated earlier renderer work so this allocation reports its own failures.
    while (glGetError() != GL_NO_ERROR) {}
    glGenTextures(1, (GLuint *)&texture->id);
    if (texture->id == 0 || glGetError() != GL_NO_ERROR) {
        eglDestroyImageKHR(display, texture->eglImage);
        texture->eglImage = EGL_NO_IMAGE_KHR;
        return nullptr;
    }

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture->id);
    GLenum error = glGetError();
    if (error != GL_NO_ERROR) {
        glDeleteTextures(1, (GLuint *)&texture->id);
        texture->id = 0;
        eglDestroyImageKHR(display, texture->eglImage);
        texture->eglImage = EGL_NO_IMAGE_KHR;
        return nullptr;
    }

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);

    glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, texture->eglImage);
    error = glGetError();
    glBindTexture(GL_TEXTURE_2D, 0);
    if (error != GL_NO_ERROR) {
        glDeleteTextures(1, (GLuint *)&texture->id);
        texture->id = 0;
        eglDestroyImageKHR(display, texture->eglImage);
        texture->eglImage = EGL_NO_IMAGE_KHR;
        return nullptr;
    }

    return texture;
}

std::unique_ptr<GLTexture> EGLRenderer::allocateTexture(int width, int height) {
    if (width <= 0 || height <= 0)
        return nullptr;

    GLint maxTextureSize = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
    if (maxTextureSize <= 0 || width > maxTextureSize || height > maxTextureSize) {
        printf("Drawable texture %dx%d exceeds GLES texture limit %d", width, height, maxTextureSize);
        return nullptr;
    }

    std::unique_ptr<GLTexture> texture = std::make_unique<GLTexture>();

    while (glGetError() != GL_NO_ERROR) {}
    glGenTextures(1, (GLuint *)&texture->id);
    GLenum error = glGetError();
    if (error != GL_NO_ERROR || texture->id == 0) {
        printf("Failed to allocate drawable texture name (GL error 0x%x)", error);
        return nullptr;
    }

    glActiveTexture(GL_TEXTURE0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glBindTexture(GL_TEXTURE_2D, texture->id);
    error = glGetError();
    if (error != GL_NO_ERROR) {
        printf("Failed to bind drawable texture (GL error 0x%x)", error);
        glDeleteTextures(1, (GLuint *)&texture->id);
        texture->id = 0;
        return nullptr;
    }

    const GLenum textureFormat = bgraTextureFormatSupported ? GL_BGRA_EXT : GL_RGBA;
    glTexImage2D(GL_TEXTURE_2D, 0, textureFormat, width, height, 0, textureFormat, GL_UNSIGNED_BYTE, nullptr);
    error = glGetError();
    if (error == GL_NO_ERROR) {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        error = glGetError();
    }

    glBindTexture(GL_TEXTURE_2D, 0);
    if (error != GL_NO_ERROR) {
        printf("Failed to initialize drawable texture %dx%d (GL error 0x%x)", width, height, error);
        glDeleteTextures(1, (GLuint *)&texture->id);
        texture->id = 0;
        return nullptr;
    }

    return texture;
}

bool EGLRenderer::reallocateTexture(GLTexture *texture, int width, int height) {
    if (texture == nullptr || texture->id == 0 || width <= 0 || height <= 0)
        return false;

    GLint maxTextureSize = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
    if (maxTextureSize <= 0 || width > maxTextureSize || height > maxTextureSize)
        return false;

    while (glGetError() != GL_NO_ERROR) {}
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture->id);
    const GLenum textureFormat = bgraTextureFormatSupported ? GL_BGRA_EXT : GL_RGBA;
    glTexImage2D(GL_TEXTURE_2D, 0, textureFormat, width, height, 0, textureFormat, GL_UNSIGNED_BYTE, nullptr);
    GLenum error = glGetError();
    glBindTexture(GL_TEXTURE_2D, 0);
    if (error != GL_NO_ERROR) {
        printf("Failed to reallocate drawable texture %dx%d (GL error 0x%x)", width, height, error);
        return false;
    }
    return true;
}

bool EGLRenderer::reallocateTextureDirect(GLTexture *texture, AHardwareBuffer* hardwareBuffer) {
    if (!nativeBufferImportSupported || texture == nullptr || texture->id == 0 || !hardwareBuffer || display == EGL_NO_DISPLAY)
        return false;

    const EGLint attribList[] = {EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE};

    EGLClientBuffer clientBuffer = eglGetNativeClientBufferANDROID(hardwareBuffer);
    if (!clientBuffer)
        return false;

    EGLImageKHR replacementImage = eglCreateImageKHR(display, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_ANDROID, clientBuffer, attribList);
    if (replacementImage == EGL_NO_IMAGE_KHR)
        return false;

    // Preserve the existing attachment until the replacement image can be attached successfully.
    while (glGetError() != GL_NO_ERROR) {}
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture->id);
    glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, replacementImage);
    GLenum error = glGetError();
    glBindTexture(GL_TEXTURE_2D, 0);
    if (error != GL_NO_ERROR) {
        eglDestroyImageKHR(display, replacementImage);
        return false;
    }

    EGLImageKHR previousImage = texture->eglImage;
    texture->eglImage = replacementImage;
    if (previousImage != EGL_NO_IMAGE_KHR)
        eglDestroyImageKHR(display, previousImage);
    return true;
}

void EGLRenderer::destroyTexture(GLTexture* texture) {
    if (!texture)
        return;

    if (texture->id != 0)
        glDeleteTextures(1, (GLuint *)&texture->id);

    if (texture->eglImage)
        eglDestroyImageKHR(display, texture->eglImage);

    texture->id = 0;
    texture->eglImage = nullptr;
}

bool EGLRenderer::updateTextureDrawable(GLTexture *texture, int width, int height, int stride, void *data) {
    if (texture == nullptr || texture->id == 0 || data == nullptr || width <= 0 || height <= 0 || stride < width)
        return false;

    const size_t rowBytes = static_cast<size_t>(width) * 4;
    const size_t sourceStrideBytes = static_cast<size_t>(stride) * 4;
    if (static_cast<size_t>(height) > std::numeric_limits<size_t>::max() / rowBytes ||
        static_cast<size_t>(height) > std::numeric_limits<size_t>::max() / sourceStrideBytes)
        return false;

    const uint8_t *source = static_cast<const uint8_t *>(data);
    const uint8_t *uploadData = source;

    // Reuse one render-thread-owned staging allocation. On the Mali fallback path this
    // avoids a heap allocation for every dirty drawable update.
    if (stride != width || !bgraTextureFormatSupported) {
        try {
            textureUploadScratch.resize(rowBytes * static_cast<size_t>(height));
        } catch (const std::exception& error) {
            printf("Unable to allocate %zu-byte drawable upload staging buffer: %s",
                   rowBytes * static_cast<size_t>(height), error.what());
            return false;
        }

        for (int y = 0; y < height; ++y) {
            const uint8_t *sourceRow = source + static_cast<size_t>(y) * sourceStrideBytes;
            uint8_t *destinationRow = textureUploadScratch.data() + static_cast<size_t>(y) * rowBytes;
            if (bgraTextureFormatSupported) {
                std::memcpy(destinationRow, sourceRow, rowBytes);
            } else {
                for (int x = 0; x < width; ++x) {
                    const size_t pixel = static_cast<size_t>(x) * 4;
                    destinationRow[pixel] = sourceRow[pixel + 2];
                    destinationRow[pixel + 1] = sourceRow[pixel + 1];
                    destinationRow[pixel + 2] = sourceRow[pixel];
                    destinationRow[pixel + 3] = sourceRow[pixel + 3];
                }
            }
        }
        uploadData = textureUploadScratch.data();
    }

    // Isolate this upload's result from errors left by earlier GL operations.
    while (glGetError() != GL_NO_ERROR) {}
    glBindTexture(GL_TEXTURE_2D, texture->id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    const GLenum format = bgraTextureFormatSupported ? GL_BGRA_EXT : GL_RGBA;
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, format, GL_UNSIGNED_BYTE, uploadData);
    GLenum error = glGetError();
    if (error != GL_NO_ERROR) {
        printf("Drawable texture upload failed %dx%d (GL error 0x%x)", width, height, error);
        return false;
    }
    // Keep this texture bound: subsequent rendering/allocation paths explicitly bind their own texture.
    return true;
}
void EGLRenderer::destroyEGLSurface() {
    if (surface != EGL_NO_SURFACE)
        eglDestroySurface(display, surface);
    surface = EGL_NO_SURFACE;
}

void EGLRenderer::invalidateDrawableTexture(Drawable *drawable) {
    if (drawable == nullptr)
        return;
    drawable->directImportFailed = false;
    drawable->cpuReadbackFailed = false;

    if (drawable->glTexture == nullptr)
        return;

    EGLImageKHR image = drawable->glTexture->eglImage;
    if (display != EGL_NO_DISPLAY && image != EGL_NO_IMAGE_KHR)
        eglDestroyImageKHR(display, image);

    // The GL context is about to be destroyed (or has been lost), so its texture
    // names are reclaimed with the context. EGLImage objects are display-owned and
    // must be explicitly released independently of the GL texture namespace.
    drawable->glTexture.reset();
}

void EGLRenderer::destroyEGLContext(bool contextLost) {
    postFX.destroy(contextLost);
    frameGen.destroy(contextLost);

    if (contextLost && drawableShader)
        drawableShader->abandon();
    delete drawableShader;
    drawableShader = nullptr;

    {
        auto lock = windowManager->windowLock.lock();
        for (auto& [id, window] : windowManager->getWindowTree()) {
            if (window->drawable)
                invalidateDrawableTexture(window->drawable.get());
            for (auto& [contentId, content] : window->directContents)
                invalidateDrawableTexture(content.get());
        }
    }

    cursorManager->forEachDrawable([this](Drawable *drawable) {
        invalidateDrawableTexture(drawable);
    });

    eglDestroyContext(display, context);
    context = EGL_NO_CONTEXT;
    contextVersion = 0;
    bgraTextureFormatSupported = false;
    nativeBufferImportSupported = false;
    nativeFenceWaitSupported = false;
}
