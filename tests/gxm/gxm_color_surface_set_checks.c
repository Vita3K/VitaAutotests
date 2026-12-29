// Which errors the color surface setters give, and what the getters read back after each set, for
// sceGxmColorSurfaceSetData, SetFormat, SetClip, SetScaleMode and SetGammaMode. The valid surface is
// 64 by 64 pixels, linear, U8U8U8U8_ABGR, with a stride of 64 and the 32 bit output register size, at
// the base of a 64 KiB USER_RW_UNCACHE block mapped with READ and WRITE. The disabled surface is made
// with sceGxmColorSurfaceInitDisabled. No scene starts, so the GPU never touches the memory. Each case
// makes its surface again, makes one call and prints its result when the call returns one, then the
// getters it says. A pointer is printed as its offset from the block base, or as a NULL or outside the
// block line. The background texture is the backgroundTex member of the surface struct. A surface
// init that fails prints its error and its case stops there. The cases:
// - set data: data at offsets 0x1000, 0x1001, 0x1002, 0x1004, 0x1008 and 0x1010, and NULL data, on the
//   valid surface, then 0x1002 on a U5U6U5_RGB surface with the 32 bit output size and 0x1004 on an
//   F16F16F16F16_ABGR surface with the 64 bit output size, then 0x1000 and 0x1002 on the disabled
//   surface. Each prints the data pointer and the background texture data pointer, and for the
//   disabled surface whether it is enabled.
// - set format: U8U8U8U8_ARGB, F32_R, U5U6U5_RGB, U8U8U8_BGR, F16F16F16F16_ABGR, U8U8_GR,
//   U2U10U10U10_ABGR and 0x70000000 on the valid surface, F32_R and U8U8U8U8_ARGB on the valid surface
//   made with MSAA downscale, U8U8U8U8_ABGR on an F16F16F16F16_ABGR surface with the 64 bit output
//   size, F16F16F16F16_ABGR on a U8U8U8U8_ABGR surface with the 64 bit output size, and U8U8U8U8_ARGB
//   and 0x70000000 on the disabled surface. Each prints the format and the background texture format.
// - set clip: the clip right after init, then (8, 16, 31, 47), (10, 20, 200, 100), which ends past the
//   surface, (0, 0, 4095, 4095), (0, 0, 4096, 4097), (4100, 4101, 63, 63), (50, 40, 10, 5), whose
//   minimum is above its maximum, and 0xFFFFFFFF for all four, on the valid surface, then the clip
//   after init and after (8, 16, 31, 47) on the disabled surface. Each prints the four clip values.
//   The case of all bits set also prints the data pointer, the format, the scale mode, the gamma mode
//   and whether the surface is enabled.
// - set scale mode: the mode after init, then MSAA downscale, 2, 3, 4 and none in turn on one valid
//   surface, then MSAA downscale on a valid F32_R surface, then MSAA downscale and 4 on the disabled
//   surface. Each prints the scale mode and whether the surface is enabled.
// - set gamma mode on the disabled surface: the outputRegisterSize member and the mode after init,
//   then R, GR, 0x2000 and none in turn, each with the result and the mode read back, then whether the
//   surface is enabled. The disabled surface reads back as U8U8U8U8_ABGR, which refuses R and GR with
//   the 32 bit output size on a valid surface too. BGR has the same value as R, so it has no case of
//   its own. Then R on a new disabled surface whose outputRegisterSize member is set to the 64 bit
//   size, a size with which U8U8U8U8_ABGR takes R, with the result, the mode read back and whether it
//   is enabled. Then R and GR, each on a new valid surface with the 64 bit output size, with the result
//   and the mode read back.
// - get clip: after (8, 16, 31, 47) on the valid surface, each of the four values alone, with NULL for the
//   other three, then all four with NULL.
// Then the NULL surface last, for set data, set format and set gamma mode.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400

#define RW (SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE)
#define BLOCK_SIZE (64 * KIB)
#define FORMAT SCE_GXM_COLOR_FORMAT_U8U8U8U8_ABGR
#define LINEAR SCE_GXM_COLOR_SURFACE_LINEAR
#define SCALE_NONE SCE_GXM_COLOR_SURFACE_SCALE_NONE
#define DOWNSCALE SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE
#define SIZE_32 SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT
#define SIZE_64 SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT
// A value that is no color format
#define NO_FORMAT ((SceGxmColorFormat)0x70000000)
// The data offset the set data cases start from
#define DATA_OFFSET 0x1000

static char *mapped;

static void display_callback(const void *data) {
    (void)data;
}

static int initialize(void) {
    SceGxmInitializeParams init = { 0 };
    init.displayQueueMaxPendingCount = 2;
    init.displayQueueCallback = display_callback;
    init.displayQueueCallbackDataSize = 4;
    init.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
    return sceGxmInitialize(&init);
}

// Makes the valid surface, with format, scale mode and register size, and prints a failed init
static int make_surface(const char *what, SceGxmColorSurface *surface, SceGxmColorFormat format,
                        SceGxmColorSurfaceScaleMode scale, SceGxmOutputRegisterSize size) {
    sceClibMemset(surface, 0, sizeof(*surface));
    const int result = sceGxmColorSurfaceInit(surface, format, LINEAR, scale, size, 64, 64, 64, mapped);
    if (result < 0)
        PRINTF(result, "%s: surface init", what);
    return result;
}

static int make_valid(const char *what, SceGxmColorSurface *surface) {
    return make_surface(what, surface, FORMAT, SCALE_NONE, SIZE_32);
}

static int make_disabled(const char *what, SceGxmColorSurface *surface) {
    sceClibMemset(surface, 0, sizeof(*surface));
    const int result = sceGxmColorSurfaceInitDisabled(surface);
    if (result < 0)
        PRINTF(result, "%s: disabled surface init", what);
    return result;
}

// Prints a pointer as its offset from the block base
static void print_pointer(const char *what, const char *label, const void *pointer) {
    const char *p = pointer;
    if (p == NULL)
        PRINTF(1, "%s: %s is NULL", what, label);
    else if (p >= mapped && p < mapped + BLOCK_SIZE)
        PRINTF(p - mapped, "%s: %s offset", what, label);
    else
        PRINTF(1, "%s: %s outside the block", what, label);
}

static void print_data(const char *what, const SceGxmColorSurface *surface) {
    print_pointer(what, "data", sceGxmColorSurfaceGetData(surface));
    print_pointer(what, "background texture data", sceGxmTextureGetData(&surface->backgroundTex));
}

static void print_format(const char *what, const SceGxmColorSurface *surface) {
    PRINTF(sceGxmColorSurfaceGetFormat(surface), "%s: format", what);
    PRINTF(sceGxmTextureGetFormat(&surface->backgroundTex), "%s: background texture format", what);
}

static void print_clip(const char *what, const SceGxmColorSurface *surface) {
    unsigned int x_min = 0, y_min = 0, x_max = 0, y_max = 0;
    sceGxmColorSurfaceGetClip(surface, &x_min, &y_min, &x_max, &y_max);
    PRINTF(x_min, "%s: clip x min", what);
    PRINTF(y_min, "%s: clip y min", what);
    PRINTF(x_max, "%s: clip x max", what);
    PRINTF(y_max, "%s: clip y max", what);
}

static void print_scale(const char *what, const SceGxmColorSurface *surface) {
    PRINTF(sceGxmColorSurfaceGetScaleMode(surface), "%s: scale mode", what);
    PRINTF(sceGxmColorSurfaceIsEnabled(surface), "%s: enabled", what);
}

// Sets the data of the valid surface to the block base plus offset, or to NULL for an offset of -1
static void set_data_valid(const char *what, int offset) {
    SceGxmColorSurface surface;
    if (make_valid(what, &surface) < 0)
        return;
    void *data = offset < 0 ? NULL : mapped + offset;
    PRINTF(sceGxmColorSurfaceSetData(&surface, data), "%s: set data", what);
    print_data(what, &surface);
}

// Sets the data of a surface of format and register size to the block base plus offset
static void set_data_format(const char *what, SceGxmColorFormat format, SceGxmOutputRegisterSize size, int offset) {
    SceGxmColorSurface surface;
    if (make_surface(what, &surface, format, SCALE_NONE, size) < 0)
        return;
    PRINTF(sceGxmColorSurfaceSetData(&surface, mapped + offset), "%s: set data", what);
    print_data(what, &surface);
}

static void set_data_disabled(const char *what, int offset) {
    SceGxmColorSurface surface;
    if (make_disabled(what, &surface) < 0)
        return;
    PRINTF(sceGxmColorSurfaceSetData(&surface, mapped + offset), "%s: set data", what);
    print_data(what, &surface);
    PRINTF(sceGxmColorSurfaceIsEnabled(&surface), "%s: enabled", what);
}

static void set_data(void) {
    set_data_valid("data at 0x1000", DATA_OFFSET);
    set_data_valid("data at 0x1001", DATA_OFFSET + 1);
    set_data_valid("data at 0x1002", DATA_OFFSET + 2);
    set_data_valid("data at 0x1004", DATA_OFFSET + 4);
    set_data_valid("data at 0x1008", DATA_OFFSET + 8);
    set_data_valid("data at 0x1010", DATA_OFFSET + 16);
    set_data_valid("NULL data", -1);
    set_data_format("U5U6U5_RGB, data at 0x1002", SCE_GXM_COLOR_FORMAT_U5U6U5_RGB, SIZE_32, DATA_OFFSET + 2);
    set_data_format("F16F16F16F16_ABGR, data at 0x1004", SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR, SIZE_64,
                    DATA_OFFSET + 4);
    set_data_disabled("disabled, data at 0x1000", DATA_OFFSET);
    set_data_disabled("disabled, data at 0x1002", DATA_OFFSET + 2);
}

// Sets format on a valid surface made with base, the scale mode and the register size
static void set_format_from(const char *what, SceGxmColorFormat base, SceGxmColorSurfaceScaleMode scale,
                            SceGxmOutputRegisterSize size, SceGxmColorFormat format) {
    SceGxmColorSurface surface;
    if (make_surface(what, &surface, base, scale, size) < 0)
        return;
    PRINTF(sceGxmColorSurfaceSetFormat(&surface, format), "%s: set format", what);
    print_format(what, &surface);
}

static void set_format_scaled(const char *what, SceGxmColorSurfaceScaleMode scale, SceGxmColorFormat format) {
    set_format_from(what, FORMAT, scale, SIZE_32, format);
}

static void set_format_disabled(const char *what, SceGxmColorFormat format) {
    SceGxmColorSurface surface;
    if (make_disabled(what, &surface) < 0)
        return;
    PRINTF(sceGxmColorSurfaceSetFormat(&surface, format), "%s: set format", what);
    print_format(what, &surface);
}

static void set_format(void) {
    set_format_scaled("to U8U8U8U8_ARGB", SCALE_NONE, SCE_GXM_COLOR_FORMAT_U8U8U8U8_ARGB);
    set_format_scaled("to F32_R", SCALE_NONE, SCE_GXM_COLOR_FORMAT_F32_R);
    set_format_scaled("to U5U6U5_RGB", SCALE_NONE, SCE_GXM_COLOR_FORMAT_U5U6U5_RGB);
    set_format_scaled("to U8U8U8_BGR", SCALE_NONE, SCE_GXM_COLOR_FORMAT_U8U8U8_BGR);
    set_format_scaled("to F16F16F16F16_ABGR", SCALE_NONE, SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR);
    set_format_scaled("to U8U8_GR", SCALE_NONE, SCE_GXM_COLOR_FORMAT_U8U8_GR);
    set_format_scaled("to U2U10U10U10_ABGR", SCALE_NONE, SCE_GXM_COLOR_FORMAT_U2U10U10U10_ABGR);
    set_format_scaled("to 0x70000000", SCALE_NONE, NO_FORMAT);
    set_format_scaled("MSAA downscale, to F32_R", DOWNSCALE, SCE_GXM_COLOR_FORMAT_F32_R);
    set_format_scaled("MSAA downscale, to U8U8U8U8_ARGB", DOWNSCALE, SCE_GXM_COLOR_FORMAT_U8U8U8U8_ARGB);
    set_format_from("64 bit F16F16F16F16_ABGR, to U8U8U8U8_ABGR", SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR,
                    SCALE_NONE, SIZE_64, FORMAT);
    set_format_from("64 bit U8U8U8U8_ABGR, to F16F16F16F16_ABGR", FORMAT, SCALE_NONE, SIZE_64,
                    SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR);
    set_format_disabled("disabled, to U8U8U8U8_ARGB", SCE_GXM_COLOR_FORMAT_U8U8U8U8_ARGB);
    set_format_disabled("disabled, to 0x70000000", NO_FORMAT);
}

// Sets the clip of a new valid surface and prints it
static void set_clip_valid(const char *what, unsigned int x_min, unsigned int y_min, unsigned int x_max,
                           unsigned int y_max) {
    SceGxmColorSurface surface;
    if (make_valid(what, &surface) < 0)
        return;
    sceGxmColorSurfaceSetClip(&surface, x_min, y_min, x_max, y_max);
    print_clip(what, &surface);
}

static void set_clip(void) {
    SceGxmColorSurface surface;
    if (make_valid("clip after init", &surface) >= 0)
        print_clip("clip after init", &surface);
    set_clip_valid("clip (8, 16, 31, 47)", 8, 16, 31, 47);
    set_clip_valid("clip (10, 20, 200, 100)", 10, 20, 200, 100);
    set_clip_valid("clip (0, 0, 4095, 4095)", 0, 0, 4095, 4095);
    set_clip_valid("clip (0, 0, 4096, 4097)", 0, 0, 4096, 4097);
    set_clip_valid("clip (4100, 4101, 63, 63)", 4100, 4101, 63, 63);
    set_clip_valid("clip (50, 40, 10, 5)", 50, 40, 10, 5);

    const char *all = "clip of all bits set";
    if (make_valid(all, &surface) >= 0) {
        sceGxmColorSurfaceSetClip(&surface, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF);
        print_clip(all, &surface);
        print_pointer(all, "data", sceGxmColorSurfaceGetData(&surface));
        PRINTF(sceGxmColorSurfaceGetFormat(&surface), "%s: format", all);
        PRINTF(sceGxmColorSurfaceGetGammaMode(&surface), "%s: gamma mode", all);
        print_scale(all, &surface);
    }

    if (make_disabled("disabled, clip after init", &surface) >= 0)
        print_clip("disabled, clip after init", &surface);
    if (make_disabled("disabled, clip (8, 16, 31, 47)", &surface) >= 0) {
        sceGxmColorSurfaceSetClip(&surface, 8, 16, 31, 47);
        print_clip("disabled, clip (8, 16, 31, 47)", &surface);
    }
}

static void set_scale_mode(void) {
    SceGxmColorSurface surface;
    if (make_valid("scale mode after init", &surface) >= 0) {
        print_scale("scale mode after init", &surface);
        sceGxmColorSurfaceSetScaleMode(&surface, DOWNSCALE);
        print_scale("scale mode MSAA downscale", &surface);
        sceGxmColorSurfaceSetScaleMode(&surface, (SceGxmColorSurfaceScaleMode)2);
        print_scale("scale mode 2", &surface);
        sceGxmColorSurfaceSetScaleMode(&surface, (SceGxmColorSurfaceScaleMode)3);
        print_scale("scale mode 3", &surface);
        sceGxmColorSurfaceSetScaleMode(&surface, (SceGxmColorSurfaceScaleMode)4);
        print_scale("scale mode 4", &surface);
        sceGxmColorSurfaceSetScaleMode(&surface, SCALE_NONE);
        print_scale("scale mode none", &surface);
    }
    const char *f32 = "F32_R, scale mode MSAA downscale";
    if (make_surface(f32, &surface, SCE_GXM_COLOR_FORMAT_F32_R, SCALE_NONE, SIZE_32) >= 0) {
        sceGxmColorSurfaceSetScaleMode(&surface, DOWNSCALE);
        print_scale(f32, &surface);
    }
    if (make_disabled("disabled, scale mode MSAA downscale", &surface) >= 0) {
        sceGxmColorSurfaceSetScaleMode(&surface, DOWNSCALE);
        print_scale("disabled, scale mode MSAA downscale", &surface);
        sceGxmColorSurfaceSetScaleMode(&surface, (SceGxmColorSurfaceScaleMode)4);
        print_scale("disabled, scale mode 4", &surface);
    }
}

// Sets the gamma mode of surface and prints the result and the mode read back
static void set_gamma(const char *what, SceGxmColorSurface *surface, SceGxmColorSurfaceGammaMode mode) {
    PRINTF(sceGxmColorSurfaceSetGammaMode(surface, mode), "%s: set gamma mode", what);
    PRINTF(sceGxmColorSurfaceGetGammaMode(surface), "%s: gamma mode", what);
}

static void set_gamma_mode(void) {
    SceGxmColorSurface surface;
    if (make_disabled("disabled, gamma", &surface) < 0)
        return;
    PRINTF(surface.outputRegisterSize, "disabled, gamma: output register size after init");
    PRINTF(sceGxmColorSurfaceGetGammaMode(&surface), "disabled, gamma mode after init");
    set_gamma("disabled, gamma R", &surface, SCE_GXM_COLOR_SURFACE_GAMMA_R);
    set_gamma("disabled, gamma GR", &surface, SCE_GXM_COLOR_SURFACE_GAMMA_GR);
    set_gamma("disabled, gamma 0x2000", &surface, (SceGxmColorSurfaceGammaMode)0x2000);
    set_gamma("disabled, gamma none", &surface, SCE_GXM_COLOR_SURFACE_GAMMA_NONE);
    PRINTF(sceGxmColorSurfaceIsEnabled(&surface), "disabled, gamma: enabled");

    const char *wide = "disabled, 64 bit output, gamma R";
    if (make_disabled(wide, &surface) >= 0) {
        surface.outputRegisterSize = SIZE_64;
        set_gamma(wide, &surface, SCE_GXM_COLOR_SURFACE_GAMMA_R);
        PRINTF(sceGxmColorSurfaceIsEnabled(&surface), "%s: enabled", wide);
    }
    if (make_surface("64 bit output, gamma R", &surface, FORMAT, SCALE_NONE, SIZE_64) >= 0)
        set_gamma("64 bit output, gamma R", &surface, SCE_GXM_COLOR_SURFACE_GAMMA_R);
    if (make_surface("64 bit output, gamma GR", &surface, FORMAT, SCALE_NONE, SIZE_64) >= 0)
        set_gamma("64 bit output, gamma GR", &surface, SCE_GXM_COLOR_SURFACE_GAMMA_GR);
}

static void get_clip(void) {
    static const char *const names[4] = { "x min", "y min", "x max", "y max" };
    const char *what = "clip (8, 16, 31, 47)";
    SceGxmColorSurface surface;
    if (make_valid(what, &surface) < 0)
        return;
    sceGxmColorSurfaceSetClip(&surface, 8, 16, 31, 47);
    for (int i = 0; i < 4; i++) {
        unsigned int value = 0;
        sceGxmColorSurfaceGetClip(&surface, i == 0 ? &value : NULL, i == 1 ? &value : NULL, i == 2 ? &value : NULL,
                                  i == 3 ? &value : NULL);
        PRINTF(value, "%s: only clip %s", what, names[i]);
    }
    sceGxmColorSurfaceGetClip(&surface, NULL, NULL, NULL, NULL);
    print_clip("the same after a get without outputs", &surface);
}

int main(void) {
    PRINT("initialize libgxm", initialize());
    const SceUID block =
        sceKernelAllocMemBlock("gxm color surface", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, NULL);
    PRINT("allocate the block", test_created(block));
    if (block < 0)
        test_exit();
    sceKernelGetMemBlockBase(block, (void **)&mapped);
    const int map = sceGxmMapMemory(mapped, BLOCK_SIZE, RW);
    PRINT("map the block", map);
    if (map < 0)
        test_exit();

    set_data();
    set_format();
    set_clip();
    set_scale_mode();
    set_gamma_mode();

    // NULL pointers go last, so an implementation that crashes on them loses nothing else
    get_clip();
    PRINT("set data on a NULL surface", sceGxmColorSurfaceSetData(NULL, mapped + DATA_OFFSET));
    PRINT("set format on a NULL surface", sceGxmColorSurfaceSetFormat(NULL, SCE_GXM_COLOR_FORMAT_U8U8U8U8_ARGB));
    PRINT("set gamma mode on a NULL surface", sceGxmColorSurfaceSetGammaMode(NULL, SCE_GXM_COLOR_SURFACE_GAMMA_NONE));

    PRINT("unmap the block", sceGxmUnmapMemory(mapped));
    sceKernelFreeMemBlock(block);
    PRINT("terminate libgxm", sceGxmTerminate());
    test_exit();
    return 0;
}
