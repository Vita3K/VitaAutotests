// A texture with 16x5 texels, and 12 bytes from row to row, that ends where its memory block ends. The last 4 bytes of
// a row have no texels but are mapped too, so the test doesn't notice a read of the ones after the last row.
#include "texture_block_end.h"

int main(void) {
    static const Texture info = {
        .type = SCE_GXM_TEXTURE_LINEAR_STRIDED,
        .width = 16,
        .height = 5,
        .stride = 12,
        .size = 60,
        .last = 55,
    };
    draw_at_end(&info);
    test_exit();
    return 0;
}
