#include <limits.h>
#include "gl_context.h"
#include "gl_renderer.h"
#include "gl_dsa.h"
#include "sysvshared_memory.h"
#include "request_handler.h"

extern EGLContext globalEGLContext;

pthread_mutex_t glx_context_mutex = PTHREAD_MUTEX_INITIALIZER;

static bool hasEGLExtension(EGLDisplay display, const char* name) {
    const char* extensions = eglQueryString(display, EGL_EXTENSIONS);
    if (!extensions || !name || !*name) return false;
    size_t length = strlen(name);
    const char* current = extensions;
    while ((current = strstr(current, name)) != NULL) {
        bool leftBoundary = current == extensions || current[-1] == ' ';
        char right = current[length];
        if (leftBoundary && (right == '\0' || right == ' ')) return true;
        current += length;
    }
    return false;
}

static EGLSurface getGLXSurface(const GLXContext* context) {
    return context ? context->eglSurface : EGL_NO_SURFACE;
}

static void loadJMethods(JMethods* jmethods) {
    JNIEnv* env;
    (*jmethods->jvm)->AttachCurrentThread(jmethods->jvm, &env, NULL);
    jmethods->env = env;

    jclass cls = (*env)->GetObjectClass(env, jmethods->obj);
    jmethods->getWindowSize = (*env)->GetMethodID(env, cls, "getWindowSize", "(I)[S");
    jmethods->clearWindowContent = (*env)->GetMethodID(env, cls, "clearWindowContent", "(I)V");
    jmethods->updateWindowContent = (*env)->GetMethodID(env, cls, "updateWindowContent", "(ISSZ)Z");
    jmethods->getGLXContextPtr = (*env)->GetMethodID(env, cls, "getGLXContextPtr", "(II)J");
}

static void getWindowSize(JMethods* jmethods, int windowId, short* outWidth, short* outHeight) {
    jshortArray windowSize = (*jmethods->env)->CallObjectMethod(jmethods->env, jmethods->obj, jmethods->getWindowSize, windowId);
    jshort* windowSizePtr = (*jmethods->env)->GetShortArrayElements(jmethods->env, windowSize, 0);
    *outWidth = windowSizePtr[0];
    *outHeight = windowSizePtr[1];
    (*jmethods->env)->ReleaseShortArrayElements(jmethods->env, windowSize, windowSizePtr, JNI_ABORT);
}

static void createDisplayBuffer(GLContext* context) {
    currentRenderer->displayBuffer = GLFramebuffer_create();
    GLFramebuffer_bind(GL_FRAMEBUFFER, currentRenderer->displayBuffer);
    GLFramebuffer_setAttachment(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, context->displayBufAttachment.texture, 0);
    GLFramebuffer_setAttachment(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, context->displayBufAttachment.renderbuffer, 0);
}

static void destroyDisplayBuffer() {
    if (currentRenderer && currentRenderer->displayBuffer > 0) {
        GLuint displayBuffer = currentRenderer->displayBuffer;
        currentRenderer->displayBuffer = 0;
        ARRAYS_FILL(currentRenderer->clientState.framebuffer, MAX_FRAMEBUFFER_TARGETS, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        GLFramebuffer_delete(displayBuffer);
    }
}

static void createDisplayBufAttachment(GLContext* context) {
    short width = currentRenderer->displaySize[0];
    short height = currentRenderer->displaySize[1];

    if (context->displayBufAttachment.texture == 0) {
        glGenTextures(1, &context->displayBufAttachment.texture);
        glBindTexture(GL_TEXTURE_2D, context->displayBufAttachment.texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, PREFERRED_FRAMEBUFFER_FORMAT, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glBindTexture(GL_TEXTURE_2D, 0);
    }

    if (context->displayBufAttachment.renderbuffer == 0) {
        glGenRenderbuffers(1, &context->displayBufAttachment.renderbuffer);
        glBindRenderbuffer(GL_RENDERBUFFER, context->displayBufAttachment.renderbuffer);
        glRenderbufferStorage(GL_RENDERBUFFER, PREFERRED_RENDERBUFFER_FORMAT, width, height);
        glBindRenderbuffer(GL_RENDERBUFFER, 0);
    }
}

static void destroyDisplayBufAttachment(GLContext* context) {
    if (context->displayBufAttachment.texture > 0) {
        glDeleteTextures(1, &context->displayBufAttachment.texture);
        context->displayBufAttachment.texture = 0;
    }

    if (context->displayBufAttachment.renderbuffer > 0) {
        glDeleteRenderbuffers(1, &context->displayBufAttachment.renderbuffer);
        context->displayBufAttachment.renderbuffer = 0;
    }
}

static void setCurrentRenderWindow(GLContext* context, int windowId) {
    if (windowId == 0 || !currentRenderer) return;
    JMethods* jmethods = &context->jmethods;

    short width = 0;
    short height = 0;
    getWindowSize(jmethods, windowId, &width, &height);
    if (width <= 0 || height <= 0) return;

    bool resized = currentRenderer->displayBuffer == 0 ||
                   currentRenderer->displaySize[0] != width ||
                   currentRenderer->displaySize[1] != height;

    if (resized) {
        destroyDisplayBuffer();
        destroyDisplayBufAttachment(context);
        (*jmethods->env)->CallVoidMethod(jmethods->env, jmethods->obj, jmethods->clearWindowContent, windowId);

        currentRenderer->displaySize[0] = width;
        currentRenderer->displaySize[1] = height;

        createDisplayBufAttachment(context);
        createDisplayBuffer(context);

        ARRAYS_FILL(currentRenderer->clientState.framebuffer, MAX_FRAMEBUFFER_TARGETS, 0);
        GLRenderer_setDrawBuffer(currentRenderer, GL_BACK);

        GLTexture* texture = GLTexture_getBound(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, texture ? texture->id : 0);

        glViewport(0, 0, width, height);
        glScissor(0, 0, width, height);
    }
}

static void swapDisplayBuffers(GLContext* context, int drawableId) {
    if (!currentRenderer) return;
    GLuint framebuffer = currentRenderer->clientState.framebuffer[indexOfGLTarget(GL_FRAMEBUFFER)];
    GLuint drawFramebuffer = currentRenderer->clientState.framebuffer[indexOfGLTarget(GL_DRAW_FRAMEBUFFER)];
    if (framebuffer != drawFramebuffer) GLFramebuffer_bind(GL_FRAMEBUFFER, drawFramebuffer);

    JMethods* jmethods = &context->jmethods;
    bool result = (*jmethods->env)->CallBooleanMethod(jmethods->env, jmethods->obj, jmethods->updateWindowContent, drawableId, currentRenderer->displaySize[0], currentRenderer->displaySize[1], JNI_TRUE);
    if (result) {
        GLTexture* texture = GLTexture_getBound(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, texture ? texture->id : 0);
    }
    else {
        destroyDisplayBuffer();
        destroyDisplayBufAttachment(context);
        setCurrentRenderWindow(context, drawableId);
    }
}

static bool isDSARequestPayloadValid(short requestCode, int payloadSize) {
    int expectedSize;
    switch (requestCode) {
        case REQUEST_CODE_GL_DSA_SAVE_ACTIVE_TEXTURE:
        case REQUEST_CODE_GL_DSA_SAVE_BOUND_TEXTURE:
        case REQUEST_CODE_GL_DSA_SAVE_BOUND_ARB_PROGRAM:
        case REQUEST_CODE_GL_DSA_SAVE_BOUND_FRAMEBUFFER:
        case REQUEST_CODE_GL_DSA_SAVE_BOUND_RENDERBUFFER:
            expectedSize = (int)sizeof(GLuint);
            break;
        case REQUEST_CODE_GL_DSA_SAVE_BOUND_BUFFER:
            expectedSize = (int)sizeof(uint64_t);
            break;
        case REQUEST_CODE_GL_DSA_RESTORE_ACTIVE_TEXTURE:
        case REQUEST_CODE_GL_DSA_RESTORE_BOUND_TEXTURE:
        case REQUEST_CODE_GL_DSA_RESTORE_BOUND_BUFFER:
        case REQUEST_CODE_GL_DSA_RESTORE_BOUND_ARB_PROGRAM:
        case REQUEST_CODE_GL_DSA_RESTORE_BOUND_FRAMEBUFFER:
        case REQUEST_CODE_GL_DSA_RESTORE_BOUND_RENDERBUFFER:
            expectedSize = 0;
            break;
        default:
            return false;
    }
    return payloadSize == expectedSize;
}

static bool isCanDrawImmediate(short requestCode) {
    return requestCode == REQUEST_CODE_GL_BEGIN ||
           requestCode == REQUEST_CODE_GL_END ||
           requestCode == REQUEST_CODE_GL_DRAW_ARRAYS ||
           requestCode == REQUEST_CODE_GL_DRAW_ELEMENTS ||
           requestCode == REQUEST_CODE_GL_ENABLE_CLIENT_STATE ||
           requestCode == REQUEST_CODE_GL_DISABLE_CLIENT_STATE ||
           requestCode == REQUEST_CODE_GL_VERTEX_POINTER ||
           requestCode == REQUEST_CODE_GL_COLOR_POINTER ||
           requestCode == REQUEST_CODE_GL_NORMAL_POINTER ||
           requestCode == REQUEST_CODE_GL_TEX_COORD_POINTER ||
           requestCode == REQUEST_CODE_GL_VERTEX4F ||
           requestCode == REQUEST_CODE_GL_COLOR4F ||
           requestCode == REQUEST_CODE_GL_NORMAL3F ||
           requestCode == REQUEST_CODE_GL_TEX_COORD4F ||
           requestCode == REQUEST_CODE_GL_MULTI_TEX_COORD4F ||
           requestCode == REQUEST_CODE_GL_ARRAY_ELEMENT ? false : true;
}

static void* requestHandlerThread(void* param) {
    GLContext* context = param;
    loadJMethods(&context->jmethods);
    short requestCode;

    while (atomic_load_explicit(&context->running, memory_order_acquire)) {
        if (!gl_recv(context->serverRing, &requestCode, &context->inputBuffer)) break;

        if (requestCode >= REQUEST_CODE_GL_DSA_START && requestCode < REQUEST_CODE_GL_CALL_START &&
            !isDSARequestPayloadValid(requestCode, context->inputBuffer.size)) {
            println("gladio: malformed DSA request code=%d size=%d",
                    requestCode, context->inputBuffer.size);
            continue;
        }

        if (isCanDrawImmediate(requestCode)) GLRenderer_drawImmediate(currentRenderer);

        switch (requestCode) {
            case REQUEST_CODE_SET_CURRENT_RENDER_WINDOW: {
                int windowId;
                int contextId;
                if (!ArrayBuffer_tryGetInt(&context->inputBuffer, &windowId) ||
                    !ArrayBuffer_tryGetInt(&context->inputBuffer, &contextId)) {
                    println("gladio: malformed SET_CURRENT_RENDER_WINDOW payload");
                    continue;
                }
                JMethods* jmethods = &context->jmethods;
                GLXContext* glxContext = (GLXContext*)(*jmethods->env)->CallLongMethod(jmethods->env, jmethods->obj, jmethods->getGLXContextPtr, context->clientFd, contextId);

                if (glxContext && context->glxContext != glxContext) {
                    EGLDisplay eglDisplay = eglGetDisplay(EGL_DEFAULT_DISPLAY);
                    destroyDisplayBuffer();
                    if (eglMakeCurrent(eglDisplay, getGLXSurface(glxContext), getGLXSurface(glxContext), glxContext->eglContext) == EGL_TRUE) {
                        GLXContext* previousContext = context->glxContext;
                        context->glxContext = glxContext;
                        currentRenderer = &glxContext->renderer;
                        GLRenderer_resetFrameCount(currentRenderer);
                        if (previousContext) releaseGLXContext(previousContext);
                    }
                    else {
                        releaseGLXContext(glxContext);
                    }
                }
                else if (glxContext) {
                    releaseGLXContext(glxContext);
                }

                setCurrentRenderWindow(context, windowId);
                gl_send(context->clientRing, REQUEST_CODE_SET_CURRENT_RENDER_WINDOW, NULL, 0);
                break;
            }
            case REQUEST_CODE_SWAP_DISPLAY_BUFFERS: {
                int drawableId;
                if (!ArrayBuffer_tryGetInt(&context->inputBuffer, &drawableId)) {
                    println("gladio: malformed SWAP_DISPLAY_BUFFERS payload");
                    continue;
                }
                currentRenderer->frameCount++;
                swapDisplayBuffers(context, drawableId);
                gl_send(context->clientRing, REQUEST_CODE_SWAP_DISPLAY_BUFFERS, NULL, 0);
                break;
            }
            default: {
                if (requestCode >= REQUEST_CODE_GL_DSA_START && requestCode < REQUEST_CODE_GL_CALL_START) {
                    handleDSARequest(context, requestCode);
                    break;
                }

#if IS_DEBUG_ENABLED(DEBUG_MODE_HANDLE_REQUEST)
                println("handleRequest name=%s size=%d", requestCodeToString(requestCode), context->inputBuffer.size);
#endif

                HandleRequestFunc handleRequestFunc = getHandleRequestFunc(requestCode);
                if (handleRequestFunc) handleRequestFunc(context);
                break;
            }
        }

#if IS_DEBUG_ENABLED(DEBUG_MODE_GL_ERROR)
        GLenum error = glGetError();
        if (error != GL_NO_ERROR) println("gladio: glError %s %x", requestCodeToString(requestCode), error);
#endif
    }

    destroyDisplayBuffer();
    destroyDisplayBufAttachment(context);
    if (context->glxContext) {
        eglMakeCurrent(eglGetDisplay(EGL_DEFAULT_DISPLAY), EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        GLXContext* previousContext = context->glxContext;
        context->glxContext = NULL;
        if (currentRenderer == &previousContext->renderer) currentRenderer = NULL;
        releaseGLXContext(previousContext);
    }
    (*context->jmethods.jvm)->DetachCurrentThread(context->jmethods.jvm);
    return NULL;
}

GLContext* createGLContext(JNIEnv* env, jobject obj, int clientFd) {
    GLContext* context = calloc(1, sizeof(GLContext));
    if (!context) return NULL;

    context->clientFd = clientFd;
    int shmFds[2] = {-1, -1};
    uint32_t serverShmSize = RingBuffer_getSHMemSize(SERVER_RING_BUFFER_SIZE);
    uint32_t clientShmSize = RingBuffer_getSHMemSize(CLIENT_RING_BUFFER_SIZE);
    if (serverShmSize == 0 || clientShmSize == 0) goto error;

    shmFds[0] = ashmemCreateRegion("gl-server-ring", serverShmSize);
    if (shmFds[0] < 0) goto error;
    shmFds[1] = ashmemCreateRegion("gl-client-ring", clientShmSize);
    if (shmFds[1] < 0) goto error;

    context->serverRing = RingBuffer_create(shmFds[0], SERVER_RING_BUFFER_SIZE);
    if (!context->serverRing) goto error;

    context->clientRing = RingBuffer_create(shmFds[1], CLIENT_RING_BUFFER_SIZE);
    if (!context->clientRing) goto error;

    if ((*env)->GetJavaVM(env, &context->jmethods.jvm) != JNI_OK) goto error;
    context->jmethods.obj = (*env)->NewGlobalRef(env, obj);
    if (!context->jmethods.obj) goto error;

    context->threadPool = ThreadPool_init(THREAD_POOL_NUM_THREADS);
    if (!context->threadPool) goto error;

    atomic_init(&context->running, true);
    if (pthread_create(&context->requestHandlerThread, NULL, requestHandlerThread, context) != 0) {
        atomic_store_explicit(&context->running, false, memory_order_release);
        goto error;
    }
    context->requestHandlerStarted = true;

    if (send_fds(clientFd, shmFds, 2, NULL, 0) < 0) goto error;

    CLOSEFD(shmFds[0]);
    CLOSEFD(shmFds[1]);
    return context;

error:
    if (context->requestHandlerStarted) {
        atomic_store_explicit(&context->running, false, memory_order_release);
        if (context->serverRing) RingBuffer_setStatus(context->serverRing, RING_STATUS_EXIT);
        if (context->clientRing) RingBuffer_setStatus(context->clientRing, RING_STATUS_EXIT);
        pthread_join(context->requestHandlerThread, NULL);
        context->requestHandlerStarted = false;
    }
    if (context->threadPool) {
        ThreadPool_destroy(context->threadPool);
        context->threadPool = NULL;
    }
    if (context->jmethods.obj) {
        (*env)->DeleteGlobalRef(env, context->jmethods.obj);
        context->jmethods.obj = NULL;
    }
    if (context->serverRing) {
        RingBuffer_free(context->serverRing);
        context->serverRing = NULL;
    }
    if (context->clientRing) {
        RingBuffer_free(context->clientRing);
        context->clientRing = NULL;
    }
    CLOSEFD(shmFds[0]);
    CLOSEFD(shmFds[1]);
    free(context);
    return NULL;
}

void destroyGLContext(JNIEnv* env, GLContext* context) {
    if (!context) return;

    atomic_store_explicit(&context->running, false, memory_order_release);

    if (context->requestHandlerStarted) {
        if (context->serverRing) RingBuffer_setStatus(context->serverRing, RING_STATUS_EXIT);
        if (context->clientRing) RingBuffer_setStatus(context->clientRing, RING_STATUS_EXIT);
        pthread_join(context->requestHandlerThread, NULL);
        context->requestHandlerStarted = false;
    }

    ThreadPool_destroy(context->threadPool);
    context->threadPool = NULL;

    RingBuffer_free(context->serverRing);
    context->serverRing = NULL;
    RingBuffer_free(context->clientRing);
    context->clientRing = NULL;

    if (context->jmethods.obj) {
        (*env)->DeleteGlobalRef(env, context->jmethods.obj);
        context->jmethods.obj = NULL;
    }

    ArrayBuffer_free(&context->inputBuffer);
    ArrayBuffer_free(&context->outputBuffer);

    free(context);
}

static void destroyGLXContextLocked(GLXContext* context) {
    EGLDisplay eglDisplay = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLDisplay previousDisplay = eglGetCurrentDisplay();
    EGLContext previousEGLContext = eglGetCurrentContext();
    EGLSurface previousDrawSurface = eglGetCurrentSurface(EGL_DRAW);
    EGLSurface previousReadSurface = eglGetCurrentSurface(EGL_READ);
    bool restorePreviousBinding = previousDisplay != EGL_NO_DISPLAY &&
                                  previousEGLContext != EGL_NO_CONTEXT &&
                                  previousEGLContext != context->eglContext;
    GLRenderer* previousRenderer = currentRenderer;
    EGLBoolean current = eglMakeCurrent(eglDisplay, getGLXSurface(context), getGLXSurface(context), context->eglContext);
    if (current == EGL_TRUE) {
        currentRenderer = &context->renderer;
        GLClientState_destroy(&context->renderer.clientState);
        GLRenderer_destroy(&context->renderer);
        currentRenderer = previousRenderer == &context->renderer ? NULL : previousRenderer;
        eglMakeCurrent(eglDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    }

    if (context->eglSurface != EGL_NO_SURFACE) eglDestroySurface(eglDisplay, context->eglSurface);
    eglDestroyContext(eglDisplay, context->eglContext);
    GLXContext* sharedContext = context->sharedContext;
    free(context);

    while (sharedContext) {
        if (sharedContext->references > 0) sharedContext->references--;
        if (sharedContext->references != 0 || !sharedContext->destroyRequested) break;

        if (sharedContext->eglContext == previousEGLContext) restorePreviousBinding = false;
        EGLBoolean sharedCurrent = eglMakeCurrent(eglDisplay, getGLXSurface(sharedContext), getGLXSurface(sharedContext), sharedContext->eglContext);
        if (sharedCurrent == EGL_TRUE) {
            GLRenderer* savedRenderer = currentRenderer;
            currentRenderer = &sharedContext->renderer;
            GLClientState_destroy(&sharedContext->renderer.clientState);
            GLRenderer_destroy(&sharedContext->renderer);
            currentRenderer = savedRenderer == &sharedContext->renderer ? NULL : savedRenderer;
            eglMakeCurrent(eglDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        }
        if (sharedContext->eglSurface != EGL_NO_SURFACE) eglDestroySurface(eglDisplay, sharedContext->eglSurface);
        eglDestroyContext(eglDisplay, sharedContext->eglContext);
        GLXContext* parent = sharedContext->sharedContext;
        free(sharedContext);
        sharedContext = parent;
    }

    if (restorePreviousBinding) {
        if (eglMakeCurrent(previousDisplay, previousDrawSurface, previousReadSurface, previousEGLContext) != EGL_TRUE) {
            EGLint error = eglGetError();
            println("gladio: failed to restore EGL context after GLX destruction, error=0x%x", error);
        }
    }
}

bool retainGLXContext(GLXContext* context) {
    if (!context) return false;
    GLX_CONTEXT_LOCK();
    bool retained = !context->destroyRequested && context->references < UINT_MAX;
    if (retained) context->references++;
    GLX_CONTEXT_UNLOCK();
    return retained;
}

void releaseGLXContext(GLXContext* context) {
    if (!context) return;
    GLX_CONTEXT_LOCK();
    if (context->references > 0) context->references--;
    if (context->references == 0 && context->destroyRequested) {
        destroyGLXContextLocked(context);
    }
    GLX_CONTEXT_UNLOCK();
}

GLXContext* createGLXContext(int contextId, GLXContext* sharedContext) {
    static const EGLint ctxAttribList[] = {
        EGL_CONTEXT_CLIENT_VERSION, 3,
        EGL_NONE
    };

    if (sharedContext && !retainGLXContext(sharedContext)) return NULL;

    EGLDisplay eglDisplay = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (eglDisplay == EGL_NO_DISPLAY) {
        if (sharedContext) releaseGLXContext(sharedContext);
        return NULL;
    }

    EGLint major, minor;
    if (eglInitialize(eglDisplay, &major, &minor) != EGL_TRUE) {
        if (sharedContext) releaseGLXContext(sharedContext);
        return NULL;
    }

    const bool surfacelessSupported = major > 1 || (major == 1 && minor >= 5) ||
                                      hasEGLExtension(eglDisplay, "EGL_KHR_surfaceless_context");
    const EGLint pbufferConfigAttribs[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
        EGL_RED_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, 8,
        EGL_NONE,
    };
    const EGLint surfacelessConfigAttribs[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_RED_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, 8,
        EGL_NONE,
    };

    int numConfigs = 0;
    EGLConfig eglConfig;
    bool pbufferConfigAvailable =
        eglChooseConfig(eglDisplay, pbufferConfigAttribs, &eglConfig, 1, &numConfigs) == EGL_TRUE &&
        numConfigs == 1;
    if (!pbufferConfigAvailable) {
        numConfigs = 0;
        if (!surfacelessSupported ||
            eglChooseConfig(eglDisplay, surfacelessConfigAttribs, &eglConfig, 1, &numConfigs) != EGL_TRUE ||
            numConfigs != 1) {
            if (sharedContext) releaseGLXContext(sharedContext);
            return NULL;
        }
    }

    EGLSurface eglSurface = EGL_NO_SURFACE;
    if (!surfacelessSupported) {
        const EGLint pbufferAttribs[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
        eglSurface = eglCreatePbufferSurface(eglDisplay, eglConfig, pbufferAttribs);
        if (eglSurface == EGL_NO_SURFACE) {
            if (sharedContext) releaseGLXContext(sharedContext);
            return NULL;
        }
    }

    EGLContext eglContext = eglCreateContext(eglDisplay, eglConfig, sharedContext ? sharedContext->eglContext : globalEGLContext, ctxAttribList);
    if (eglContext == EGL_NO_CONTEXT) {
        if (eglSurface != EGL_NO_SURFACE) eglDestroySurface(eglDisplay, eglSurface);
        if (sharedContext) releaseGLXContext(sharedContext);
        return NULL;
    }

    GLXContext* context = calloc(1, sizeof(GLXContext));
    if (!context) {
        eglDestroyContext(eglDisplay, eglContext);
        if (eglSurface != EGL_NO_SURFACE) eglDestroySurface(eglDisplay, eglSurface);
        if (sharedContext) releaseGLXContext(sharedContext);
        return NULL;
    }
    context->eglContext = eglContext;
    context->eglSurface = eglSurface;
    context->renderer.contextId = contextId;
    context->sharedContext = sharedContext;
    context->references = 1;

    GLX_CONTEXT_LOCK();
    if (eglMakeCurrent(eglDisplay, getGLXSurface(context), getGLXSurface(context), context->eglContext) != EGL_TRUE &&
        context->eglSurface == EGL_NO_SURFACE) {
        // Some vendor EGL drivers advertise surfaceless support but reject
        // EGL_NO_SURFACE for a GLES context. Retry with the pbuffer-capable config.
        const EGLint pbufferAttribs[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
        context->eglSurface = eglCreatePbufferSurface(eglDisplay, eglConfig, pbufferAttribs);
        if (context->eglSurface != EGL_NO_SURFACE) {
            eglMakeCurrent(eglDisplay, context->eglSurface, context->eglSurface, context->eglContext);
        }
    }
    if (eglGetCurrentContext() != context->eglContext) {
        EGLint error = eglGetError();
        println("gladio: unable to bind GLX EGL context, error=0x%x", error);
        GLX_CONTEXT_UNLOCK();
        eglDestroyContext(eglDisplay, context->eglContext);
        if (context->eglSurface != EGL_NO_SURFACE) eglDestroySurface(eglDisplay, context->eglSurface);
        free(context);
        if (sharedContext) releaseGLXContext(sharedContext);
        return NULL;
    }

    if (!GLClientState_init(&context->renderer.clientState, sharedContext ? &sharedContext->renderer.clientState : NULL)) {
        eglMakeCurrent(eglDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        GLX_CONTEXT_UNLOCK();
        eglDestroyContext(eglDisplay, context->eglContext);
        if (context->eglSurface != EGL_NO_SURFACE) eglDestroySurface(eglDisplay, context->eglSurface);
        free(context);
        if (sharedContext) releaseGLXContext(sharedContext);
        return NULL;
    }
    GLVertexArrayObject_setBound(&context->renderer.clientState, 0);
    GLRenderer_initOnEGLContext(&context->renderer);
    eglMakeCurrent(eglDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    GLX_CONTEXT_UNLOCK();
    return context;
}

void destroyGLXContext(GLXContext* context) {
    if (!context) return;
    GLX_CONTEXT_LOCK();
    if (!context->destroyRequested) {
        context->destroyRequested = true;
        if (context->references > 0) context->references--;
        if (context->references == 0) destroyGLXContextLocked(context);
    }
    GLX_CONTEXT_UNLOCK();
}

static void internalReadVertexArrayElement(GLContext* context, int arrayIdx, int elementIdx, ArrayBuffer* dstBuffer, float* constValue) {
#define PARSE_VALUESF(glType, divVal) \
    const glType* values = srcValues; \
    for (int i = 0; i < vertexAttrib->size; i++) dstValues[i] = arrayIdx == COLOR_ARRAY_INDEX ? (float)values[i] / divVal : (float)values[i]

    GLClientState* clientState = &currentRenderer->clientState;
    if (!clientState->vao->attribs[arrayIdx].state) {
        if (constValue && dstBuffer->position > 0) {
            if (arrayIdx == NORMAL_ARRAY_INDEX) {
                ArrayBuffer_putBytes(dstBuffer, constValue, 3 * sizeof(float));
            }
            else ArrayBuffer_putBytes(dstBuffer, constValue, 4 * sizeof(float));
        }
        return;
    }

    GLVertexAttrib* vertexAttrib = &clientState->vao->attribs[arrayIdx];

    float* dstValues = NULL;
    if (arrayIdx == NORMAL_ARRAY_INDEX) {
        dstValues = ArrayBuffer_putFloat3(dstBuffer, 0.0f, 0.0f, 1.0f);
    }
    else dstValues = ArrayBuffer_putFloat4(dstBuffer, 0.0f, 0.0f, 0.0f, 1.0f);
    dstBuffer->position++;

    void* srcValues;
    if (vertexAttrib->pointer) {
        srcValues = vertexAttrib->pointer + (elementIdx - clientState->indexStart) * vertexAttrib->stride;
    }
    else srcValues = ArrayBuffer_getBytes(&context->inputBuffer, vertexAttrib->stride);

    switch (vertexAttrib->type) {
        case GL_FLOAT: {
            memcpy(dstValues, srcValues, vertexAttrib->size * sizeof(float));
            break;
        }
        case GL_HALF_FLOAT: {
            const GLhalf* values = srcValues;
            _Float16 value;
            for (int i = 0; i < vertexAttrib->size; i++) {
                memcpy(&value, &values[i], sizeof(value));
                dstValues[i] = (float)value;
            }
            break;
        }
        case GL_BYTE: {
            PARSE_VALUESF(GLbyte, INT8_MAX);
            break;
        }
        case GL_UNSIGNED_BYTE: {
            PARSE_VALUESF(GLubyte, UINT8_MAX);
            break;
        }
        case GL_SHORT: {
            PARSE_VALUESF(GLshort, INT16_MAX);
            break;
        }
        case GL_UNSIGNED_SHORT: {
            PARSE_VALUESF(GLushort, UINT16_MAX);
            break;
        }
        case GL_INT: {
            PARSE_VALUESF(GLint, (double)INT32_MAX);
            break;
        }
        case GL_UNSIGNED_INT: {
            PARSE_VALUESF(GLuint, (double)UINT32_MAX);
            break;
        }
        case GL_DOUBLE: {
            PARSE_VALUESF(GLdouble, 1);
            break;
        }
    }

#undef PARSE_VALUESF
}

void readCommandBuffer(GLContext* context) {
    if (!context || !context->serverRing || !currentRenderer) return;

    ArrayBuffer* input = &context->inputBuffer;
    int available = ArrayBuffer_available(input);
    if (available == 0) {
        GLRenderer_endImmediate(currentRenderer);
        return;
    }
    if (available < 4 * (int)sizeof(int)) return;

    GLenum mode = (GLenum)ArrayBuffer_getInt(input);
    int indexStart = ArrayBuffer_getInt(input);
    int indexCount = ArrayBuffer_getInt(input);
    int bufferSize = ArrayBuffer_getInt(input);

    if (indexCount < 0 || bufferSize < 0 ||
        (uint32_t)bufferSize > context->serverRing->bufferSize) return;
    if (bufferSize == 0) return;

    GLClientState* clientState = &currentRenderer->clientState;
    if (!clientState->vao) return;

    size_t inlineBytes = 0;
    if (indexCount > 0) {
        for (int i = 0; i < clientState->vao->maxEnabledAttribs; i++) {
            GLVertexAttrib* attrib = &clientState->vao->attribs[i];
            if (!attrib->state) continue;
            if (attrib->stride < 0) return;

            size_t stride = (size_t)attrib->stride;
            if (stride != 0 && (size_t)indexCount > SIZE_MAX / stride) return;
            size_t attribBytes = (size_t)indexCount * stride;
            if (attribBytes > SIZE_MAX - inlineBytes) return;
            inlineBytes += attribBytes;
        }
        if (inlineBytes > (size_t)ArrayBuffer_available(input)) return;
    }

    int dataStart = input->position;
    if (indexCount == 0) {
        ArrayBuffer_rewind(input);
        dataStart = 0;
    }
    else {
        if (inlineBytes > (size_t)(INT_MAX - dataStart)) return;
        dataStart += (int)inlineBytes;
        if (dataStart != input->size) return;
    }

    if (bufferSize > INT_MAX - dataStart) return;
    int targetSize = dataStart + bufferSize;
    if (!ArrayBuffer_ensureCapacity(input, targetSize)) return;

    if (!RingBuffer_read(context->serverRing, input->buffer + dataStart,
                         (uint32_t)bufferSize)) return;

    input->position = dataStart;
    input->size = targetSize;
    clientState->indexStart = indexStart;

    if (indexCount > 0) {
        int attribOffset = input->position - (int)inlineBytes;
        for (int i = 0; i < clientState->vao->maxEnabledAttribs; i++) {
            GLVertexAttrib* attrib = &clientState->vao->attribs[i];
            if (!attrib->state) continue;
            attrib->pointer = input->buffer + attribOffset;
            attribOffset += indexCount * (int)attrib->stride;
        }
    }

    GLRenderer_beginImmediate(currentRenderer, mode);
    while (ArrayBuffer_available(input) > 0) {
        short requestCode = ArrayBuffer_getShort(input);
        HandleRequestFunc handleRequestFunc = getHandleRequestFunc(requestCode);
        if (!handleRequestFunc) break;
        handleRequestFunc(context);
    }
    GLRenderer_endImmediate(currentRenderer);

    for (int i = 0; i < clientState->vao->maxEnabledAttribs; i++) {
        if (clientState->vao->attribs[i].state) clientState->vao->attribs[i].pointer = NULL;
    }
    clientState->indexStart = 0;
}

void readVertexArrayElement(GLContext* context, int arrayIdx, int elementIdx) {
    switch (arrayIdx) {
        case POSITION_ARRAY_INDEX:
            internalReadVertexArrayElement(context, arrayIdx, elementIdx, &currentRenderer->geometry.vertices, NULL);
            break;
        case COLOR_ARRAY_INDEX:
            internalReadVertexArrayElement(context, arrayIdx, elementIdx, &currentRenderer->geometry.colors, currentRenderer->state.color);
            break;
        case NORMAL_ARRAY_INDEX:
            internalReadVertexArrayElement(context, arrayIdx, elementIdx, &currentRenderer->geometry.normals, currentRenderer->state.normal);
            break;
        default:
            if (arrayIdx >= TEXCOORD_ARRAY_INDEX) {
                int index = arrayIdx - TEXCOORD_ARRAY_INDEX;
                internalReadVertexArrayElement(context, arrayIdx, elementIdx, &currentRenderer->geometry.texCoords[index], currentRenderer->state.texCoords[index]);
            }
            break;
    }
}

bool readUnboundVertexArrays(GLContext* context, GLenum drawMode, int drawCount, void** outIndices, GLenum indexType) {
    if (indexType != GL_NONE) {
        if (GLBuffer_getBound(GL_ELEMENT_ARRAY_BUFFER)) {
            *outIndices = (void*)(uint64_t)ArrayBuffer_getInt(&context->inputBuffer);
        }
        else *outIndices = ArrayBuffer_getBytes(&context->inputBuffer, drawCount * sizeofGLType(indexType));
    }

    if (ArrayBuffer_available(&context->inputBuffer) == 0) return false;
    bool meshCreated = false;

    GLClientState* clientState = &currentRenderer->clientState;
    for (int i = 0, j; i < clientState->vao->maxEnabledAttribs; i++) {
        bool legacyEnabledWithProgram = GLClientState_isLegacyEnabledWithProgram(clientState, i);
        if (clientState->vao->attribs[i].state == VERTEX_ATTRIB_ENABLED || legacyEnabledWithProgram) {
            GLVertexAttrib* vertexAttrib = &clientState->vao->attribs[i];
            int size = MIN(4, vertexAttrib->size);

            int byteCount = ArrayBuffer_getInt(&context->inputBuffer);
            void* pointer = ArrayBuffer_getBytes(&context->inputBuffer, byteCount);

            GLBuffer* oldArrayBuffer = NULL;
            if (vertexAttrib->size == GL_BGRA) {
                uint64_t offset = (uint64_t)vertexAttrib->pointer;
                swapPixelsRedBlue(pointer + offset, vertexAttrib->stride, byteCount - offset);
                oldArrayBuffer = clientState->vao->buffer[indexOfGLTarget(GL_ARRAY_BUFFER)];
                if (clientState->vao->bgraBuffer == 0) glGenBuffers(1, &clientState->vao->bgraBuffer);
                glBindBuffer(GL_ARRAY_BUFFER, clientState->vao->bgraBuffer);
                glBufferData(GL_ARRAY_BUFFER, byteCount, pointer, GL_DYNAMIC_DRAW);
                pointer = vertexAttrib->pointer;
            }

            int location = i;
            if (legacyEnabledWithProgram || clientState->arbProgram[0]) {
                if (clientState->program) {
                    location = clientState->program->location.attributes[i];
                }
                else location = clientState->arbProgram[0]->material->location.attributes[i];
                GLRenderer_enableVertexAttribute(currentRenderer, location);
            }

            glVertexAttribPointer(location, size, vertexAttrib->type, vertexAttrib->normalized, vertexAttrib->stride, pointer);
            if (oldArrayBuffer) glBindBuffer(GL_ARRAY_BUFFER, oldArrayBuffer->id);
        }
        else if (clientState->vao->attribs[i].state == VERTEX_ATTRIB_LEGACY_ENABLED) {
            if (!meshCreated) {
                GLRenderer_beginImmediate(currentRenderer, drawMode);
                meshCreated = true;
            }

            for (j = 0; j < drawCount; j++) {
                readVertexArrayElement(context, i, -1);
                if (i == POSITION_ARRAY_INDEX) {
                    GLRenderer_addArrayElement(currentRenderer, currentRenderer->geometry.vertices.position-1);
                }
            }
        }
    }
    if (meshCreated) GLRenderer_endImmediate(currentRenderer);
    return meshCreated;
}

const char* getGLExtensions(int* outNumExtensions) {
    static int numExtensions = 0;
    static const char* extensionNames = "GL_EXT_abgr GL_ARB_shadow GL_ARB_window_pos GL_EXT_packed_pixels GL_ARB_vertex_buffer_object GL_ARB_vertex_array_object GL_ARB_texture_border_clamp GL_ARB_texture_env_add GL_EXT_texture_env_add GL_EXT_draw_range_elements GL_EXT_bgra GL_ARB_texture_compression GL_EXT_texture_compression_s3tc GL_EXT_texture_compression_dxt1 GL_EXT_texture_compression_dxt3 GL_EXT_texture_compression_dxt5 GL_ARB_point_parameters GL_EXT_point_parameters GL_EXT_texture_edge_clamp GL_EXT_multi_draw_arrays GL_ARB_multisample GL_EXT_polygon_offset GL_ARB_draw_elements_base_vertex GL_ARB_texture_rectangle GL_EXT_vertex_array GL_ARB_vertex_array_bgra GL_ARB_texture_non_power_of_two GL_EXT_blend_color GL_EXT_blend_minmax GL_EXT_blend_equation_separate GL_EXT_blend_func_separate GL_EXT_blend_subtract GL_EXT_texture_filter_anisotropic GL_ARB_texture_mirrored_repeat GL_ARB_point_sprite GL_ARB_texture_cube_map GL_EXT_texture_cube_map GL_EXT_texture_rg GL_ARB_texture_rg GL_EXT_texture_float GL_ARB_texture_float GL_EXT_texture_half_float GL_EXT_color_buffer_float GL_EXT_color_buffer_half_float GL_EXT_depth_texture GL_ARB_depth_texture GL_ARB_depth_clamp GL_ARB_ES2_compatibility GL_ARB_fragment_shader GL_ARB_vertex_shader GL_ARB_shading_language_100 GL_ARB_draw_instanced GL_EXT_draw_instanced GL_ARB_instanced_arrays GL_EXT_instanced_arrays GL_ARB_framebuffer_object GL_EXT_framebuffer_object GL_EXT_packed_depth_stencil GL_EXT_framebuffer_blit GL_ARB_draw_buffers GL_ARB_internalformat_query GL_ARB_internalformat_query2 GL_ARB_map_buffer_range GL_ARB_draw_buffers_blend GL_ARB_multitexture GL_ARB_texture_env_combine GL_EXT_texture_env_combine GL_ARB_texture_env_dot3 GL_EXT_texture_env_dot3 GL_ARB_shader_objects GL_ARB_vertex_program GL_ARB_fragment_program GL_ARB_buffer_storage GL_EXT_buffer_storage GL_ARB_sync GL_ARB_sampler_objects GL_ARB_texture_multisample GL_ARB_color_buffer_float GL_ARB_occlusion_query GL_ARB_occlusion_query2 GL_EXT_direct_state_access GL_ARB_uniform_buffer_object GL_ARB_timer_query GL_EXT_timer_query GL_ARB_texture_swizzle GL_ARB_copy_buffer GL_ARB_depth_buffer_float GL_ARB_sample_shading GL_ARB_tessellation_shader GL_ARB_derivative_control GL_ARB_compute_shader GL_EXT_gpu_program_parameters";

    if (numExtensions == 0) {
        char* ptr = (char*)extensionNames;
        while ((ptr = strchr(ptr, ' '))) {
            while (*ptr == ' ') ptr++;
            numExtensions++;
        }
    }

    if (outNumExtensions) *outNumExtensions = numExtensions;
    return extensionNames;
}