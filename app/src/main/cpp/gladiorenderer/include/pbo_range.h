#ifndef GLADIO_PBO_RANGE_H
#define GLADIO_PBO_RANGE_H

#include <stdbool.h>
#include <stdint.h>

static inline bool gd_pbo_range_valid(bool mapped, int64_t bufferSize, int64_t imageSize, int64_t offset) {
    if (!mapped || bufferSize < 0 || imageSize < 0 || offset < 0 || offset > bufferSize) return false;
    return imageSize <= bufferSize - offset;
}

#endif
