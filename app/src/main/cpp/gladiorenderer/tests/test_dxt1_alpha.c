#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>

#define MIN(a, b) ((a) < (b) ? (a) : (b))
#include "../../winlator/include/thread_pool.h"
#include "../include/bc_decoder.h"
#include "../include/dxt1_alpha.h"

static uint32_t readIndices(const uint8_t* block) {
    return (uint32_t)block[4] |
        ((uint32_t)block[5] << 8) |
        ((uint32_t)block[6] << 16) |
        ((uint32_t)block[7] << 24);
}

static void testTransparentPixelsUseIndexThree(void) {
    uint8_t rgba[16 * 4];
    const uint8_t opaqueBlock[8] = {0x00, 0xF8, 0xE0, 0x07, 0, 0, 0, 0};
    uint8_t encoded[8];

    for (int pixel = 0; pixel < 16; pixel++) {
        rgba[pixel * 4 + 0] = 255;
        rgba[pixel * 4 + 1] = 0;
        rgba[pixel * 4 + 2] = 0;
        rgba[pixel * 4 + 3] = 255;
    }
    rgba[3] = 127;
    rgba[7] = 128;

    compressDxt1AlphaBlock(rgba, opaqueBlock, encoded);

    const uint16_t color0 = dxt1Read565(encoded, 0);
    const uint16_t color1 = dxt1Read565(encoded, 2);
    const uint32_t indices = readIndices(encoded);

    assert(color0 <= color1);
    assert((indices & 3u) == 3u);
    assert(((indices >> 2) & 3u) != 3u);
    for (int pixel = 2; pixel < 16; pixel++) {
        assert(((indices >> (pixel * 2)) & 3u) != 3u);
    }

    uint8_t decoded[16 * 4];
    BCDecoder_decode(encoded, decoded, 4, 4, 1, false, NULL);
    assert(decoded[3] == 0);
    for (int pixel = 1; pixel < 16; pixel++) assert(decoded[pixel * 4 + 3] == 255);
}

static void testOpaqueBlocksRemainFourColor(void) {
    uint8_t rgba[16 * 4];
    const uint8_t opaqueBlock[8] = {0x00, 0xF8, 0xE0, 0x07, 0x1B, 0xE4, 0x1B, 0xE4};
    uint8_t encoded[8];

    for (int pixel = 0; pixel < 16; pixel++) {
        rgba[pixel * 4 + 0] = (uint8_t)(pixel * 13);
        rgba[pixel * 4 + 1] = (uint8_t)(pixel * 7);
        rgba[pixel * 4 + 2] = (uint8_t)(pixel * 3);
        rgba[pixel * 4 + 3] = 255;
    }

    compressDxt1AlphaBlock(rgba, opaqueBlock, encoded);
    assert(memcmp(encoded, opaqueBlock, sizeof(encoded)) == 0);
}

int main(void) {
    testTransparentPixelsUseIndexThree();
    testOpaqueBlocksRemainFourColor();
    puts("DXT1 alpha tests passed");
    return 0;
}
