#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "../include/pbo_range.h"
#include "../include/pbo_pack_layout.h"

static void test_pack_layout(void) {
    int64_t bytes = -1;

    assert(gd_pbo_required_bytes_rgba8(3, 2, 0, 0, 0, 4, &bytes));
    assert(bytes == 24);

    assert(gd_pbo_required_bytes_rgba8(3, 2, 0, 0, 0, 8, &bytes));
    assert(bytes == 28);

    assert(gd_pbo_required_bytes_rgba8(3, 2, 5, 0, 0, 4, &bytes));
    assert(bytes == 32);

    assert(gd_pbo_required_bytes_rgba8(3, 2, 8, 2, 1, 4, &bytes));
    assert(bytes == 84);

    assert(gd_pbo_required_bytes_rgba8(3, 2, 2, 0, 0, 4, &bytes));
    assert(bytes == 20);

    assert(gd_pbo_required_bytes_rgba8(1, 1, 0, 0, 0, 1, &bytes));
    assert(bytes == 4);

    assert(!gd_pbo_required_bytes_rgba8(0, 1, 0, 0, 0, 4, &bytes));
    assert(!gd_pbo_required_bytes_rgba8(1, 0, 0, 0, 0, 4, &bytes));
    assert(!gd_pbo_required_bytes_rgba8(-1, 1, 0, 0, 0, 4, &bytes));
    assert(!gd_pbo_required_bytes_rgba8(1, 1, -1, 0, 0, 4, &bytes));
    assert(!gd_pbo_required_bytes_rgba8(1, 1, 0, -1, 0, 4, &bytes));
    assert(!gd_pbo_required_bytes_rgba8(1, 1, 0, 0, -1, 4, &bytes));
    assert(!gd_pbo_required_bytes_rgba8(1, 1, 0, 0, 0, 3, &bytes));
    assert(!gd_pbo_required_bytes_rgba8(INT64_MAX, INT64_MAX, 0, 0, 0, 8, &bytes));

    assert(gd_pbo_required_bytes_rgba8(3, 2, 8, 2, 1, 4, &bytes));
    assert(gd_pbo_range_valid(true, 100, bytes, 16));
    assert(!gd_pbo_range_valid(true, 99, bytes, 16));
    assert(gd_pbo_range_valid(true, 84, bytes, 0));
    assert(!gd_pbo_range_valid(true, 83, bytes, 0));
}

int main(void) {
    assert(gd_pbo_range_valid(true, 16, 8, 0));
    assert(gd_pbo_range_valid(true, 16, 8, 8));
    assert(gd_pbo_range_valid(true, 16, 0, 16));
    assert(!gd_pbo_range_valid(false, 16, 1, 0));
    assert(!gd_pbo_range_valid(true, -1, 1, 0));
    assert(!gd_pbo_range_valid(true, 16, -1, 0));
    assert(!gd_pbo_range_valid(true, 16, 1, -1));
    assert(!gd_pbo_range_valid(true, 16, 1, 17));
    assert(!gd_pbo_range_valid(true, 16, 9, 8));
    assert(!gd_pbo_range_valid(true, INT64_MAX, INT64_MAX, 1));
    test_pack_layout();
    puts("PBO range and pack layout tests passed");
    return 0;
}
