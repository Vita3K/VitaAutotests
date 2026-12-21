// Checks whether a scene keeps what the CPU wrote to a linear color surface before the scene, so
// whether the GPU starts from the surface memory or from something else. The surface is A8B8G8R8,
// linear, 128 by 64 pixels with a stride of 128 pixels, in 32 KiB of a 64 KiB USER_RW_UNCACHE block,
// drawn through a render target of the same size with 32 bit output registers. After each case every
// pixel gets a class: P for the pattern word 0xA5000000 | i, where i is the pixel index, R for red
// 0xFF0000FF, G for green 0xFF00FF00, 0 for zero, and X for anything else. The case prints the count
// of each class, then a map of the 8 by 8 pixel blocks, one character per block, which is the class
// of the block or + when its pixels are mixed. The cases:
// - cpu rows then rect: a red clear, then the CPU writes the pattern to rows 0 to 7 and to columns
//   100 to 127 of every row, then a green rectangle from (20, 12) to (52, 36) with no clear
// - cpu rows then no draws: the same, but the second scene has no draws
// - cpu write inside a scene: a red clear, then a second scene where the CPU writes the pattern to
//   rows 56 to 63 before a green rectangle from (20, 12) to (52, 36)
// - two scenes then one finish: a red clear in a scene that ends without sceGxmFinish, then a second
//   scene with a green rectangle from (20, 12) to (52, 36) that finishes
// - rect on zeroed memory: the CPU writes 0 to the whole surface, then a scene with the green
//   rectangle from (20, 12) to (52, 36)
// The first four cases write 0 to the surface before they start.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define KIB 0x400
#define WIDTH 128
#define HEIGHT 64
#define STRIDE 128
#define WORDS (WIDTH * HEIGHT)
#define BLOCK_SIZE (64 * KIB)
#define BLOCK_PIXELS 8
#define BLOCK_COLUMNS (WIDTH / BLOCK_PIXELS)
#define BLOCK_ROWS (HEIGHT / BLOCK_PIXELS)
#define CLASS_COUNT 5
#define RED 0xFF0000FFu
#define GREEN 0xFF00FF00u
#define PATTERN_TAG 0xA5000000u
#define RECT_X0 20.0f
#define RECT_Y0 12.0f
#define RECT_X1 52.0f
#define RECT_Y1 36.0f
// Rows and columns the CPU writes in the first case
#define CPU_ROWS 8
#define CPU_COLUMN 100
// Rows the CPU writes inside a scene in the third case
#define SCENE_WRITE_FIRST 56
#define SCENE_WRITE_END 64

// Class letters, indexed by the class of pixel_class()
static const char class_letters[] = "PRG0X";

static SceGxmColorSurface surface;
static SceGxmRenderTarget *render_target;
static SceGxmFragmentProgram *flat;
static void *surface_mem;
static volatile unsigned int *words;

// The word a pixel holds after the CPU writes its pattern
static unsigned int pattern(int index) {
    return PATTERN_TAG | (unsigned int)index;
}

// Writes 0 to every word of the surface with plain stores
static void fill_zero(void) {
    for (int i = 0; i < WORDS; i++)
        words[i] = 0;
}

// Writes the pattern to the pixels of rows first_row up to end_row
static void write_pattern_rows(int first_row, int end_row) {
    for (int i = first_row * STRIDE; i < end_row * STRIDE; i++)
        words[i] = pattern(i);
}

// Writes the pattern to rows 0 to 7 and to columns 100 to 127 of every row
static void write_pattern_rows_and_columns(void) {
    for (int i = 0; i < WORDS; i++) {
        const int x = i % STRIDE, y = i / STRIDE;
        if (y < CPU_ROWS || x >= CPU_COLUMN)
            words[i] = pattern(i);
    }
}

// Returns the index in class_letters of the class of the pixel at index
static int pixel_class(int index) {
    const unsigned int word = words[index];
    if (word == pattern(index))
        return 0;
    if (word == RED)
        return 1;
    if (word == GREEN)
        return 2;
    if (word == 0)
        return 3;
    return 4;
}

// Returns the class letter of the block at block column bx and block row by, or + when mixed
static char block_letter(int bx, int by) {
    const int first = by * BLOCK_PIXELS * STRIDE + bx * BLOCK_PIXELS;
    const int cls = pixel_class(first);
    for (int y = 0; y < BLOCK_PIXELS; y++) {
        for (int x = 0; x < BLOCK_PIXELS; x++) {
            if (pixel_class(first + y * STRIDE + x) != cls)
                return '+';
        }
    }
    return class_letters[cls];
}

// Prints one row of the block map of a case
static void report_map_row(const char *name, int by) {
    char row[BLOCK_COLUMNS + 1];
    char line[160];
    for (int bx = 0; bx < BLOCK_COLUMNS; bx++)
        row[bx] = block_letter(bx, by);
    row[BLOCK_COLUMNS] = '\0';
    const int len = sceClibSnprintf(line, sizeof(line), "%s map row %d: %s\n", name, by, row);
    test_output(line, len < (int)sizeof(line) ? len : (int)sizeof(line) - 1);
}

// Prints the count of each pixel class, then the block map
static void report_surface(const char *name) {
    int counts[CLASS_COUNT] = { 0 };
    for (int i = 0; i < WORDS; i++)
        counts[pixel_class(i)]++;
    for (int k = 0; k < CLASS_COUNT; k++)
        PRINTF(counts[k], "%s: %c pixels", name, class_letters[k]);
    for (int by = 0; by < BLOCK_ROWS; by++)
        report_map_row(name, by);
}

// Prints the result of scene number scene of a case
static void report_scene(const char *name, int scene, int result) {
    PRINTF(result, "%s: scene %d result", name, scene);
}

// Makes the surface memory and its color surface, and a render target of the same size
static int setup_surface(void) {
    int error = 0;
    surface_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    if (surface_mem == NULL)
        return error;
    words = surface_mem;
    const int color_result = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8,
                                                    SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                                    SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH, HEIGHT, STRIDE,
                                                    surface_mem);
    PRINT("color surface init", color_result);
    if (color_result < 0)
        return color_result;
    const int target_result = render_create_target(WIDTH, HEIGHT, &render_target);
    PRINT("render target", target_result);
    return target_result;
}

// Sets up rendering, the flat color program and the surface, and returns the first error
static int setup(void) {
    const int render = render_init();
    PRINT("set up rendering", render);
    if (render < 0)
        return render;
    flat = render_color_program(NULL);
    const int program = flat == NULL ? -1 : 0;
    PRINT("color program", program);
    if (program < 0)
        return program;
    const int surface_result = setup_surface();
    PRINT("set up surface", surface_result);
    return surface_result;
}

// Starts a scene on the surface, with no depth surface and no valid region
static int begin_scene(void) {
    return render_begin_surface(render_target, NULL, &surface, NULL, WIDTH, HEIGHT);
}

// A scene that clears the surface to color, then ends it
static int clear_scene(unsigned int color) {
    const int begin = begin_scene();
    if (begin < 0)
        return begin;
    render_clear(color);
    return render_end_surface();
}

// A scene with the green rectangle, then ends it
static int rect_scene(void) {
    const int begin = begin_scene();
    if (begin < 0)
        return begin;
    render_rect(flat, RECT_X0, RECT_Y0, RECT_X1, RECT_Y1, 0.5f, GREEN);
    return render_end_surface();
}

// A scene with no draws, then ends it
static int empty_scene(void) {
    const int begin = begin_scene();
    if (begin < 0)
        return begin;
    return render_end_surface();
}

// A scene where the CPU writes rows 56 to 63 before the green rectangle
static int write_then_rect_scene(void) {
    const int begin = begin_scene();
    if (begin < 0)
        return begin;
    write_pattern_rows(SCENE_WRITE_FIRST, SCENE_WRITE_END);
    render_rect(flat, RECT_X0, RECT_Y0, RECT_X1, RECT_Y1, 0.5f, GREEN);
    return render_end_surface();
}

// A red clear that ends with sceGxmEndScene only, so the scene is not finished
static int clear_scene_no_finish(void) {
    const int begin = begin_scene();
    if (begin < 0)
        return begin;
    render_clear(RED);
    return sceGxmEndScene(render_context, NULL, NULL);
}

static void case_rows_then_rect(void) {
    const char *name = "cpu rows then rect";
    fill_zero();
    report_scene(name, 1, clear_scene(RED));
    write_pattern_rows_and_columns();
    report_scene(name, 2, rect_scene());
    report_surface(name);
}

static void case_rows_then_no_draws(void) {
    const char *name = "cpu rows then no draws";
    fill_zero();
    report_scene(name, 1, clear_scene(RED));
    write_pattern_rows_and_columns();
    report_scene(name, 2, empty_scene());
    report_surface(name);
}

static void case_write_inside_scene(void) {
    const char *name = "cpu write inside a scene";
    fill_zero();
    report_scene(name, 1, clear_scene(RED));
    report_scene(name, 2, write_then_rect_scene());
    report_surface(name);
}

static void case_two_scenes_then_one_finish(void) {
    const char *name = "two scenes then one finish";
    fill_zero();
    // Both scenes go to the GPU before anything prints, since a print takes long enough for the first
    // one to end
    const int first = clear_scene_no_finish();
    const int second = rect_scene();
    report_scene(name, 1, first);
    report_scene(name, 2, second);
    report_surface(name);
}

static void case_rect_on_zeroed_memory(void) {
    const char *name = "rect on zeroed memory";
    fill_zero();
    report_scene(name, 1, rect_scene());
    report_surface(name);
}

int main(void) {
    const int setup_result = setup();
    if (setup_result < 0)
        test_exit();
    case_rows_then_rect();
    case_rows_then_no_draws();
    case_write_inside_scene();
    case_two_scenes_then_one_finish();
    case_rect_on_zeroed_memory();
    test_exit();
    return 0;
}
