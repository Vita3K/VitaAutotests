// What a scene reads from a texture in memory that another texture had before it was unmapped and freed. For linear
// textures of 32 by 32 and of 128 by 128 texels:
// - a scene draws three texels of a texture in a new block, each of them over one pixel
// - the memory is unmapped and freed, and a new block takes the same address. The test skips if none does.
// - the CPU writes other texels there, and a scene draws the same three
// A line has the colors of the three pixels after one of the scenes, as 0xAABBGGRR.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 32
#define HEIGHT 8
#define PIXELS 3
#define TRIES 16

static struct freed_case {
    const char *name;
    int size;
    unsigned int before[PIXELS], after[PIXELS];
} cases[] = { { .name = "32x32", .size = 32 }, { .name = "128x128", .size = 128 } };

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;
static SceGxmColorSurface surface;
static volatile unsigned int *pixels;

static void check(const char *step, int result) {
    if (result >= 0)
        return;
    PRINT(step, result);
    test_exit();
}

static SceUID allocate(int size, unsigned int **memory) {
    void *base = NULL;
    const unsigned int bytes = size * size * 4;
    const SceUID block = sceKernelAllocMemBlock("texture", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, bytes, NULL);
    check("allocate a block", block);
    check("get the base", sceKernelGetMemBlockBase(block, &base));
    check("map the block", sceGxmMapMemory(base, bytes, SCE_GXM_MEMORY_ATTRIB_READ));
    *memory = base;
    return block;
}

// Writes the texels and draws the first one, the one in the middle and the last one
static void draw(unsigned int *data, int size, unsigned int seed, unsigned int *result) {
    for (int i = 0; i < size * size; i++)
        data[i] = 0xFF000000 | (i * 0x010307 + seed * 0x112233);
    // No texel has this color
    for (int i = 0; i < PIXELS; i++)
        pixels[i] = 0;
    SceGxmTexture texture;
    check("init the texture",
          sceGxmTextureInitLinear(&texture, data, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, size, size, 0));
    check("set the min filter", sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT));
    check("set the mag filter", sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT));
    check("begin the scene", render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT));
    for (int i = 0; i < PIXELS; i++) {
        const float texel = i * (size - 1) / (PIXELS - 1);
        render_textured_rect(program, &texture, i, 0, i + 1, 1, texel / size, texel / size, (texel + 1) / size,
                             (texel + 1) / size);
    }
    check("end the scene", render_end_surface());
    for (int i = 0; i < PIXELS; i++)
        result[i] = pixels[i];
}

static void run_case(struct freed_case *test) {
    unsigned int *freed, *memory = NULL;
    const SceUID block = allocate(test->size, &freed);
    draw(freed, test->size, 1, test->before);
    check("unmap the block", sceGxmUnmapMemory(freed));
    check("free the block", sceKernelFreeMemBlock(block));

    // The blocks before the one at the address fill smaller holes, and stay until the test ends
    for (int i = 0; i < TRIES && memory != freed; i++)
        allocate(test->size, &memory);
    if (memory != freed)
        test_skip("no new block takes the memory that was freed");
    draw(memory, test->size, 2, test->after);
}

static void print(const char *name, const char *when, const unsigned int *colors) {
    char line[128];
    const int length = sceClibSnprintf(line, sizeof(line), "%s, %s: 0x%08x 0x%08x 0x%08x\n", name, when, colors[0],
                                       colors[1], colors[2]);
    test_output(line, length);
}

int main(void) {
    check("set up rendering", render_init());
    int error = 0;
    void *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, WIDTH * HEIGHT * 4, &error);
    check("allocate the surface", error);
    pixels = memory;
    check("create the render target", render_create_target(WIDTH, HEIGHT, &target));
    program = render_texture_program(NULL);
    check("create the program", program == NULL ? -1 : 0);
    check("init the surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH, HEIGHT,
                                 WIDTH, memory));
    // All of them before any output, since the test can still skip here
    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        run_case(&cases[i]);
    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        print(cases[i].name, "first block", cases[i].before);
        print(cases[i].name, "block after it was freed", cases[i].after);
    }
    test_exit();
    return 0;
}
