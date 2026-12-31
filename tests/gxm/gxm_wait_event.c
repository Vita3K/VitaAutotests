// Checks that sceGxmWaitEvent() sleeps until the GPU has finished some work, so that an app can poll a notification
// with it without keeping the CPU busy. It also returns for other work of the GPU and, after a while, without any, so
// the test does not print how often it was called.
// - "without work": two calls before the test gives the GPU any work. At most the first one can return for work that
//   was finished earlier.
// - "long scene": a scene with many draws over all of its surface and a fragment notification, then calls until the
//   notification is there. The scene takes several milliseconds, so a function that returned right away would be called
//   thousands of times.
// - "short scenes": scenes with one draw, and calls until the notification of each is there before the next one starts.
//   The same scenes with sceGxmNotificationWait() tell how long that takes on this machine. A function that did not
//   notice the end of a scene would need several seconds more for all of them.
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 512
#define LONG_DRAWS 300
#define SHORT_SCENES 40
#define FEW_CALLS 50
#define SECOND 1000000
#define TIMEOUT (5 * SECOND)
// How much longer all short scenes together may take with sceGxmWaitEvent() than with sceGxmNotificationWait()
#define MAX_EXTRA_TIME (2 * SECOND)

// vitasdk has a stub for it but no prototype
int sceGxmWaitEvent(void);

static SceGxmRenderTarget *target;
static SceGxmColorSurface surface;
static SceGxmFragmentProgram *program;

static int run_scene(int draws, const SceGxmNotification *notification) {
    const int error = render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE);
    if (error < 0)
        return error;
    for (int i = 0; i < draws; i++)
        render_rect(program, 0, 0, SIZE, SIZE, 0.5f, 0x01010101);
    return render_end_surface_notify(NULL, notification);
}

// Calls sceGxmWaitEvent() until the notification has its value and returns how often
static int wait_for(const SceGxmNotification *notification, int *failed_calls) {
    const SceUInt64 start = sceKernelGetProcessTimeWide();
    int calls = 0;
    while (*notification->address != notification->value && sceKernelGetProcessTimeWide() - start < TIMEOUT) {
        if (sceGxmWaitEvent() != 0)
            (*failed_calls)++;
        calls++;
    }
    return calls;
}

static void long_scene(void) {
    const SceGxmNotification notification = { sceGxmGetNotificationRegion(), 1 };
    *notification.address = 0;
    const int error = run_scene(LONG_DRAWS, &notification);
    // The result is printed after the calls, since a print can take longer than the scene
    int calls = 0, failed_calls = 0;
    if (error >= 0)
        calls = wait_for(&notification, &failed_calls);
    PRINT("long scene", error);
    if (error < 0)
        return;
    PRINT("long scene: notification", *notification.address);
    PRINT("long scene: calls that failed", failed_calls);
    PRINT("long scene: the GPU was still busy", calls > 0);
    PRINT("long scene: few calls", calls <= FEW_CALLS);
}

// Renders the short scenes and waits for each of them, with sceGxmWaitEvent() or with sceGxmNotificationWait(). Returns
// how long all of them took
static SceUInt64 short_scenes(const char *name, int with_events) {
    SceGxmNotification notification = { sceGxmGetNotificationRegion(), 0 };
    *notification.address = 0;
    int error = 0, failed_calls = 0;
    const SceUInt64 start = sceKernelGetProcessTimeWide();
    while (notification.value < SHORT_SCENES && error >= 0 && *notification.address == notification.value) {
        notification.value++;
        error = run_scene(1, &notification);
        if (error >= 0 && with_events)
            wait_for(&notification, &failed_calls);
        else if (error >= 0 && sceGxmNotificationWait(&notification) != 0)
            failed_calls++;
    }
    const SceUInt64 time = sceKernelGetProcessTimeWide() - start;
    PRINTF(error, "short scenes, %s", name);
    PRINTF(*notification.address, "short scenes, %s: last notification", name);
    PRINTF(failed_calls, "short scenes, %s: calls that failed", name);
    return time;
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", error);
    if (error < 0)
        test_exit();
    // Blending keeps the GPU from skipping the draws below others
    static const SceGxmBlendInfo blend = { .colorMask = SCE_GXM_COLOR_MASK_ALL,
                                           .colorFunc = SCE_GXM_BLEND_FUNC_ADD,
                                           .alphaFunc = SCE_GXM_BLEND_FUNC_ADD,
                                           .colorSrc = SCE_GXM_BLEND_FACTOR_ONE,
                                           .colorDst = SCE_GXM_BLEND_FACTOR_ONE,
                                           .alphaSrc = SCE_GXM_BLEND_FACTOR_ONE,
                                           .alphaDst = SCE_GXM_BLEND_FACTOR_ONE };
    program = render_color_program(&blend);
    PRINT("create the fragment program", program != NULL);
    void *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SIZE * SIZE * 4, &error);
    PRINT("allocate the memory", error);
    if (program == NULL || memory == NULL)
        test_exit();
    error = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                   SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE,
                                   SIZE, memory);
    PRINT("color surface", error);
    if (error < 0)
        test_exit();

    PRINT("without work, first call", sceGxmWaitEvent());
    PRINT("without work, second call", sceGxmWaitEvent());
    long_scene();
    // All scenes use the same notification and the same memory for their vertices
    sceGxmFinish(render_context);
    // Each draw added 1 to every channel, up to 255. An emulator that writes the notification before it has drawn
    // everything has to do the rest here, and not while the short scenes run
    PRINT("long scene: pixel", *(volatile unsigned int *)memory);
    const SceUInt64 time_of_waits = short_scenes("sceGxmNotificationWait", 0);
    sceGxmFinish(render_context);
    const SceUInt64 time_of_events = short_scenes("sceGxmWaitEvent", 1);
    sceGxmFinish(render_context);
    PRINT("short scenes: sceGxmWaitEvent is not much slower", time_of_events < time_of_waits + MAX_EXTRA_TIME);
    test_exit();
    return 0;
}
