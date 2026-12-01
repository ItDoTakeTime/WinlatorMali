#include <assert.h>
#include <stdio.h>
#include "texture_utils.h"

int main(void) {
    assert(computeTexImageDataSize(GL_RGBA, GL_UNSIGNED_BYTE, 4, 3, 1) == 48);
    assert(computeTexImageDataSize(GL_RGB, GL_UNSIGNED_SHORT_5_6_5, 4, 3, 1) == 24);
    assert(computeTexImageDataSize(GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, 4, 3, 1) == 48);
    assert(computeTexImageDataSize(GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, 4, 3, 1) == 12);
    assert(computeTexImageDataSize(GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, 4, 3, 1) == 48);
    assert(computeTexImageDataSize(GL_DEPTH_STENCIL, GL_FLOAT_32_UNSIGNED_INT_24_8_REV, 4, 3, 1) == 96);
    assert(computeTexImageDataSize(GL_RGB, GL_UNSIGNED_INT_10F_11F_11F_REV, 4, 3, 1) == 48);
    assert(computeTexImageDataSize(GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, 4, 3, 1) == 48);
    assert(computeTexImageDataSize(GL_RGBA, GL_INT_2_10_10_10_REV, 4, 3, 1) == 48);
    assert(computeTexImageDataSize(GL_RGBA, GL_UNSIGNED_BYTE, 4, 3, 2) == 96);
    assert(computeTexImageDataSize(0xffffffffu, GL_UNSIGNED_BYTE, 4, 3, 1) == 0);
    puts("Texture transfer size tests passed");
    return 0;
}
