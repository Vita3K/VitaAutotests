// Checks what later scenes see of a surface that a scene with a valid region drew to, without a read by the CPU between
// them.
// The render target has 128 by 128 pixels. The surfaces are linear, in USER_RW_UNCACHE memory that is new for each
// case, and have a pixel for each sample, or one for each pixel of the target if the scene downscales.
// The first scene draws red over all of the surface. The second one has a valid region of 64 by 32 pixels at (0, 0) and
// the region clip mode SCE_GXM_REGION_CLIP_NONE, and draws green over all of the target. Only the pixels in the region
// can be green then, the others stay red. The cases:
// - "as a texture": a scene draws the surface 1:1 with point filtering to an output surface, which is counted
// - "then a scene": a scene without a valid region draws white over the last 16 by 16 pixels of the target, which are
//   outside of the region, then the surface is counted
// - "clip outside of the region": the second scene draws green with SCE_GXM_REGION_CLIP_OUTSIDE and a region clip of
//   the last 32 by 32 pixels of the target, which its valid region doesn't have. So nothing can be green, and the
//   surface is counted
// - "depth as a texture": the same as the first case with a DF32 surface that is stored, and the depths 0x3E800040
//   instead of red and 0x3F4000C0 instead of green. It has a depth for each sample, also if the scene downscales. The
//   output gets the red the shader reads from an F32 texture, which is the lowest byte of a depth, so 0x40 and 0xC0. It
//   can be 1 away
// All scenes are waited for before the CPU counts.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define TARGET 128
#define REGION_WIDTH 64
#define REGION_HEIGHT 32
#define PART 16
#define CLIP 32
#define MAX_SIZE (2 * TARGET)
#define MAX_PIXELS (MAX_SIZE * MAX_SIZE)
#define RED 0xFF0000FFu
#define GREEN 0xFF00FF00u
#define WHITE 0xFFFFFFFFu
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))
// The color, the depth and the output
#define CASE_SURFACES 3

typedef union depth_bits {
    unsigned int word;
    float depth;
} depth_bits;

static const depth_bits first_depth = { 0x3E800040 }, region_depth = { 0x3F4000C0 };

static const struct {
    const char *name;
    SceGxmMultisampleMode multisample;
    SceGxmColorSurfaceScaleMode scale;
    // Pixels and samples of the surface for each pixel of the target, in x and in y
    int factor, samples;
} modes[] = {
    { "1x", SCE_GXM_MULTISAMPLE_NONE, SCE_GXM_COLOR_SURFACE_SCALE_NONE, 1, 1 },
    { "4x", SCE_GXM_MULTISAMPLE_4X, SCE_GXM_COLOR_SURFACE_SCALE_NONE, 2, 2 },
    { "4x downscale", SCE_GXM_MULTISAMPLE_4X, SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE, 1, 2 },
};

typedef enum { AS_TEXTURE, THEN_SCENE, CLIP_OUTSIDE, DEPTH_AS_TEXTURE, KINDS } case_kind;

static const char *const kind_names[KINDS]
    = { "as a texture", "then a scene", "clip outside of the region", "depth as a texture" };

// The first output target is as large as the targets, the second one has a pixel for each sample with 4x
static SceGxmRenderTarget *targets[COUNT(modes)], *output_targets[2];
static SceGxmFragmentProgram *programs[COUNT(modes)], *copy_program, *red_program;

static int begin(SceGxmRenderTarget *target, const SceGxmValidRegion *region, volatile unsigned int *color_memory,
                 int size, SceGxmColorSurfaceScaleMode scale, volatile unsigned int *depth_memory, int depth_stride,
                 int target_size) {
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR, scale,
                                       SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, size, size, size, (void *)color_memory);
    if (error == 0 && depth_memory != NULL) {
        error = sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, depth_stride, (void *)depth_memory,
                                              NULL);
        sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    }
    if (error < 0)
        return error;
    error = render_begin_surface(target, region, &color, depth_memory != NULL ? &depth : NULL, target_size,
                                 target_size);
    if (error < 0) {
        // This clears the error for the next scene
        render_end_surface();
        return error;
    }
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetRegionClip(render_context, SCE_GXM_REGION_CLIP_NONE, 0, 0, 0, 0);
    return 0;
}

static int draw_texture(case_kind kind, const volatile unsigned int *memory, int size, volatile unsigned int *output) {
    SceGxmTexture texture;
    const SceGxmTextureFormat format
        = kind == DEPTH_AS_TEXTURE ? SCE_GXM_TEXTURE_FORMAT_F32_R : SCE_GXM_TEXTURE_FORMAT_A8B8G8R8;
    int error = sceGxmTextureInitLinear(&texture, (const void *)memory, format, size, size, 0);
    if (error == 0)
        error = sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = begin(output_targets[size / TARGET - 1], NULL, output, size, SCE_GXM_COLOR_SURFACE_SCALE_NONE, NULL, 0,
                      size);
    if (error < 0)
        return error;
    render_textured_rect(kind == DEPTH_AS_TEXTURE ? red_program : copy_program, &texture, 0, 0, size, size, 0, 0, 1, 1);
    return render_end_surface();
}

static int is_right(case_kind kind, unsigned int pixel, int in_region) {
    if (kind != DEPTH_AS_TEXTURE)
        return pixel == (in_region && kind != CLIP_OUTSIDE ? GREEN : RED);
    const unsigned int red = (in_region ? region_depth.word : first_depth.word) & 0xFF;
    return pixel >= red - 1 && pixel <= red + 1;
}

static void run_case(int mode, case_kind kind, volatile unsigned int *memory) {
    static const SceGxmValidRegion region = { REGION_WIDTH - 1, REGION_HEIGHT - 1 };
    // The depth has samples, all else that is counted has pixels
    const int factor = kind == DEPTH_AS_TEXTURE ? modes[mode].samples : modes[mode].factor, size = TARGET * factor;
    const int color_size = TARGET * modes[mode].factor;
    volatile unsigned int *depth = kind == DEPTH_AS_TEXTURE ? memory + MAX_PIXELS : NULL;
    volatile unsigned int *output = memory + 2 * MAX_PIXELS;
    for (int i = 0; i < size * size; i++)
        output[i] = 0;

    int error = 0;
    for (int scene = 0; scene < 2 && error == 0; scene++) {
        error = begin(targets[mode], scene == 0 ? NULL : &region, memory, color_size, modes[mode].scale, depth, size,
                      TARGET);
        if (error < 0)
            break;
        if (scene == 1 && kind == CLIP_OUTSIDE)
            sceGxmSetRegionClip(render_context, SCE_GXM_REGION_CLIP_OUTSIDE, TARGET - CLIP, TARGET - CLIP, TARGET - 1,
                                TARGET - 1);
        render_rect(programs[mode], 0, 0, TARGET, TARGET, scene == 0 ? first_depth.depth : region_depth.depth,
                    scene == 0 ? RED : GREEN);
        error = render_end_surface();
    }
    if (error == 0 && kind == THEN_SCENE) {
        error = begin(targets[mode], NULL, memory, color_size, modes[mode].scale, NULL, 0, TARGET);
        if (error == 0) {
            render_rect(programs[mode], TARGET - PART, TARGET - PART, TARGET, TARGET, 0.5f, WHITE);
            error = render_end_surface();
        }
    } else if (error == 0 && kind != CLIP_OUTSIDE) {
        error = draw_texture(kind, depth != NULL ? depth : memory, size, output);
    }
    PRINTF(error, "%s, %s: scenes", modes[mode].name, kind_names[kind]);
    if (error < 0)
        return;

    const volatile unsigned int *counted = kind == THEN_SCENE || kind == CLIP_OUTSIDE ? memory : output;
    int inside = 0, outside = 0, part = 0;
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            const unsigned int pixel = counted[y * size + x];
            if (x < REGION_WIDTH * factor && y < REGION_HEIGHT * factor)
                inside += is_right(kind, pixel, 1);
            else if (kind == THEN_SCENE && x >= size - PART * factor && y >= size - PART * factor)
                part += pixel == WHITE;
            else
                outside += is_right(kind, pixel, 0);
        }
    }
    PRINTF(inside, "%s, %s: right pixels in the region", modes[mode].name, kind_names[kind]);
    PRINTF(outside, "%s, %s: right pixels outside of it", modes[mode].name, kind_names[kind]);
    if (kind == THEN_SCENE)
        PRINTF(part, "%s, %s: white pixels", modes[mode].name, kind_names[kind]);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = render_create_target(TARGET, TARGET, &output_targets[0]);
    if (error == 0)
        error = render_create_target(2 * TARGET, 2 * TARGET, &output_targets[1]);
    for (unsigned int i = 0; i < COUNT(modes) && error == 0; i++) {
        error = render_create_target_multisample(TARGET, TARGET, modes[i].multisample, &targets[i]);
        if (error == 0)
            programs[i] = render_color_program_multisample(NULL, modes[i].multisample, &error);
    }
    PRINT("create the render targets and programs", error);
    if (error < 0)
        test_exit();
    // The F32 texture has one component, and the shader takes four
    static const SceGxmBlendInfo red_only
        = { SCE_GXM_COLOR_MASK_R,      SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FACTOR_ONE,
            SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ZERO };
    copy_program = render_texture_program(NULL);
    red_program = render_texture_program(&red_only);
    PRINT("create the texture programs", copy_program == NULL || red_program == NULL ? -1 : 0);
    const int cases = COUNT(modes) * KINDS;
    volatile unsigned int *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                          cases * CASE_SURFACES * MAX_PIXELS * 4, &error);
    PRINT("allocate the memory", error);
    if (copy_program == NULL || red_program == NULL || memory == NULL)
        test_exit();

    int index = 0;
    for (unsigned int i = 0; i < COUNT(modes); i++)
        for (int kind = AS_TEXTURE; kind < KINDS; kind++)
            run_case(i, kind, memory + index++ * CASE_SURFACES * MAX_PIXELS);
    test_exit();
    return 0;
}
