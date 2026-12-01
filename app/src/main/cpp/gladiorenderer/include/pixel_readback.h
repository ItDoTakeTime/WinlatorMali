#ifndef GLADIO_PIXEL_READBACK_H
#define GLADIO_PIXEL_READBACK_H

#include <stdint.h>

static inline uint8_t gd_rgba8_luminance(const uint8_t rgba[4]) {
    unsigned int luminance = 77u * rgba[0] + 150u * rgba[1] + 29u * rgba[2];
    return (uint8_t)((luminance + 128u) >> 8);
}

#endif
