#include <assert.h>
#include <stdint.h>
#include "pixel_readback.h"

int main(void) {
    assert(gd_pixel_readback_supported(0x1908, 0x1401));
    assert(gd_pixel_readback_supported(0x80E1, 0x8035));
    assert(gd_pixel_readback_supported(0x1907, 0x8363));
    assert(gd_pixel_readback_supported(0x1903, 0x1401));
    assert(!gd_pixel_readback_supported(0x1908, 0x1406)); /* GL_FLOAT */
    assert(!gd_pixel_readback_supported(0x1908, 0x1400)); /* GL_BYTE */
    assert(!gd_pixel_readback_supported(0x1907, 0x8035));
    assert(!gd_pixel_readback_supported(0x84F9, 0x84FA)); /* depth-stencil */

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

    const uint8_t rgb565Red[4] = {255, 0, 0, 255};
    const uint8_t rgb565Green[4] = {0, 255, 0, 255};
    const uint8_t rgb565Blue[4] = {0, 0, 255, 255};
    uint8_t packed565[2] = {0, 0};
    gd_rgba8_to_rgb565(rgb565Red, packed565);
    assert(packed565[0] == 0x00 && packed565[1] == 0xF8);
    gd_rgba8_to_rgb565(rgb565Green, packed565);
    assert(packed565[0] == 0xE0 && packed565[1] == 0x07);
    gd_rgba8_to_rgb565(rgb565Blue, packed565);
    assert(packed565[0] == 0x1F && packed565[1] == 0x00);

    const uint8_t rgb565BelowThreshold[4] = {7, 3, 7, 0};
    const uint8_t rgb565AtThreshold[4] = {8, 4, 8, 255};
    const uint8_t rgb565Midtone[4] = {127, 128, 254, 17};
    gd_rgba8_to_rgb565(rgb565BelowThreshold, packed565);
    assert(packed565[0] == 0x00 && packed565[1] == 0x00);
    gd_rgba8_to_rgb565(rgb565AtThreshold, packed565);
    assert(packed565[0] == 0x21 && packed565[1] == 0x08);
    gd_rgba8_to_rgb565(rgb565Midtone, packed565);
    assert(packed565[0] == 0x1F && packed565[1] == 0x7C);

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
