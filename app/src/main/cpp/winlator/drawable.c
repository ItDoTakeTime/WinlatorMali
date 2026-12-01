#include <jni.h>
#include <string.h>
#include <stdint.h>
#include <malloc.h>
#include <stdbool.h>
#include <stdlib.h>
#include <math.h>
#include <android/bitmap.h>
#include <android/hardware_buffer.h>
#include <android/log.h>

#define WHITE 0xffffff
#define BLACK 0x000000
#define printf(...) __android_log_print(ANDROID_LOG_DEBUG, "System.out", __VA_ARGS__);

enum GCFunction {GCF_CLEAR, GCF_AND, GCF_AND_REVERSE, GCF_COPY, GCF_AND_INVERTED, GCF_NO_OP, GCF_XOR, GCF_OR, GCF_NOR, GCF_EQUIV, GCF_INVERT, GCF_OR_REVERSE, GCF_COPY_INVERTED, GCF_OR_INVERTED, GCF_NAND, GCF_SET};

static int packColor(int8_t r, int8_t g, int8_t b) {
    return ((r & 0xff) << 16) | ((g & 0xff) << 8) | (b & 0xff);
}

static void unpackColor(int color, uint8_t *rgba) {
    rgba[2] = (color >> 16) & 255;
    rgba[1] = (color >> 8) & 255;
    rgba[0] = color & 255;
    rgba[3] = 255;
}

static int8_t getBit(uint8_t *line, int x) {
    uint8_t mask = (1 << (x & 7));
    line += (x >> 3);
    return (*line & mask) ? 1 : 0;
}

static int getBitmapBytePad(int width) {
    return ((width + 32 - 1) >> 5) << 2;
}

static bool validRgbaRegion(jlong capacity, int x, int y, int width, int height, int stride) {
    if (capacity < 0 || x < 0 || y < 0 || width <= 0 || height <= 0 || stride <= 0) return false;
    if ((int64_t)x + width > stride) return false;
    int64_t lastPixel = (int64_t)(y + (int64_t)height - 1) * stride + x + width;
    return lastPixel >= 0 && lastPixel <= capacity / 4;
}

static int setPixelOp(int srcColor, int dstColor, enum GCFunction gcFunction) {
    switch (gcFunction) {
        case GCF_CLEAR:
            return BLACK;
        case GCF_AND:
            return srcColor & dstColor;
        case GCF_AND_REVERSE:
            return srcColor & ~dstColor;
        case GCF_COPY:
            return srcColor;
        case GCF_AND_INVERTED:
            return ~srcColor & dstColor;
        case GCF_XOR:
            return srcColor ^ dstColor;
        case GCF_OR:
            return srcColor | dstColor;
        case GCF_NOR:
            return ~srcColor & ~dstColor;
        case GCF_EQUIV:
            return ~srcColor ^ dstColor;
        case GCF_INVERT:
            return ~dstColor;
        case GCF_OR_REVERSE:
            return srcColor | ~dstColor;
        case GCF_COPY_INVERTED:
            return ~srcColor;
        case GCF_OR_INVERTED:
            return ~srcColor | dstColor;
        case GCF_NAND:
            return ~srcColor | ~dstColor;
        case GCF_SET:
            return WHITE;
        case GCF_NO_OP:
        default:
            return dstColor;
    }
}

JNIEXPORT void JNICALL
Java_com_winlator_cmod_xserver_Drawable_drawBitmap(JNIEnv *env, jclass obj,
                                              jshort width, jshort height, jobject srcData,
                                              jshort dstStride, jobject dstData) {
    uint8_t *srcDataAddr = (*env)->GetDirectBufferAddress(env, srcData);
    uint8_t *dstDataAddr = (*env)->GetDirectBufferAddress(env, dstData);
    jlong srcLength = (*env)->GetDirectBufferCapacity(env, srcData);
    jlong dstLength = (*env)->GetDirectBufferCapacity(env, dstData);
    if (!srcDataAddr || !dstDataAddr || srcX < 0 || srcY < 0 ||
        width <= 0 || height <= 0 || totalWidth <= 0 ||
        (int64_t)srcX + width > totalWidth || dstStride < width ||
        srcLength < 0 || dstLength < 0 ||
        (int64_t)getBitmapBytePad(totalWidth) * ((int64_t)srcY + height) > srcLength ||
        !validRgbaRegion(dstLength, 0, 0, width, height, dstStride)) {
        printf("Rejected invalid drawBitmap buffer region\\n");
        return;
    }
    int sourceStride = getBitmapBytePad(totalWidth);
    for (int y = 0; y < height; y++) {
        int *dst = (int *)dstDataAddr + (int64_t)y * dstStride;
        const uint8_t *src = srcDataAddr + (int64_t)(srcY + y) * sourceStride;
        for (int x = 0; x < width; x++) {
            dst[x] = getBit((uint8_t *)src, srcX + x) ? WHITE : BLACK;
        }
    }
}

JNIEXPORT void JNICALL
Java_com_winlator_cmod_xserver_Drawable_copyArea(JNIEnv *env, jclass obj, jshort srcX,
                                            jshort srcY, jshort dstX, jshort dstY,
                                            jshort width, jshort height, jshort srcStride,
                                            jshort dstStride, jobject srcData,
                                            jobject dstData) {
    uint8_t *srcDataAddr = (*env)->GetDirectBufferAddress(env, srcData);
    uint8_t *dstDataAddr = (*env)->GetDirectBufferAddress(env, dstData);
    jlong srcLength = (*env)->GetDirectBufferCapacity(env, srcData);
    jlong dstLength = (*env)->GetDirectBufferCapacity(env, dstData);
    if (!srcDataAddr || !dstDataAddr ||
        !validRgbaRegion(srcLength, srcX, srcY, width, height, srcStride) ||
        !validRgbaRegion(dstLength, dstX, dstY, width, height, dstStride)) {
        printf("Rejected invalid copyArea buffer region\\n");
        return;
    }
    bool sameBuffer = srcDataAddr == dstDataAddr;
    int startY = sameBuffer && dstY > srcY ? height - 1 : 0;
    int endY = sameBuffer && dstY > srcY ? -1 : height;
    int stepY = sameBuffer && dstY > srcY ? -1 : 1;
    size_t copyAmount = (size_t)width * 4;
    for (int y = startY; y != endY; y += stepY) {
        memmove(dstDataAddr + ((int64_t)(dstY + y) * dstStride + dstX) * 4,
                srcDataAddr + ((int64_t)(srcY + y) * srcStride + srcX) * 4, copyAmount);
    }
}

JNIEXPORT void JNICALL
Java_com_winlator_cmod_xserver_Drawable_copyAreaOp(JNIEnv *env, jclass obj, jshort srcX,
                                              jshort srcY, jshort dstX, jshort dstY,
                                              jshort width, jshort height, jshort srcStride,
                                              jshort dstStride, jobject srcData,
                                              jobject dstData, int gcFunction) {
    uint8_t *srcDataAddr = (*env)->GetDirectBufferAddress(env, srcData);
    uint8_t *dstDataAddr = (*env)->GetDirectBufferAddress(env, dstData);
    jlong srcLength = (*env)->GetDirectBufferCapacity(env, srcData);
    jlong dstLength = (*env)->GetDirectBufferCapacity(env, dstData);
    if (!srcDataAddr || !dstDataAddr ||
        !validRgbaRegion(srcLength, srcX, srcY, width, height, srcStride) ||
        !validRgbaRegion(dstLength, dstX, dstY, width, height, dstStride) ||
        gcFunction < GCF_CLEAR || gcFunction > GCF_SET) {
        printf("Rejected invalid copyAreaOp buffer region\\n");
        return;
    }
    for (int y = 0; y < height; y++) for (int x = 0; x < width; x++) {
        int64_t i = ((int64_t)(srcY + y) * srcStride + srcX + x) * 4;
        int64_t j = ((int64_t)(dstY + y) * dstStride + dstX + x) * 4;
        int srcColor = (srcDataAddr[i] << 16) | (srcDataAddr[i+1] << 8) | srcDataAddr[i+2];
        int dstColor = (dstDataAddr[j] << 16) | (dstDataAddr[j+1] << 8) | dstDataAddr[j+2];
        dstColor = setPixelOp(srcColor, dstColor, gcFunction);
        dstDataAddr[j] = (dstColor >> 16) & 0xff;
        dstDataAddr[j+1] = (dstColor >> 8) & 0xff;
        dstDataAddr[j+2] = dstColor & 0xff;
    }
}

JNIEXPORT void JNICALL
Java_com_winlator_cmod_xserver_Drawable_fillRect(JNIEnv *env, jclass obj, jshort x, jshort y,
                                            jshort width, jshort height, jint color, jshort stride,
                                            jobject data) {
    uint8_t *dataAddr = (*env)->GetDirectBufferAddress(env, data);
    jlong capacity = (*env)->GetDirectBufferCapacity(env, data);
    if (!dataAddr || !validRgbaRegion(capacity, x, y, width, height, stride)) {
        printf("Rejected invalid fillRect buffer region\\n");
        return;
    }
    uint8_t rgba[4];
    unpackColor(color, rgba);
    for (int row = 0; row < height; row++) {
        uint8_t *dst = dataAddr + ((int64_t)(y + row) * stride + x) * 4;
        for (int col = 0; col < width; col++) memcpy(dst + (int64_t)col * 4, rgba, 4);
    }
}

JNIEXPORT void JNICALL
Java_com_winlator_cmod_xserver_Drawable_drawLine(JNIEnv *env, jclass obj, jshort x0, jshort y0,
                                            jshort x1, jshort y1, jint color, jshort lineWidth,
                                            jshort stride, jobject data) {
    uint8_t *dataAddr = (*env)->GetDirectBufferAddress(env, data);
    jlong capacity = (*env)->GetDirectBufferCapacity(env, data);
    if (!dataAddr || lineWidth <= 0 || stride <= 0 ||
        x0 < 0 || y0 < 0 || x1 < 0 || y1 < 0 ||
        (int64_t)(x0 > x1 ? x0 : x1) + lineWidth > stride ||
        !validRgbaRegion(capacity, 0, y0 < y1 ? y0 : y1,
                         (x0 > x1 ? x0 : x1) + lineWidth,
                         (y0 > y1 ? y0 : y1) - (y0 < y1 ? y0 : y1) + 1,
                         stride)) {
        printf("Rejected invalid drawLine buffer region\\n");
        return;
    }
    int dx = abs(x1 - x0), dy = -abs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int error = dx + dy;
    uint8_t rgba[4];
    unpackColor(color, rgba);
    for (;;) {
        for (int i = 0; i < lineWidth; i++) {
            uint8_t *dst = dataAddr + ((int64_t)y0 * stride + x0 + i) * 4;
            memcpy(dst, rgba, 4);
        }
        if (x0 == x1 && y0 == y1) break;
        int twice = error * 2;
        if (twice >= dy) { error += dy; x0 += sx; }
        if (twice <= dx) { error += dx; y0 += sy; }
    }
}

JNIEXPORT void JNICALL
Java_com_winlator_cmod_xserver_Drawable_drawAlphaMaskedBitmap(JNIEnv *env, jclass obj,
                                                          jbyte foreRed, jbyte foreGreen,
                                                          jbyte foreBlue, jbyte backRed,
                                                          jbyte backGreen, jbyte backBlue,
                                                          jobject srcData, jshort srcStride,
                                                          jobject maskData, jshort maskStride,
                                                          jshort width, jshort height,
                                                          jshort dstStride, jobject dstData) {
    int *srcDataAddr = (*env)->GetDirectBufferAddress(env, srcData);
    int *maskDataAddr = (*env)->GetDirectBufferAddress(env, maskData);
    int *dstDataAddr = (*env)->GetDirectBufferAddress(env, dstData);

    if (!srcDataAddr || !maskDataAddr || !dstDataAddr) {
        printf("Error: NULL buffer address in drawAlphaMaskedBitmap\n");
        return;
    }

    int foreColor = packColor(foreRed, foreGreen, foreBlue);
    int backColor = packColor(backRed, backGreen, backBlue);

    for (int16_t y = 0; y < height; y++) {
        int rowStart = y * dstStride;
        int srcStart = y * srcStride;
        int maskStart = y * maskStride;
        for (int16_t x = 0; x < width; x++) {
            int srcIdx = x + srcStart;
            int dstIdx = x + rowStart;
            int maskIdx = x + maskStart;
            dstDataAddr[dstIdx] = maskDataAddr[maskIdx] == WHITE ? (srcDataAddr[srcIdx] == WHITE ? foreColor : backColor) | 0xff000000 : 0x00000000;
        }
    }
}

JNIEXPORT void JNICALL
Java_com_winlator_cmod_xserver_Drawable_fromBitmap(JNIEnv *env, jclass obj, jobject bitmap,
                                              jobject data) {
    char *dataAddr = (*env)->GetDirectBufferAddress(env, data);

    if (!dataAddr) {
        printf("Error: NULL buffer address in fromBitmap\n");
        return;
    }

    AndroidBitmapInfo info;
    uint8_t *pixels;

    if (AndroidBitmap_getInfo(env, bitmap, &info) < 0) {
        printf("Error: Failed to get bitmap info in fromBitmap\n");
        return;
    }
    if (AndroidBitmap_lockPixels(env, bitmap, (void**)&pixels) < 0) {
        printf("Error: Failed to lock bitmap pixels in fromBitmap\n");
        return;
    }

    memcpy(dataAddr, pixels, info.width * info.height * 4);

    AndroidBitmap_unlockPixels(env, bitmap);
}

JNIEXPORT void JNICALL
Java_com_winlator_cmod_xserver_Pixmap_toBitmap(JNIEnv *env, jclass obj, jobject colorData,
                                          jobject maskData, jobject bitmap) {
    char *colorDataAddr = (*env)->GetDirectBufferAddress(env, colorData);
    char *maskDataAddr = maskData ? (*env)->GetDirectBufferAddress(env, maskData) : NULL;

    if (!colorDataAddr) {
        printf("Error: NULL color data address in toBitmap\n");
        return;
    }

    AndroidBitmapInfo info;
    uint8_t *pixels;

    if (AndroidBitmap_getInfo(env, bitmap, &info) < 0) {
        printf("Error: Failed to get bitmap info in toBitmap\n");
        return;
    }
    if (AndroidBitmap_lockPixels(env, bitmap, (void**)&pixels) < 0) {
        printf("Error: Failed to lock bitmap pixels in toBitmap\n");
        return;
    }

    for (int i = 0, size = info.width * info.height * 4; i < size; i += 4) {
        pixels[i+2] = colorDataAddr[i+0];
        pixels[i+1] = colorDataAddr[i+1];
        pixels[i+0] = colorDataAddr[i+2];
        pixels[i+3] = maskDataAddr ? maskDataAddr[i+0] : colorDataAddr[i+3];
    }

    AndroidBitmap_unlockPixels(env, bitmap);
}

JNIEXPORT jlong JNICALL
Java_com_winlator_cmod_xserver_Drawable_allocate(JNIEnv *env, jobject obj, jint width, jint height, jint format) {
    AHardwareBuffer *ahb;
    AHardwareBuffer_Desc desc = {
        .width = (uint32_t)width,
        .height = (uint32_t)height,
        .layers = 1,
        .format = format == 5 ? 5 : AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM,
        .usage = AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE | AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT | AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN | AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN | AHARDWAREBUFFER_USAGE_COMPOSER_OVERLAY,
    };
    
    int ret = AHardwareBuffer_allocate(&desc, &ahb);
    if (ret != 0) return 0;
    
    AHardwareBuffer_Desc outDesc;
    AHardwareBuffer_describe(ahb, &outDesc);
    jclass cls = (*env)->GetObjectClass(env, obj);
    jfieldID strideField = (*env)->GetFieldID(env, cls, "stride", "S");
    if (strideField) {
        (*env)->SetShortField(env, obj, strideField, (jshort)outDesc.stride);
    }
    
    return (jlong)ahb;
}

JNIEXPORT jobject JNICALL
Java_com_winlator_cmod_xserver_Drawable_lockBuffer(JNIEnv *env, jclass obj, jlong ahb) {
    if (!ahb) return NULL;
    void *addr;
    AHardwareBuffer_Desc outDesc;
    AHardwareBuffer_describe((AHardwareBuffer *)ahb, &outDesc);
    int ret = AHardwareBuffer_lock((AHardwareBuffer *)ahb, AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN | AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN, -1, NULL, &addr);
    if (ret != 0) return NULL;
    return (*env)->NewDirectByteBuffer(env, addr, outDesc.stride * outDesc.height * 4);
}

JNIEXPORT void JNICALL
Java_com_winlator_cmod_xserver_Drawable_unlockBuffer(JNIEnv *env, jclass obj, jlong ahb) {
    if (ahb) {
        AHardwareBuffer_unlock((AHardwareBuffer *)ahb, NULL);
    }
}