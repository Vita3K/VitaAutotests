// Checks that what writes to a color or depth surface that nothing read since its last scene ends up over what that
// scene drew, whoever writes, and that the next scene starts with both.
//
// The surfaces are linear, 64 by 64 pixels with a stride of 64, in USER_RW_UNCACHE memory, with new memory for each
// case. The color surface is A8B8G8R8 and the depth surface S8D24 with force store on.
// A first scene covers the whole surface, with green, or with depth 0.75 and stencil 0x21. After the GPU is done, a
// writer writes other words, red or depth 0.25 with stencil 0x42, and nothing reads the surface:
// - "one word": the CPU writes one word, at (3, 3)
// - "memset": sceClibMemset writes 0xFF bytes to rows 10 to 19, which is white, or depth 1 with stencil 0xFF
// - "file": sceIoRead reads rows 10 to 19 from a file
// - "thread": another thread writes rows 10 to 19
// - "two parts": the CPU writes row 10, then row 50
// For color, a second scene then draws a blue rectangle from (16, 16) to (48, 48), and the test prints how many pixels
// of the surface have each color. For depth, a second scene with force load on and force store off draws over the whole
// surface at three depths with the depth test EQUAL, each in another color, on a color surface of its own. The test
// prints how many pixels have each of them.
#include <psp2/gxm.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define PIXELS (SIZE * SIZE)
#define SURFACE_BYTES (PIXELS * 4)
#define RED 0xFF0000FFu
#define GREEN 0xFF00FF00u
#define BLUE 0xFFFF0000u
#define WHITE 0xFFFFFFFFu
#define NEAR_WORD 0x42400000u
#define FIRST_ROW 10
#define ROWS 10
#define FILE_DIR "ux0:data/vita-autotests/io"
#define FILE_PATH FILE_DIR "/unread_writers.bin"

typedef enum { ONE_WORD, MEMSET, FROM_FILE, THREAD, TWO_PARTS, WRITER_COUNT } writer_kind;

static const char *const writer_names[WRITER_COUNT] = { "one word", "memset", "file", "thread", "two parts" };

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;
static unsigned int file_words[ROWS * SIZE];
// What the thread writes and where
static volatile unsigned int *thread_words;
static unsigned int thread_word;

static void write_words(volatile unsigned int *words, int count, unsigned int word) {
    for (int i = 0; i < count; i++)
        words[i] = word;
}

static int writer_thread(SceSize size, void *argument) {
    (void)size;
    (void)argument;
    write_words(thread_words, ROWS * SIZE, thread_word);
    return 0;
}

// Reads rows of word from a file it makes first. Returns the first error, -1 for a short write or read, or 0.
static int read_file(volatile unsigned int *words, unsigned int word) {
    write_words(file_words, ROWS * SIZE, word);
    sceIoMkdir(FILE_DIR, 0777);
    SceUID file = sceIoOpen(FILE_PATH, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (file < 0)
        return file;
    int result = sceIoWrite(file, file_words, sizeof(file_words));
    sceIoClose(file);
    if (result != (int)sizeof(file_words))
        return result < 0 ? result : -1;
    file = sceIoOpen(FILE_PATH, SCE_O_RDONLY, 0);
    if (file < 0)
        return file;
    result = sceIoRead(file, (void *)words, sizeof(file_words));
    sceIoClose(file);
    sceIoRemove(FILE_PATH);
    if (result != (int)sizeof(file_words))
        return result < 0 ? result : -1;
    return 0;
}

// Runs a writer on the surface. Returns the first error or 0.
static int run_writer(writer_kind writer, volatile unsigned int *words, unsigned int word) {
    volatile unsigned int *rows = words + FIRST_ROW * SIZE;
    switch (writer) {
    case ONE_WORD:
        words[3 * SIZE + 3] = word;
        return 0;
    case MEMSET:
        sceClibMemset((void *)rows, 0xFF, ROWS * SIZE * 4);
        return 0;
    case FROM_FILE:
        return read_file(rows, word);
    case THREAD: {
        thread_words = rows;
        thread_word = word;
        const SceUID thread = sceKernelCreateThread("writer", writer_thread, 0x10000100, 0x1000, 0, 0, NULL);
        if (thread < 0)
            return thread;
        int result = sceKernelStartThread(thread, 0, NULL);
        if (result == 0)
            result = sceKernelWaitThreadEnd(thread, NULL, NULL);
        sceKernelDeleteThread(thread);
        return result;
    }
    default:
        write_words(rows, SIZE, word);
        write_words(words + 50 * SIZE, SIZE, word);
        return 0;
    }
}

// Starts a scene on the color surface at pixels, and on the depth surface at depths unless that is NULL
static int begin_scene(volatile unsigned int *pixels, volatile unsigned int *depths, int load) {
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE,
                                       SIZE, (void *)pixels);
    if (error < 0 || depths == NULL)
        return error < 0 ? error : render_begin_surface(target, NULL, &color, NULL, SIZE, SIZE);
    error = sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
                                          SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, (void *)depths, NULL);
    if (error < 0)
        return error;
    if (load)
        sceGxmDepthStencilSurfaceSetForceLoadMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    else
        sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    return render_begin_surface(target, NULL, &color, &depth, SIZE, SIZE);
}

static int draw_square(volatile unsigned int *pixels, int start, int end, unsigned int color) {
    const int error = begin_scene(pixels, NULL, 0);
    if (error < 0)
        return error;
    render_rect(program, start, start, end, end, 0.5f, color);
    return render_end_surface();
}

static int count_pixels(const volatile unsigned int *pixels, unsigned int color) {
    int count = 0;
    for (int i = 0; i < PIXELS; i++)
        count += pixels[i] == color;
    return count;
}

static void run_color(writer_kind writer, volatile unsigned int *pixels) {
    const char *name = writer_names[writer];
    int error = draw_square(pixels, 0, SIZE, GREEN);
    if (error == 0)
        error = run_writer(writer, pixels, RED);
    if (error == 0)
        error = draw_square(pixels, 16, 48, BLUE);
    PRINTF(error, "color, %s: scenes", name);
    PRINTF(count_pixels(pixels, GREEN), "color, %s: pixels of the first scene", name);
    PRINTF(count_pixels(pixels, writer == MEMSET ? WHITE : RED), "color, %s: pixels of the writer", name);
    PRINTF(count_pixels(pixels, BLUE), "color, %s: pixels of the second scene", name);
}

static void run_depth(writer_kind writer, volatile unsigned int *depths, volatile unsigned int *pixels) {
    const char *name = writer_names[writer];
    int error = begin_scene(pixels, depths, 0);
    if (error == 0) {
        sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
        sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE,
                                  SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
        sceGxmSetFrontStencilRef(render_context, 0x21);
        render_rect(program, 0, 0, SIZE, SIZE, 0.75f, WHITE);
        error = render_end_surface();
    }
    if (error == 0)
        error = run_writer(writer, depths, NEAR_WORD);

    volatile unsigned int *result = pixels + PIXELS;
    if (error == 0)
        error = begin_scene(result, depths, 1);
    if (error == 0) {
        sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_EQUAL);
        render_rect(program, 0, 0, SIZE, SIZE, 0.75f, GREEN);
        render_rect(program, 0, 0, SIZE, SIZE, 0.25f, RED);
        render_rect(program, 0, 0, SIZE, SIZE, 1.0f, WHITE);
        error = render_end_surface();
    }
    PRINTF(error, "depth, %s: scenes", name);
    PRINTF(count_pixels(result, GREEN), "depth, %s: depths of the first scene", name);
    PRINTF(count_pixels(result, writer == MEMSET ? WHITE : RED), "depth, %s: depths of the writer", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned int *block =
        render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 4 * WRITER_COUNT * SURFACE_BYTES, &error);
    PRINT("allocate the memory", error);
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    program = render_color_program(NULL);
    PRINT("create the color program", program == NULL ? -1 : 0);
    if (block == NULL || created < 0 || program == NULL)
        test_exit();
    for (int i = 0; i < WRITER_COUNT; i++)
        run_color(i, block + i * PIXELS);
    block += WRITER_COUNT * PIXELS;
    for (int i = 0; i < WRITER_COUNT; i++)
        run_depth(i, block + 3 * i * PIXELS, block + (3 * i + 1) * PIXELS);
    test_exit();
    return 0;
}
