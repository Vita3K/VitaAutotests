// What a shader gets from the lowest values of the signed formats, -128 and -32768. Reads that are normalized give -1
// for them, like for -127 and -32767. When the results aren't normalized a shader gets -128 as it is.
//
// Each texture has the lowest value and another one. A line has what two programs read from both: 32 bit floats that
// are rounded to hundredths, and the bits of the components. In the bits of a normalized texture the lowest value
// becomes the next one, 0x81 or 0x8001. The values of a SBC4 block are never below -127.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>
#include <string.h>

#include "render.h"
#include "shader_code.h"
#include "test.h"

#define TEXELS 8
#define SIZE 32

// vitasdk has a stub for it but no prototype
int sceGxmTextureSetNormalizeMode(SceGxmTexture *texture, SceGxmTextureNormalizeMode mode);

static const struct format {
    const char *name;
    SceGxmTextureFormat format;
    int bytes;
    // Texels 0 and 1, or a block whose texels are by turns its first and its second color
    unsigned int texels[2];
} formats[] = {
    { "S8", SCE_GXM_TEXTURE_FORMAT_S8_R, 1, { 0x80, 0x81 } },
    { "S8S8", SCE_GXM_TEXTURE_FORMAT_S8S8_GR, 2, { 0x8180, 0x8081 } },
    { "S8S8S8S8", SCE_GXM_TEXTURE_FORMAT_S8S8S8S8_ABGR, 4, { 0x80818180, 0x81808081 } },
    { "S16", SCE_GXM_TEXTURE_FORMAT_S16_R, 2, { 0x8000, 0x8080 } },
    { "S16S16", SCE_GXM_TEXTURE_FORMAT_S16S16_GR, 4, { 0x80808000, 0x80008080 } },
    { "SBC4", SCE_GXM_TEXTURE_FORMAT_SBC4_R, 8, { 0x82088180, 0x20820820 } },
};

static char line[160];
static int length;

#define ADD(...) length += sceClibSnprintf(line + length, sizeof(line) - length, __VA_ARGS__)

static void add_number(float value) {
    const int hundredths = (int)(value * 100 + (value < 0 ? -0.5f : 0.5f));
    const int size = hundredths < 0 ? -hundredths : hundredths;
    ADD(" %s%d", hundredths < 0 ? "-" : "", size / 100);
    if (size % 100 != 0)
        ADD(".%02d", size % 100);
}

static void check(const char *step, int result) {
    if (result >= 0)
        return;
    PRINT(step, result);
    test_exit();
}

static void make_texture(SceGxmTexture *texture, const struct format *format, SceGxmTextureNormalizeMode mode) {
    unsigned char *const data = render_texture_memory(TEXELS * format->bytes);
    check("allocate memory for a texture", data == NULL ? -1 : 0);
    const int has_blocks = format->bytes == 8;
    for (int i = 0; i < TEXELS; i++)
        memcpy(data + i * format->bytes, &format->texels[has_blocks ? 0 : i % 2], format->bytes);
    check("make a texture", has_blocks ? sceGxmTextureInitSwizzled(texture, data, format->format, TEXELS, 4, 0)
                                       : sceGxmTextureInitLinear(texture, data, format->format, TEXELS, 1, 0));
    check("set the mode", sceGxmTextureSetNormalizeMode(texture, mode));
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned int *const pixels =
        render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SIZE * SIZE * 8, &error);
    check("allocate the surface", error);
    SceGxmRenderTarget *target;
    check("create the render target", render_create_target(SIZE, SIZE, &target));
    SceGxmColorSurface surface;
    check("initialize the surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, SIZE, SIZE, SIZE,
                                 (void *)pixels));
    static shader_code code[2];
    SceGxmFragmentProgram *programs[2];
    for (int read = 0; read < 2; read++) {
        programs[read] = shader_texture(&code[read], read == 0 ? SHADER_READ_FLOAT : SHADER_READ_BITS, &error);
        check("make a fragment program", error);
    }

    for (unsigned int i = 0; i < sizeof(formats) / sizeof(formats[0]); i++) {
        for (int normalized = 1; normalized >= 0; normalized--) {
            SceGxmTexture texture;
            make_texture(&texture, &formats[i],
                         normalized ? SCE_GXM_TEXTURE_NORMALIZE_ENABLED : SCE_GXM_TEXTURE_NORMALIZE_DISABLED);
            ADD("%s, %s:", formats[i].name, normalized ? "normalized" : "integers");
            for (int read = 0; read < 2; read++) {
                for (int j = 0; j < TEXELS * 2; j++)
                    pixels[j] = 0;
                check("begin the scene", render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE));
                render_textured_rect(programs[read], &texture, 0, 0, TEXELS, 1, 0, 0, 1, 1);
                check("end the scene", render_end_surface());
                for (int x = 0; x < 2; x++) {
                    // The first register of what the program read
                    const unsigned int bits = pixels[x * 2];
                    float value;
                    memcpy(&value, &bits, sizeof(value));
                    if (read == 0)
                        add_number(value);
                    else
                        ADD("%s 0x%08X", x == 0 ? ", bits" : "", bits);
                }
            }
            ADD("\n");
            test_output(line, length);
            length = 0;
        }
    }
    test_exit();
    return 0;
}
