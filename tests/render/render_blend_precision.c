// Blending: how a Vita rounds what it blends to 8 bits. Every value of the frame under it is a column
// of one flat color, red going up from 0 to 255, green the same and blue going down, and each row
// blends one flat color over all of them, so nothing but the blend rounds. Captures:
// - color: alpha blending at alphas around each quarter, multiplying, adding and subtracting
// - alpha: the columns' alpha going up from 0 to 255 too, blended by factors of the destination
//   alpha and with the alpha channel itself blended
#include "capture.h"
#include "render.h"
#include "test.h"

#define F(name) SCE_GXM_BLEND_FACTOR_##name
#define ADD SCE_GXM_BLEND_FUNC_ADD
#define LEFT 96
#define ROW 11

typedef struct row {
    SceGxmBlendFunc func;
    SceGxmBlendFactor src, dst, alpha_src, alpha_dst;
    unsigned int color;
} row;

static const row color_rows[] = {
    // Alpha blending of black, white and gray
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0x01000000 },
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0x02000000 },
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0x3F000000 },
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0x40000000 },
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0x7F000000 },
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0x80000000 },
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0x81000000 },
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0xBF000000 },
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0xC0000000 },
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0xFD000000 },
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0xFE000000 },
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0x01FFFFFF },
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0x02FFFFFF },
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0x3FFFFFFF },
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0x40FFFFFF },
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0x7FFFFFFF },
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0x80FFFFFF },
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0x81FFFFFF },
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0xBFFFFFFF },
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0xC0FFFFFF },
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0xFDFFFFFF },
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0xFEFFFFFF },
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0x40808080 },
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0x80808080 },
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0xC0808080 },
    { ADD, F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), F(ONE), F(ZERO), 0x80123456 },
    // Multiplying by the frame, by 1, 127, 128 and 254, and by itself
    { ADD, F(DST_COLOR), F(ZERO), F(ONE), F(ZERO), 0xFF010101 },
    { ADD, F(DST_COLOR), F(ZERO), F(ONE), F(ZERO), 0xFF7F7F7F },
    { ADD, F(DST_COLOR), F(ZERO), F(ONE), F(ZERO), 0xFF808080 },
    { ADD, F(DST_COLOR), F(ZERO), F(ONE), F(ZERO), 0xFFFEFEFE },
    { ADD, F(DST_COLOR), F(SRC_COLOR), F(ONE), F(ZERO), 0xFF808080 },
    { ADD, F(ZERO), F(SRC_COLOR), F(ONE), F(ZERO), 0xFF4080C0 },
    { ADD, F(ONE_MINUS_DST_COLOR), F(ONE), F(ONE), F(ZERO), 0xFF808080 },
    // Adding and subtracting
    { ADD, F(ONE), F(ONE), F(ONE), F(ZERO), 0xFF010101 },
    { ADD, F(ONE), F(ONE), F(ONE), F(ZERO), 0xFF808080 },
    { SCE_GXM_BLEND_FUNC_SUBTRACT, F(ONE), F(ONE), F(ONE), F(ZERO), 0xFF808080 },
    { SCE_GXM_BLEND_FUNC_REVERSE_SUBTRACT, F(ONE), F(ONE), F(ONE), F(ZERO), 0xFF010101 },
    { SCE_GXM_BLEND_FUNC_REVERSE_SUBTRACT, F(ONE), F(ONE), F(ONE), F(ZERO), 0xFF808080 },
    // a Vita takes min and max only with every factor ONE
    { SCE_GXM_BLEND_FUNC_MIN, F(ONE), F(ONE), F(ONE), F(ONE), 0xFF808080 },
    { SCE_GXM_BLEND_FUNC_MAX, F(ONE), F(ONE), F(ONE), F(ONE), 0xFF808080 },
    { ADD, F(SRC_ALPHA), F(ONE), F(ONE), F(ZERO), 0x80FFFFFF },
};

static const row alpha_rows[] = {
    // Factors of the frame's alpha
    { ADD, F(DST_ALPHA), F(ZERO), F(ONE), F(ZERO), 0xFFFFFFFF },
    { ADD, F(DST_ALPHA), F(ZERO), F(ONE), F(ZERO), 0xFF808080 },
    { ADD, F(ONE_MINUS_DST_ALPHA), F(ZERO), F(ONE), F(ZERO), 0xFFFFFFFF },
    { ADD, F(ZERO), F(DST_ALPHA), F(ONE), F(ZERO), 0xFF000000 },
    { ADD, F(DST_ALPHA), F(ONE_MINUS_DST_ALPHA), F(ONE), F(ZERO), 0xFFFFFFFF },
    { ADD, F(DST_ALPHA_SATURATE), F(ZERO), F(ONE), F(ZERO), 0x40FFFFFF },
    { ADD, F(DST_ALPHA_SATURATE), F(ZERO), F(ONE), F(ZERO), 0xC0FFFFFF },
    // The alpha channel blended, the color kept
    { ADD, F(ZERO), F(ONE), F(SRC_ALPHA), F(ONE_MINUS_SRC_ALPHA), 0x80000000 },
    { ADD, F(ZERO), F(ONE), F(ONE), F(ONE), 0x01000000 },
    { ADD, F(ZERO), F(ONE), F(ONE), F(ONE), 0x80000000 },
    { ADD, F(ZERO), F(ONE), F(DST_ALPHA), F(ZERO), 0x80000000 },
    { ADD, F(ZERO), F(ONE), F(ONE_MINUS_DST_ALPHA), F(ONE), 0x40000000 },
    { SCE_GXM_BLEND_FUNC_REVERSE_SUBTRACT, F(ZERO), F(ONE), F(ONE), F(ONE), 0x80000000 },
};

static SceGxmFragmentProgram *opaque;

// The columns of every value, with alpha going up too or staying 255
static void columns(int alpha) {
    for (int v = 0; v < 256; v++) {
        const unsigned int a = alpha ? v : 255;
        render_rect(opaque, LEFT + v * 3, 0, LEFT + v * 3 + 3, RENDER_HEIGHT, 0.5f,
                    a << 24 | (255 - v) << 16 | v << 8 | v);
    }
}

static void rows(const row *list, int count) {
    for (int i = 0; i < count; i++) {
        const SceGxmBlendInfo blend = { SCE_GXM_COLOR_MASK_ALL, list[i].func, list[i].func, list[i].src,
                                        list[i].dst,            list[i].alpha_src, list[i].alpha_dst };
        const float y = 4 + i * ROW;
        render_rect(render_color_program(&blend), LEFT, y, LEFT + 768, y + ROW - 2, 0.5f, list[i].color);
    }
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    opaque = render_color_program(NULL);

    PRINT("begin a frame", render_begin());
    render_clear(0xFF000000);
    columns(0);
    rows(color_rows, sizeof(color_rows) / sizeof(color_rows[0]));
    PRINT("blend colors", render_end());
    test_capture_display("color");

    PRINT("begin a frame", render_begin());
    render_clear(0xFF000000);
    columns(1);
    rows(alpha_rows, sizeof(alpha_rows) / sizeof(alpha_rows[0]));
    PRINT("blend with alpha", render_end());
    test_capture_display("alpha");

    test_exit();
    return 0;
}
