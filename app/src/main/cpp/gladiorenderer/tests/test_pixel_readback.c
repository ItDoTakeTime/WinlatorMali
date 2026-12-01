#include <assert.h>
#include <stdint.h>
#include "pixel_readback.h"

int main(void) {
    const uint8_t black[4] = {0, 0, 0, 255};
    const uint8_t white[4] = {255, 255, 255, 0};
    const uint8_t red[4] = {255, 0, 0, 255};
    const uint8_t green[4] = {0, 255, 0, 255};
    const uint8_t blue[4] = {0, 0, 255, 255};
    assert(gd_rgba8_luminance(black) == 0);
    assert(gd_rgba8_luminance(white) == 255);
    assert(gd_rgba8_luminance(red) == 77);
    assert(gd_rgba8_luminance(green) == 149);
    assert(gd_rgba8_luminance(blue) == 29);
    return 0;
}
