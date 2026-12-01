#pragma once

#include <cstdint>
#include <mutex>
#include <memory>
#include <android/hardware_buffer.h>

#include "renderer_jni.hpp"

struct GLTexture {
    int id = 0;
    bool isDirty = false;
    EGLImageKHR eglImage = EGL_NO_IMAGE_KHR;
    bool sizeChanged = false;
};

struct Drawable {
    int id;
    int width;
    int format;
    int height;
    int stride;
    std::unique_ptr<GLTexture> glTexture;
    bool isDirectContent;
    // Client buffers (DRI3) are allocated as RGBA but hold X11 BGRA pixels.
    bool swapRB;
    // Pending buffer after a resize, swapped in once the client has drawn into it.
    AHardwareBuffer *pendingAhb;
    int pendingWidth;
    int pendingHeight;
    int pendingStride;
    int64_t pendingSince;
    void *data;
    jobject drawableObj;
    AHardwareBuffer *ahb;
    void *cpuData;
    bool cpuLocked;
    bool directImportFailed;
    bool cpuReadbackFailed;
    int sync_fence;
};

// Render thread only: switches to the buffer queued by a resize.
inline void applyPendingBuffer(Drawable *drawable) {
    if (drawable->pendingAhb == nullptr)
        return;

    if (drawable->cpuLocked && drawable->ahb != nullptr)
        AHardwareBuffer_unlock(drawable->ahb, nullptr);
    drawable->cpuData = nullptr;
    drawable->cpuLocked = false;
    drawable->data = nullptr;
    drawable->directImportFailed = false;
    drawable->cpuReadbackFailed = false;

    if (drawable->ahb != nullptr)
        AHardwareBuffer_release(drawable->ahb);

    drawable->ahb = drawable->pendingAhb;
    drawable->width = drawable->pendingWidth;
    drawable->height = drawable->pendingHeight;
    drawable->stride = drawable->pendingStride;
    drawable->pendingAhb = nullptr;

    if (drawable->glTexture != nullptr)
        drawable->glTexture->sizeChanged = true;
}
