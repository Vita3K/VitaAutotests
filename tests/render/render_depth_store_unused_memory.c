// Checks that a scene with force store only writes the memory that the format of its depth stencil surface uses.
//
// Every surface is linear, 64 by 64 with a stride of 64, and has both depth and stencil data, in USER_RW_UNCACHE
// memory filled with 0x5A bytes. The color surface is A8B8G8R8. Each case draws one rectangle over everything at
// depth 0.25 with stencil 0x42, the depth and stencil tests always pass, and both are written. The formats are
// S8D24, D16 and DF32, of which only the first has stencil, in the depth memory, S8, which has no depth, and
// DF32_S8, which has both.
//
// The test prints how many bytes of the depth and of the stencil memory changed, and the first word of each.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define BLOCK_BYTES (SIZE * SIZE * 4)
#define FILL_WORD 0x5A5A5A5Au
#define FILL_BYTE 0x5A

static const struct {
    const char *name;
    SceGxmDepthStencilFormat format;
} formats[] = {
    { "S8D24", SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24 },     { "D16", SCE_GXM_DEPTH_STENCIL_FORMAT_D16 },
    { "DF32", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32 },       { "S8", SCE_GXM_DEPTH_STENCIL_FORMAT_S8 },
    { "DF32_S8", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8 },
};
#define FORMAT_COUNT (int)(sizeof(formats) / sizeof(formats[0]))

static int count_changed(const volatile unsigned char *memory) {
    int count = 0;
    for (int i = 0; i < BLOCK_BYTES; i++)
        count += memory[i] != FILL_BYTE;
    return count;
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned char *memory =
        render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, (1 + 2 * FORMAT_COUNT) * BLOCK_BYTES, &error);
    PRINT("allocate the memory", error);
    SceGxmRenderTarget *target;
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    SceGxmFragmentProgram *program = render_color_program(NULL);
    PRINT("create the color program", program == NULL ? -1 : 0);
    if (memory == NULL || created < 0 || program == NULL)
        test_exit();
    volatile unsigned int *words = (volatile unsigned int *)memory;
    for (int i = 0; i < (1 + 2 * FORMAT_COUNT) * BLOCK_BYTES / 4; i++)
        words[i] = FILL_WORD;

    for (int i = 0; i < FORMAT_COUNT; i++) {
        volatile unsigned char *depth_memory = memory + (1 + 2 * i) * BLOCK_BYTES;
        volatile unsigned char *stencil_memory = depth_memory + BLOCK_BYTES;
        SceGxmColorSurface color;
        SceGxmDepthStencilSurface depth;
        error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE,
                                       SIZE, (void *)memory);
        if (error == 0)
            error = sceGxmDepthStencilSurfaceInit(&depth, formats[i].format, SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE,
                                                  (void *)depth_memory, (void *)stencil_memory);
        if (error == 0) {
            sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
            error = render_begin_surface(target, NULL, &color, &depth, SIZE, SIZE);
        }
        if (error == 0) {
            sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
            sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
            sceGxmSetFrontStencilRef(render_context, 0x42);
            sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE,
                                      SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
            render_rect(program, 0, 0, SIZE, SIZE, 0.25f, 0xFFFFFFFF);
            error = render_end_surface();
        }
        PRINTF(error, "%s: scene", formats[i].name);
        PRINTF(count_changed(depth_memory), "%s: bytes of the depth memory that changed", formats[i].name);
        PRINTF(*(volatile unsigned int *)depth_memory, "%s: first word of the depth memory", formats[i].name);
        PRINTF(count_changed(stencil_memory), "%s: bytes of the stencil memory that changed", formats[i].name);
        PRINTF(*(volatile unsigned int *)stencil_memory, "%s: first word of the stencil memory", formats[i].name);
    }
    test_exit();
    return 0;
}
