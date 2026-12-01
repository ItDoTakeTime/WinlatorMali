#ifndef GLADIO_PIXEL_READBACK_H
#define GLADIO_PIXEL_READBACK_H

#include <stdint.h>

static inline uint8_t gd_rgba8_luminance(const uint8_t rgba[4]) {
    unsigned int luminance = 77u * rgba[0] + 150u * rgba[1] + 29u * rgba[2];
    return (uint8_t)((luminance + 128u) >> 8);
}

static inline void gd_rgba8_to_bgra8(const uint8_t rgba[4], uint8_t bgra[4]) {
    bgra[0] = rgba[2];
    bgra[1] = rgba[1];
    bgra[2] = rgba[0];
    bgra[3] = rgba[3];
}

static inline void gd_rgba8_to_packed8888(const uint8_t rgba[4], uint8_t output[4],
                                          int reverse, int bgraFormat) {
    uint32_t first = bgraFormat ? rgba[2] : rgba[0];
    uint32_t third = bgraFormat ? rgba[0] : rgba[2];
    uint32_t packed;
    if (reverse) {
        packed = first |
                 ((uint32_t)rgba[1] << 8) |
                 (third << 16) |
                 ((uint32_t)rgba[3] << 24);
    } else {
        packed = (first << 24) |
                 ((uint32_t)rgba[1] << 16) |
                 (third << 8) |
                 (uint32_t)rgba[3];
    }
    output[0] = (uint8_t)packed;
    output[1] = (uint8_t)(packed >> 8);
    output[2] = (uint8_t)(packed >> 16);
    output[3] = (uint8_t)(packed >> 24);
}

#endif
