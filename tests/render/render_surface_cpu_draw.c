// Checks that a scene that draws only part of a surface keeps what the CPU or a
// transfer wrote to the rest of it before the scene. The surfaces are 64x64
// pixels, in USER_RW_UNCACHE memory mapped for GPU reads and writes, and
// nothing clears them in the last scene, which draws a rectangle from (16, 16)
// to (48, 48). The format cases, for a few color formats and memory layouts:
// - a scene clears the surface to a color, sceGxmFinish returns and the CPU
// reads all of the surface
// - the CPU writes a different value to each pixel of the upper half
// - a scene draws the rectangle
// The test counts the pixels outside the rectangle that hold what the CPU wrote
// and what the clear stored, and the pixels in it that hold one color, which is
// not the one of the clear. The other cases use linear A8B8G8R8 surfaces and
// count the same pixels:
// - twice: the upper half is written again after the rectangle, and a scene
// draws it again
// - new memory: the CPU writes to all of the memory, which nothing drew to
// before, and a scene draws the rectangle
// - another format: a scene clears the memory as an R5G6B5 surface with the
// same size and the CPU reads it. Then the CPU
//   writes to all of the memory of the A8B8G8R8 surface, and a scene draws the
//   rectangle.
// - fill: like the format cases, but sceGxmTransferFill writes one color to the
// upper half
// - copy: the same with sceGxmTransferCopy, from memory the CPU wrote a
// different value to each pixel of
// - after a fill: sceGxmTransferFill writes one color to all of the surface, and
// the CPU writes to the upper half after sceGxmTransferFinish
// - smaller scene: the CPU writes to all of the surface, a scene draws the
// rectangle to a 64x32 surface in the same memory, and then one draws it to the
// 64x64 surface
// The last cases read all of the memory before their last scene, which draws the
// rectangle, and count the words that change and add up their indices:
// - swizzled, fewer rows: after a scene cleared a swizzled 64x64 surface the CPU
// writes to all of the memory, and the last scene uses a swizzled 64x32 surface
// - more rows: the CPU writes to all of the memory, a scene draws the rectangle to
// a 64x32 surface, and the last scene uses a 64x64 one
// - other format, stored: a scene clears an R5G6B5 surface that takes the first
// half of the memory, and the last scene uses the 64x64 A8B8G8R8 one
// - more columns: the CPU writes to all of the memory, a scene draws the
// rectangle to a surface 32 pixels wide with a stride of 64, and the last scene
// uses the 64x64 one
// - other format, same size: a scene clears an F16 surface, and the last scene
// uses a U8U8 one
// - other format, more columns: a scene clears an F16 surface, and the last scene
// uses a U8 one that is 128 pixels wide, so its rows take the same memory
// - the cases with an arrow: the CPU writes to all of the memory, a scene draws
// the rectangle to the first surface, and the last scene uses the second one,
// which takes the same memory. The A4R4G4B4 one is 128 pixels wide.
// - inside another surface: a scene clears 16 rows in the middle of the memory
// as a surface of their own, one clears all of the memory as an A8B8G8R8
// surface, and the last scene uses an R5G6B5 one
#include <stdbool.h>

#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64u
#define PIXELS (SIZE * SIZE)
#define TILE 32u
#define RECT_BEGIN 16u
#define RECT_END 48u
#define CLEAR_COLOR 0xFF2040C0u
#define DRAW_COLOR 0xFF80F010u
#define FILL_COLOR 0xFF13579Bu

typedef struct surface_case {
    const char *name;
    SceGxmColorFormat format;
    SceGxmColorSurfaceType type;
    unsigned int bytes;
} surface_case;

static const surface_case format_cases[] = {
    { "A8B8G8R8 linear", SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR, 4 },
    { "A8B8G8R8 tiled", SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_TILED, 4 },
    { "A8B8G8R8 swizzled", SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_SWIZZLED, 4 },
    { "A8R8G8B8 linear", SCE_GXM_COLOR_FORMAT_A8R8G8B8, SCE_GXM_COLOR_SURFACE_LINEAR, 4 },
    { "R8G8B8A8 swizzled", SCE_GXM_COLOR_FORMAT_U8U8U8U8_RGBA, SCE_GXM_COLOR_SURFACE_SWIZZLED, 4 },
    { "R5G6B5 linear", SCE_GXM_COLOR_FORMAT_R5G6B5, SCE_GXM_COLOR_SURFACE_LINEAR, 2 },
    { "B5G6R5 tiled", SCE_GXM_COLOR_FORMAT_U5U6U5_BGR, SCE_GXM_COLOR_SURFACE_TILED, 2 },
    { "A4R4G4B4 linear", SCE_GXM_COLOR_FORMAT_A4R4G4B4, SCE_GXM_COLOR_SURFACE_LINEAR, 2 },
    { "A1R5G5B5 linear", SCE_GXM_COLOR_FORMAT_A1R5G5B5, SCE_GXM_COLOR_SURFACE_LINEAR, 2 },
};

static SceGxmRenderTarget *target, *half_target, *narrow_target, *strip_target, *wide_target;
static SceGxmFragmentProgram *flat;
// Keeps the reads whose values don't matter
static volatile unsigned int sink;

static void check(const char *step, int result) {
    if (result >= 0)
        return;
    PRINT(step, result);
    test_exit();
}

static volatile void *surface_memory(void) {
    int error = 0;
    void *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, PIXELS * 4, &error);
    check("allocate memory", memory == NULL ? error : 0);
    return memory;
}

static unsigned int spread_bits(unsigned int value) {
    unsigned int bits = 0;
    for (unsigned int i = 0; i < 6; i++)
        bits |= ((value >> i) & 1) << (2 * i);
    return bits;
}

// Where the pixel is in memory, in pixels
static unsigned int pixel_index(SceGxmColorSurfaceType type, unsigned int x, unsigned int y) {
    if (type == SCE_GXM_COLOR_SURFACE_TILED)
        return ((y / TILE) * (SIZE / TILE) + x / TILE) * TILE * TILE + (y % TILE) * TILE + x % TILE;
    if (type == SCE_GXM_COLOR_SURFACE_SWIZZLED)
        return (spread_bits(x) << 1) | spread_bits(y);
    return y * SIZE + x;
}

static unsigned int read_pixel(const surface_case *test, volatile void *memory, unsigned int x, unsigned int y) {
    const unsigned int index = pixel_index(test->type, x, y);
    if (test->bytes == 2)
        return ((volatile unsigned short *)memory)[index];
    return ((volatile unsigned int *)memory)[index];
}

// A value for each pixel that is not the one of its neighbors
static unsigned int pattern(const surface_case *test, unsigned int x, unsigned int y, unsigned int seed) {
    const unsigned int value = (y * SIZE + x + seed) * 0x01030507u;
    return test->bytes == 2 ? value & 0xFFFF : value;
}

static void write_rows(const surface_case *test, volatile void *memory, unsigned int rows, unsigned int seed) {
    for (unsigned int y = 0; y < rows; y++) {
        for (unsigned int x = 0; x < SIZE; x++) {
            const unsigned int index = pixel_index(test->type, x, y);
            if (test->bytes == 2)
                ((volatile unsigned short *)memory)[index] = pattern(test, x, y, seed);
            else
                ((volatile unsigned int *)memory)[index] = pattern(test, x, y, seed);
        }
    }
}

static SceGxmRenderTarget *find_target(unsigned int width, unsigned int rows) {
    if (width != SIZE)
        return width < SIZE ? narrow_target : wide_target;
    if (rows == SIZE)
        return target;
    return rows == SIZE / 2 ? half_target : strip_target;
}

// A scene on the first rows and columns of the surface that clears them, or draws
// the rectangle without a clear
static void draw_part(const surface_case *test, volatile void *memory, unsigned int width, unsigned int rows,
                      bool clear) {
    SceGxmColorSurface surface;
    check("init the surface",
          sceGxmColorSurfaceInit(&surface, test->format, test->type, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                 SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, width, rows, width > SIZE ? width : SIZE,
                                 (void *)memory));
    check("begin the scene",
          render_begin_surface(find_target(width, rows), NULL, &surface, NULL, width, rows));
    if (clear)
        render_clear(CLEAR_COLOR);
    else
        render_rect(flat, RECT_BEGIN, RECT_BEGIN, RECT_END, RECT_END, 0.5f, DRAW_COLOR);
    check("end the scene", render_end_surface());
    sceGxmFinish(render_context);
}

static void draw_rows(const surface_case *test, volatile void *memory, unsigned int rows, bool clear) {
    draw_part(test, memory, SIZE, rows, clear);
}

static void draw(const surface_case *test, volatile void *memory, bool clear) {
    draw_rows(test, memory, SIZE, clear);
}

// Clears the surface and reads all of it. Returns what the clear stored in each
// pixel.
static unsigned int clear_and_read(const surface_case *test, volatile void *memory) {
    draw(test, memory, true);
    for (unsigned int y = 0; y < SIZE; y++) {
        for (unsigned int x = 0; x < SIZE; x++)
            sink = read_pixel(test, memory, x, y);
    }
    return read_pixel(test, memory, 0, 0);
}

// The upper half has the pattern of seed, or the color fill if it is not 0
static void report(const char *name, const surface_case *test, volatile void *memory, unsigned int rows,
                   unsigned int seed, unsigned int fill, unsigned int cleared) {
    const unsigned int drawn = read_pixel(test, memory, SIZE / 2, SIZE / 2);
    unsigned int written_pixels = 0, cleared_pixels = 0, drawn_pixels = 0;
    for (unsigned int y = 0; y < SIZE; y++) {
        for (unsigned int x = 0; x < SIZE; x++) {
            const unsigned int pixel = read_pixel(test, memory, x, y);
            if (x >= RECT_BEGIN && x < RECT_END && y >= RECT_BEGIN && y < RECT_END)
                drawn_pixels += pixel == drawn && pixel != cleared;
            else if (y < rows)
                written_pixels += pixel == (fill != 0 ? fill : pattern(test, x, y, seed));
            else
                cleared_pixels += pixel == cleared;
        }
    }
    PRINTF(written_pixels, "%s: pixels that keep what was written", name);
    PRINTF(cleared_pixels, "%s: pixels that keep the clear", name);
    PRINTF(drawn_pixels, "%s: pixels of the rectangle", name);
}

static void run_format(const surface_case *test) {
    volatile void *memory = surface_memory();
    const unsigned int cleared = clear_and_read(test, memory);
    write_rows(test, memory, SIZE / 2, 1);
    draw(test, memory, false);
    report(test->name, test, memory, SIZE / 2, 1, 0, cleared);
}

static void run_twice(void) {
    const surface_case *test = &format_cases[0];
    volatile void *memory = surface_memory();
    const unsigned int cleared = clear_and_read(test, memory);
    write_rows(test, memory, SIZE / 2, 1);
    draw(test, memory, false);
    write_rows(test, memory, SIZE / 2, 0x1234);
    draw(test, memory, false);
    report("twice", test, memory, SIZE / 2, 0x1234, 0, cleared);
}

static void run_new_memory(void) {
    const surface_case *test = &format_cases[0];
    volatile void *memory = surface_memory();
    write_rows(test, memory, SIZE, 1);
    draw(test, memory, false);
    report("new memory", test, memory, SIZE, 1, 0, 0);
}

static void run_another_format(void) {
    const surface_case *test = &format_cases[0];
    const surface_case before = { "", SCE_GXM_COLOR_FORMAT_R5G6B5, SCE_GXM_COLOR_SURFACE_LINEAR, 2 };
    volatile void *memory = surface_memory();
    clear_and_read(&before, memory);
    write_rows(test, memory, SIZE, 1);
    draw(test, memory, false);
    report("another format", test, memory, SIZE, 1, 0, 0);
}

static void run_transfer(const char *name, bool fill) {
    const surface_case *test = &format_cases[0];
    volatile void *memory = surface_memory();
    volatile void *source = surface_memory();
    write_rows(test, source, SIZE, 1);
    const unsigned int cleared = clear_and_read(test, memory);
    if (fill)
        check("fill", sceGxmTransferFill(FILL_COLOR, SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR, (void *)memory, 0, 0, SIZE,
                                         SIZE / 2, SIZE * 4, NULL, 0, NULL));
    else
        check("copy", sceGxmTransferCopy(SIZE, SIZE / 2, 0, 0, SCE_GXM_TRANSFER_COLORKEY_NONE,
                                         SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR, SCE_GXM_TRANSFER_LINEAR,
                                         (const void *)source, 0, 0, SIZE * 4, SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR,
                                         SCE_GXM_TRANSFER_LINEAR, (void *)memory, 0, 0, SIZE * 4, NULL, 0, NULL));
    check("finish the transfer", sceGxmTransferFinish());
    draw(test, memory, false);
    report(name, test, memory, SIZE / 2, 1, fill ? FILL_COLOR : 0, cleared);
}

static void run_after_fill(void) {
    const surface_case *test = &format_cases[0];
    volatile void *memory = surface_memory();
    clear_and_read(test, memory);
    check("fill", sceGxmTransferFill(FILL_COLOR, SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR, (void *)memory, 0, 0, SIZE, SIZE,
                                     SIZE * 4, NULL, 0, NULL));
    check("finish the transfer", sceGxmTransferFinish());
    write_rows(test, memory, SIZE / 2, 1);
    draw(test, memory, false);
    report("after a fill", test, memory, SIZE / 2, 1, 0, FILL_COLOR);
}

static void run_smaller_scene(void) {
    const surface_case *test = &format_cases[0];
    volatile void *memory = surface_memory();
    const unsigned int cleared = clear_and_read(test, memory);
    write_rows(test, memory, SIZE, 1);
    draw_rows(test, memory, SIZE / 2, false);
    draw(test, memory, false);
    report("smaller scene", test, memory, SIZE, 1, 0, cleared);
}

static unsigned int before[PIXELS];

static void read_memory(volatile void *memory) {
    for (unsigned int i = 0; i < PIXELS; i++)
        before[i] = ((volatile unsigned int *)memory)[i];
}

static void report_changes(const char *name, volatile void *memory) {
    unsigned int changed = 0, indices = 0;
    for (unsigned int i = 0; i < PIXELS; i++) {
        if (((volatile unsigned int *)memory)[i] != before[i]) {
            changed++;
            indices += i;
        }
    }
    PRINTF(changed, "%s: words that change", name);
    PRINTF(indices, "%s: the sum of their indices", name);
}

static void run_swizzled_fewer_rows(void) {
    const surface_case *test = &format_cases[2];
    volatile void *memory = surface_memory();
    clear_and_read(test, memory);
    write_rows(&format_cases[0], memory, SIZE, 1);
    read_memory(memory);
    draw_rows(test, memory, SIZE / 2, false);
    report_changes("swizzled, fewer rows", memory);
}

static void run_more_rows(void) {
    const surface_case *test = &format_cases[0];
    volatile void *memory = surface_memory();
    write_rows(test, memory, SIZE, 1);
    draw_rows(test, memory, SIZE / 2, false);
    read_memory(memory);
    // The first scene drew the upper half of the rectangle in the same color
    draw(test, memory, false);
    report_changes("more rows", memory);
}

static void run_other_format_stored(void) {
    const surface_case other = { "", SCE_GXM_COLOR_FORMAT_R5G6B5, SCE_GXM_COLOR_SURFACE_LINEAR, 2 };
    volatile void *memory = surface_memory();
    write_rows(&format_cases[0], memory, SIZE, 1);
    draw(&other, memory, true);
    read_memory(memory);
    draw(&format_cases[0], memory, false);
    report_changes("other format, stored", memory);
}

static void run_more_columns(void) {
    const surface_case *test = &format_cases[0];
    volatile void *memory = surface_memory();
    write_rows(test, memory, SIZE, 1);
    draw_part(test, memory, SIZE / 2, SIZE, false);
    read_memory(memory);
    draw(test, memory, false);
    report_changes("more columns", memory);
}

static void run_same_size(void) {
    const surface_case first = { "", SCE_GXM_COLOR_FORMAT_F16_R, SCE_GXM_COLOR_SURFACE_LINEAR, 2 };
    const surface_case last = { "", SCE_GXM_COLOR_FORMAT_U8U8_GR, SCE_GXM_COLOR_SURFACE_LINEAR, 2 };
    volatile void *memory = surface_memory();
    write_rows(&format_cases[0], memory, SIZE, 1);
    draw(&first, memory, true);
    read_memory(memory);
    draw(&last, memory, false);
    report_changes("other format, same size", memory);
}

static void run_wider_format(void) {
    const surface_case first = { "", SCE_GXM_COLOR_FORMAT_F16_R, SCE_GXM_COLOR_SURFACE_LINEAR, 2 };
    const surface_case last = { "", SCE_GXM_COLOR_FORMAT_U8_R, SCE_GXM_COLOR_SURFACE_LINEAR, 1 };
    volatile void *memory = surface_memory();
    write_rows(&format_cases[0], memory, SIZE, 1);
    draw(&first, memory, true);
    read_memory(memory);
    draw_part(&last, memory, SIZE * 2, SIZE, false);
    report_changes("other format, more columns", memory);
}

static void run_other_surface(const char *name, const surface_case *first, const surface_case *last) {
    volatile void *memory = surface_memory();
    write_rows(&format_cases[0], memory, SIZE, 1);
    draw(first, memory, false);
    read_memory(memory);
    draw_part(last, memory, last->bytes == 4 ? SIZE : SIZE * 2, SIZE, false);
    report_changes(name, memory);
}

static void run_inside(void) {
    const surface_case last = { "", SCE_GXM_COLOR_FORMAT_R5G6B5, SCE_GXM_COLOR_SURFACE_LINEAR, 2 };
    volatile void *memory = surface_memory();
    write_rows(&format_cases[0], memory, SIZE, 1);
    draw_rows(&format_cases[0], (volatile unsigned int *)memory + 16 * SIZE, 16, true);
    draw(&format_cases[0], memory, true);
    read_memory(memory);
    draw(&last, memory, false);
    report_changes("inside another surface", memory);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    check("create the render target", render_create_target(SIZE, SIZE, &target));
    check("create the smaller render target", render_create_target(SIZE, SIZE / 2, &half_target));
    check("create the narrow render target", render_create_target(SIZE / 2, SIZE, &narrow_target));
    check("create the render target of 16 rows", render_create_target(SIZE, 16, &strip_target));
    check("create the wide render target", render_create_target(SIZE * 2, SIZE, &wide_target));
    flat = render_color_program(NULL);
    check("create the program", flat == NULL ? -1 : 0);

    for (unsigned int i = 0; i < sizeof(format_cases) / sizeof(format_cases[0]); i++)
        run_format(&format_cases[i]);
    run_twice();
    run_new_memory();
    run_another_format();
    run_transfer("fill", true);
    run_transfer("copy", false);
    run_after_fill();
    run_smaller_scene();
    run_swizzled_fewer_rows();
    run_more_rows();
    run_other_format_stored();
    run_more_columns();
    run_same_size();
    run_wider_format();
    run_other_surface("A8B8G8R8 -> A4R4G4B4", &format_cases[0], &format_cases[7]);
    run_other_surface("tiled -> linear", &format_cases[1], &format_cases[0]);
    run_other_surface("linear -> tiled", &format_cases[0], &format_cases[1]);
    run_other_surface("linear -> swizzled", &format_cases[0], &format_cases[2]);
    run_other_surface("A8B8G8R8 -> A8R8G8B8", &format_cases[0], &format_cases[3]);
    run_inside();
    test_exit();
    return 0;
}
