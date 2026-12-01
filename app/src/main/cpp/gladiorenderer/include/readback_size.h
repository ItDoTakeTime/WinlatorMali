#ifndef GLADIO_READBACK_SIZE_H
#define GLADIO_READBACK_SIZE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <limits.h>

static inline bool gd_checked_image_size_int(uint64_t width, uint64_t height,
                                              uint64_t depth, uint64_t channels,
                                              uint64_t bytes_per_channel,
                                              int* out_size) {
    if (!out_size || width == 0 || height == 0 || depth == 0 ||
        channels == 0 || bytes_per_channel == 0)
        return false;

    uint64_t value = width;
    if (height > (uint64_t)INT_MAX / value) return false;
    value *= height;
    if (depth > (uint64_t)INT_MAX / value) return false;
    value *= depth;
    if (channels > (uint64_t)INT_MAX / value) return false;
    value *= channels;
    if (bytes_per_channel > (uint64_t)INT_MAX / value) return false;
    value *= bytes_per_channel;

    *out_size = (int)value;
    return true;
}

static inline bool gd_checked_rgba8_readback_size(int64_t width, int64_t height,
                                                   size_t* out_size) {
    if (!out_size || width <= 0 || height <= 0) return false;
    if ((uint64_t)width > SIZE_MAX / 4u) return false;
    size_t row_size = (size_t)width * 4u;
    if ((uint64_t)height > SIZE_MAX / row_size) return false;
    *out_size = row_size * (size_t)height;
    return true;
}

#endif
