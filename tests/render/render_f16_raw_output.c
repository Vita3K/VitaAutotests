// What a fragment program that declares its output as two raw U32 words writes to an F16F16F16F16
// surface. The program is a copy of color_f, whose output is four F16 values, with only its header
// changed to say the output is U32 with two components, the same 64 bits. Its code is unchanged,
// so it still puts four half floats in the output registers.
//
// One scene draws three stripes into a linear 960x544 F16F16F16F16 surface that starts out zero, in
// the vertex color 0xFF2080C0: color_f with the HALF4 output register format, then the copy with
// DECLARED, then the copy with HALF4. The test prints the results of making the programs, and for
// each stripe the two 32 bit words of its middle pixel in the surface. Then a frame shows the
// surface as an F16F16F16F16 texture, and the test prints the pixel in the middle of each stripe on
// the display.
//
// The words of an F16 pixel hold R and G, then B and A, as half floats.
//
// On a PS Vita the copy with DECLARED writes the same bits as color_f, 0x38043A06 and 0x3C003004, and
// shows the same 0xFF2080C0: the surface gets the raw words as they are, here four half floats. The
// shader patcher doesn't make the copy with HALF4, it returns 0x805B0003, so that stripe stays zero.
#include <psp2/display.h>
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SURFACE_SIZE (RENDER_WIDTH * RENDER_HEIGHT * 8)
#define STRIPES 3
#define COLOR 0xFF2080C0

static unsigned char raw_copy[1024] __attribute__((aligned(16)));

static unsigned int display_pixel(int x, int y) {
    SceDisplayFrameBuf fb = { .size = sizeof(fb) };
    if (sceDisplayGetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME) < 0 || fb.base == NULL)
        return 0xDEADBEEF;
    return ((const unsigned int *)fb.base)[y * fb.pitch + x];
}

// color_f with its output declared as U32 with two components. Returns 0, or -1 if it doesn't fit.
static int make_raw_copy(void) {
    const unsigned char *source = (const unsigned char *)color_f_gxp;
    const unsigned int size = *(const unsigned int *)(source + 8);
    if (size > sizeof(raw_copy))
        return -1;
    sceClibMemcpy(raw_copy, source, size);
    // varyings_offset counts from its own field at 0x2C; the output type and count are bytes 10 and 11 there
    const unsigned int varyings = 0x2C + *(const unsigned int *)(raw_copy + 0x2C);
    raw_copy[varyings + 10] = SCE_GXM_PARAMETER_TYPE_U32;
    raw_copy[varyings + 11] = 2;
    return 0;
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    PRINT("copy color_f with a U32 output", make_raw_copy());
    int errors[STRIPES];
    SceGxmFragmentProgram *programs[STRIPES];
    programs[0] = render_color_program_from(color_f_gxp, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, &errors[0]);
    programs[1] = render_color_program_from((const SceGxmProgram *)raw_copy, SCE_GXM_OUTPUT_REGISTER_FORMAT_DECLARED,
                                            &errors[1]);
    programs[2] = render_color_program_from((const SceGxmProgram *)raw_copy, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4,
                                            &errors[2]);
    static const char *const names[STRIPES] = { "color_f, HALF4", "U32 copy, DECLARED", "U32 copy, HALF4" };
    for (int i = 0; i < STRIPES; i++)
        PRINTF(errors[i], "%s: make the fragment program", names[i]);

    const SceUID block = sceKernelAllocMemBlock("f16 surface", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                (SURFACE_SIZE + 0x3FFFF) & ~0x3FFFF, NULL);
    PRINT("allocate the surface", test_created(block));
    void *mem = NULL;
    if (block < 0 || sceKernelGetMemBlockBase(block, &mem) < 0)
        test_exit();
    const int mapped = sceGxmMapMemory(mem, (SURFACE_SIZE + 0x3FFFF) & ~0x3FFFF,
                                       SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE);
    PRINT("map the surface", mapped);
    if (mapped < 0)
        test_exit();
    sceClibMemset(mem, 0, SURFACE_SIZE);

    SceGxmColorSurface surface;
    PRINT("set up the surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, RENDER_WIDTH,
                                 RENDER_HEIGHT, RENDER_WIDTH, mem));
    SceGxmRenderTarget *target = NULL;
    SceGxmRenderTargetParams target_params = { 0 };
    target_params.width = RENDER_WIDTH;
    target_params.height = RENDER_HEIGHT;
    target_params.scenesPerFrame = 1;
    target_params.multisampleMode = SCE_GXM_MULTISAMPLE_NONE;
    target_params.driverMemBlock = -1;
    PRINT("create the render target", sceGxmCreateRenderTarget(&target_params, &target));

    int result = sceGxmBeginScene(render_context, 0, target, NULL, NULL, NULL, &surface, NULL);
    PRINT("begin the scene", result);
    if (result == 0) {
        // The state render_begin() sets for a frame
        sceGxmSetViewport(render_context, RENDER_WIDTH / 2.0f, RENDER_WIDTH / 2.0f, RENDER_HEIGHT / 2.0f,
                          -RENDER_HEIGHT / 2.0f, 0.0f, 1.0f);
        sceGxmSetCullMode(render_context, SCE_GXM_CULL_NONE);
        sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
        sceGxmSetBackDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
        for (int i = 0; i < STRIPES; i++) {
            if (programs[i] != NULL)
                render_rect(programs[i], i * RENDER_WIDTH / STRIPES, 0, (i + 1) * RENDER_WIDTH / STRIPES,
                            RENDER_HEIGHT, 0.5f, COLOR);
        }
        PRINT("end the scene", sceGxmEndScene(render_context, NULL, NULL));
        sceGxmFinish(render_context);
    }

    const int middle_y = RENDER_HEIGHT / 2;
    for (int i = 0; i < STRIPES; i++) {
        const int x = i * RENDER_WIDTH / STRIPES + RENDER_WIDTH / STRIPES / 2;
        const unsigned int *words = (const unsigned int *)mem + 2 * (middle_y * RENDER_WIDTH + x);
        PRINTF(words[0], "%s: surface word 0", names[i]);
        PRINTF(words[1], "%s: surface word 1", names[i]);
    }

    SceGxmTexture texture;
    PRINT("set up the texture",
          sceGxmTextureInitLinear(&texture, mem, SCE_GXM_TEXTURE_FORMAT_F16F16F16F16_ABGR, RENDER_WIDTH, RENDER_HEIGHT, 0));
    SceGxmFragmentProgram *textured = render_texture_program(NULL);
    PRINT("begin a frame", render_begin());
    render_clear(0xFF000000);
    render_textured_rect(textured, &texture, 0, 0, RENDER_WIDTH, RENDER_HEIGHT, 0, 0, 1, 1);
    PRINT("end the frame", render_end());
    for (int i = 0; i < STRIPES; i++) {
        const int x = i * RENDER_WIDTH / STRIPES + RENDER_WIDTH / STRIPES / 2;
        PRINTF(display_pixel(x, middle_y), "%s: on the display", names[i]);
    }

    PRINT("destroy the render target", sceGxmDestroyRenderTarget(target));
    sceGxmUnmapMemory(mem);
    sceKernelFreeMemBlock(block);
    test_exit();
    return 0;
}
