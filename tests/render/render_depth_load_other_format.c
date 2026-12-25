// Checks which depth and stencil a scene with force load starts with, when the scene before stored another depth
// stencil format to the same memory.
// All surfaces are linear with 256 bytes for each of their 64 rows, so there are 64 samples in a row of DF32 and S8D24,
// 128 of D16 and 256 of S8. They are in USER_RW_UNCACHE memory that is new for each case, and both scenes have force
// store on. The first scene draws a checkerboard with fields of 32 bytes by 8 rows. The second one has force load on,
// with the same format or another one. It only draws from byte 64 to 128 of the rows 16 to 31, so all other bytes stay
// what they were. Each scene is waited for, and nothing reads the memory before the second one is done.
// Each value is one byte, 0x3D and 0x3E for the checkerboard and 0x3C for the second scene. A draw has the depth and
// the stencil that have this value as all of their bytes in memory. In every format these are depths between 0 and 1,
// and each format can hold the ones of the others exactly.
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
// The depth and stencil, and room for the color surface of the widest scene
#define CASE_BYTES (SURFACE_BYTES + ROW_BYTES * ROWS * 4)

typedef struct depth_format {
    const char *name;
    SceGxmDepthStencilFormat format;
    // Of a sample in memory
    int bytes;
} depth_format;

typedef enum { D16, DF32, S8D24, S8, FORMATS } format_index;

static const depth_format formats[FORMATS] = {
    [D16] = { "D16", SCE_GXM_DEPTH_STENCIL_FORMAT_D16, 2 },
    [DF32] = { "DF32", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32, 4 },
    [S8D24] = { "S8D24", SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24, 4 },
    [S8] = { "S8", SCE_GXM_DEPTH_STENCIL_FORMAT_S8, 1 },
};

static SceGxmRenderTarget *targets[FORMATS];
static SceGxmFragmentProgram *program;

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
                find_depth(format, value), 0xFFFFFFFF);
}

static int run_scene(format_index format, int load, volatile unsigned char *memory) {
    const int width = ROW_BYTES / formats[format].bytes;
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, width,
                                       ROWS, width, (void *)(memory + SURFACE_BYTES));
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&depth, formats[format].format, SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR,
                                              width, format == S8 ? NULL : (void *)memory,
                                              format == S8 ? (void *)memory : NULL);
    if (error < 0)
        return error;
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    if (load)
        sceGxmDepthStencilSurfaceSetForceLoadMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    error = render_begin_surface(targets[format], NULL, &color, &depth, width, ROWS);
    if (error < 0)
        return error;
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE,
                              SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
    if (load) {
        draw_part(format, PART_FIRST_BYTE, PART_FIRST_ROW, PART_BYTES, PART_ROWS, PART_VALUE);
    } else {
        for (int row = 0; row < ROWS; row += FIELD_ROWS)
            for (int byte = 0; byte < ROW_BYTES; byte += FIELD_BYTES)
                draw_part(format, byte, row, FIELD_BYTES, FIELD_ROWS, field_value(byte, row));
    }
    return render_end_surface();
}

static void run_case(format_index stored, format_index loaded, volatile unsigned char *memory) {
    int error = run_scene(stored, 0, memory);
    if (error == 0)
        error = run_scene(loaded, 1, memory);
    PRINTF(error, "%s loaded as %s: scenes", formats[stored].name, formats[loaded].name);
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
        const format_index writer = in_part ? loaded : stored;
        const unsigned int tolerance = writer == DF32 || writer == S8D24 ? 1 : 0;
        if (word < expected - tolerance || word > expected + tolerance)
            continue;
        right++;
        first += !in_part;
    }
    PRINTF(right, "%s loaded as %s: right words", formats[stored].name, formats[loaded].name);
    PRINTF(first, "%s loaded as %s: right words of the first scene", formats[stored].name, formats[loaded].name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    for (int i = 0; i < FORMATS && error == 0; i++)
        error = render_create_target(ROW_BYTES / formats[i].bytes, ROWS, &targets[i]);
    PRINT("create the render targets", error);
    if (error < 0)
        test_exit();
    program = render_color_program(NULL);
    PRINT("create the program", program == NULL ? -1 : 0);
    volatile unsigned char *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                           FORMATS * FORMATS * CASE_BYTES, &error);
    PRINT("allocate the memory", error);
    if (program == NULL || memory == NULL)
        test_exit();

    for (int stored = 0; stored < FORMATS; stored++)
        for (int loaded = 0; loaded < FORMATS; loaded++)
            run_case(stored, loaded, memory + (stored * FORMATS + loaded) * CASE_BYTES);
    test_exit();
    return 0;
}
