#include <android/log.h>
#include <android/hardware_buffer.h>
#include <android/native_window.h>

#define EGL_EGLEXT_PROTOTYPES
#define GL_GLEXT_PROTOTYPES

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <jni.h>
#include <unistd.h>
#include <string.h>
#include <stdint.h>
#include <limits.h>

#define LOG_TAG "System.out"
#define printf(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define HAL_PIXEL_FORMAT_BGRA_8888 5

// Function to create a hardware buffer
AHardwareBuffer* createHardwareBuffer(int width, int height) {
    AHardwareBuffer_Desc buffDesc = {};
    buffDesc.width = width;
    buffDesc.height = height;
    buffDesc.layers = 1;
    buffDesc.usage = AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE | AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN | AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN;
    buffDesc.format = HAL_PIXEL_FORMAT_BGRA_8888;

    AHardwareBuffer *hardwareBuffer = NULL;
    if (AHardwareBuffer_allocate(&buffDesc, &hardwareBuffer) != 0) {
        printf("Failed to allocate AHardwareBuffer\n");
        return NULL;
    }

    return hardwareBuffer;
}

// JNI method to extract a hardware buffer from a socketpair
JNIEXPORT jlong JNICALL
Java_com_winlator_cmod_renderer_GPUImage_hardwareBufferFromSocket(JNIEnv *env, jclass obj, jint fd) {
    AHardwareBuffer *ahb;
    
    uint8_t buf = 1;
    
    if ((write(fd, &buf, 1)) == -1) {
        printf("Failed to write data to socketpair");
        return 0;
    }
    
    if ((AHardwareBuffer_recvHandleFromUnixSocket(fd, &ahb)) != 0) {
        printf("Failed to extract hardware buffer from socketpair");
        return 0;
    }
    
    return (jlong)ahb;
}

// JNI method to create a hardware buffer
JNIEXPORT jlong JNICALL
Java_com_winlator_cmod_renderer_GPUImage_createHardwareBuffer(JNIEnv *env, jclass obj, jshort width, jshort height) {
    AHardwareBuffer *buffer = createHardwareBuffer(width, height);
    if (!buffer) {
        printf("Failed to create hardware buffer\n");
        return 0;
    }
    return (jlong)buffer;
}

// JNI method to destroy a hardware buffer
JNIEXPORT void JNICALL
Java_com_winlator_cmod_renderer_GPUImage_destroyHardwareBuffer(JNIEnv *env, jobject obj, jlong hardwareBufferPtr) {
    AHardwareBuffer *hardwareBuffer = (AHardwareBuffer *)hardwareBufferPtr;
    if (hardwareBuffer) AHardwareBuffer_release(hardwareBuffer);
}

JNIEXPORT void JNICALL
Java_com_winlator_cmod_renderer_GPUImage_unlockHardwareBuffer(JNIEnv *env, jobject obj, jlong hardwareBufferPtr) {
    AHardwareBuffer *hardwareBuffer = (AHardwareBuffer *)hardwareBufferPtr;
    if (hardwareBuffer) AHardwareBuffer_unlock(hardwareBuffer, NULL);
}

JNIEXPORT void JNICALL
Java_com_winlator_cmod_renderer_GPUImage_describeHardwareBuffer(JNIEnv *env, jobject obj, jlong hardwareBufferPtr) {
    AHardwareBuffer *hardwareBuffer = (AHardwareBuffer *)hardwareBufferPtr;
    if (!hardwareBuffer) return;
    AHardwareBuffer_Desc desc = {};
    AHardwareBuffer_describe(hardwareBuffer, &desc);
    if (desc.width == 0 || desc.height == 0 || desc.layers != 1 || desc.stride == 0 ||
        desc.stride > SHRT_MAX || desc.format != HAL_PIXEL_FORMAT_BGRA_8888 ||
        (desc.usage & AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE) == 0 ||
        (uint64_t)desc.stride * desc.height * 4U > (uint64_t)INT_MAX) return;
    jclass cls = (*env)->GetObjectClass(env, obj);
    if (!cls) return;
    jmethodID setBufferInfo = (*env)->GetMethodID(env, cls, "setBufferInfo", "(SIII)V");
    if (!setBufferInfo) return;
    (*env)->CallVoidMethod(env, obj, setBufferInfo, (jshort)desc.stride,
                           (jint)desc.format, (jint)desc.width, (jint)desc.height);
}

// JNI method to lock a hardware buffer
JNIEXPORT jobject JNICALL
Java_com_winlator_cmod_renderer_GPUImage_lockHardwareBuffer(JNIEnv *env, jobject obj, jlong hardwareBufferPtr) {
    AHardwareBuffer *hardwareBuffer = (AHardwareBuffer *)hardwareBufferPtr;
    if (!hardwareBuffer) return NULL;

    AHardwareBuffer_Desc desc = {};
    AHardwareBuffer_describe(hardwareBuffer, &desc);
    if (desc.width == 0 || desc.height == 0 || desc.layers != 1 || desc.stride == 0 ||
        desc.stride > SHRT_MAX || desc.format != HAL_PIXEL_FORMAT_BGRA_8888 ||
        (desc.usage & AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE) == 0 ||
        (uint64_t)desc.stride * desc.height * 4U > (uint64_t)INT_MAX ||
        false) {
        printf("Unsupported AHardwareBuffer descriptor\\n");
        return NULL;
    }

    jclass cls = (*env)->GetObjectClass(env, obj);
    if (!cls) return NULL;
    jmethodID setBufferInfo = (*env)->GetMethodID(env, cls, "setBufferInfo", "(SIII)V");
    if (!setBufferInfo) return NULL;
    (*env)->CallVoidMethod(env, obj, setBufferInfo, (jshort)desc.stride,
                           (jint)desc.format, (jint)desc.width, (jint)desc.height);
    if ((*env)->ExceptionCheck(env)) return NULL;

    if ((desc.usage & AHARDWAREBUFFER_USAGE_CPU_READ_MASK) == AHARDWAREBUFFER_USAGE_CPU_READ_NEVER)
        return NULL;

    uint64_t cpuAccessUsage = desc.usage & (AHARDWAREBUFFER_USAGE_CPU_READ_MASK | AHARDWAREBUFFER_USAGE_CPU_WRITE_MASK);
    if ((cpuAccessUsage & AHARDWAREBUFFER_USAGE_CPU_READ_MASK) == AHARDWAREBUFFER_USAGE_CPU_READ_NEVER ||
        (cpuAccessUsage & AHARDWAREBUFFER_USAGE_CPU_WRITE_MASK) == AHARDWAREBUFFER_USAGE_CPU_WRITE_NEVER) return NULL;
    void *virtualAddr = NULL;
    if (AHardwareBuffer_lock(hardwareBuffer, cpuAccessUsage, -1, NULL, &virtualAddr) != 0 || !virtualAddr) {
        printf("Failed to lock AHardwareBuffer\\n");
        return NULL;
    }

    uint64_t byteSize = (uint64_t)desc.stride * desc.height * 4U;
    jobject buffer = (*env)->NewDirectByteBuffer(env, virtualAddr, (jlong)byteSize);
    if (!buffer) {
        AHardwareBuffer_unlock(hardwareBuffer, NULL);
        return NULL;
    }
    return buffer;
}
