#ifndef GLADIO_BC_TEXTURE_LAYOUT_H
#define GLADIO_BC_TEXTURE_LAYOUT_H

#include <limits.h>
#include <stdbool.h>
#include <stdint.h>

static inline bool bcGetMipDimensions(int width, int height, int level, int* mipWidth, int* mipHeight) {
    if (width <= 0 || height <= 0 || level < 0 || !mipWidth || !mipHeight) return false;

    *mipWidth = level >= 31 ? 1 : width >> level;
    *mipHeight = level >= 31 ? 1 : height >> level;
    if (*mipWidth < 1) *mipWidth = 1;
    if (*mipHeight < 1) *mipHeight = 1;
    return true;
}

static inline bool bcIsValidCompressedSubImage(int textureWidth, int textureHeight,
                                               int xoffset, int yoffset,
                                               int width, int height) {
    if (textureWidth <= 0 || textureHeight <= 0 || xoffset < 0 || yoffset < 0 ||
        width <= 0 || height <= 0 || xoffset > textureWidth || yoffset > textureHeight ||
        width > textureWidth - xoffset || height > textureHeight - yoffset)
        return false;

    if ((xoffset & 3) != 0 || (yoffset & 3) != 0) return false;
    if ((width & 3) != 0 && xoffset + width != textureWidth) return false;
    if ((height & 3) != 0 && yoffset + height != textureHeight) return false;
    return true;
}

static inline int bcGetCompressedDataSize(int width, int height, int level, int blockBytes) {
    int mipWidth;
    int mipHeight;
    if (!bcGetMipDimensions(width, height, level, &mipWidth, &mipHeight) || blockBytes <= 0) return 0;

    uint64_t blocksX = ((uint64_t)mipWidth + 3u) / 4u;
    uint64_t blocksY = ((uint64_t)mipHeight + 3u) / 4u;
    uint64_t size = blocksX * blocksY * (uint64_t)blockBytes;
    return size > INT_MAX ? 0 : (int)size;
}

#endif
