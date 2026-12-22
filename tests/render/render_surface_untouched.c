// Checks that what scenes and transfers wrote to surfaces is in memory when nothing but the GPU used
// that memory before. Every surface is A8B8G8R8 linear in USER_RW_UNCACHE memory mapped for GPU
// reads and writes. The CPU doesn't access a surface between the time its memory is allocated and the
// first read a case describes, and every case waits for sceGxmFinish and sceGxmTransferFinish before
// it reads. A case reads all of its memory before it prints.
// The cases:
// - many surfaces: 80 surfaces of 64x64 pixels one after the other in one block. A scene each clears
//   them to a color of their own. Prints how many surfaces hold their color in every pixel, in the
//   order they were drawn.
// - memory allocated again: a scene clears a 64x128 surface at the start of a 64 KiB block, then the
//   block is unmapped and freed. A new block of the same size is allocated and mapped, and a scene
//   clears a 128x64 surface at its start. Prints whether the second block has the address of the first,
//   and how many pixels of the second surface hold its color.
// - surface around an older one: a scene clears a 64x64 surface 16 KiB into a 64 KiB block, then
//   another clears a 128x128 surface over the whole block. sceGxmTransferCopy copies the last 128x32
//   pixels of the block to a second block. Prints the results and how many copied pixels hold the
//   color of the second scene.
// - transfers in order: A is a 64x64 image that holds 0xA5000000 | i in word i, and the CPU has read
//   the surface before. A scene clears the surface, sceGxmTransferCopy copies the first 32 rows of A to
//   it, then sceGxmTransferFill fills A. The transfers wait for the scene with the fragment transfer
//   sync flags. Prints the results, how many of the first 32 rows' pixels hold the old words of A, how
//   many of the last 32 rows' pixels hold the color of the scene, and how many words of A hold the fill
//   color. It runs 8 times and prints the sums.
// - read in the display callback: a scene with sync object 1 clears a surface, and a display queue entry
//   waits for it and holds sync object 2 until its callback returns. The callback counts the pixels of
//   the surface that hold the color of the scene. Another scene, with sync object 2, clears the same
//   surface to another color, so it has to wait for the callback. The stencil reference is set between
//   the two scenes. Prints the results, the count, and how many pixels hold the second color at the end.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64u
#define PIXELS (SIZE * SIZE)
#define SURFACE_BYTES (PIXELS * 4u)
#define BLOCK_SIZE (64u * 1024u)
#define SURFACES 80u
#define MANY_SIZE (SURFACES * SURFACE_BYTES)
#define OLD_TAG 0xA5000000u
#define RED 0xFF0000FFu
#define GREEN 0xFF00FF00u
#define BLUE 0xFFFF0000u
#define FILL_COLOR 0xFF336699u
#define ROUNDS 8
#define FORMAT SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR
#define LINEAR SCE_GXM_TRANSFER_LINEAR

static SceGxmRenderTarget *small_target, *tall_target, *wide_target, *big_target;

// Clears a width by height surface at memory to color in a scene, waits for it, and returns the first
// error or 0
static int clear_surface(SceGxmRenderTarget *target, volatile unsigned int *memory, unsigned int width,
                         unsigned int height, unsigned int color) {
    SceGxmColorSurface surface;
    int result = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                        SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, width,
                                        height, width, (void *)memory);
    if (result < 0)
        return result;
    result = render_begin_surface(target, NULL, &surface, NULL, width, height);
    if (result < 0)
        return result;
    render_clear(color);
    return render_end_surface();
}

static unsigned int count_color(const volatile unsigned int *memory, unsigned int pixels, unsigned int color) {
    unsigned int count = 0;
    for (unsigned int i = 0; i < pixels; i++)
        count += memory[i] == color;
    return count;
}

// Memory for surfaces, which ends the test when it can't be made
static volatile unsigned int *surface_memory(const char *name, unsigned int size) {
    int error = 0;
    void *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, size, &error);
    if (memory == NULL) {
        PRINTF(error, "%s: allocate memory", name);
        test_exit();
    }
    return memory;
}

static void many_surfaces(void) {
    volatile unsigned int *memory = surface_memory("many surfaces", MANY_SIZE);
    int error = 0;
    for (unsigned int i = 0; i < SURFACES && error == 0; i++)
        error = clear_surface(small_target, memory + i * PIXELS, SIZE, SIZE, 0xFF000000u | (i + 1) * 0x020103u);

    unsigned int right = 0;
    for (unsigned int i = 0; i < SURFACES; i++)
        right += count_color(memory + i * PIXELS, PIXELS, 0xFF000000u | (i + 1) * 0x020103u) == PIXELS;
    PRINT("many surfaces: scenes", error);
    PRINT("many surfaces: surfaces that hold their color", right);
}

// Clears a surface at the start of a new block, counts its pixels of color when count isn't NULL, then
// frees the block. Sets *base to the address of the block and returns the first error or 0.
static int new_block_scene(SceGxmRenderTarget *target, unsigned int width, unsigned int height, unsigned int color,
                           void **base, unsigned int *count) {
    const SceUID block = sceKernelAllocMemBlock("surface", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, NULL);
    if (block < 0)
        return block;
    void *memory = NULL;
    int result = sceKernelGetMemBlockBase(block, &memory);
    if (result >= 0)
        result = sceGxmMapMemory(memory, BLOCK_SIZE, SCE_GXM_MEMORY_ATTRIB_RW);
    if (result >= 0) {
        result = clear_surface(target, memory, width, height, color);
        if (count != NULL)
            *count = count_color(memory, width * height, color);
        const int unmapped = sceGxmUnmapMemory(memory);
        if (result >= 0)
            result = unmapped;
    }
    *base = memory;
    const int freed = sceKernelFreeMemBlock(block);
    return result < 0 ? result : freed;
}

static void memory_allocated_again(void) {
    unsigned int count = 0;
    void *first_base = NULL, *second_base = NULL;
    const int first = new_block_scene(tall_target, SIZE, SIZE * 2, RED, &first_base, NULL);
    const int second = new_block_scene(wide_target, SIZE * 2, SIZE, GREEN, &second_base, &count);
    PRINT("memory allocated again: first block", first);
    PRINT("memory allocated again: second block", second);
    PRINT("memory allocated again: same address", first_base == second_base);
    PRINT("memory allocated again: pixels of the second scene", count);
}

static void around_older_surface(void) {
    volatile unsigned int *memory = surface_memory("surface around an older one", BLOCK_SIZE);
    volatile unsigned int *copied = surface_memory("surface around an older one", BLOCK_SIZE);
    const int first = clear_surface(small_target, memory + PIXELS, SIZE, SIZE, RED);
    const int second = clear_surface(big_target, memory, SIZE * 2, SIZE * 2, GREEN);
    const int stride = SIZE * 2 * 4;
    const int copy = sceGxmTransferCopy(SIZE * 2, SIZE / 2, 0, 0, SCE_GXM_TRANSFER_COLORKEY_NONE, FORMAT, LINEAR,
                                        (const void *)(memory + 3 * PIXELS), 0, 0, stride, FORMAT, LINEAR,
                                        (void *)copied, 0, 0, stride, NULL, 0, NULL);
    const int finish = sceGxmTransferFinish();
    const unsigned int count = count_color(copied, PIXELS, GREEN);
    PRINT("surface around an older one: first scene", first);
    PRINT("surface around an older one: second scene", second);
    PRINT("surface around an older one: copy", copy);
    PRINT("surface around an older one: transfer finish", finish);
    PRINT("surface around an older one: copied pixels of the second scene", count);
}

static void transfers_in_order(void) {
    volatile unsigned int *memory = surface_memory("transfers in order", BLOCK_SIZE);
    volatile unsigned int *a = surface_memory("transfers in order", BLOCK_SIZE);
    const int stride = SIZE * 4;
    static const float matrix[16] = {
        2.0f / SIZE, 0, 0, 0, 0, -2.0f / SIZE, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1,
    };
    SceGxmColorSurface surface;
    int error = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE,
                                       SIZE, (void *)memory);
    // The first read comes after a scene
    if (error == 0)
        error = clear_surface(small_target, memory, SIZE, SIZE, RED);
    const unsigned int before = count_color(memory, PIXELS, RED);

    unsigned int old = 0, drawn = 0, filled = 0;
    for (int round = 0; round < ROUNDS && error == 0; round++) {
        for (unsigned int i = 0; i < PIXELS; i++)
            a[i] = OLD_TAG | i;
        const int begin = sceGxmBeginScene(render_context, SCE_GXM_SCENE_FRAGMENT_TRANSFER_SYNC, small_target, NULL,
                                           NULL, NULL, &surface, NULL);
        render_draw_into(render_context);
        sceGxmSetViewport(render_context, SIZE / 2.0f, SIZE / 2.0f, SIZE / 2.0f, -(SIZE / 2.0f), 0.0f, 1.0f);
        render_set_transform(matrix);
        render_clear(BLUE);
        const int end = sceGxmEndScene(render_context, NULL, NULL);
        const int copy = sceGxmTransferCopy(SIZE, SIZE / 2, 0, 0, SCE_GXM_TRANSFER_COLORKEY_NONE, FORMAT, LINEAR,
                                            (const void *)a, 0, 0, stride, FORMAT, LINEAR, (void *)memory, 0, 0, stride,
                                            NULL, SCE_GXM_TRANSFER_FRAGMENT_SYNC, NULL);
        const int fill = sceGxmTransferFill(FILL_COLOR, FORMAT, (void *)a, 0, 0, SIZE, SIZE, stride, NULL,
                                            SCE_GXM_TRANSFER_FRAGMENT_SYNC, NULL);
        sceGxmFinish(render_context);
        const int finish = sceGxmTransferFinish();
        error = begin < 0 ? begin : end < 0 ? end : copy < 0 ? copy : fill < 0 ? fill : finish;
        for (unsigned int i = 0; i < PIXELS / 2; i++)
            old += memory[i] == (OLD_TAG | i);
        drawn += count_color(memory + PIXELS / 2, PIXELS / 2, BLUE);
        filled += count_color(a, PIXELS, FILL_COLOR);
    }
    PRINT("transfers in order: calls", error);
    PRINT("transfers in order: pixels of the scene before", before);
    PRINT("transfers in order: old words of A in the surface", old);
    PRINT("transfers in order: pixels of the scene below them", drawn);
    PRINT("transfers in order: fill words in A", filled);
}

static volatile unsigned int *shown;
static volatile unsigned int shown_pixels;

static void count_shown(void) {
    shown_pixels = count_color(shown, PIXELS, RED);
}

// Clears a 64x64 surface at memory to color in a scene with sync as its fragment sync object, without
// waiting for it. Returns the first error or 0.
static int clear_with_sync(volatile unsigned int *memory, SceGxmSyncObject *sync, unsigned int color) {
    static const float matrix[16] = {
        2.0f / SIZE, 0, 0, 0, 0, -2.0f / SIZE, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1,
    };
    SceGxmColorSurface surface;
    int result = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                        SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE,
                                        SIZE, SIZE, (void *)memory);
    if (result < 0)
        return result;
    result = sceGxmBeginScene(render_context, 0, small_target, NULL, NULL, sync, &surface, NULL);
    if (result < 0)
        return result;
    render_draw_into(render_context);
    sceGxmSetViewport(render_context, SIZE / 2.0f, SIZE / 2.0f, SIZE / 2.0f, -(SIZE / 2.0f), 0.0f, 1.0f);
    render_set_transform(matrix);
    render_clear(color);
    return sceGxmEndScene(render_context, NULL, NULL);
}

static void read_in_display_callback(void) {
    shown = surface_memory("read in the display callback", BLOCK_SIZE);
    SceGxmSyncObject *shown_sync = NULL, *next_sync = NULL;
    int created_syncs = sceGxmSyncObjectCreate(&shown_sync);
    if (created_syncs >= 0)
        created_syncs = sceGxmSyncObjectCreate(&next_sync);
    PRINT("read in the display callback: create the sync objects", created_syncs);
    if (created_syncs < 0)
        return;

    static const unsigned char data[RENDER_DISPLAY_DATA_SIZE];
    render_set_display_callback(count_shown);
    const int first = clear_with_sync(shown, shown_sync, RED);
    const int added = sceGxmDisplayQueueAddEntry(next_sync, shown_sync, data);
    sceGxmSetFrontStencilRef(render_context, 1);
    const int second = clear_with_sync(shown, next_sync, GREEN);
    const int finished = sceGxmDisplayQueueFinish();
    sceGxmFinish(render_context);
    render_set_display_callback(NULL);
    const unsigned int next_pixels = count_color(shown, PIXELS, GREEN);
    PRINT("read in the display callback: first scene", first);
    PRINT("read in the display callback: add the entry", added);
    PRINT("read in the display callback: second scene", second);
    PRINT("read in the display callback: display queue finish", finished);
    PRINT("read in the display callback: pixels the callback saw", shown_pixels);
    PRINT("read in the display callback: pixels of the second scene", next_pixels);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int created = render_create_target(SIZE, SIZE, &small_target);
    if (created >= 0)
        created = render_create_target(SIZE, SIZE * 2, &tall_target);
    if (created >= 0)
        created = render_create_target(SIZE * 2, SIZE, &wide_target);
    if (created >= 0)
        created = render_create_target(SIZE * 2, SIZE * 2, &big_target);
    PRINT("create the render targets", created);
    if (created < 0)
        test_exit();

    many_surfaces();
    memory_allocated_again();
    around_older_surface();
    transfers_in_order();
    read_in_display_callback();
    test_exit();
    return 0;
}
