#include <assert.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include "readback_size.h"

int main(void) {
    size_t rgba_size = 0;
    int image_size = -1;

    assert(gd_checked_rgba8_readback_size(1, 1, &rgba_size) && rgba_size == 4);
    assert(gd_checked_rgba8_readback_size(256, 256, &rgba_size) && rgba_size == 262144);
    assert(!gd_checked_rgba8_readback_size(0, 1, &rgba_size));
    assert(!gd_checked_rgba8_readback_size(1, 0, &rgba_size));
    assert(!gd_checked_rgba8_readback_size(-1, 2, &rgba_size));
    assert(!gd_checked_rgba8_readback_size(2, -1, &rgba_size));
    assert(!gd_checked_rgba8_readback_size(INT64_MAX, 2, &rgba_size));
    assert(!gd_checked_rgba8_readback_size(2, INT64_MAX, &rgba_size));
    assert(!gd_checked_rgba8_readback_size(1, 1, NULL));

    assert(gd_checked_image_size_int(640, 480, 1, 4, 1, &image_size));
    assert(image_size == 1228800);
    assert(gd_checked_image_size_int(320, 200, 1, 3, 2, &image_size));
    assert(image_size == 384000);
    assert(!gd_checked_image_size_int(0, 1, 1, 4, 1, &image_size));
    assert(!gd_checked_image_size_int(UINT32_MAX, UINT32_MAX, 1, 4, 1, &image_size));
    /* RGB output can fit the protocol's int size while RGBA staging overflows it. */
    assert(gd_checked_image_size_int(32768, 16384, 1, 3, 1, &image_size));
    assert(image_size == 1610612736);
    assert(!gd_checked_image_size_int(32768, 16384, 1, 4, 1, &image_size));
    assert(!gd_checked_image_size_int(1, 1, 1, 1, 0, &image_size));
    assert(!gd_checked_image_size_int(1, 1, 1, 1, 1, NULL));
    return 0;
}
