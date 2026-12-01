#ifndef GLADIO_PIXEL_READBACK_H
#define GLADIO_PIXEL_READBACK_H

#include <stdint.h>

static inline int gd_pixel_readback_supported(unsigned int format, unsigned int type) {
    switch (format) {
        case 0x1903: /* GL_RED */
        case 0x1904: /* GL_GREEN */
        case 0x1905: /* GL_BLUE */
        case 0x1909: /* GL_LUMINANCE */
        case 0x80E0: /* GL_BGR */
            return type == 0x1401; /* GL_UNSIGNED_BYTE */
        case 0x1907: /* GL_RGB */
            return type == 0x1401 || type == 0x8363; /* UBYTE or 565 */
        case 0x80E1: /* GL_BGRA */
        case 0x1908: /* GL_RGBA */
            return type == 0x1401 || type == 0x8035 || type == 0x8367;
            /* UBYTE, 8_8_8_8, or 8_8_8_8_REV */
        default:
            return 0;
    }
}


static inline uint8_t gd_rgba8_luminance(const uint8_t rgba[4]) {
    unsigned int luminance = 77u * rgba[0] + 150u * rgba[1] + 29u * rgba[2];
    return (uint8_t)((luminance + 128u) >> 8);
}

static inline void gd_rgba8_to_rgb565(const uint8_t rgba[4], uint8_t output[2]) {
    uint16_t packed = (uint16_t)(((uint16_t)(rgba[0] >> 3) << 11) |
                                 ((uint16_t)(rgba[1] >> 2) << 5) |
                                 (uint16_t)(rgba[2] >> 3));
    output[0] = (uint8_t)packed;
    output[1] = (uint8_t)(packed >> 8);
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
