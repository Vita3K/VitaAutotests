// Checks what is left in memory after a scene drew to a part of a surface, when the scene before drew to the same
// memory with another format, and at least one of the two is a color format.
// All surfaces are linear with 256 bytes for each of their 64 rows, so there are 64 pixels or samples in a row of
// A8B8G8R8, DF32 and S8D24, and 128 of R5G6B5 and D16. They are in USER_RW_UNCACHE memory that is new for each case.
// Depth stencil surfaces have force store on, and force load too in the second scene. Color scenes have no depth
// stencil surface. The first scene draws a checkerboard with fields of 32 bytes by 8 rows. The second one only draws
// from byte 64 to 128 of the rows 16 to 31, so all other bytes stay what they were. Each scene is waited for, and
// nothing reads the memory before the second one is done.
// Each value is one byte, 0x3D and 0x3E for the checkerboard and 0x3C for the second scene. A draw has the color, or
// the depth and the stencil, that have this value as all of their bytes in memory. In every depth format these are
// depths between 0 and 1.
// The CPU counts the words that have the bytes of the last scene that drew there, and how many of those are from the
// first scene. Only the depth of DF32 and S8D24 can be 1 away.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define ROW_BYTES 256
#define ROWS 64
#define SURFACE_BYTES (ROW_BYTES * ROWS)
#define FIELD_BYTES 32
#define FIELD_ROWS 8
#define PART_FIRST_BYTE 64
#define PART_BYTES 64
#define PART_FIRST_ROW 16
#define PART_ROWS 16
#define PART_VALUE 0x3Cu
// The surface, and room for the color surface of the widest depth scene
#define CASE_BYTES (SURFACE_BYTES + 128 * ROWS * 4)

typedef enum { A8B8G8R8, R5G6B5, D16, DF32, S8D24, FORMATS, DEPTHS = D16 } format_index;

static const struct {
    const char *name;
    // Of a pixel or sample in memory
    int bytes;
    // The color formats have no depth format, and the other way around
    SceGxmColorFormat color;
    SceGxmDepthStencilFormat depth;
} formats[FORMATS] = {
    [A8B8G8R8] = { "A8B8G8R8", 4, .color = SCE_GXM_COLOR_FORMAT_A8B8G8R8 },
    [R5G6B5] = { "R5G6B5", 2, .color = SCE_GXM_COLOR_FORMAT_R5G6B5 },
    [D16] = { "D16", 2, .depth = SCE_GXM_DEPTH_STENCIL_FORMAT_D16 },
    [DF32] = { "DF32", 4, .depth = SCE_GXM_DEPTH_STENCIL_FORMAT_DF32 },
    [S8D24] = { "S8D24", 4, .depth = SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24 },
};

static SceGxmRenderTarget *targets[2];
static SceGxmFragmentProgram *program;

// The color that has value as all of its bytes in memory. Its components have the bits of R5G6B5 at the top and again
// below, so they stay the same with fewer bits.
static unsigned int find_color(format_index format, unsigned int value) {
    if (format != R5G6B5)
        return value * 0x1010101;
    const unsigned int pixel = value * 0x101;
    const unsigned int red = pixel >> 11, green = pixel >> 5 & 0x3F, blue = pixel & 0x1F;
    return 0xFF000000 | (blue << 3 | blue >> 2) << 16 | (green << 2 | green >> 4) << 8 | (red << 3 | red >> 2);
}

// The depth that has value as all of its bytes in memory
static float find_depth(format_index format, unsigned int value) {
    // In the middle of the depths that D16 keeps as the same value
    if (format == D16)
        return (value * 0x101 + 0.5f) / 65536.0f;
    if (format == S8D24)
        return value * 0x10101 / 16777216.0f;
    union {
        unsigned int word;
        float depth;
    } bits = { value * 0x1010101 };
    return format == DF32 ? bits.depth : 0.5f;
}

static unsigned int field_value(int byte, int row) {
    return 0x3D + ((byte / FIELD_BYTES + row / FIELD_ROWS) & 1);
}

static void draw_part(format_index format, int first_byte, int first_row, int bytes, int rows, unsigned int value) {
    const int size = formats[format].bytes;
    sceGxmSetFrontStencilRef(render_context, value);
    render_rect(program, first_byte / size, first_row, (first_byte + bytes) / size, first_row + rows,
                find_depth(format, value), find_color(format, value));
}

static int run_scene(format_index format, int second, volatile unsigned char *memory) {
    const int is_depth = format >= DEPTHS;
    const int width = ROW_BYTES / formats[format].bytes;
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    int error = sceGxmColorSurfaceInit(&color, is_depth ? SCE_GXM_COLOR_FORMAT_A8B8G8R8 : formats[format].color,
                                       SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                       SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, width, ROWS, width,
                                       (void *)(is_depth ? memory + SURFACE_BYTES : memory));
    if (error == 0 && is_depth) {
        error = sceGxmDepthStencilSurfaceInit(&depth, formats[format].depth, SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR,
                                              width, (void *)memory, NULL);
        if (error < 0)
            return error;
        sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
        if (second)
            sceGxmDepthStencilSurfaceSetForceLoadMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    }
    if (error == 0)
        error = render_begin_surface(targets[width / 128], NULL, &color, is_depth ? &depth : NULL, width, ROWS);
    if (error < 0)
        return error;
    if (is_depth) {
        sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
        sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
        sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE,
                                  SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
    }
    if (second) {
        draw_part(format, PART_FIRST_BYTE, PART_FIRST_ROW, PART_BYTES, PART_ROWS, PART_VALUE);
    } else {
        for (int row = 0; row < ROWS; row += FIELD_ROWS)
            for (int byte = 0; byte < ROW_BYTES; byte += FIELD_BYTES)
                draw_part(format, byte, row, FIELD_BYTES, FIELD_ROWS, field_value(byte, row));
    }
    return render_end_surface();
}

static void run_case(format_index before, format_index after, volatile unsigned char *memory) {
    const char *first_name = formats[before].name, *second_name = formats[after].name;
    int error = run_scene(before, 0, memory);
    if (error == 0)
        error = run_scene(after, 1, memory);
    PRINTF(error, "%s, then %s: scenes", first_name, second_name);
    if (error < 0)
        return;
    const volatile unsigned int *words = (const volatile unsigned int *)memory;
    int right = 0, first = 0;
    for (int i = 0; i < SURFACE_BYTES / 4; i++) {
        const int byte = i * 4 % ROW_BYTES, row = i * 4 / ROW_BYTES;
        const int in_part = byte >= PART_FIRST_BYTE && byte < PART_FIRST_BYTE + PART_BYTES && row >= PART_FIRST_ROW
            && row < PART_FIRST_ROW + PART_ROWS;
        const unsigned int expected = (in_part ? PART_VALUE : field_value(byte, row)) * 0x1010101;
        const unsigned int word = words[i];
        const format_index writer = in_part ? after : before;
        const unsigned int tolerance = writer == DF32 || writer == S8D24 ? 1 : 0;
        if (word < expected - tolerance || word > expected + tolerance)
            continue;
        right++;
        first += !in_part;
    }
    PRINTF(right, "%s, then %s: right words", first_name, second_name);
    PRINTF(first, "%s, then %s: right words of the first scene", first_name, second_name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = render_create_target(64, ROWS, &targets[0]);
    if (error == 0)
        error = render_create_target(128, ROWS, &targets[1]);
    PRINT("create the render targets", error);
    if (error < 0)
        test_exit();
    program = render_color_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("create the program", error);
    volatile unsigned char *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                           FORMATS * FORMATS * CASE_BYTES, &error);
    PRINT("allocate the memory", error);
    if (program == NULL || memory == NULL)
        test_exit();

    for (int before = 0; before < FORMATS; before++)
        for (int after = 0; after < FORMATS; after++)
            if (before < DEPTHS || after < DEPTHS)
                run_case(before, after, memory + (before * FORMATS + after) * CASE_BYTES);
    test_exit();
    return 0;
}
