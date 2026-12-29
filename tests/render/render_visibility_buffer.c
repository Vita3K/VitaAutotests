// Where the visibility test counts after the game changes its buffer between scenes. The counters are 32
// bit words in memory. Each of the four GPU cores has its own ones, and the test prints the sum of the
// four. Every scene starts with cleared counters and draws a rectangle of 32 by 32 pixels, 0x400 samples.
// - a buffer with 16 counters for each core, then one with 64 at the same address, up to the last of them
// - another buffer, while the counters of the first one keep their values, and the first one again
// - the same buffer after its memory was unmapped and mapped again, without setting it again
// - other memory, after the first one was freed
// Then what sceGxmSetVisibilityBuffer returns: no context, no buffer, an address or a stride that isn't a
// multiple of 16, and in a scene, whose draws go on counting in the buffer it started with.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 128
#define CORES 4
#define BLOCK_BYTES 0x10000
// The second buffer is in the other half of the block
#define SECOND (BLOCK_BYTES / 2 / 4)

static SceGxmColorSurface surface;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;
static SceUID block;

static volatile unsigned int *make_memory(const char *name) {
    void *base = NULL;
    block = sceKernelAllocMemBlock("counters", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, NULL);
    int error = block < 0 ? block : sceKernelGetMemBlockBase(block, &base);
    if (error >= 0)
        error = sceGxmMapMemory(base, BLOCK_BYTES, SCE_GXM_MEMORY_ATTRIB_RW);
    PRINTF(error, "%s", name);
    if (error < 0)
        test_exit();
    return base;
}

static int set_buffer(volatile unsigned int *buffer, unsigned int counters) {
    return sceGxmSetVisibilityBuffer(render_context, (void *)buffer, counters * 4);
}

static void clear(volatile unsigned int *buffer, unsigned int counters) {
    for (unsigned int i = 0; i < CORES * counters; i++)
        buffer[i] = 0;
}

static unsigned int sum_of(volatile unsigned int *buffer, unsigned int counters, unsigned int counter) {
    unsigned int sum = 0;
    for (unsigned int core = 0; core < CORES; core++)
        sum += buffer[core * counters + counter];
    return sum;
}

static void draw(unsigned int counter) {
    sceGxmSetFrontVisibilityTestIndex(render_context, counter);
    sceGxmSetFrontVisibilityTestOp(render_context, SCE_GXM_VISIBILITY_TEST_OP_INCREMENT);
    sceGxmSetFrontVisibilityTestEnable(render_context, SCE_GXM_VISIBILITY_TEST_ENABLED);
    render_rect(program, 32, 32, 64, 64, 0.5f, 0xFF00FF00u);
    sceGxmSetFrontVisibilityTestEnable(render_context, SCE_GXM_VISIBILITY_TEST_DISABLED);
}

// A scene that counts in a buffer that is already set
static void count(const char *name, volatile unsigned int *buffer, unsigned int counters, unsigned int counter) {
    clear(buffer, counters);
    render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE);
    draw(counter);
    const int error = render_end_surface();
    if (error < 0)
        PRINTF(error, "%s", name);
    PRINTF(sum_of(buffer, counters, counter), "%s: counter %u of %u", name, counter, counters);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    int error = 0;
    void *color = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SIZE * SIZE * 4, &error);
    PRINT("make the color memory", error);
    if (color == NULL)
        test_exit();
    PRINT("make the surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE, SIZE,
                                 color));
    PRINT("make the render target", render_create_target(SIZE, SIZE, &target));
    program = render_color_program(NULL);
    PRINT("make the program", program == NULL ? -1 : 0);
    if (target == NULL || program == NULL)
        test_exit();

    volatile unsigned int *first = make_memory("make the memory of the counters");
    volatile unsigned int *second = first + SECOND;

    PRINT("set 16 counters", set_buffer(first, 16));
    count("first buffer", first, 16, 3);
    count("first buffer", first, 16, 15);
    PRINT("set 64 counters at the same address", set_buffer(first, 64));
    count("larger buffer", first, 64, 40);
    count("larger buffer", first, 64, 63);

    PRINT("set another buffer", set_buffer(second, 16));
    count("second buffer", second, 16, 3);
    PRINT("second buffer: what the first one has", sum_of(first, 64, 63));
    PRINT("set the first buffer again", set_buffer(first, 16));
    count("first buffer again", first, 16, 4);
    PRINT("first buffer again: what the second one has", sum_of(second, 16, 3));

    for (unsigned int round = 0; round < 2; round++) {
        PRINT("unmap the memory", sceGxmUnmapMemory((void *)first));
        PRINT("map the memory", sceGxmMapMemory((void *)first, BLOCK_BYTES, SCE_GXM_MEMORY_ATTRIB_RW));
        count("mapped again", first, 16, 5 + round);
    }

    PRINT("unmap the memory", sceGxmUnmapMemory((void *)first));
    PRINT("free the memory", sceKernelFreeMemBlock(block));
    first = make_memory("make other memory");
    second = first + SECOND;
    PRINT("set a buffer in it", set_buffer(first, 16));
    count("other memory", first, 16, 7);

    PRINT("no context", sceGxmSetVisibilityBuffer(NULL, (void *)first, 64));
    PRINT("no buffer", sceGxmSetVisibilityBuffer(render_context, NULL, 0));
    PRINT("set the buffer again", set_buffer(first, 16));
    PRINT("address + 8", sceGxmSetVisibilityBuffer(render_context, (char *)first + 8, 64));
    PRINT("stride of 72", sceGxmSetVisibilityBuffer(render_context, (void *)first, 72));
    count("after these", first, 16, 8);

    clear(first, 16);
    clear(second, 16);
    render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE);
    const int in_scene = set_buffer(second, 16);
    draw(9);
    PRINT("end the scene", render_end_surface());
    PRINT("in a scene", in_scene);
    PRINT("in a scene: what the first one has", sum_of(first, 16, 9));
    PRINT("in a scene: what the second one has", sum_of(second, 16, 9));

    test_exit();
    return 0;
}
