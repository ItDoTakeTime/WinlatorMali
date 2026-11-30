#ifndef GLADIO_DXT3_ALPHA_H
#define GLADIO_DXT3_ALPHA_H

#include <stdint.h>
#include <string.h>

// DXT3 stores sixteen explicit 4-bit alpha values in row-major pixel order.
// Quantize to the nearest 4-bit value and pack the first pixel in the low nibble.
static inline void compressDxt3AlphaBlock(const uint8_t* rgba, uint8_t* alphaBlock) {
    memset(alphaBlock, 0, 8);
    for (int pixel = 0; pixel < 16; pixel++) {
        const uint8_t alpha = rgba[pixel * 4 + 3];
        const uint8_t alpha4 = (uint8_t)(((unsigned int)alpha * 15u + 127u) / 255u);
        alphaBlock[pixel >> 1] |= (uint8_t)(alpha4 << ((pixel & 1) * 4));
    }
}

#endif
