#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include "readback_size.h"

int main(void) {
    size_t size = 0;
    assert(gd_checked_rgba8_readback_size(1, 1, &size) && size == 4);
    assert(gd_checked_rgba8_readback_size(256, 256, &size) && size == 262144);
    assert(!gd_checked_rgba8_readback_size(0, 1, &size));
    assert(!gd_checked_rgba8_readback_size(1, 0, &size));
    assert(!gd_checked_rgba8_readback_size(-1, 2, &size));
    assert(!gd_checked_rgba8_readback_size(2, -1, &size));
    assert(!gd_checked_rgba8_readback_size(INT64_MAX, 2, &size));
    assert(!gd_checked_rgba8_readback_size(2, INT64_MAX, &size));
    assert(!gd_checked_rgba8_readback_size(1, 1, NULL));
    return 0;
}
