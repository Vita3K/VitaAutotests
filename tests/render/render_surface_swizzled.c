// Checks where the GPU writes the pixels of a SCE_GXM_COLOR_SURFACE_SWIZZLED color surface in memory.
// Every pixel (x, y) is drawn as a flat color 0xFF800000 | (y << 8) | x in A8B8G8R8, so the word a
// color lands in tells which pixel it came from. The memory is filled with the marker 0x5A5A5A5A
// before each case, then all 16384 words of a 64 KiB block are scanned. A word holding the marker is
// untouched, a word with 0xFF80 in its top half is a pixel color, and any other word is neither.
// The cases, all A8B8G8R8 with a 32 bit output register and a stride equal to the width, each with
// a render target of its own size:
// - 1 swizzled 64x64
// - 2 swizzled 64x32
// - 3 swizzled 32x64
// - 4 swizzled 16x16
// - 5 swizzled 128x16
// For each case the test prints the counts of untouched, pixel colored and other words, and for each
// model of the word index of pixel (x, y) it prints how many pixel colors sit at the index that model
// gives. It also prints how many pixels have their color in no word, and the word index and pixel of
// the first pixel colors that match no model. A pixel drawn into more than one word shows as more
// words with a pixel color than pixels.
// With m the smaller of width and height, the square models give the index b * m * m + s, where
// s = morton(x % m, y % m) and b = x / m when the width is larger than the height, else y / m. Their
// morton code puts bit k of y at bit 2k and bit k of x at bit 2k + 1, or the other way round for
// square x first. The plain model has no square part: it is morton y first over the whole x and y,
// with the bits of the longer of the two placed above the bits both have.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define BLOCK_SIZE (64 * 1024)
#define BLOCK_WORDS (BLOCK_SIZE / 4)
#define MARKER 0x5A5A5A5Au
#define PIXEL_TOP 0xFF80u
#define PIXEL_BASE 0xFF800000u
// The most pixels in one case, 64 by 64
#define MAX_PIXELS 4096
// Pixels per render_colored call, 6 vertices each, which stays under RENDER_MAX_VERTICES
#define PIXELS_PER_DRAW 680
#define MAX_UNMATCHED 4

typedef struct surface_case {
    const char *name;
    unsigned int width;
    unsigned int height;
} surface_case;

enum { MODEL_SQUARE_Y_FIRST, MODEL_SQUARE_X_FIRST, MODEL_PLAIN, MODEL_COUNT };

static const char *model_names[MODEL_COUNT] = {
    "square y first",
    "square x first",
    "plain morton y first",
};

static const surface_case cases[] = {
    { "swizzled 64x64", 64, 64 },
    { "swizzled 64x32", 64, 32 },
    { "swizzled 32x64", 32, 64 },
    { "swizzled 16x16", 16, 16 },
    { "swizzled 128x16", 128, 16 },
};

typedef struct unmatched_word {
    int index;
    int x;
    int y;
} unmatched_word;

typedef struct scan_result {
    int untouched;
    int pixel_words;
    int other_words;
    int distinct;
    int model_hits[MODEL_COUNT];
    int unmatched_count;
    unmatched_word unmatched[MAX_UNMATCHED];
} scan_result;

static SceGxmFragmentProgram *color_program;
static void *block_memory;
static volatile unsigned int *words;
static render_color_vertex pixel_vertices[PIXELS_PER_DRAW * 6];
// Set for each pixel found in the current case, cleared before each scan
static unsigned char seen[MAX_PIXELS];

// The number of bits needed to hold v, 0 for 0
static int bit_count(unsigned int v) {
    int n = 0;
    while ((v >> n) != 0)
        n++;
    return n;
}

// Interleaves the low bits of x and y. The bits both have are interleaved in pairs, y first or x
// first. Each bit of the longer one above that is placed at its bit number plus the shorter length.
static unsigned int morton(unsigned int x, unsigned int y, int bits_x, int bits_y, int y_first) {
    const int common = bits_x < bits_y ? bits_x : bits_y;
    unsigned int index = 0;
    for (int k = 0; k < common; k++) {
        const unsigned int x_bit = (x >> k) & 1;
        const unsigned int y_bit = (y >> k) & 1;
        if (y_first)
            index |= (y_bit << (2 * k)) | (x_bit << (2 * k + 1));
        else
            index |= (x_bit << (2 * k)) | (y_bit << (2 * k + 1));
    }
    for (int k = common; k < bits_x; k++)
        index |= ((x >> k) & 1) << (common + k);
    for (int k = common; k < bits_y; k++)
        index |= ((y >> k) & 1) << (common + k);
    return index;
}

// The word index of pixel (x, y) of a width by height surface under model
static unsigned int model_index(int model, unsigned int x, unsigned int y, unsigned int width,
                                unsigned int height) {
    if (model == MODEL_PLAIN)
        return morton(x, y, bit_count(width - 1), bit_count(height - 1), 1);
    const unsigned int m = width < height ? width : height;
    const int bits = bit_count(m - 1);
    const unsigned int block = width > height ? x / m : y / m;
    const int y_first = model == MODEL_SQUARE_Y_FIRST;
    return block * m * m + morton(x % m, y % m, bits, bits, y_first);
}

// The color of pixel (x, y)
static unsigned int pixel_color(int x, int y) {
    return PIXEL_BASE | ((unsigned int)y << 8) | (unsigned int)x;
}

static void fill_marker(void) {
    for (int i = 0; i < BLOCK_WORDS; i++)
        words[i] = MARKER;
}

static void set_vertex(render_color_vertex *v, float x, float y, unsigned int color) {
    v->x = x;
    v->y = y;
    v->z = 0.5f;
    v->color = color;
}

// Draws count pixels from pixel first on, two triangles each, in the color of each pixel
static void draw_pixels(int width, int first, int count) {
    for (int i = 0; i < count; i++) {
        const int x = (first + i) % width;
        const int y = (first + i) / width;
        const unsigned int color = pixel_color(x, y);
        render_color_vertex *v = &pixel_vertices[i * 6];
        set_vertex(v + 0, (float)x, (float)y, color);
        set_vertex(v + 1, (float)(x + 1), (float)y, color);
        set_vertex(v + 2, (float)x, (float)(y + 1), color);
        set_vertex(v + 3, (float)(x + 1), (float)y, color);
        set_vertex(v + 4, (float)(x + 1), (float)(y + 1), color);
        set_vertex(v + 5, (float)x, (float)(y + 1), color);
    }
    render_colored(color_program, SCE_GXM_PRIMITIVE_TRIANGLES, pixel_vertices, count * 6);
}

// Draws every pixel of a width by height surface, in batches
static void draw_all(int width, int pixels) {
    for (int first = 0; first < pixels; first += PIXELS_PER_DRAW) {
        const int left = pixels - first;
        draw_pixels(width, first, left < PIXELS_PER_DRAW ? left : PIXELS_PER_DRAW);
    }
}

// Notes a decoded pixel word at index, which is at (x, y) of a width by height surface
static void note_pixel_word(int index, unsigned int x, unsigned int y, unsigned int width, unsigned int height,
                            scan_result *r) {
    int matched = 0;
    if (x < width && y < height) {
        if (!seen[y * width + x]) {
            seen[y * width + x] = 1;
            r->distinct++;
        }
        for (int m = 0; m < MODEL_COUNT; m++) {
            if (model_index(m, x, y, width, height) == (unsigned int)index) {
                r->model_hits[m]++;
                matched = 1;
            }
        }
    }
    if (!matched && r->unmatched_count < MAX_UNMATCHED) {
        unmatched_word *u = &r->unmatched[r->unmatched_count];
        u->index = index;
        u->x = (int)x;
        u->y = (int)y;
        r->unmatched_count++;
    }
}

// Classifies the word at index of the block for a width by height surface
static void scan_word(int index, unsigned int width, unsigned int height, scan_result *r) {
    const unsigned int w = words[index];
    if (w == MARKER) {
        r->untouched++;
    } else if ((w >> 16) == PIXEL_TOP) {
        r->pixel_words++;
        note_pixel_word(index, w & 0xFF, (w >> 8) & 0xFF, width, height, r);
    } else {
        r->other_words++;
    }
}

static void scan_block(unsigned int width, unsigned int height, scan_result *r) {
    for (int i = 0; i < BLOCK_WORDS; i++)
        scan_word(i, width, height, r);
}

static void print_scan(const surface_case *c, const scan_result *r) {
    PRINTF(r->untouched, "%s: words untouched", c->name);
    PRINTF(r->pixel_words, "%s: words with a pixel color", c->name);
    PRINTF(r->other_words, "%s: words not a pixel color or the marker", c->name);
    for (int m = 0; m < MODEL_COUNT; m++)
        PRINTF(r->model_hits[m], "%s: pixels where the %s model puts them", c->name, model_names[m]);
    PRINTF((int)(c->width * c->height) - r->distinct, "%s: pixels missing", c->name);
    for (int i = 0; i < r->unmatched_count; i++)
        PRINTF(r->unmatched[i].index, "%s: word index of x %d y %d", c->name, r->unmatched[i].x,
               r->unmatched[i].y);
}

static void scan_case(const surface_case *c) {
    scan_result r = { 0 };
    for (int p = 0; p < MAX_PIXELS; p++)
        seen[p] = 0;
    scan_block(c->width, c->height, &r);
    print_scan(c, &r);
}

// Makes the color surface of c over the block, a render target of its size, and runs a scene
static void run_case(const surface_case *c) {
    SceGxmColorSurface surface;
    SceGxmRenderTarget *target = NULL;
    const int init = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_SWIZZLED,
                                            SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                            c->width, c->height, c->width, block_memory);
    PRINTF(init, "%s: color surface init", c->name);
    const int created = render_create_target(c->width, c->height, &target);
    PRINTF(created, "%s: render target create", c->name);
    // A scene needs a surface and a target that were made
    if (init < 0 || created < 0)
        return;
    fill_marker();
    PRINTF(render_begin_surface(target, NULL, &surface, NULL, c->width, c->height), "%s: begin scene",
           c->name);
    draw_all((int)c->width, (int)(c->width * c->height));
    PRINTF(render_end_surface(), "%s: render", c->name);
    scan_case(c);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    color_program = render_color_program(NULL);
    if (color_program == NULL)
        test_exit();

    int memory_error = 0;
    block_memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &memory_error);
    PRINT("allocate the surface memory", memory_error);
    if (block_memory == NULL)
        test_exit();
    words = block_memory;

    for (int i = 0; i < (int)(sizeof(cases) / sizeof(cases[0])); i++)
        run_case(&cases[i]);

    test_exit();
    return 0;
}
