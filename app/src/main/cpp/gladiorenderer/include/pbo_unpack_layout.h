#ifndef GLADIO_PBO_UNPACK_LAYOUT_H
#define GLADIO_PBO_UNPACK_LAYOUT_H

#include "pbo_pack_layout.h"

static inline bool gd_pbo_required_bytes(int64_t width, int64_t height,
                                        int64_t depth, int64_t rowLength,
                                        int64_t imageHeight, int64_t skipPixels,
                                        int64_t skipRows, int64_t skipImages,
                                        int64_t alignment, int64_t bytesPerPixel,
                                        int64_t* requiredBytes) {
    if (!requiredBytes || width <= 0 || height <= 0 || depth <= 0 ||
        rowLength < 0 || imageHeight < 0 || skipPixels < 0 ||
        skipRows < 0 || skipImages < 0 || bytesPerPixel <= 0 ||
        (alignment != 1 && alignment != 2 && alignment != 4 && alignment != 8))
        return false;

    uint64_t effectiveRowLength = rowLength > 0 ? (uint64_t)rowLength : (uint64_t)width;
    uint64_t effectiveImageHeight = imageHeight > 0 ? (uint64_t)imageHeight : (uint64_t)height;
    uint64_t rowBytes = 0;
    uint64_t alignedNumerator = 0;
    if (!gd_pbo_u64_mul(effectiveRowLength, (uint64_t)bytesPerPixel, &rowBytes) ||
        !gd_pbo_u64_add(rowBytes, (uint64_t)alignment - 1, &alignedNumerator))
        return false;

    uint64_t rowStride = (alignedNumerator / (uint64_t)alignment) * (uint64_t)alignment;
    uint64_t imageStride = 0;
    uint64_t skippedImagesBytes = 0;
    uint64_t skippedRowsBytes = 0;
    uint64_t skippedPixelsBytes = 0;
    uint64_t precedingImagesBytes = 0;
    uint64_t precedingRowsBytes = 0;
    uint64_t writtenRowBytes = 0;
    uint64_t total = 0;

    if (!gd_pbo_u64_mul(effectiveImageHeight, rowStride, &imageStride) ||
        !gd_pbo_u64_mul((uint64_t)skipImages, imageStride, &skippedImagesBytes) ||
        !gd_pbo_u64_mul((uint64_t)skipRows, rowStride, &skippedRowsBytes) ||
        !gd_pbo_u64_mul((uint64_t)skipPixels, (uint64_t)bytesPerPixel, &skippedPixelsBytes) ||
        !gd_pbo_u64_mul((uint64_t)(depth - 1), imageStride, &precedingImagesBytes) ||
        !gd_pbo_u64_mul((uint64_t)(height - 1), rowStride, &precedingRowsBytes) ||
        !gd_pbo_u64_mul((uint64_t)width, (uint64_t)bytesPerPixel, &writtenRowBytes) ||
        !gd_pbo_u64_add(skippedImagesBytes, skippedRowsBytes, &total) ||
        !gd_pbo_u64_add(total, skippedPixelsBytes, &total) ||
        !gd_pbo_u64_add(total, precedingImagesBytes, &total) ||
        !gd_pbo_u64_add(total, precedingRowsBytes, &total) ||
        !gd_pbo_u64_add(total, writtenRowBytes, &total) ||
        total > (uint64_t)INT64_MAX)
        return false;

    *requiredBytes = (int64_t)total;
    return true;
}

#endif
