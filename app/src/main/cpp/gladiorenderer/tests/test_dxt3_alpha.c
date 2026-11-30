#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>

#define MIN(a, b) ((a) < (b) ? (a) : (b))
#include "../../winlator/include/thread_pool.h"
#include "../include/bc_decoder.h"
#include "../include/dxt3_alpha.h"

static void testDxt3AlphaNibbleOrder(void) {
    uint8_t rgba[16 * 4];
    uint8_t encoded[8];

    for (int pixel = 0; pixel < 16; pixel++) {
        rgba[pixel * 4 + 0] = 0;
        rgba[pixel * 4 + 1] = 0;
        rgba[pixel * 4 + 2] = 0;
        rgba[pixel * 4 + 3] = (uint8_t)(pixel * 17);
    }

    compressDxt3AlphaBlock(rgba, encoded);

    for (int pair = 0; pair < 8; pair++) {
        const uint8_t expected = (uint8_t)((pair * 2) | ((pair * 2 + 1) << 4));
        assert(encoded[pair] == expected);
    }
}

static void testDxt3AlphaRoundingAndExtremes(void) {
    uint8_t rgba[16 * 4] = {0};
    uint8_t encoded[8];

    rgba[3] = 0;
    rgba[7] = 8;
    rgba[11] = 127;
    rgba[15] = 128;
    rgba[19] = 136;
    rgba[23] = 254;
    rgba[27] = 255;
    memset(encoded, 0xFF, sizeof(encoded));

    compressDxt3AlphaBlock(rgba, encoded);

    assert((encoded[0] & 0x0F) == 0);
    assert((encoded[0] >> 4) == 0);
    assert((encoded[1] & 0x0F) == 7);
    assert((encoded[1] >> 4) == 8);
    assert((encoded[2] & 0x0F) == 8);
    assert((encoded[2] >> 4) == 15);
    assert((encoded[3] & 0x0F) == 15);
    for (int i = 4; i < 8; i++) assert(encoded[i] == 0);
}

static void testDxt3AlphaDecoderRoundTrip(void) {
    static const uint8_t alphaValues[16] = {
        0, 8, 127, 128, 136, 254, 255, 17,
        34, 51, 68, 85, 102, 119, 153, 238
    };
    uint8_t rgba[16 * 4] = {0};
    uint8_t compressed[16];
    uint8_t decoded[16 * 4];
    const uint8_t colorBlock[8] = {0x00, 0xF8, 0xE0, 0x07, 0, 0, 0, 0};

    for (int pixel = 0; pixel < 16; pixel++) rgba[pixel * 4 + 3] = alphaValues[pixel];
    compressDxt3AlphaBlock(rgba, compressed);
    memcpy(compressed + 8, colorBlock, sizeof(colorBlock));

    BCDecoder_decode(compressed, decoded, 4, 4, 2, true, NULL);

    for (int pixel = 0; pixel < 16; pixel++) {
        const unsigned int alpha4 = ((unsigned int)alphaValues[pixel] * 15u + 127u) / 255u;
        assert(decoded[pixel * 4 + 3] == alpha4 * 17u);
    }
}

int main(void) {
    testDxt3AlphaNibbleOrder();
    testDxt3AlphaRoundingAndExtremes();
    testDxt3AlphaDecoderRoundTrip();
    puts("DXT3 alpha tests passed");
    return 0;
}
