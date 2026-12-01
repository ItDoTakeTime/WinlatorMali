#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "pbo_unpack_layout.h"

int main(void) {
    int64_t size = 0;
    assert(gd_pbo_required_bytes(4, 2, 0, 0, 0, 4, 4, &size) && size == 32);
    assert(gd_pbo_required_bytes(3, 2, 5, 1, 2, 8, 2, &size) && size == 39);
    assert(gd_pbo_required_bytes(2, 2, 0, 0, 0, 4, 1, &size) && size == 6);
    assert(!gd_pbo_required_bytes(4, 2, 0, 0, 0, 3, 4, &size));
    assert(!gd_pbo_required_bytes(4, 2, 0, 0, 0, 4, 0, &size));
    assert(!gd_pbo_required_bytes(4, 2, 0, -1, 0, 4, 4, &size));
    assert(!gd_pbo_required_bytes(INT64_MAX, 2, 0, 0, 0, 8, 8, &size));
    puts("PBO unpack layout tests passed");
    return 0;
}
