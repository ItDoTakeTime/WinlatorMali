#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "pbo_unpack_layout.h"

int main(void) {
    int64_t size = 0;
    assert(gd_pbo_required_bytes(4, 2, 1, 0, 0, 0, 0, 0, 4, 4, &size) && size == 32);
    assert(gd_pbo_required_bytes(3, 2, 1, 5, 0, 1, 2, 0, 8, 2, &size) && size == 56);
    assert(gd_pbo_required_bytes(2, 2, 1, 0, 0, 0, 0, 0, 4, 1, &size) && size == 6);
    assert(gd_pbo_required_bytes(2, 2, 2, 0, 0, 0, 0, 0, 4, 1, &size) && size == 14);
    assert(gd_pbo_required_bytes(2, 2, 2, 4, 3, 1, 1, 1, 4, 1, &size) && size == 35);
    assert(!gd_pbo_required_bytes(4, 2, 1, 0, 0, 0, 0, 0, 3, 4, &size));
    assert(!gd_pbo_required_bytes(4, 2, 1, 0, 0, 0, 0, 0, 4, 0, &size));
    assert(!gd_pbo_required_bytes(4, 2, 1, 0, 0, -1, 0, 0, 4, 4, &size));
    assert(!gd_pbo_required_bytes(INT64_MAX, 2, 2, 0, 0, 0, 0, 0, 8, 8, &size));
    puts("PBO unpack layout tests passed");
    return 0;
}
