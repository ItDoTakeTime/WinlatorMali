#ifndef GLADIO_PBO_PACK_LAYOUT_H
#define GLADIO_PBO_PACK_LAYOUT_H

#include <stdbool.h>
#include <stdint.h>
#include <limits.h>

static inline bool gd_pbo_u64_add(uint64_t a, uint64_t b, uint64_t* result) {
    if (!result || b > UINT64_MAX - a) return false;
    *result = a + b;
    return true;
}

static inline bool gd_pbo_u64_mul(uint64_t a, uint64_t b, uint64_t* result) {
    if (!result || (a != 0 && b > UINT64_MAX / a)) return false;
    *result = a * b;
    return true;
}

static inline bool gd_pbo_required_bytes_rgba8(int64_t width, int64_t height,
                                                int64_t rowLength,
                                                int64_t skipPixels,
                                                int64_t skipRows,
                                                int64_t alignment,
                                                int64_t* requiredBytes) {
    if (!requiredBytes || width <= 0 || height <= 0 || rowLength < 0 ||
        skipPixels < 0 || skipRows < 0 ||
        (alignment != 1 && alignment != 2 && alignment != 4 && alignment != 8))
        return false;

    uint64_t effectiveRowLength = rowLength > 0 ? (uint64_t)rowLength : (uint64_t)width;
    uint64_t rowBytes = 0;
    uint64_t alignedNumerator = 0;
    if (!gd_pbo_u64_mul(effectiveRowLength, 4, &rowBytes) ||
        !gd_pbo_u64_add(rowBytes, (uint64_t)alignment - 1, &alignedNumerator))
        return false;

    uint64_t rowStride = (alignedNumerator / (uint64_t)alignment) * (uint64_t)alignment;
    uint64_t skippedRowsBytes = 0;
    uint64_t skippedPixelsBytes = 0;
    uint64_t precedingRowsBytes = 0;
    uint64_t writtenRowBytes = 0;
    uint64_t total = 0;

    if (!gd_pbo_u64_mul((uint64_t)skipRows, rowStride, &skippedRowsBytes) ||
        !gd_pbo_u64_mul((uint64_t)skipPixels, 4, &skippedPixelsBytes) ||
        !gd_pbo_u64_mul((uint64_t)(height - 1), rowStride, &precedingRowsBytes) ||
        !gd_pbo_u64_mul((uint64_t)width, 4, &writtenRowBytes) ||
        !gd_pbo_u64_add(skippedRowsBytes, skippedPixelsBytes, &total) ||
        !gd_pbo_u64_add(total, precedingRowsBytes, &total) ||
        !gd_pbo_u64_add(total, writtenRowBytes, &total) ||
        total > (uint64_t)INT64_MAX)
        return false;

    *requiredBytes = (int64_t)total;
    return true;
}

#endif
