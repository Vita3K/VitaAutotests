// Checks the fragment and vertex notifications of a scene drawn on a 128 by 64 surface. When the
// fragment notification reaches its value, the pixels of the scene must already be in memory, and the
// GPU must not write the surface after that. The vertex notification only says the vertex work is
// done, so its case reads the pixels after sceGxmFinish. The cases:
// - scenes 1 to 4, each cleared to one color with the fragment notification, with the value set to
//   the case number. Each prints the results of sceGxmEndScene and sceGxmNotificationWait, the
//   number of pixels drawn when the wait returned, and the notification value.
// - cpu write after the notification: scene 5 with the fragment notification, cleared to 0xFF0000FF.
//   After the wait, the CPU writes a pattern to every pixel, then sceGxmFinish. Prints how many
//   pixels still hold the pattern and how many are drawn.
// - vertex notification: scene 6 cleared to 0xFF0000FF with the notification as the vertex
//   notification. After the wait and sceGxmFinish, prints the number of pixels drawn.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 128
#define HEIGHT 64
#define PIXELS (WIDTH * HEIGHT)
// The block the surface is in, of which the surface uses the first 32 KiB
#define BLOCK_SIZE 0x10000
// The pattern the CPU writes, with the pixel index in the low bits
#define PATTERN 0xA5000000u

static const unsigned int colors[] = { 0xFF0000FF, 0xFF00FF00, 0xFFFF0000, 0xFFFFFFFF };

static volatile unsigned int *pixels;
static volatile unsigned int *region;
static SceGxmRenderTarget *target;
static SceGxmColorSurface surface;

// Stores word in every pixel of the surface
static void fill_pixels(unsigned int word) {
    for (int i = 0; i < PIXELS; i++)
        pixels[i] = word;
}

// Counts the pixels that hold color
static int count_color(unsigned int color) {
    int count = 0;
    for (int i = 0; i < PIXELS; i++)
        if (pixels[i] == color)
            count++;
    return count;
}

// Counts the pixels that hold the pattern of their own index
static int count_pattern(void) {
    int count = 0;
    for (int i = 0; i < PIXELS; i++)
        if (pixels[i] == (PATTERN | (unsigned int)i))
            count++;
    return count;
}

// The results of a scene from run_scene(), printed only after the pixels were read, since a print
// takes long enough for the GPU to end the scene
typedef struct scene_results {
    int begin, end, wait;
} scene_results;

// Clears the surface to color in a scene that sends a notification with value number, as the vertex
// notification when vertex is set and as the fragment notification otherwise, then waits for it. A
// scene that failed to begin or end sends no notification, so the wait then takes the error.
static scene_results run_scene(unsigned int number, unsigned int color, int vertex) {
    scene_results results;
    region[0] = 0;
    SceGxmNotification n = { region, number };
    fill_pixels(0);
    results.begin = render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT);
    render_clear(color);
    results.end = vertex ? sceGxmEndScene(render_context, &n, NULL) : sceGxmEndScene(render_context, NULL, &n);
    if (results.begin < 0)
        results.wait = results.begin;
    else if (results.end < 0)
        results.wait = results.end;
    else
        results.wait = sceGxmNotificationWait(&n);
    return results;
}

static void print_scene(const char *name, scene_results results) {
    PRINTF(results.begin, "%s: begin the scene", name);
    PRINTF(results.end, "%s: end scene", name);
    PRINTF(results.wait, "%s: notification wait", name);
}

// Scenes 1 to 4: the pixels are counted as soon as the fragment notification came
static void fragment_case(const char *name, unsigned int number) {
    const unsigned int color = colors[number - 1];
    const scene_results results = run_scene(number, color, 0);
    const int drawn = count_color(color);
    const unsigned int value = region[0];
    sceGxmFinish(render_context);
    print_scene(name, results);
    PRINTF(drawn, "%s: pixels drawn when the notification came", name);
    PRINTF(value, "%s: notification value", name);
}

// The CPU writes to the surface right after the fragment notification came
static void cpu_write_case(void) {
    const unsigned int color = colors[0];
    const scene_results results = run_scene(5, color, 0);
    for (int i = 0; i < PIXELS; i++)
        pixels[i] = PATTERN | (unsigned int)i;
    sceGxmFinish(render_context);
    print_scene("cpu write after the notification", results);
    PRINTF(count_pattern(), "cpu write after the notification: pattern pixels after the finish");
    PRINTF(count_color(color), "cpu write after the notification: drawn pixels after the finish");
}

// The notification is the vertex notification, and the pixels are counted only after sceGxmFinish
static void vertex_case(void) {
    const unsigned int color = colors[0];
    const scene_results results = run_scene(6, color, 1);
    sceGxmFinish(render_context);
    print_scene("vertex notification", results);
    PRINTF(count_color(color), "vertex notification: pixels drawn after the finish");
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    region = sceGxmGetNotificationRegion();

    int error = 0;
    void *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the surface memory", error);
    if (memory == NULL)
        test_exit();
    pixels = memory;

    const int created = render_create_target(WIDTH, HEIGHT, &target);
    PRINT("create the render target", created);
    if (created < 0)
        test_exit();

    const int inited = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8,
                                              SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                              SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH, HEIGHT, WIDTH, memory);
    PRINT("init the color surface", inited);
    if (inited < 0)
        test_exit();

    fragment_case("scene 1", 1);
    fragment_case("scene 2", 2);
    fragment_case("scene 3", 3);
    fragment_case("scene 4", 4);
    cpu_write_case();
    vertex_case();

    test_exit();
    return 0;
}
