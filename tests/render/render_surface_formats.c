// What the GPU writes for a flat color in each color surface format: the bytes of the first pixels,
// how many pixels match the first one, and whether the GPU writes past the end of the surface. The
// surface is linear, 32 by 8 pixels with a stride of 32, 32 bit output, at the base of a 64 KiB
// USER_RW_UNCACHE block that is filled with 0x5A before each scene. Each format is drawn with two
// colors, 0x80C04020 and 0xFF7F3F1F. The cases:
// - the 13 unsigned color formats listed in formats[], from SCE_GXM_COLOR_FORMAT_A8B8G8R8 to
//   SCE_GXM_COLOR_FORMAT_U8_R
// - for each format and color: the init result, the render result, the first 8 bytes of row 0 as
//   two words, the number of pixels with the same bytes as pixel (0, 0), and the number of bytes
//   changed in the 4 KiB after the surface
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SURFACE_WIDTH 32
#define SURFACE_HEIGHT 8
#define SURFACE_STRIDE 32
#define SURFACE_BLOCK_SIZE (64 * 1024)
#define SURFACE_TAIL_BYTES 4096
#define SURFACE_FILL_BYTE 0x5A
#define SURFACE_FILL_WORD 0x5A5A5A5Au

struct format_case {
    const char *name;
    SceGxmColorFormat format;
    unsigned int bytes_per_pixel;
};

static const struct format_case formats[] = {
    { "SCE_GXM_COLOR_FORMAT_A8B8G8R8", SCE_GXM_COLOR_FORMAT_A8B8G8R8, 4 },
    { "SCE_GXM_COLOR_FORMAT_A8R8G8B8", SCE_GXM_COLOR_FORMAT_A8R8G8B8, 4 },
    { "SCE_GXM_COLOR_FORMAT_U8U8U8U8_RGBA", SCE_GXM_COLOR_FORMAT_U8U8U8U8_RGBA, 4 },
    { "SCE_GXM_COLOR_FORMAT_U8U8U8U8_BGRA", SCE_GXM_COLOR_FORMAT_U8U8U8U8_BGRA, 4 },
    { "SCE_GXM_COLOR_FORMAT_U5U6U5_BGR", SCE_GXM_COLOR_FORMAT_U5U6U5_BGR, 2 },
    { "SCE_GXM_COLOR_FORMAT_U5U6U5_RGB", SCE_GXM_COLOR_FORMAT_U5U6U5_RGB, 2 },
    { "SCE_GXM_COLOR_FORMAT_U4U4U4U4_ABGR", SCE_GXM_COLOR_FORMAT_U4U4U4U4_ABGR, 2 },
    { "SCE_GXM_COLOR_FORMAT_U4U4U4U4_ARGB", SCE_GXM_COLOR_FORMAT_U4U4U4U4_ARGB, 2 },
    { "SCE_GXM_COLOR_FORMAT_U1U5U5U5_ABGR", SCE_GXM_COLOR_FORMAT_U1U5U5U5_ABGR, 2 },
    { "SCE_GXM_COLOR_FORMAT_U8U8U8_BGR", SCE_GXM_COLOR_FORMAT_U8U8U8_BGR, 3 },
    { "SCE_GXM_COLOR_FORMAT_U2U10U10U10_ABGR", SCE_GXM_COLOR_FORMAT_U2U10U10U10_ABGR, 4 },
    { "SCE_GXM_COLOR_FORMAT_U8U8_GR", SCE_GXM_COLOR_FORMAT_U8U8_GR, 2 },
    { "SCE_GXM_COLOR_FORMAT_U8_R", SCE_GXM_COLOR_FORMAT_U8_R, 1 },
};

static const unsigned int colors[] = { 0x80C04020, 0xFF7F3F1F };

// Sets the first words 32-bit words of mem to value
static void fill_words(volatile unsigned int *mem, unsigned int words, unsigned int value) {
    for (unsigned int i = 0; i < words; i++) {
        mem[i] = value;
    }
}

// Returns the byte at offset of mem, read with a 32-bit load
static unsigned int byte_at(const volatile unsigned int *mem, unsigned int offset) {
    return (mem[offset / 4] >> ((offset % 4) * 8)) & 0xFF;
}

// Returns the four bytes from offset as a little endian word, read with byte loads
static unsigned int word_from_bytes(volatile unsigned int *mem, unsigned int offset) {
    const volatile unsigned char *bytes = (const volatile unsigned char *)mem;
    return (unsigned int)bytes[offset] | ((unsigned int)bytes[offset + 1] << 8) |
        ((unsigned int)bytes[offset + 2] << 16) | ((unsigned int)bytes[offset + 3] << 24);
}

// Returns how many of the pixels have the same bytes as pixel (0, 0)
static int count_same_pixels(const volatile unsigned int *mem, unsigned int bytes_per_pixel) {
    int same = 0;
    for (unsigned int y = 0; y < SURFACE_HEIGHT; y++) {
        for (unsigned int x = 0; x < SURFACE_WIDTH; x++) {
            const unsigned int pixel = (y * SURFACE_STRIDE + x) * bytes_per_pixel;
            int equal = 1;
            for (unsigned int i = 0; i < bytes_per_pixel; i++) {
                if (byte_at(mem, pixel + i) != byte_at(mem, i)) {
                    equal = 0;
                }
            }
            same += equal;
        }
    }
    return same;
}

// Returns how many of the bytes in the tail after the surface are not the fill byte
static int count_changed_tail(const volatile unsigned int *mem, unsigned int surface_bytes) {
    int changed = 0;
    for (unsigned int i = surface_bytes; i < surface_bytes + SURFACE_TAIL_BYTES; i++) {
        changed += byte_at(mem, i) != SURFACE_FILL_BYTE;
    }
    return changed;
}

// Draws color on one surface of format, then prints what the GPU wrote to the surface memory
static void run_case(const struct format_case *fc, unsigned int color, volatile unsigned int *mem,
                     SceGxmRenderTarget *target, SceGxmFragmentProgram *program) {
    SceGxmColorSurface surface;
    fill_words(mem, SURFACE_BLOCK_SIZE / 4, SURFACE_FILL_WORD);
    const int init = sceGxmColorSurfaceInit(&surface, fc->format, SCE_GXM_COLOR_SURFACE_LINEAR,
                                            SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                            SURFACE_WIDTH, SURFACE_HEIGHT, SURFACE_STRIDE, (void *)mem);
    PRINTF(init, "%s color %08X: init", fc->name, color);
    if (init < 0) {
        return;
    }

    render_begin_surface(target, NULL, &surface, NULL, SURFACE_WIDTH, SURFACE_HEIGHT);
    render_rect(program, 0, 0, SURFACE_WIDTH, SURFACE_HEIGHT, 0.5f, color);
    PRINTF(render_end_surface(), "%s color %08X: render", fc->name, color);

    const unsigned int surface_bytes = SURFACE_STRIDE * SURFACE_HEIGHT * fc->bytes_per_pixel;
    PRINTF(word_from_bytes(mem, 0), "%s color %08X: bytes 0 to 3", fc->name, color);
    PRINTF(word_from_bytes(mem, 4), "%s color %08X: bytes 4 to 7", fc->name, color);
    PRINTF(count_same_pixels(mem, fc->bytes_per_pixel), "%s color %08X: pixels like the first", fc->name, color);
    PRINTF(count_changed_tail(mem, surface_bytes), "%s color %08X: bytes changed past the surface", fc->name,
           color);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0) {
        test_exit();
    }

    SceGxmRenderTarget *target = NULL;
    const int target_result = render_create_target(SURFACE_WIDTH, SURFACE_HEIGHT, &target);
    PRINT("make the render target", target_result);
    if (target_result < 0) {
        test_exit();
    }

    SceGxmFragmentProgram *program = render_color_program(NULL);
    PRINT("make the color program", program == NULL ? -1 : 0);
    if (program == NULL) {
        test_exit();
    }

    int error = 0;
    volatile unsigned int *mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                       SURFACE_BLOCK_SIZE, &error);
    PRINT("make the surface memory", error);
    if (mem == NULL) {
        test_exit();
    }

    for (unsigned int f = 0; f < sizeof(formats) / sizeof(formats[0]); f++) {
        for (unsigned int c = 0; c < sizeof(colors) / sizeof(colors[0]); c++) {
            run_case(&formats[f], colors[c], mem, target, program);
        }
    }

    test_exit();
    return 0;
}
