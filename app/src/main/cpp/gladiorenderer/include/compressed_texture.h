#ifndef GLADIO_COMPRESSED_TEXTURE_H
#define GLADIO_COMPRESSED_TEXTURE_H

#include "gladio.h"
#include "thread_pool.h"
#include "bc_texture_layout.h"

static inline int getCompressedTextureBlockBytes(uint32_t format) {
    switch (format) {
        case GL_COMPRESSED_RGB_S3TC_DXT1_EXT:
        case GL_COMPRESSED_RGBA_S3TC_DXT1_EXT:
            return 8;
        case GL_COMPRESSED_RGBA_S3TC_DXT3_EXT:
        case GL_COMPRESSED_RGBA_S3TC_DXT5_EXT:
            return 16;
        default:
            return 0;
    }
}

static inline int getCompressedImageSize(uint32_t format, int width, int height, int level) {
    int blockBytes = getCompressedTextureBlockBytes(format);
    return blockBytes ? bcGetCompressedDataSize(width, height, level, blockBytes) : 0;
}

extern void compressTexImage2D(uint32_t format, int width, int height, void* imageData, void* compressedData);
extern void* decompressTexImage2D(uint32_t format, int width, int height, int imageSize, const void* imageData, ThreadPool* threadPool, GLenum* error);

#endif
