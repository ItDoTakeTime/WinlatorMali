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

    const uint8_t rgba[4] = {12, 34, 56, 78};
    uint8_t bgra[4] = {0, 0, 0, 0};
    gd_rgba8_to_bgra8(rgba, bgra);
    assert(bgra[0] == 56);
    assert(bgra[1] == 34);
    assert(bgra[2] == 12);
    assert(bgra[3] == 78);

    const uint8_t rgbaPacked[4] = {0x12, 0x34, 0x56, 0x78};
    uint8_t packed[4] = {0, 0, 0, 0};
    gd_rgba8_to_packed8888(rgbaPacked, packed, 0, 0);
    assert(packed[0] == 0x78 && packed[1] == 0x56 &&
           packed[2] == 0x34 && packed[3] == 0x12);
    gd_rgba8_to_packed8888(rgbaPacked, packed, 1, 0);
    assert(packed[0] == 0x12 && packed[1] == 0x34 &&
           packed[2] == 0x56 && packed[3] == 0x78);
    gd_rgba8_to_packed8888(rgbaPacked, packed, 0, 1);
    assert(packed[0] == 0x78 && packed[1] == 0x12 &&
           packed[2] == 0x34 && packed[3] == 0x56);
    gd_rgba8_to_packed8888(rgbaPacked, packed, 1, 1);
    assert(packed[0] == 0x56 && packed[1] == 0x34 &&
           packed[2] == 0x12 && packed[3] == 0x78);
    return 0;
}
