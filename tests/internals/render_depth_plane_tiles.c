// Checks how the stored depth of a sloped triangle compares with its exact plane, tile by tile. The
// color surface is linear A8B8G8R8 of 128 by 128 pixels with a 32 bit output register. The depth
// stencil surface is a linear S8D24 surface of 128 by 128 samples with no stencil data, force load
// disabled, force store enabled, a background depth of 1 and a background stencil of 0, its block
// filled with 0x5A5A5A5A. Each is at the base of its own 256 KiB USER_RW_UNCACHE block.
//
// Each case runs one scene with no clear, depth test always and depth writes on. Positions are in
// 1/16 of a pixel and depths in 2^-24, so each vertex is exact as a float.
// - "same triangle": the triangle (64, 48), (464, 144), (176, 448) with depths 3355443, 11744051 and
//   7549747, drawn in tiles (0, 0), (1, 0), (2, 1) and (3, 3) of 32 by 32 pixels, moved by the tile's
//   origin
// - "triangle A": the triangle (212, 1622), (160, 359), (974, 438) with depths 3314629, 13588166 and
//   2679057
// - "triangle B": the triangle (1551, 60), (1486, 1497), (923, 1931) with depths 14649169, 12199504
//   and 4400181
// A covered word is one that is neither the fill nor the background 0x00FFFFFF. For each covered word
// the test takes the exact depth of the triangle that covers it at the pixel centre, as
// floor(z * 2^24) from the edge functions in integers, and for "same triangle" the triangle of the
// word's tile.
//
// For each tile of each case with covered words the test prints the number of covered words and how
// many of them are the exact value minus 1, the exact value, the exact value plus 1, and other
// values. For "same triangle" it also prints, for each tile but (0, 0), the number of words that
// differ from the word at the same offset in tile (0, 0).
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 128
#define TILE 32
#define TILES (SIZE / TILE)
#define BLOCK_BYTES (256 * 1024)
#define BLOCK_WORDS (BLOCK_BYTES / 4)
#define COLOR_FILL_WORD 0xFF808080u
#define DEPTH_FILL_WORD 0x5A5A5A5Au
#define GREEN 0xFF00FF00u

typedef struct triangle {
    int x[3], y[3], z[3];
} triangle;

static const triangle same = { { 64, 464, 176 }, { 48, 144, 448 }, { 3355443, 11744051, 7549747 } };
static const triangle tri_a = { { 212, 160, 974 }, { 1622, 359, 438 }, { 3314629, 13588166, 2679057 } };
static const triangle tri_b = { { 1551, 1486, 923 }, { 60, 1497, 1931 }, { 14649169, 12199504, 4400181 } };
static const int same_tiles[4][2] = { { 0, 0 }, { 1, 0 }, { 2, 1 }, { 3, 3 } };

static unsigned int *color_mem;
static unsigned int *depth_mem;
static SceGxmColorSurface color_surface;
static SceGxmDepthStencilSurface depth_surface;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

static void fill_words(unsigned int *mem, unsigned int value) {
    volatile unsigned int *words = mem;
    for (int i = 0; i < BLOCK_WORDS; i++)
        words[i] = value;
}

static void setup(void) {
    int error = 0;
    color_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, &error);
    PRINT("allocate the color memory", error);
    depth_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, &error);
    PRINT("allocate the depth memory", error);
    if (color_mem == NULL || depth_mem == NULL)
        test_exit();
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    program = render_color_program(NULL);
    PRINT("create the color program", program == NULL ? -1 : 0);
    if (created < 0 || program == NULL)
        test_exit();
}

static int setup_surfaces(void) {
    const int color = sceGxmColorSurfaceInit(&color_surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8,
                                             SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                             SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE, SIZE, color_mem);
    if (color < 0)
        return color;
    const int depth = sceGxmDepthStencilSurfaceInit(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
                                                    SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, depth_mem, NULL);
    if (depth < 0)
        return depth;
    sceGxmDepthStencilSurfaceSetBackgroundDepth(&depth_surface, 1.0f);
    sceGxmDepthStencilSurfaceSetBackgroundStencil(&depth_surface, 0);
    sceGxmDepthStencilSurfaceSetForceLoadMode(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    return 0;
}

static void draw_triangle(const triangle *t, int dx, int dy) {
    render_color_vertex v[3];
    for (int k = 0; k < 3; k++) {
        v[k].x = (float)(t->x[k] + dx) / 16.0f;
        v[k].y = (float)(t->y[k] + dy) / 16.0f;
        v[k].z = (float)t->z[k] / 16777216.0f;
        v[k].color = GREEN;
    }
    render_colored(program, SCE_GXM_PRIMITIVE_TRIANGLES, v, 3);
}

static long long floor_div(long long a, long long b) {
    long long q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0)))
        q--;
    return q;
}

// floor(z * 2^24) of the plane of t moved by (dx, dy) at the centre of pixel (px, py)
static long long exact_word(const triangle *t, int dx, int dy, int px, int py) {
    long long x[3], y[3];
    for (int k = 0; k < 3; k++) {
        x[k] = t->x[k] + dx;
        y[k] = t->y[k] + dy;
    }
    const long long cx = px * 16 + 8, cy = py * 16 + 8;
    long long e[3];
    for (int k = 0; k < 3; k++) {
        const int a = (k + 1) % 3, b = (k + 2) % 3;
        e[k] = (x[b] - x[a]) * (cy - y[a]) - (y[b] - y[a]) * (cx - x[a]);
    }
    const long long area = e[0] + e[1] + e[2];
    return floor_div(e[0] * t->z[0] + e[1] * t->z[1] + e[2] * t->z[2], area);
}

static int run_scene(const char *name, const triangle *t, int same_case) {
    fill_words(color_mem, COLOR_FILL_WORD);
    fill_words(depth_mem, DEPTH_FILL_WORD);
    const int init = setup_surfaces();
    PRINTF(init, "%s: set up the surfaces", name);
    if (init < 0)
        return init;
    const int begin = render_begin_surface(target, NULL, &color_surface, &depth_surface, SIZE, SIZE);
    if (begin >= 0) {
        sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
        sceGxmSetBackDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
        sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
        sceGxmSetBackDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
        if (same_case) {
            for (int i = 0; i < 4; i++)
                draw_triangle(t, same_tiles[i][0] * TILE * 16, same_tiles[i][1] * TILE * 16);
        } else {
            draw_triangle(t, 0, 0);
        }
    }
    const int result = render_end_surface();
    PRINTF(begin, "%s: begin scene", name);
    PRINTF(result, "%s: render", name);
    return begin < 0 ? begin : result;
}

static void report(const char *name, const triangle *t, int same_case) {
    const volatile unsigned int *words = depth_mem;
    for (int ty = 0; ty < TILES; ty++) {
        for (int tx = 0; tx < TILES; tx++) {
            const int dx = same_case ? tx * TILE * 16 : 0, dy = same_case ? ty * TILE * 16 : 0;
            int covered = 0, below = 0, equal = 0, above = 0, other = 0, unlike = 0;
            for (int y = ty * TILE; y < (ty + 1) * TILE; y++) {
                for (int x = tx * TILE; x < (tx + 1) * TILE; x++) {
                    const unsigned int w = words[y * SIZE + x];
                    if (same_case && (tx || ty) && w != words[(y - ty * TILE) * SIZE + x - tx * TILE])
                        unlike++;
                    if (w == DEPTH_FILL_WORD || w == 0x00FFFFFFu)
                        continue;
                    covered++;
                    const long long d = (long long)(w & 0xFFFFFF) - exact_word(t, dx, dy, x, y);
                    if (d == -1)
                        below++;
                    else if (d == 0)
                        equal++;
                    else if (d == 1)
                        above++;
                    else
                        other++;
                }
            }
            if (!covered)
                continue;
            char line[200];
            const int len = sceClibSnprintf(line, sizeof(line),
                                            "%s: tile (%d, %d): covered %d, exact - 1: %d, exact: %d, exact + 1: %d, "
                                            "other: %d\n",
                                            name, tx, ty, covered, below, equal, above, other);
            test_output(line, len < (int)sizeof(line) ? len : (int)sizeof(line) - 1);
            if (same_case && (tx || ty))
                PRINTF(unlike, "%s: tile (%d, %d): words unlike tile (0, 0)", name, tx, ty);
        }
    }
}

int main(void) {
    const int init = render_init();
    PRINT("set up rendering", init);
    if (init < 0)
        test_exit();
    setup();
    if (run_scene("same triangle", &same, 1) >= 0)
        report("same triangle", &same, 1);
    if (run_scene("triangle A", &tri_a, 0) >= 0)
        report("triangle A", &tri_a, 0);
    if (run_scene("triangle B", &tri_b, 0) >= 0)
        report("triangle B", &tri_b, 0);
    test_exit();
    return 0;
}
