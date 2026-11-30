#ifndef GLADIO_DXT1_ALPHA_H
#define GLADIO_DXT1_ALPHA_H

#include <stdint.h>
#include <string.h>

static inline uint16_t dxt1Read565(const uint8_t* block, int offset) {
    return (uint16_t)((uint16_t)block[offset] | ((uint16_t)block[offset + 1] << 8));
}

static inline void dxt1Write565(uint8_t* block, int offset, uint16_t value) {
    block[offset] = (uint8_t)value;
    block[offset + 1] = (uint8_t)(value >> 8);
}

static inline void dxt1Expand565(uint16_t value, uint8_t* color) {
    color[0] = (uint8_t)(((value & 0x001Fu) << 3) | ((value & 0x001Cu) >> 2));
    color[1] = (uint8_t)(((value & 0x07E0u) >> 3) | ((value & 0x0600u) >> 9));
    color[2] = (uint8_t)(((value & 0xF800u) >> 8) | ((value & 0xE000u) >> 13));
}

static inline int dxt1ColorDistance(const uint8_t* a, const uint8_t* b) {
    const int red = (int)a[0] - (int)b[0];
    const int green = (int)a[1] - (int)b[1];
    const int blue = (int)a[2] - (int)b[2];
    return red * red + green * green + blue * blue;
}

// Convert an opaque BC1 color block to BC1's three-color transparent mode.
// Alpha values below 128 map to index 3; opaque pixels choose the nearest
// of the two endpoints and their 1:1 interpolated midpoint.
static inline void compressDxt1AlphaBlock(const uint8_t* rgba, const uint8_t* opaqueBlock, uint8_t* output) {
    int hasTransparentPixel = 0;
    for (int pixel = 0; pixel < 16; pixel++) {
        if (rgba[pixel * 4 + 3] < 128) {
            hasTransparentPixel = 1;
            break;
        }
    }

    if (!hasTransparentPixel) {
        memcpy(output, opaqueBlock, 8);
        return;
    }

    uint16_t color0 = dxt1Read565(opaqueBlock, 0);
    uint16_t color1 = dxt1Read565(opaqueBlock, 2);
    if (color0 > color1) {
        const uint16_t temporary = color0;
        color0 = color1;
        color1 = temporary;
    }

    uint8_t palette[3][3];
    dxt1Expand565(color0, palette[0]);
    dxt1Expand565(color1, palette[1]);
    for (int channel = 0; channel < 3; channel++) {
        palette[2][channel] = (uint8_t)(((unsigned int)palette[0][channel] + palette[1][channel]) / 2u);
    }

    uint32_t indices = 0;
    for (int pixel = 0; pixel < 16; pixel++) {
        unsigned int index = 3;
        if (rgba[pixel * 4 + 3] >= 128) {
            int bestDistance = dxt1ColorDistance(rgba + pixel * 4, palette[0]);
            for (unsigned int candidate = 1; candidate < 3; candidate++) {
                const int distance = dxt1ColorDistance(rgba + pixel * 4, palette[candidate]);
                if (distance < bestDistance) {
                    bestDistance = distance;
                    index = candidate;
                }
            }
        }
        indices |= index << (pixel * 2);
    }

    dxt1Write565(output, 0, color0);
    dxt1Write565(output, 2, color1);
    output[4] = (uint8_t)indices;
    output[5] = (uint8_t)(indices >> 8);
    output[6] = (uint8_t)(indices >> 16);
    output[7] = (uint8_t)(indices >> 24);
}

#endif
