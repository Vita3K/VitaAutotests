// The data alignment that sceGxmTextureSetData takes for textures of each format, and what
// sceGxmColorSurfaceSetData does with a disabled surface. For each format in the tables, an 8 by 8 texture is
// made, swizzled for formats with blocks of pixels and linear for the others, and the init result is printed.
// If that fails, nothing else is printed for the format. Otherwise sceGxmTextureSetData is called with the
// data 1, 2, 4, 8, 12 and 16 bytes into a buffer aligned to 64 bytes. The mask printed has bit 0 for 1 byte,
// bit 1 for 2 bytes and so on, set for each call that worked. After each call, sceGxmTextureGetData must give
// the data of the last call that worked, or the init data if none did, and the value printed is 1 when that
// holds after every call. A NULL texture gives an error code. For a disabled color surface,
// sceGxmColorSurfaceSetData gives error codes, and sceGxmColorSurfaceGetData gives the same data after them
// as before. Palette and planar formats are not in the tables, and neither is ETC1, which needs an initialize
// flag that this test does not set.
#include <psp2/gxm.h>

#include "test.h"

static char buffer[128] __attribute__((aligned(64)));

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

typedef struct named_format {
    const char *name;
    SceGxmTextureFormat format;
} named_format;

static const named_format linear_formats[] = {
    { "U8_R", SCE_GXM_TEXTURE_FORMAT_U8_R },
    { "S8_R", SCE_GXM_TEXTURE_FORMAT_S8_R },
    { "U4U4U4U4_ARGB", SCE_GXM_TEXTURE_FORMAT_U4U4U4U4_ARGB },
    { "U8U3U3U2_ARGB", SCE_GXM_TEXTURE_FORMAT_U8U3U3U2_ARGB },
    { "U1U5U5U5_ARGB", SCE_GXM_TEXTURE_FORMAT_U1U5U5U5_ARGB },
    { "U5U6U5_RGB", SCE_GXM_TEXTURE_FORMAT_U5U6U5_RGB },
    { "S5S5U6_RGB", SCE_GXM_TEXTURE_FORMAT_S5S5U6_RGB },
    { "U8U8_GR", SCE_GXM_TEXTURE_FORMAT_U8U8_GR },
    { "S8S8_GR", SCE_GXM_TEXTURE_FORMAT_S8S8_GR },
    { "U16_R", SCE_GXM_TEXTURE_FORMAT_U16_R },
    { "S16_R", SCE_GXM_TEXTURE_FORMAT_S16_R },
    { "F16_R", SCE_GXM_TEXTURE_FORMAT_F16_R },
    { "U8U8U8U8_ARGB", SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ARGB },
    { "S8S8S8S8_ARGB", SCE_GXM_TEXTURE_FORMAT_S8S8S8S8_ARGB },
    { "U2U10U10U10_ARGB", SCE_GXM_TEXTURE_FORMAT_U2U10U10U10_ARGB },
    { "U16U16_GR", SCE_GXM_TEXTURE_FORMAT_U16U16_GR },
    { "S16S16_GR", SCE_GXM_TEXTURE_FORMAT_S16S16_GR },
    { "F16F16_GR", SCE_GXM_TEXTURE_FORMAT_F16F16_GR },
    { "F32_R", SCE_GXM_TEXTURE_FORMAT_F32_R },
    { "F32M_R", SCE_GXM_TEXTURE_FORMAT_F32M_R },
    { "X8S8S8U8_1BGR", SCE_GXM_TEXTURE_FORMAT_X8S8S8U8_1BGR },
    { "X8U24_SD", SCE_GXM_TEXTURE_FORMAT_X8U24_SD },
    { "U32_R", SCE_GXM_TEXTURE_FORMAT_U32_R },
    { "S32_R", SCE_GXM_TEXTURE_FORMAT_S32_R },
    { "SE5M9M9M9_RGB", SCE_GXM_TEXTURE_FORMAT_SE5M9M9M9_RGB },
    { "F11F11F10_RGB", SCE_GXM_TEXTURE_FORMAT_F11F11F10_RGB },
    { "F16F16F16F16_ARGB", SCE_GXM_TEXTURE_FORMAT_F16F16F16F16_ARGB },
    { "U16U16U16U16_ARGB", SCE_GXM_TEXTURE_FORMAT_U16U16U16U16_ARGB },
    { "S16S16S16S16_ARGB", SCE_GXM_TEXTURE_FORMAT_S16S16S16S16_ARGB },
    { "F32F32_GR", SCE_GXM_TEXTURE_FORMAT_F32F32_GR },
    { "U32U32_GR", SCE_GXM_TEXTURE_FORMAT_U32U32_GR },
    { "YUYV422_CSC0", SCE_GXM_TEXTURE_FORMAT_YUYV422_CSC0 },
    { "U8U8U8_RGB", SCE_GXM_TEXTURE_FORMAT_U8U8U8_RGB },
    { "S8S8S8_RGB", SCE_GXM_TEXTURE_FORMAT_S8S8S8_RGB },
    { "U2F10F10F10_ARGB", SCE_GXM_TEXTURE_FORMAT_U2F10F10F10_ARGB },
};

// The formats with blocks of pixels, which a linear texture can't have
static const named_format block_formats[] = {
    { "PVRT2BPP_ABGR", SCE_GXM_TEXTURE_FORMAT_PVRT2BPP_ABGR },
    { "PVRT4BPP_ABGR", SCE_GXM_TEXTURE_FORMAT_PVRT4BPP_ABGR },
    { "PVRTII2BPP_ABGR", SCE_GXM_TEXTURE_FORMAT_PVRTII2BPP_ABGR },
    { "PVRTII4BPP_ABGR", SCE_GXM_TEXTURE_FORMAT_PVRTII4BPP_ABGR },
    { "UBC1_ABGR", SCE_GXM_TEXTURE_FORMAT_UBC1_ABGR },
    { "UBC2_ABGR", SCE_GXM_TEXTURE_FORMAT_UBC2_ABGR },
    { "UBC3_ABGR", SCE_GXM_TEXTURE_FORMAT_UBC3_ABGR },
    { "UBC4_R", SCE_GXM_TEXTURE_FORMAT_UBC4_R },
    { "SBC4_R", SCE_GXM_TEXTURE_FORMAT_SBC4_R },
    { "UBC5_GR", SCE_GXM_TEXTURE_FORMAT_UBC5_GR },
    { "SBC5_GR", SCE_GXM_TEXTURE_FORMAT_SBC5_GR },
};

// Makes a linear or swizzled texture of format with buffer as its data, and sets its data in turn to 1, 2, 4,
// 8, 12 and 16 bytes into buffer
static void check_format(const char *name, SceGxmTextureFormat format, int swizzled) {
    SceGxmTexture texture;
    const int init = swizzled ? sceGxmTextureInitSwizzled(&texture, buffer, format, 8, 8, 1)
                              : sceGxmTextureInitLinear(&texture, buffer, format, 8, 8, 1);
    PRINTF(init, "%s: init", name);
    if (init != 0)
        return;

    const void *const data[6] = { buffer + 1, buffer + 2, buffer + 4, buffer + 8, buffer + 12, buffer + 16 };
    const void *current = buffer;
    unsigned int worked = 0;
    int kept = 1;
    for (int i = 0; i < 6; i++) {
        if (sceGxmTextureSetData(&texture, data[i]) == 0) {
            worked |= 1u << i;
            current = data[i];
        }
        if (sceGxmTextureGetData(&texture) != current)
            kept = 0;
    }
    PRINTF(worked, "%s: data mask", name);
    PRINTF(kept, "%s: data after each call", name);
}

int main(void) {
    PRINT("initialize libgxm", initialize());

    for (unsigned int i = 0; i < sizeof(linear_formats) / sizeof(linear_formats[0]); i++)
        check_format(linear_formats[i].name, linear_formats[i].format, 0);
    for (unsigned int i = 0; i < sizeof(block_formats) / sizeof(block_formats[0]); i++)
        check_format(block_formats[i].name, block_formats[i].format, 1);

    PRINT("a NULL texture", sceGxmTextureSetData(NULL, buffer));

    SceGxmColorSurface surface;
    PRINT("initialize a disabled surface", sceGxmColorSurfaceInitDisabled(&surface));
    const void *const before = sceGxmColorSurfaceGetData(&surface);
    PRINT("a disabled surface: data at the base", sceGxmColorSurfaceSetData(&surface, buffer));
    PRINT("a disabled surface: data 2 bytes in", sceGxmColorSurfaceSetData(&surface, buffer + 2));
    PRINT("a disabled surface: it didn't change", sceGxmColorSurfaceGetData(&surface) == before);
    PRINT("a NULL surface", sceGxmColorSurfaceSetData(NULL, buffer));

    PRINT("terminate libgxm", sceGxmTerminate());
    test_exit();
    return 0;
}
