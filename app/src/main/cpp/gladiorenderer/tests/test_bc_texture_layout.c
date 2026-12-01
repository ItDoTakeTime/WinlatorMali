#include <assert.h>
#include <limits.h>
#include <stdio.h>

#include "../include/bc_texture_layout.h"

static void testMipDimensions(void) {
    int width;
    int height;
    assert(bcGetMipDimensions(5, 7, 0, &width, &height));
    assert(width == 5 && height == 7);
    assert(bcGetMipDimensions(5, 7, 1, &width, &height));
    assert(width == 2 && height == 3);
    assert(bcGetMipDimensions(5, 7, 2, &width, &height));
    assert(width == 1 && height == 1);
    assert(bcGetMipDimensions(4096, 2048, 31, &width, &height));
    assert(width == 1 && height == 1);
    assert(!bcGetMipDimensions(0, 7, 0, &width, &height));
    assert(!bcGetMipDimensions(7, 7, -1, &width, &height));
    assert(!bcGetMipDimensions(7, 7, 0, NULL, &height));
}

static void testCompressedSubImageLayout(void) {
    assert(bcIsValidCompressedSubImage(64, 64, 0, 0, 16, 16));
    assert(bcIsValidCompressedSubImage(64, 64, 16, 20, 12, 8));
    assert(bcIsValidCompressedSubImage(70, 50, 68, 48, 2, 2));
    assert(bcIsValidCompressedSubImage(7, 5, 4, 4, 3, 1));
    assert(!bcIsValidCompressedSubImage(64, 64, 2, 0, 4, 4));
    assert(!bcIsValidCompressedSubImage(64, 64, 0, 2, 4, 4));
    assert(!bcIsValidCompressedSubImage(64, 64, 0, 0, 6, 4));
    assert(!bcIsValidCompressedSubImage(64, 64, 4, 0, 6, 4));
    assert(!bcIsValidCompressedSubImage(64, 64, 60, 0, 8, 4));
    assert(!bcIsValidCompressedSubImage(64, 64, -4, 0, 4, 4));
    assert(!bcIsValidCompressedSubImage(64, 64, 0, 0, 0, 4));
}

static void testCompressedSizes(void) {
    assert(bcGetCompressedDataSize(1, 1, 0, 8) == 8);
    assert(bcGetCompressedDataSize(4, 4, 0, 8) == 8);
    assert(bcGetCompressedDataSize(5, 5, 0, 8) == 32);
    assert(bcGetCompressedDataSize(5, 5, 0, 16) == 64);
    assert(bcGetCompressedDataSize(5, 3, 0, 8) == 16);
    assert(bcGetCompressedDataSize(8, 4, 0, 16) == 32);
    assert(bcGetCompressedDataSize(5, 5, 1, 8) == 8);
    assert(bcGetCompressedDataSize(5, 5, 2, 8) == 8);
    assert(bcGetCompressedDataSize(INT_MAX, INT_MAX, 0, 16) == 0);
    assert(bcGetCompressedDataSize(4, 4, 0, 0) == 0);
}

int main(void) {
    testMipDimensions();
    testCompressedSizes();
    testCompressedSubImageLayout();
    puts("BC texture layout tests passed");
    return 0;
}
