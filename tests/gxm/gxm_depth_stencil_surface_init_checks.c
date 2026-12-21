// Which error sceGxmDepthStencilSurfaceInit gives for each kind of bad argument, which check wins
// when a call has two, and what the getters read back from the surfaces it and
// sceGxmDepthStencilSurfaceInitDisabled make. The valid surface is DF32_S8, linear, with a stride
// of 64 samples, its depth data at the base of a 1 MiB USER_RW_UNCACHE block mapped with READ and
// WRITE and its stencil data 512 KiB in. No scene starts, so the GPU never touches the memory. Each
// surface is filled with 0xFF bytes before the call. Each case changes the valid surface as it says
// and prints the result. The cases:
// - each of the 7 formats with depth and stencil data, then its format and whether it is enabled as
//   the getters read them, then with NULL depth data, NULL stencil data and both NULL
// - the formats 0, 0x00044001, 0x01244000 and 0x00088000
// - linear, tiled and the first word of the tiled surface, then the surface types 0x00001000,
//   0x00010000, 0x00100000 and 0x00000002
// - for linear and for tiled, strides of 0, 16, 31, 32, 33 and 48 samples
// - strides of 64, 8192 and 8224 samples, each with the stride the getter reads back
// - depth data 1, 4, 8 and 16 bytes in, and stencil data 8 and 16 bytes in
// - pairs of bad arguments: format 0, a stride of 0 and a stride of 48 each with depth data 8 bytes
//   in, depth data and stencil data 8 bytes in each with surface type 0x00001000, DF32_S8 with
//   depth data 8 bytes in and NULL stencil data, DF32 with NULL depth data and stencil data 8 bytes
//   in, and S8 with depth data 8 bytes in and NULL stencil data
// - the valid surface, then its first word, format, stride, whether it is enabled, force load and
//   force store modes, the bits of its background depth, its background stencil, its last word, and
//   whether its depth and stencil data are the ones passed
// - the first and the last word of a surface after a call with format 0
// - sceGxmDepthStencilSurfaceInitDisabled, then the same getters and words as for the valid surface
//   and whether its depth and stencil data are NULL
// Then a NULL surface with the valid arguments, with format 0 and with depth data 8 bytes in, and
// sceGxmDepthStencilSurfaceInitDisabled with a NULL surface last.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define MIB 0x100000

#define RW (SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE)
#define BLOCK_SIZE MIB
#define FORMAT SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8
#define LINEAR SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR
#define TILED SCE_GXM_DEPTH_STENCIL_SURFACE_TILED
#define STRIDE 64
#define NO_FORMAT ((SceGxmDepthStencilFormat)0)
#define BAD_TYPE ((SceGxmDepthStencilSurfaceType)0x00001000)
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

static const struct {
    const char *name;
    SceGxmDepthStencilFormat format;
} formats[] = {
    { "DF32", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32 },
    { "S8", SCE_GXM_DEPTH_STENCIL_FORMAT_S8 },
    { "DF32_S8", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8 },
    { "DF32M", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32M },
    { "DF32M_S8", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32M_S8 },
    { "S8D24", SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24 },
    { "D16", SCE_GXM_DEPTH_STENCIL_FORMAT_D16 },
};

static const unsigned int bad_formats[] = { 0, 0x00044001, 0x01244000, 0x00088000 };
static const unsigned int bad_types[] = { 0x00001000, 0x00010000, 0x00100000, 0x00000002 };
static const unsigned int strides[] = { 0, 16, 31, 32, 33, 48 };
static const unsigned int read_back_strides[] = { 64, 8192, 8224 };

static char *depth;
static char *stencil;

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

static unsigned int float_bits(float value) {
    unsigned int bits;
    sceClibMemcpy(&bits, &value, sizeof(bits));
    return bits;
}

static int init(SceGxmDepthStencilSurface *surface, SceGxmDepthStencilFormat format,
                SceGxmDepthStencilSurfaceType type, unsigned int stride, void *depth_data,
                void *stencil_data) {
    sceClibMemset(surface, 0xFF, sizeof(*surface));
    return sceGxmDepthStencilSurfaceInit(surface, format, type, stride, depth_data, stencil_data);
}

static void check(const char *what, SceGxmDepthStencilFormat format,
                  SceGxmDepthStencilSurfaceType type, unsigned int stride, void *depth_data,
                  void *stencil_data) {
    SceGxmDepthStencilSurface surface;
    PRINT(what, init(&surface, format, type, stride, depth_data, stencil_data));
}

// What the getters read back, and the first and last words of the surface
static void print_state(const SceGxmDepthStencilSurface *surface) {
    PRINT("  first word", surface->zlsControl);
    PRINT("  format", sceGxmDepthStencilSurfaceGetFormat(surface));
    PRINT("  stride in samples", sceGxmDepthStencilSurfaceGetStrideInSamples(surface));
    PRINT("  enabled", sceGxmDepthStencilSurfaceIsEnabled(surface));
    PRINT("  force load mode", sceGxmDepthStencilSurfaceGetForceLoadMode(surface));
    PRINT("  force store mode", sceGxmDepthStencilSurfaceGetForceStoreMode(surface));
    PRINT("  background depth bits",
          float_bits(sceGxmDepthStencilSurfaceGetBackgroundDepth(surface)));
    PRINT("  background stencil", sceGxmDepthStencilSurfaceGetBackgroundStencil(surface));
    PRINT("  last word", surface->backgroundControl);
}

static void check_formats(void) {
    SceGxmDepthStencilSurface surface;
    for (unsigned int i = 0; i < COUNT(formats); i++) {
        const char *name = formats[i].name;
        const SceGxmDepthStencilFormat format = formats[i].format;
        PRINTF(init(&surface, format, LINEAR, STRIDE, depth, stencil),
               "%s with depth and stencil data", name);
        PRINTF(sceGxmDepthStencilSurfaceGetFormat(&surface), "  %s format read back", name);
        PRINTF(sceGxmDepthStencilSurfaceIsEnabled(&surface), "  %s enabled", name);
        PRINTF(init(&surface, format, LINEAR, STRIDE, NULL, stencil), "%s with NULL depth data",
               name);
        PRINTF(init(&surface, format, LINEAR, STRIDE, depth, NULL), "%s with NULL stencil data",
               name);
        PRINTF(init(&surface, format, LINEAR, STRIDE, NULL, NULL),
               "%s with NULL depth and stencil data", name);
    }
    for (unsigned int i = 0; i < COUNT(bad_formats); i++)
        PRINTF(init(&surface, (SceGxmDepthStencilFormat)bad_formats[i], LINEAR, STRIDE, depth,
                    stencil),
               "format 0x%08X", bad_formats[i]);
}

static void check_types(void) {
    SceGxmDepthStencilSurface surface;
    check("linear", FORMAT, LINEAR, STRIDE, depth, stencil);
    PRINT("tiled", init(&surface, FORMAT, TILED, STRIDE, depth, stencil));
    PRINT("  tiled first word", surface.zlsControl);
    for (unsigned int i = 0; i < COUNT(bad_types); i++)
        PRINTF(init(&surface, FORMAT, (SceGxmDepthStencilSurfaceType)bad_types[i], STRIDE, depth,
                    stencil),
               "surface type 0x%08X", bad_types[i]);
}

static void check_strides(void) {
    SceGxmDepthStencilSurface surface;
    for (unsigned int i = 0; i < COUNT(strides); i++) {
        PRINTF(init(&surface, FORMAT, LINEAR, strides[i], depth, stencil),
               "linear with a stride of %u", strides[i]);
        PRINTF(init(&surface, FORMAT, TILED, strides[i], depth, stencil),
               "tiled with a stride of %u", strides[i]);
    }
    for (unsigned int i = 0; i < COUNT(read_back_strides); i++) {
        PRINTF(init(&surface, FORMAT, LINEAR, read_back_strides[i], depth, stencil),
               "a stride of %u", read_back_strides[i]);
        PRINTF(sceGxmDepthStencilSurfaceGetStrideInSamples(&surface), "  stride %u read back",
               read_back_strides[i]);
    }
}

static void check_alignment(void) {
    check("depth data 1 byte in", FORMAT, LINEAR, STRIDE, depth + 1, stencil);
    check("depth data 4 bytes in", FORMAT, LINEAR, STRIDE, depth + 4, stencil);
    check("depth data 8 bytes in", FORMAT, LINEAR, STRIDE, depth + 8, stencil);
    check("depth data 16 bytes in", FORMAT, LINEAR, STRIDE, depth + 16, stencil);
    check("stencil data 8 bytes in", FORMAT, LINEAR, STRIDE, depth, stencil + 8);
    check("stencil data 16 bytes in", FORMAT, LINEAR, STRIDE, depth, stencil + 16);
}

static void check_pairs(void) {
    check("format 0 with depth data 8 bytes in", NO_FORMAT, LINEAR, STRIDE, depth + 8, stencil);
    check("a stride of 0 with depth data 8 bytes in", FORMAT, LINEAR, 0, depth + 8, stencil);
    check("a stride of 48 with depth data 8 bytes in", FORMAT, LINEAR, 48, depth + 8, stencil);
    check("depth data 8 bytes in with surface type 0x00001000", FORMAT, BAD_TYPE, STRIDE,
          depth + 8, stencil);
    check("stencil data 8 bytes in with surface type 0x00001000", FORMAT, BAD_TYPE, STRIDE, depth,
          stencil + 8);
    check("DF32_S8 with depth data 8 bytes in and NULL stencil data", FORMAT, LINEAR, STRIDE,
          depth + 8, NULL);
    check("DF32 with NULL depth data and stencil data 8 bytes in",
          SCE_GXM_DEPTH_STENCIL_FORMAT_DF32, LINEAR, STRIDE, NULL, stencil + 8);
    check("S8 with depth data 8 bytes in and NULL stencil data", SCE_GXM_DEPTH_STENCIL_FORMAT_S8,
          LINEAR, STRIDE, depth + 8, NULL);
}

static void check_state(void) {
    SceGxmDepthStencilSurface surface;
    PRINT("the valid surface", init(&surface, FORMAT, LINEAR, STRIDE, depth, stencil));
    print_state(&surface);
    PRINT("  depth data is the one passed", surface.depthData == depth);
    PRINT("  stencil data is the one passed", surface.stencilData == stencil);

    init(&surface, NO_FORMAT, LINEAR, STRIDE, depth, stencil);
    PRINT("first word after format 0", surface.zlsControl);
    PRINT("last word after format 0", surface.backgroundControl);

    sceClibMemset(&surface, 0xFF, sizeof(surface));
    PRINT("init disabled", sceGxmDepthStencilSurfaceInitDisabled(&surface));
    print_state(&surface);
    PRINT("  depth data is NULL", surface.depthData == NULL);
    PRINT("  stencil data is NULL", surface.stencilData == NULL);
}

int main(void) {
    const int initialized = initialize();
    PRINT("initialize libgxm", initialized);
    if (initialized < 0)
        test_exit();
    const SceUID block = sceKernelAllocMemBlock("gxm depth stencil surface",
                                                SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                BLOCK_SIZE, NULL);
    PRINT("allocate the block", test_created(block));
    if (block < 0) {
        sceGxmTerminate();
        test_exit();
    }
    sceKernelGetMemBlockBase(block, (void **)&depth);
    const int mapped = sceGxmMapMemory(depth, BLOCK_SIZE, RW);
    PRINT("map the block", mapped);
    if (mapped < 0) {
        sceKernelFreeMemBlock(block);
        sceGxmTerminate();
        test_exit();
    }
    stencil = depth + 512 * KIB;

    check_formats();
    check_types();
    check_strides();
    check_alignment();
    check_pairs();
    check_state();

    // NULL surfaces go last, so an implementation that crashes on them loses nothing else
    PRINT("a NULL surface",
          sceGxmDepthStencilSurfaceInit(NULL, FORMAT, LINEAR, STRIDE, depth, stencil));
    PRINT("a NULL surface with format 0",
          sceGxmDepthStencilSurfaceInit(NULL, NO_FORMAT, LINEAR, STRIDE, depth, stencil));
    PRINT("a NULL surface with depth data 8 bytes in",
          sceGxmDepthStencilSurfaceInit(NULL, FORMAT, LINEAR, STRIDE, depth + 8, stencil));
    PRINT("init disabled with a NULL surface", sceGxmDepthStencilSurfaceInitDisabled(NULL));

    PRINT("unmap the block", sceGxmUnmapMemory(depth));
    sceKernelFreeMemBlock(block);
    PRINT("terminate libgxm", sceGxmTerminate());
    test_exit();
    return 0;
}
