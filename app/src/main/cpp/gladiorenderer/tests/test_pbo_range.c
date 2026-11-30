#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "../include/pbo_range.h"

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
    puts("PBO range validation tests passed");
    return 0;
}
