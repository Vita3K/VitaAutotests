// A linear texture with 16x5 texels that ends where its memory block ends
#include "texture_block_end.h"

int main(void) {
    static const Texture info = {
        .type = SCE_GXM_TEXTURE_LINEAR,
        .width = 16,
        .height = 5,
        .size = 40,
        .last = 39,
    };
    draw_at_end(&info);
    test_exit();
    return 0;
}
