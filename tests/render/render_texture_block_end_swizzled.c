// A swizzled texture with 2x16 texels that ends where its memory block ends
#include "texture_block_end.h"

int main(void) {
    static const Texture info = {
        .type = SCE_GXM_TEXTURE_SWIZZLED,
        .width = 2,
        .height = 16,
        .size = 16,
        .last = 15,
    };
    draw_at_end(&info);
    test_exit();
    return 0;
}
