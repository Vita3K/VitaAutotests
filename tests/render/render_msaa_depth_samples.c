// Checks where a 4x multisampled scene takes the depth of each sample of a sloped triangle: at the
// sample's position, at the pixel centre, or somewhere else. The render target is 64 by 64 pixels with
// 4x multisampling and a color program made for it. The color surface is linear A8B8G8R8 with a 32
// bit output register and SCE_GXM_COLOR_SURFACE_SCALE_NONE, 128 by 128 with a stride of 128, so it
// holds a pixel per sample. The depth stencil surface is a linear S8D24 surface of 128 by 128 samples
// with no stencil data, force load disabled, force store enabled, a background depth of 1 and a
// background stencil of 0. Each surface is at the base of its own 256 KiB USER_RW_UNCACHE block. The
// 4x samples are s0 (3/8, 1/8), s1 (7/8, 3/8), s2 (1/8, 5/8) and s3 (5/8, 7/8) of a pixel, stored
// at surface pixels (2x, 2y), (2x + 1, 2y), (2x, 2y + 1) and (2x + 1, 2y + 1) (render_msaa_resolve).
//
// One scene with no clear, depth test always and depth writes on, draws two green strips. Each is a
// plane whose depth rises from 0.25 by 1024 steps of 2^-24 over 64 pixels, 16 steps a pixel, so a
// sample offset of 1/16 of a pixel is one step. A depth d is stored as floor(d * 2^24)
// (render_depth_encode), 0x00400000 for 0.25.
// - "x slope": from (0, 56) to (64, 64), the depth rising with x
// - "y slope": from (16, 0) to (24, 64), the depth rising with y, drawn after the x slope
//
// The test prints, for pixels 0 to 3 along the x slope in row 60 and pixels 16 to 19 along the y slope
// in column 20, the depth word of each sample minus 0x00400000.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define TARGET 64
#define SIZE (2 * TARGET)
#define BLOCK_BYTES (256 * 1024)
#define BLOCK_WORDS (BLOCK_BYTES / 4)
#define FILL_WORD 0x5A5A5A5Au
#define GREEN 0xFF00FF00u
#define STEP (1.0f / 16777216.0f)
#define BASE 0.25f
#define RISE (1024.0f * STEP)

static unsigned int *color_mem;
static unsigned int *depth_mem;
static SceGxmColorSurface color_surface;
static SceGxmDepthStencilSurface depth_surface;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

static void fill_words(unsigned int *mem, int count, unsigned int value) {
    volatile unsigned int *words = mem;
    for (int i = 0; i < count; i++)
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
    const int created = render_create_target_multisample(TARGET, TARGET, SCE_GXM_MULTISAMPLE_4X, &target);
    PRINT("create the render target", created);
    error = 0;
    program = render_color_program_multisample(NULL, SCE_GXM_MULTISAMPLE_4X, &error);
    PRINT("create the color program", error);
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

static void draw(void) {
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetBackDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetBackDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    const render_color_vertex x_slope[4] = {
        { 0, 56, BASE, GREEN }, { 64, 56, BASE + RISE, GREEN }, { 0, 64, BASE, GREEN }, { 64, 64, BASE + RISE, GREEN }
    };
    render_colored(program, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, x_slope, 4);
    const render_color_vertex y_slope[4] = {
        { 16, 0, BASE, GREEN }, { 24, 0, BASE, GREEN }, { 16, 64, BASE + RISE, GREEN }, { 24, 64, BASE + RISE, GREEN }
    };
    render_colored(program, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, y_slope, 4);
}

static void report(void) {
    const volatile unsigned int *words = depth_mem;
    for (int p = 0; p < 4; p++) {
        for (int s = 0; s < 4; s++) {
            const int x = 2 * p + (s & 1), y = 2 * 60 + (s >> 1);
            PRINTF(words[y * SIZE + x] - 0x00400000u, "x slope, pixel (%d, 60), sample %d", p, s);
        }
    }
    for (int p = 0; p < 4; p++) {
        for (int s = 0; s < 4; s++) {
            const int x = 2 * 20 + (s & 1), y = 2 * (16 + p) + (s >> 1);
            PRINTF(words[y * SIZE + x] - 0x00400000u, "y slope, pixel (20, %d), sample %d", 16 + p, s);
        }
    }
}

int main(void) {
    const int init = render_init();
    PRINT("set up rendering", init);
    if (init < 0)
        test_exit();
    setup();
    fill_words(color_mem, BLOCK_WORDS, FILL_WORD);
    fill_words(depth_mem, BLOCK_WORDS, FILL_WORD);
    const int surfaces = setup_surfaces();
    PRINT("set up the surfaces", surfaces);
    if (surfaces < 0)
        test_exit();
    const int begin = render_begin_surface(target, NULL, &color_surface, &depth_surface, TARGET, TARGET);
    if (begin >= 0)
        draw();
    const int result = render_end_surface();
    PRINT("begin scene", begin);
    PRINT("render", result);
    if (begin >= 0)
        report();
    test_exit();
    return 0;
}
