// Which values the setters of a texture take, and what the getters return after each. Every case starts from a new
// texture of 64 by 64 pixels in U8U8U8U8_ABGR, without mipmaps (256 bytes a row for the strided one), and makes one
// call. No scene starts, so the GPU never reads the memory.
// A line has a setter on one type of texture. For each value it has the value, the result of the call, and what the
// getter returns after it.
// Other formats have a part of their own: which of them take a border or a mirrored address mode, a gamma mode, a
// palette and an address that isn't a multiple of 16. The last part has the results of sceGxmTextureValidate.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define SIZE 64
#define BLOCK_BYTES (256 * 1024)
#define COUNT(array) (int)(sizeof(array) / sizeof((array)[0]))

// vitasdk has stubs for them but no prototypes
int sceGxmTextureInitCubeArbitrary(SceGxmTexture *texture, const void *data, SceGxmTextureFormat format,
                                   unsigned int width, unsigned int height, unsigned int mipCount);
int sceGxmTextureSetLodMin(SceGxmTexture *texture, unsigned int lodMin);
unsigned int sceGxmTextureGetLodMin(const SceGxmTexture *texture);
int sceGxmTextureSetNormalizeMode(SceGxmTexture *texture, unsigned int mode);
unsigned int sceGxmTextureGetNormalizeMode(const SceGxmTexture *texture);
int sceGxmTextureSetUAddrModeSafe(SceGxmTexture *texture, unsigned int mode);
unsigned int sceGxmTextureGetUAddrModeSafe(const SceGxmTexture *texture);
int sceGxmTextureSetVAddrModeSafe(SceGxmTexture *texture, unsigned int mode);
unsigned int sceGxmTextureGetVAddrModeSafe(const SceGxmTexture *texture);

static unsigned char *data;

static int init_strided(SceGxmTexture *texture, const void *memory, SceGxmTextureFormat format, unsigned int width,
                        unsigned int height, unsigned int mip_count) {
    (void)mip_count;
    return sceGxmTextureInitLinearStrided(texture, memory, format, width, height, SIZE * 4);
}

typedef int init_function(SceGxmTexture *texture, const void *memory, SceGxmTextureFormat format, unsigned int width,
                          unsigned int height, unsigned int mip_count);

static const struct texture_type {
    const char *name;
    init_function *init;
} types[] = {
    { "linear", sceGxmTextureInitLinear },
    { "strided", init_strided },
    { "tiled", sceGxmTextureInitTiled },
    { "swizzled", sceGxmTextureInitSwizzled },
    { "swizzled arbitrary", sceGxmTextureInitSwizzledArbitrary },
    { "cube", sceGxmTextureInitCube },
    { "cube arbitrary", sceGxmTextureInitCubeArbitrary },
};

#define SETTER(name)                                                         \
    static int set_##name(SceGxmTexture *texture, unsigned int value) {      \
        return sceGxmTextureSet##name(texture, value);                       \
    }                                                                        \
    static unsigned int get_##name(const SceGxmTexture *texture) {           \
        return sceGxmTextureGet##name(texture);                              \
    }
SETTER(Width)
SETTER(Height)
SETTER(MipmapCount)
SETTER(LodMin)
SETTER(LodBias)
SETTER(Stride)
SETTER(UAddrMode)
SETTER(VAddrMode)
SETTER(UAddrModeSafe)
SETTER(VAddrModeSafe)
SETTER(MinFilter)
SETTER(MagFilter)
SETTER(MipFilter)
SETTER(NormalizeMode)
SETTER(GammaMode)

static const struct setter {
    const char *name;
    int (*set)(SceGxmTexture *texture, unsigned int value);
    unsigned int (*get)(const SceGxmTexture *texture);
    unsigned int values[9];
    int count;
} setters[] = {
    { "Width", set_Width, get_Width, { 0, 1, 31, 32, 48, 128, 4096, 4097 }, 8 },
    { "Height", set_Height, get_Height, { 0, 1, 31, 32, 48, 128, 4096, 4097 }, 8 },
    { "MipmapCount", set_MipmapCount, get_MipmapCount, { 0, 1, 2, 3, 13, 14 }, 6 },
    { "LodMin", set_LodMin, get_LodMin, { 0, 1, 12, 13, 16 }, 5 },
    { "LodBias", set_LodBias, get_LodBias, { 0, 31, 63, 64 }, 4 },
    { "Stride", set_Stride, get_Stride, { 0, 4, 254, 256, 260, 0x20000, 0x20004 }, 7 },
    { "UAddrMode", set_UAddrMode, get_UAddrMode, { 0, 1, 2, 3, 4, 5, 6, 7 }, 8 },
    { "VAddrMode", set_VAddrMode, get_VAddrMode, { 0, 1, 2, 3, 4, 5, 6, 7 }, 8 },
    { "UAddrModeSafe", set_UAddrModeSafe, get_UAddrModeSafe, { 0, 1, 2, 3, 4, 5, 6, 7 }, 8 },
    { "VAddrModeSafe", set_VAddrModeSafe, get_VAddrModeSafe, { 0, 1, 2, 3, 4, 5, 6, 7 }, 8 },
    { "MinFilter", set_MinFilter, get_MinFilter, { 0, 1 }, 2 },
    { "MagFilter", set_MagFilter, get_MagFilter, { 0, 1 }, 2 },
    { "MipFilter", set_MipFilter, get_MipFilter, { 0, SCE_GXM_TEXTURE_MIP_FILTER_ENABLED }, 2 },
    { "NormalizeMode", set_NormalizeMode, get_NormalizeMode, { 0, SCE_GXM_TEXTURE_NORMALIZE_ENABLED }, 2 },
    { "GammaMode", set_GammaMode, get_GammaMode, { 0, SCE_GXM_TEXTURE_GAMMA_BGR }, 2 },
};

static const struct format_case {
    const char *name;
    SceGxmTextureFormat format;
} formats[] = {
    { "U8", SCE_GXM_TEXTURE_FORMAT_U8_R },
    { "U5U6U5", SCE_GXM_TEXTURE_FORMAT_U5U6U5_BGR },
    { "U8U8U8U8 ARGB", SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ARGB },
    { "S8S8S8S8", SCE_GXM_TEXTURE_FORMAT_S8S8S8S8_ABGR },
    { "F32", SCE_GXM_TEXTURE_FORMAT_F32_R },
    { "F16F16F16F16", SCE_GXM_TEXTURE_FORMAT_F16F16F16F16_ABGR },
    { "UBC1", SCE_GXM_TEXTURE_FORMAT_UBC1_ABGR },
    { "UBC2", SCE_GXM_TEXTURE_FORMAT_UBC2_ABGR },
    { "P8", SCE_GXM_TEXTURE_FORMAT_P8_ABGR },
    { "U8U8U8", SCE_GXM_TEXTURE_FORMAT_U8U8U8_BGR },
    { "YUV420P2", SCE_GXM_TEXTURE_FORMAT_YUV420P2_CSC0 },
    { "YUV422", SCE_GXM_TEXTURE_FORMAT_YUYV422_CSC0 },
};

static char line[512];
static int length;

#define ADD(...) length += sceClibSnprintf(line + length, sizeof(line) - length, __VA_ARGS__)

static void end_line(void) {
    ADD("\n");
    test_output(line, length);
    length = 0;
}

static void add_result(unsigned int value, int result, unsigned int after) {
    ADD(", %X: %X %X", value, (unsigned int)result, after);
}

static void run_setter(const struct texture_type *type, const struct setter *setter) {
    ADD("%s, Set%s", type->name, setter->name);
    for (int i = 0; i < setter->count; i++) {
        SceGxmTexture texture = { 0 };
        const int made = type->init(&texture, data, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, SIZE, SIZE, 0);
        if (made < 0) {
            ADD(", init %X", (unsigned int)made);
            continue;
        }
        const int result = setter->set(&texture, setter->values[i]);
        add_result(setter->values[i], result, setter->get(&texture));
    }
    end_line();
}

// Whether a texture of type can be made in format, which another line of the output has
static int make(const struct texture_type *type, SceGxmTexture *texture, SceGxmTextureFormat format) {
    sceClibMemset(texture, 0, sizeof(*texture));
    return type->init(texture, data, format, SIZE, SIZE, 0);
}

static void run_format(const struct texture_type *type, const struct format_case *format) {
    SceGxmTexture texture;
    ADD("%s %s: init %X", type->name, format->name, (unsigned int)make(type, &texture, format->format));
    if (make(type, &texture, format->format) < 0) {
        end_line();
        return;
    }
    static const unsigned int modes[] = { SCE_GXM_TEXTURE_ADDR_MIRROR, SCE_GXM_TEXTURE_ADDR_REPEAT_IGNORE_BORDER };
    for (int i = 0; i < COUNT(modes); i++) {
        make(type, &texture, format->format);
        const int result = sceGxmTextureSetUAddrMode(&texture, modes[i]);
        ADD(", address mode %X %X", (unsigned int)result, sceGxmTextureGetUAddrMode(&texture));
    }
    make(type, &texture, format->format);
    int result = sceGxmTextureSetGammaMode(&texture, SCE_GXM_TEXTURE_GAMMA_BGR);
    ADD(", gamma %X %X", (unsigned int)result, sceGxmTextureGetGammaMode(&texture));
    static const unsigned int offsets[] = { 2, 4, 8, 16 };
    ADD(", data");
    for (int i = 0; i < COUNT(offsets); i++) {
        make(type, &texture, format->format);
        result = sceGxmTextureSetData(&texture, data + offsets[i]);
        ADD(" %X %X", (unsigned int)result, (unsigned int)((unsigned char *)sceGxmTextureGetData(&texture) - data));
    }
    end_line();
}

static void run_set_format(const struct texture_type *type) {
    ADD("%s, SetFormat", type->name);
    for (int i = 0; i < COUNT(formats); i++) {
        SceGxmTexture texture;
        make(type, &texture, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR);
        const int result = sceGxmTextureSetFormat(&texture, formats[i].format);
        ADD(", %s: %X %X", formats[i].name, (unsigned int)result, (unsigned int)sceGxmTextureGetFormat(&texture));
    }
    end_line();
}

static void run_palette(SceGxmTextureFormat format, const char *name) {
    static const unsigned int offsets[] = { 0, 32, 64 };
    ADD("palette of %s", name);
    for (int i = 0; i < COUNT(offsets); i++) {
        SceGxmTexture texture;
        make(&types[0], &texture, format);
        const int result = sceGxmTextureSetPalette(&texture, data + offsets[i]);
        const unsigned char *palette = sceGxmTextureGetPalette(&texture);
        const unsigned int offset = palette == NULL ? 0xFFFFFFFFu : (unsigned int)(palette - data);
        ADD(", %X: %X %X", offsets[i], (unsigned int)result, offset);
    }
    SceGxmTexture texture;
    make(&types[0], &texture, format);
    ADD(", NULL: %X", (unsigned int)sceGxmTextureSetPalette(&texture, NULL));
    end_line();
}

static void run_validate(void) {
    SceGxmTexture texture;
    for (int i = 0; i < COUNT(types); i++) {
        make(&types[i], &texture, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR);
        PRINTF(sceGxmTextureValidate(&texture), "validate %s", types[i].name);
    }
    const struct texture_type *swizzled = &types[3];
    make(swizzled, &texture, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR);
    sceGxmTextureSetData(&texture, NULL);
    PRINT("validate without data", sceGxmTextureValidate(&texture));
    make(swizzled, &texture, SCE_GXM_TEXTURE_FORMAT_P8_ABGR);
    PRINT("validate P8 without a palette", sceGxmTextureValidate(&texture));
    sceGxmTextureSetPalette(&texture, data);
    PRINT("validate P8 with a palette", sceGxmTextureValidate(&texture));
    make(swizzled, &texture, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR);
    sceGxmTextureSetUAddrMode(&texture, SCE_GXM_TEXTURE_ADDR_CLAMP_FULL_BORDER);
    PRINT("validate with a border only in U", sceGxmTextureValidate(&texture));
    sceGxmTextureSetVAddrMode(&texture, SCE_GXM_TEXTURE_ADDR_REPEAT_IGNORE_BORDER);
    PRINT("validate with a border in U and V", sceGxmTextureValidate(&texture));
    PRINT("validate NULL", sceGxmTextureValidate(NULL));
}

static void display_callback(const void *callback_data) {
    (void)callback_data;
}

int main(void) {
    SceGxmInitializeParams init = { 0 };
    init.displayQueueMaxPendingCount = 2;
    init.displayQueueCallback = display_callback;
    init.displayQueueCallbackDataSize = 4;
    init.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
    PRINT("initialize libgxm", sceGxmInitialize(&init));
    const SceUID block =
        sceKernelAllocMemBlock("textures", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, NULL);
    PRINT("allocate the memory", test_created(block));
    void *base = NULL;
    PRINT("get its address", sceKernelGetMemBlockBase(block, &base));
    data = base;
    if (data == NULL)
        test_exit();

    for (int i = 0; i < COUNT(types); i++)
        for (int j = 0; j < COUNT(setters); j++)
            run_setter(&types[i], &setters[j]);
    for (int i = 0; i < COUNT(types); i++)
        for (int j = 0; j < COUNT(formats); j++)
            run_format(&types[i], &formats[j]);
    for (int i = 0; i < COUNT(types); i++)
        run_set_format(&types[i]);
    run_palette(SCE_GXM_TEXTURE_FORMAT_P8_ABGR, "P8");
    run_palette(SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, "U8U8U8U8");
    run_validate();
    test_exit();
    return 0;
}
