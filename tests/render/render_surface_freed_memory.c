// Checks that a scene in memory that was freed and allocated again keeps what the
// CPU wrote there. For new memory of the same size, and of half the size:
// - a scene clears a linear 64x64 A8B8G8R8 surface, sceGxmFinish returns, and the
// CPU reads all of it
// - the memory is unmapped and freed, and a new block takes the same address. The
// test skips if none does.
// - the CPU writes a different value to each word of it
// - a scene without a clear draws a rectangle from (16, 16) to (48, 48) to a
// surface with as many rows as the new block has memory for
// The test counts the words that change in the last scene, and adds up their
// indices.
#include <stdbool.h>

#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64u
#define RECT_BEGIN 16u
#define RECT_END 48u
#define CLEAR_COLOR 0xFF2040C0u
#define DRAW_COLOR 0xFF80F010u
#define TRIES 16u

typedef struct freed_case {
    const char *name;
    unsigned int rows;
    SceGxmRenderTarget *target;
    volatile unsigned int *memory;
} freed_case;

static freed_case cases[] = {
    { "same size", SIZE, NULL, NULL },
    { "half the size", SIZE / 2, NULL, NULL },
};

static SceGxmFragmentProgram *flat;
// Keeps the reads whose values don't matter
static volatile unsigned int sink;

static void check(const char *step, int result) {
    if (result >= 0)
        return;
    PRINT(step, result);
    test_exit();
}

static SceUID allocate(unsigned int rows, volatile unsigned int **memory) {
    void *base = NULL;
    const unsigned int size = rows * SIZE * 4;
    const SceUID block = sceKernelAllocMemBlock("surface", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, size, NULL);
    check("allocate a block", block);
    check("get the base", sceKernelGetMemBlockBase(block, &base));
    check("map the block", sceGxmMapMemory(base, size, SCE_GXM_MEMORY_ATTRIB_RW));
    *memory = base;
    return block;
}

static void draw(SceGxmRenderTarget *target, volatile unsigned int *memory, unsigned int rows, bool clear) {
    SceGxmColorSurface surface;
    check("init the surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, rows, SIZE,
                                 (void *)memory));
    check("begin the scene", render_begin_surface(target, NULL, &surface, NULL, SIZE, rows));
    if (clear)
        render_clear(CLEAR_COLOR);
    else
        render_rect(flat, RECT_BEGIN, RECT_BEGIN, RECT_END, RECT_END, 0.5f, DRAW_COLOR);
    check("end the scene", render_end_surface());
    sceGxmFinish(render_context);
}

// Allocates memory where a surface was that is freed now
static void take_freed_memory(freed_case *test) {
    volatile unsigned int *freed;
    const SceUID block = allocate(SIZE, &freed);
    draw(cases[0].target, freed, SIZE, true);
    for (unsigned int i = 0; i < SIZE * SIZE; i++)
        sink = freed[i];
    check("unmap the block", sceGxmUnmapMemory((void *)freed));
    check("free the block", sceKernelFreeMemBlock(block));

    // The blocks before the one at the address fill smaller holes, and stay
    for (unsigned int i = 0; i < TRIES; i++) {
        allocate(test->rows, &test->memory);
        if (test->memory == freed)
            return;
    }
    test_skip("no new block takes the memory that was freed");
}

static unsigned int pattern(unsigned int index) {
    return (index + 1) * 0x01030507u;
}

static void run_case(const freed_case *test) {
    const unsigned int words = test->rows * SIZE;
    for (unsigned int i = 0; i < words; i++)
        test->memory[i] = pattern(i);
    draw(test->target, test->memory, test->rows, false);

    unsigned int changed = 0, indices = 0;
    for (unsigned int i = 0; i < words; i++) {
        if (test->memory[i] != pattern(i)) {
            changed++;
            indices += i;
        }
    }
    PRINTF(changed, "%s: words that change", test->name);
    PRINTF(indices, "%s: the sum of their indices", test->name);
}

int main(void) {
    check("set up rendering", render_init());
    flat = render_color_program(NULL);
    check("create the program", flat == NULL ? -1 : 0);
    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        check("create a render target", render_create_target(SIZE, cases[i].rows, &cases[i].target));
    // Both before any output, since the test can still skip here
    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        take_freed_memory(&cases[i]);
    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        run_case(&cases[i]);
    test_exit();
    return 0;
}
