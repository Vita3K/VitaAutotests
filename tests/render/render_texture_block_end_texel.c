// A swizzled texture with a single texel, the lower half of the first of the last 4 bytes of its memory block. The data
// of a texture starts at a multiple of 4 bytes, so the test doesn't notice a read of the 3 bytes after this one.
#include "texture_block_end.h"

int main(void) {
    static const Texture info = {
        .type = SCE_GXM_TEXTURE_SWIZZLED,
        .width = 1,
        .height = 1,
        .size = 4,
        .last = 0,
    };
    draw_at_end(&info);
    test_exit();
    return 0;
}
