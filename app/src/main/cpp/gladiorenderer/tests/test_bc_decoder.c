#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MIN(a, b) ((a) < (b) ? (a) : (b))
#include "../../winlator/include/thread_pool.h"
#include "../include/bc_decoder.h"

static void fillBc4Blocks(uint8_t* data, int blockCount, uint8_t firstValue) {
    for (int i = 0; i < blockCount; i++) {
        uint8_t* block = data + i * 8;
        block[0] = (uint8_t)(firstValue + i);
        block[1] = 0;
        memset(block + 2, 0, 6);
    }
}

static void testBc4UsesEightByteBlocks(void) {
    const int width = 8;
    const int height = 4;
    uint8_t compressed[16];
    uint8_t output[width * height * 4];
    memset(output, 0, sizeof(output));
    fillBc4Blocks(compressed, 2, 10);

    BCDecoder_decode(compressed, output, width, height, 4, true, NULL);

    assert(output[0] == 10);
    assert(output[4 * 4] == 11);
}

static void testWidthBeyondUint16(void) {
    const int width = 65536;
    const int height = 1;
    const int blockCount = width / 4;
    uint8_t* compressed = calloc((size_t)blockCount, 8);
    uint8_t* output = calloc((size_t)width, 4);
    assert(compressed && output);
    fillBc4Blocks(compressed, blockCount, 1);

    BCDecoder_decode(compressed, output, width, height, 4, true, NULL);

    assert(output[0] == 1);
    assert(output[(size_t)(width - 4) * 4] == (uint8_t)(1 + blockCount - 1));
    free(compressed);
    free(output);
}

static void testHeightBeyondUint16(void) {
    const int width = 1;
    const int height = 65536;
    const int blockCount = height / 4;
    uint8_t* compressed = calloc((size_t)blockCount, 8);
    uint8_t* output = calloc((size_t)width * height, 4);
    assert(compressed && output);
    fillBc4Blocks(compressed, blockCount, 1);

    BCDecoder_decode(compressed, output, width, height, 4, true, NULL);

    assert(output[0] == 1);
    assert(output[(size_t)(height - 1) * 4] == (uint8_t)(1 + blockCount - 1));
    free(compressed);
    free(output);
}

static void testBc4OutputChannelsInitialized(void) {
    uint8_t compressed[8] = {25, 0, 0, 0, 0, 0, 0, 0};
    uint8_t output[4 * 4 * 4];
    memset(output, 0xCD, sizeof(output));
    BCDecoder_decode(compressed, output, 4, 4, 4, true, NULL);
    for (int pixel = 0; pixel < 16; pixel++) {
        assert(output[pixel * 4 + 1] == 0);
        assert(output[pixel * 4 + 2] == 0);
        assert(output[pixel * 4 + 3] == 255);
    }
}

static void testBc5OutputChannelsInitialized(void) {
    uint8_t compressed[16] = {40, 0, 0, 0, 0, 0, 0, 0, 80, 0, 0, 0, 0, 0, 0, 0};
    uint8_t output[4 * 4 * 4];
    memset(output, 0xCD, sizeof(output));
    BCDecoder_decode(compressed, output, 4, 4, 5, true, NULL);
    assert(output[0] == 40);
    assert(output[1] == 80);
    for (int pixel = 0; pixel < 16; pixel++) {
        assert(output[pixel * 4 + 2] == 0);
        assert(output[pixel * 4 + 3] == 255);
    }
}


static void testBc5PartialBlockDimensions(void) {
    const int width = 3;
    const int height = 2;
    uint8_t compressed[16] = {90, 0, 0, 0, 0, 0, 0, 0, 120, 0, 0, 0, 0, 0, 0, 0};
    uint8_t output[width * height * 4];
    memset(output, 0xCD, sizeof(output));

    BCDecoder_decode(compressed, output, width, height, 5, true, NULL);

    for (int pixel = 0; pixel < width * height; pixel++) {
        assert(output[pixel * 4] == 90);
        assert(output[pixel * 4 + 1] == 120);
        assert(output[pixel * 4 + 2] == 0);
        assert(output[pixel * 4 + 3] == 255);
    }
}


static void testBc4NonAlignedMultiBlockGrid(void) {
    const int width = 5;
    const int height = 5;
    const int blockCount = 4;
    uint8_t compressed[blockCount * 8];
    uint8_t output[width * height * 4];
    fillBc4Blocks(compressed, blockCount, 30);
    memset(output, 0xCD, sizeof(output));

    BCDecoder_decode(compressed, output, width, height, 4, true, NULL);

    assert(output[0] == 30);
    assert(output[(size_t)(width - 1) * 4] == 31);
    assert(output[(size_t)(height - 1) * width * 4] == 32);
    assert(output[(size_t)(height - 1) * width * 4 + (width - 1) * 4] == 33);
    for (int pixel = 0; pixel < width * height; pixel++) {
        assert(output[pixel * 4 + 1] == 0);
        assert(output[pixel * 4 + 2] == 0);
        assert(output[pixel * 4 + 3] == 255);
    }
}

static void testSignedBc4EndpointBytes(void) {
    uint8_t compressed[8] = {0x80, 0x7F, 0, 0, 0, 0, 0, 0};
    uint8_t output[4 * 4 * 4];
    memset(output, 0, sizeof(output));
    BCDecoder_decode(compressed, output, 4, 4, 4, false, NULL);
    for (int pixel = 0; pixel < 16; pixel++) {
        assert(output[pixel * 4] == 0x80);
        assert(output[pixel * 4 + 1] == 0);
        assert(output[pixel * 4 + 2] == 0);
        assert(output[pixel * 4 + 3] == 255);
    }
}

static void testSignedBc4NegativeInterpolation(void) {
    uint64_t block = 0xE2F6u;
    uint8_t compressed[8];
    uint8_t output[4 * 4 * 4];

    for (int pixel = 0; pixel < 16; pixel++) {
        block |= 2ull << (16 + pixel * 3);
    }
    memcpy(compressed, &block, sizeof(compressed));
    memset(output, 0, sizeof(output));

    BCDecoder_decode(compressed, output, 4, 4, 4, false, NULL);

    // SwiftShader's BC4_SNORM interpolation: (6 * -10 + -30) / 7 = -12.
    for (int pixel = 0; pixel < 16; pixel++) assert(output[pixel * 4] == (uint8_t)-12);
}

static void testSignedBc5EndpointBytes(void) {
    uint8_t compressed[16] = {0x81, 0x7F, 0, 0, 0, 0, 0, 0, 0xFE, 0x7F, 0, 0, 0, 0, 0, 0};
    uint8_t output[4 * 4 * 4];
    memset(output, 0, sizeof(output));
    BCDecoder_decode(compressed, output, 4, 4, 5, false, NULL);
    for (int pixel = 0; pixel < 16; pixel++) {
        assert(output[pixel * 4] == 0x81);
        assert(output[pixel * 4 + 1] == 0xFE);
        assert(output[pixel * 4 + 2] == 0);
        assert(output[pixel * 4 + 3] == 255);
    }
}

static void testParallelBc4MatchesSerial(void) {
    const int width = 9;
    const int height = 256;
    const int blockColumns = (width + 3) / 4;
    const int blockRows = (height + 3) / 4;
    const size_t compressedSize = (size_t)blockColumns * blockRows * 8;
    uint8_t* compressed = malloc(compressedSize);
    uint8_t* serial = malloc((size_t)width * height * 4);
    uint8_t* parallel = malloc((size_t)width * height * 4);
    assert(compressed && serial && parallel);
    for (int i = 0; i < blockColumns * blockRows; i++) {
        uint8_t* block = compressed + (size_t)i * 8;
        block[0] = (uint8_t)(i % 200 + 20);
        block[1] = 0;
        memset(block + 2, 0, 6);
    }
    BCDecoder_decode(compressed, serial, width, height, 4, true, NULL);
    ThreadPool* pool = ThreadPool_init(4);
    assert(pool);
    for (int iteration = 0; iteration < 64; iteration++) {
        memset(parallel, 0xA5, (size_t)width * height * 4);
        BCDecoder_decode(compressed, parallel, width, height, 4, true, pool);
        assert(memcmp(serial, parallel, (size_t)width * height * 4) == 0);
    }
    ThreadPool_destroy(pool);
    free(compressed);
    free(serial);
    free(parallel);
}

static void testParallelBc5MatchesSerial(void) {
    const int width = 7;
    const int height = 132;
    const int blockColumns = (width + 3) / 4;
    const int blockRows = (height + 3) / 4;
    const size_t compressedSize = (size_t)blockColumns * blockRows * 16;
    const size_t outputSize = (size_t)width * height * 4;
    uint8_t* compressed = malloc(compressedSize);
    uint8_t* serial = malloc(outputSize);
    uint8_t* parallel = malloc(outputSize);
    assert(compressed && serial && parallel);

    for (int i = 0; i < blockColumns * blockRows; i++) {
        uint8_t* block = compressed + (size_t)i * 16;
        block[0] = (uint8_t)(i % 180 + 30);
        block[1] = 0;
        memset(block + 2, (uint8_t)(i & 0xFF), 6);
        block[8] = (uint8_t)(i % 160 + 50);
        block[9] = 0;
        memset(block + 10, (uint8_t)((i * 3) & 0xFF), 6);
    }

    BCDecoder_decode(compressed, serial, width, height, 5, true, NULL);
    ThreadPool* pool = ThreadPool_init(4);
    assert(pool);
    for (int iteration = 0; iteration < 64; iteration++) {
        memset(parallel, 0xA5, outputSize);
        BCDecoder_decode(compressed, parallel, width, height, 5, true, pool);
        assert(memcmp(serial, parallel, outputSize) == 0);
    }

    ThreadPool_destroy(pool);
    free(compressed);
    free(serial);
    free(parallel);
}

static void testUnalignedCompressedSources(void) {
    _Alignas(8) uint8_t aligned[64];
    uint8_t unaligned[65];
    uint8_t expected[8 * 8 * 4];
    uint8_t actual[8 * 8 * 4];

    for (int i = 0; i < 64; i++) aligned[i] = (uint8_t)(i * 37 + 11);
    memcpy(unaligned + 1, aligned, sizeof(aligned));

    for (int format = 1; format <= 5; format++) {
        memset(expected, 0, sizeof(expected));
        memset(actual, 0, sizeof(actual));
        BCDecoder_decode(aligned, expected, 8, 8, format, true, NULL);
        BCDecoder_decode(unaligned + 1, actual, 8, 8, format, true, NULL);
        assert(memcmp(expected, actual, sizeof(expected)) == 0);
    }
}

int main(void) {
    testBc4UsesEightByteBlocks();
    testBc4OutputChannelsInitialized();
    testBc5OutputChannelsInitialized();
    testBc5PartialBlockDimensions();
    testBc4NonAlignedMultiBlockGrid();
    testSignedBc4EndpointBytes();
    testSignedBc4NegativeInterpolation();
    testSignedBc5EndpointBytes();
    testWidthBeyondUint16();
    testHeightBeyondUint16();
    testParallelBc4MatchesSerial();
    testParallelBc5MatchesSerial();
    testUnalignedCompressedSources();
    puts("BC decoder tests passed");
    return 0;
}
