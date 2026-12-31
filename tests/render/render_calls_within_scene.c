// Checks that a scene goes on after sceGxmMidSceneFlush() when an app makes other calls before its next draw. The
// target has 64 by 64 pixels. The color surface is linear A8B8G8R8 and white before each scene, the depth stencil
// surface is tiled S8D24 and neither loaded nor stored. Each scene sets all of its state before its first draw: a
// region clip that only shows the columns from 0 to 31, a depth test that only lets nearer pixels pass, a stencil test
// that only lets a pixel pass twice, a texture whose left half is red and whose right half is green, a vertex stream
// and the uniforms. Then it has two draws over the whole width, which only differ in their indices:
// - draw 0 is red and has three quads. Two of them cover the rows from 0 to 15, the first one with the depth 0.8 and
//   the second one with 0.6. The third one covers the rows from 16 to 31 with the depth 0.25.
// - draw 1 is green, and its quad covers all rows with the depth 0.5. Only the stencil test keeps it out of the rows
//   from 0 to 15, where it is the nearest one but two quads have passed. Only the depth test keeps it out of the rows
//   from 16 to 31, where one quad has passed. So it reaches the rows from 32 to 63.
// Between them the scene is flushed with a notification, in a way that keeps the uniforms. The test waits for the
// notification, and then makes the calls of the case:
// - "no call"
// - "display queue": three entries for the display queue, whose callback counts them, then a wait for the queue
// - "frames": three times the display gets one of two frames that other scenes have drawn, and a wait until it shows it
// - "finish": sceGxmFinish()
// - "read": the CPU reads a surface that another scene has filled with blue before
// - "copy": sceGxmTransferCopy() from that surface to a buffer, a wait for it, and a look at the buffer
// - "target": a render target is created and destroyed
// - "map": a memory block is mapped and unmapped
// - "context": an immediate context is created and destroyed
// - "deferred context": the same with a deferred context
// For each case the test prints the first error, how many of the 512 pixels that the stencil test keeps and of the 512
// that the depth test keeps are red, how many of the 1024 that draw 1 reaches are green, and how many of the 2048
// pixels outside of the region clip are still white.
#include <psp2/display.h>
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define KIB 0x400
#define SIZE 64
#define SURFACE_BYTES (SIZE * SIZE * 4)
#define TEXTURE_SIZE 8
#define QUADS 4
#define CLIP_COLUMNS 32
#define WHITE 0xFFFFFFFFu
#define RED 0xFF0000FFu
#define GREEN 0xFF00FF00u
#define BLUE 0xFFFF0000u
#define ROUNDS 3
#define FRAME_BYTES (2 * 1024 * KIB)
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

static volatile unsigned int *pixels, *earlier_pixels, *copied;
static SceGxmColorSurface color, earlier;
static SceGxmDepthStencilSurface depth;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *fill_program, *texture_program;
static SceGxmTexture texture;
static const SceGxmProgramParameter *wvp;
static render_texture_vertex *vertices;
static unsigned short *indices;
static SceGxmNotification notification;
static SceGxmSyncObject *syncs[2];
static char *frames;
static volatile int entries_shown;

static void count_entry(void) {
    entries_shown++;
}

static int no_call(void) {
    return 0;
}

static int use_display_queue(void) {
    static const char data[RENDER_DISPLAY_DATA_SIZE];
    int error = 0;
    entries_shown = 0;
    for (int i = 0; i < ROUNDS && error == 0; i++)
        error = sceGxmDisplayQueueAddEntry(syncs[i & 1], syncs[~i & 1], data);
    if (error == 0)
        error = sceGxmDisplayQueueFinish();
    return error != 0 ? error : entries_shown - ROUNDS;
}

static int show_frames(void) {
    int error = 0;
    for (int i = 0; i < ROUNDS && error == 0; i++) {
        const SceDisplayFrameBuf frame = { sizeof(frame), frames + (i & 1) * FRAME_BYTES, RENDER_WIDTH,
                                           SCE_DISPLAY_PIXELFORMAT_A8B8G8R8, RENDER_WIDTH, RENDER_HEIGHT };
        error = sceDisplaySetFrameBuf(&frame, SCE_DISPLAY_SETBUF_NEXTFRAME);
        if (error == 0)
            error = sceDisplayWaitSetFrameBuf();
        if (error == 0)
            error = sceDisplayWaitVblankStart();
    }
    return error;
}

static int finish(void) {
    sceGxmFinish(render_context);
    return 0;
}

// Returns 0 when all pixels are blue
static int check_blue(const volatile unsigned int *surface) {
    for (int i = 0; i < SIZE * SIZE; i++) {
        if (surface[i] != BLUE)
            return -1;
    }
    return 0;
}

static int read_surface(void) {
    return check_blue(earlier_pixels);
}

static int copy_surface(void) {
    for (int i = 0; i < SIZE * SIZE; i++)
        copied[i] = WHITE;
    int error = sceGxmTransferCopy(SIZE, SIZE, 0, 0, SCE_GXM_TRANSFER_COLORKEY_NONE,
                                   SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR, SCE_GXM_TRANSFER_LINEAR,
                                   (const void *)earlier_pixels, 0, 0, SIZE * 4,
                                   SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR, SCE_GXM_TRANSFER_LINEAR, (void *)copied, 0,
                                   0, SIZE * 4, NULL, 0, NULL);
    if (error == 0)
        error = sceGxmTransferFinish();
    return error != 0 ? error : check_blue(copied);
}

static int make_target(void) {
    SceGxmRenderTarget *other;
    const int error = render_create_target(2 * SIZE, 2 * SIZE, &other);
    return error != 0 ? error : sceGxmDestroyRenderTarget(other);
}

static int map_memory(void) {
    const SceUID block = sceKernelAllocMemBlock("block", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 64 * KIB, NULL);
    if (block < 0)
        return block;
    void *base = NULL;
    int error = sceKernelGetMemBlockBase(block, &base);
    if (error == 0)
        error = sceGxmMapMemory(base, 64 * KIB, SCE_GXM_MEMORY_ATTRIB_RW);
    if (error == 0)
        error = sceGxmUnmapMemory(base);
    const int freed = sceKernelFreeMemBlock(block);
    return error != 0 ? error : freed;
}

static char host_memory[4 * KIB] __attribute__((aligned(16)));
static char *rings;
static void *usse_ring;
static unsigned int usse_offset;

static int make_context(void) {
    SceGxmContextParams params = { 0 };
    params.hostMem = host_memory;
    params.hostMemSize = sizeof(host_memory);
    params.vdmRingBufferMem = rings;
    params.vdmRingBufferMemSize = 128 * KIB;
    params.vertexRingBufferMem = rings + 128 * KIB;
    params.vertexRingBufferMemSize = 64 * KIB;
    params.fragmentRingBufferMem = rings + 192 * KIB;
    params.fragmentRingBufferMemSize = 64 * KIB;
    params.fragmentUsseRingBufferMem = usse_ring;
    params.fragmentUsseRingBufferMemSize = 16 * KIB;
    params.fragmentUsseRingBufferOffset = usse_offset;
    SceGxmContext *context = NULL;
    const int error = sceGxmCreateContext(&params, &context);
    return error != 0 ? error : sceGxmDestroyContext(context);
}

static void *no_memory(void *user_data, SceSize minimum, SceSize *size) {
    (void)user_data;
    (void)minimum;
    *size = 0;
    return NULL;
}

static int make_deferred_context(void) {
    SceGxmDeferredContextParams params = { 0 };
    params.hostMem = host_memory;
    params.hostMemSize = sizeof(host_memory);
    params.vdmCallback = no_memory;
    params.vertexCallback = no_memory;
    params.fragmentCallback = no_memory;
    SceGxmContext *context = NULL;
    const int error = sceGxmCreateDeferredContext(&params, &context);
    return error != 0 ? error : sceGxmDestroyDeferredContext(context);
}

static const struct {
    const char *name;
    int (*call)(void);
} cases[] = {
    { "no call", no_call },         { "display queue", use_display_queue },
    { "frames", show_frames },      { "finish", finish },
    { "read", read_surface },       { "copy", copy_surface },
    { "target", make_target },      { "map", map_memory },
    { "context", make_context },    { "deferred context", make_deferred_context },
};

// Draws a scene that fills a surface with a color
static int fill_surface(SceGxmRenderTarget *surface_target, const SceGxmColorSurface *surface, int width, int height,
                        unsigned int fill_color) {
    const int error = render_begin_surface(surface_target, NULL, surface, NULL, width, height);
    render_rect(fill_program, 0, 0, width, height, 0.5f, fill_color);
    const int ended = render_end_surface();
    return error != 0 ? error : ended;
}

// Sets everything that both draws need, inside of a scene
static int set_state(void) {
    SceGxmContext *const context = render_context;
    sceGxmSetRegionClip(context, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 0, CLIP_COLUMNS - 1, SIZE - 1);
    sceGxmSetFrontDepthWriteEnable(context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontDepthFunc(context, SCE_GXM_DEPTH_FUNC_LESS);
    sceGxmSetFrontStencilRef(context, 2);
    sceGxmSetFrontStencilFunc(context, SCE_GXM_STENCIL_FUNC_NOT_EQUAL, SCE_GXM_STENCIL_OP_KEEP,
                              SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_INCR, 0xFF, 0xFF);
    sceGxmSetVertexProgram(context, render_texture_vertex_program());
    sceGxmSetFragmentProgram(context, texture_program);
    int error = sceGxmSetFragmentTexture(context, 0, &texture);
    if (error == 0)
        error = sceGxmSetVertexStream(context, 0, vertices);
    void *uniforms = NULL;
    if (error == 0)
        error = sceGxmReserveVertexDefaultUniformBuffer(context, &uniforms);
    if (error == 0 && uniforms == NULL)
        error = -1;
    // The positions of the vertices are in clip space already
    static const float identity[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    if (error == 0)
        error = sceGxmSetUniformDataF(uniforms, wvp, 0, 16, identity);
    return error;
}

static int draw_quads(int first, int count) {
    return sceGxmDraw(render_context, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, indices + first * 6,
                      count * 6);
}

static int draw_scene(int (*call)(void)) {
    int error = render_begin_surface(target, NULL, &color, &depth, SIZE, SIZE);
    if (error == 0)
        error = set_state();
    if (error == 0)
        error = draw_quads(0, 3);
    if (error == 0) {
        *notification.address = 0;
        notification.value = 1;
        error = sceGxmMidSceneFlush(render_context, SCE_GXM_MIDSCENE_PRESERVE_DEFAULT_UNIFORM_BUFFERS, NULL,
                                    &notification);
    }
    if (error == 0)
        error = sceGxmNotificationWait(&notification);
    if (error == 0)
        error = call();
    // Also after an error of the calls, which shows whether the scene goes on
    const int drawn = draw_quads(3, 1);
    const int ended = render_end_surface();
    return error != 0 ? error : drawn != 0 ? drawn : ended;
}

// A quad over the whole width, from one row to another, with the color at u of the texture
static void set_quad(int index, int first_row, int end_row, float z, float u) {
    for (int i = 0; i < 4; i++) {
        const int row = i < 2 ? first_row : end_row;
        vertices[index * 4 + i] = (render_texture_vertex){ i % 2 * 2 - 1, 1 - row * 2.0f / SIZE, z, u, 0.5f };
    }
    static const unsigned char corners[6] = { 0, 1, 2, 2, 1, 3 };
    for (int i = 0; i < 6; i++)
        indices[index * 6 + i] = index * 4 + corners[i];
}

static void set_up(void) {
    PRINT_NEEDED(render_init(), "set up rendering");
    int error = 0;
    char *const memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 5 * SURFACE_BYTES, &error);
    PRINT_NEEDED(error, "allocate the surfaces");
    pixels = (volatile unsigned int *)memory;
    earlier_pixels = pixels + SIZE * SIZE;
    copied = earlier_pixels + SIZE * SIZE;
    unsigned int *const texels = (unsigned int *)(memory + 4 * SURFACE_BYTES);
    vertices = (render_texture_vertex *)(texels + TEXTURE_SIZE * TEXTURE_SIZE);
    indices = (unsigned short *)(vertices + QUADS * 4);
    PRINT_NEEDED(sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                        SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE,
                                        SIZE, SIZE, (void *)pixels),
                 "init the color surface");
    PRINT_NEEDED(sceGxmColorSurfaceInit(&earlier, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                        SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE,
                                        SIZE, SIZE, (void *)earlier_pixels),
                 "init the surface of the earlier scene");
    PRINT_NEEDED(sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
                                               SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, SIZE, memory + 3 * SURFACE_BYTES,
                                               NULL),
                 "init the depth surface");
    PRINT_NEEDED(render_create_target(SIZE, SIZE, &target), "create the render target");

    for (int i = 0; i < TEXTURE_SIZE * TEXTURE_SIZE; i++)
        texels[i] = i % TEXTURE_SIZE < TEXTURE_SIZE / 2 ? RED : GREEN;
    PRINT_NEEDED(sceGxmTextureInitLinear(&texture, texels, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, TEXTURE_SIZE,
                                         TEXTURE_SIZE, 0),
                 "init the texture");
    set_quad(0, 0, SIZE / 4, 0.8f, 0.25f);
    set_quad(1, 0, SIZE / 4, 0.6f, 0.25f);
    set_quad(2, SIZE / 4, SIZE / 2, 0.25f, 0.25f);
    set_quad(3, 0, SIZE, 0.5f, 0.75f);
    fill_program = render_color_program(NULL);
    texture_program = render_texture_program(NULL);
    wvp = sceGxmProgramFindParameterByName(texture_v_gxp, "wvp");
    PRINT_NEEDED(fill_program == NULL || texture_program == NULL || wvp == NULL ? -1 : 0, "make the programs");

    notification.address = sceGxmGetNotificationRegion();
    PRINT_NEEDED(notification.address == NULL ? -1 : 0, "get the notifications");
    PRINT_NEEDED(sceGxmSyncObjectCreate(&syncs[0]), "create a sync object");
    PRINT_NEEDED(sceGxmSyncObjectCreate(&syncs[1]), "create another sync object");
    frames = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 2 * FRAME_BYTES, &error);
    PRINT_NEEDED(error, "allocate the frames");
    SceGxmRenderTarget *frame_target;
    PRINT_NEEDED(render_create_target(RENDER_WIDTH, RENDER_HEIGHT, &frame_target),
                 "create the render target of the frames");
    for (int i = 0; i < 2; i++) {
        SceGxmColorSurface frame;
        PRINT_NEEDED(sceGxmColorSurfaceInit(&frame, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                            SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                            RENDER_WIDTH, RENDER_HEIGHT, RENDER_WIDTH, frames + i * FRAME_BYTES),
                     "init the surface of frame %d", i);
        PRINT_NEEDED(fill_surface(frame_target, &frame, RENDER_WIDTH, RENDER_HEIGHT, BLUE), "draw frame %d", i);
    }
    rings = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 256 * KIB, &error);
    PRINT_NEEDED(error, "allocate the ring buffers");
    const SceUID usse_block = sceKernelAllocMemBlock("usse", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 16 * KIB, NULL);
    PRINT_NEEDED(usse_block < 0 ? usse_block : sceKernelGetMemBlockBase(usse_block, &usse_ring),
                 "allocate the USSE ring buffer");
    PRINT_NEEDED(sceGxmMapFragmentUsseMemory(usse_ring, 16 * KIB, &usse_offset), "map the USSE ring buffer");
    render_set_display_callback(count_entry);
}

int main(void) {
    set_up();

    for (unsigned int i = 0; i < COUNT(cases); i++) {
        const char *const name = cases[i].name;
        PRINT_NEEDED(fill_surface(target, &earlier, SIZE, SIZE, BLUE), "%s: draw the earlier scene", name);
        for (int j = 0; j < SIZE * SIZE; j++)
            pixels[j] = WHITE;
        PRINTF(draw_scene(cases[i].call), "%s: first error", name);
        int stencil_kept = 0, depth_kept = 0, green = 0, white = 0;
        for (int j = 0; j < SIZE * SIZE; j++) {
            if (j % SIZE >= CLIP_COLUMNS)
                white += pixels[j] == WHITE;
            else if (j / SIZE < SIZE / 4)
                stencil_kept += pixels[j] == RED;
            else if (j / SIZE < SIZE / 2)
                depth_kept += pixels[j] == RED;
            else
                green += pixels[j] == GREEN;
        }
        PRINTF(stencil_kept, "%s: right pixels that the stencil test keeps", name);
        PRINTF(depth_kept, "%s: right pixels that the depth test keeps", name);
        PRINTF(green, "%s: right pixels of draw 1", name);
        PRINTF(white, "%s: pixels outside of the clip", name);
    }

    test_exit();
    return 0;
}
