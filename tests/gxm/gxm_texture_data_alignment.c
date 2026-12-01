// The data alignment that sceGxmTextureSetData wants for each texture format, and what
// sceGxmColorSurfaceSetData does with a surface that is disabled. A texture here is four words set
// by hand, with the format extension bit (the top bit of word 0) and the base format (bits 24 to 28
// of word 1) of the case and the rest 0, so no format has to be one that a texture can use. The
// word that holds the data starts as 3. The cases:
// - for each of the 32 base formats with the extension bit clear and set, sceGxmTextureSetData with
//   the data 4, 8, 12 and 16 bytes into a buffer aligned to 64 bytes, with the data NULL and with
//   the buffer's base, printed as a mask with a bit for each of the six that worked. A bit 0x40 is
//   set when a call that failed changed the word of the data or a call that worked didn't store the
//   data with the low 2 bits of the word kept.
// - base format 0 and 6 with the extension bit clear and set and bits 28 to 30 of word 3 set, the
//   texture swizzle, to see whether they change the alignment
// - a data pointer 1 byte in for a base format 0 and a base format 22 texture
// - sceGxmTextureSetData with a NULL texture
// - sceGxmColorSurfaceInitDisabled and then sceGxmColorSurfaceSetData with the buffer's base, 2
//   bytes in and a NULL surface, with whether the surface changed
//
// On a PS Vita TV on firmware 3.65 the data alignment depends on the base format and the extension
// bit and not on the swizzle. With the bit clear it is 4 bytes for the base formats 0 to 21 and 23 to
// 26, 8 bytes for 27 to 31, and base format 22 takes only NULL data. With the bit set it is 8 bytes
// for the base formats 0 to 5, 8 and 9, 16 bytes for 6, 7, 10 and 11, 4 bytes for 16 to 18, 20, 21
// and 24 to 26, and the others take only NULL data. So the mask is 0x3F for 4 bytes, 0x3A for 8,
// 0x38 for 16 and 0x10 for NULL only, and a call that fails changes nothing. Data 1 byte in gives
// 0x805B0005 (INVALID_ALIGNMENT) for every format, also for the one that takes only NULL data. A
// NULL texture gives 0x805B0004 (INVALID_POINTER). sceGxmColorSurfaceSetData gives 0x805B0009
// (UNSUPPORTED) for a disabled surface, also with data 2 bytes in, and 0x805B0004 for a NULL
// surface, and doesn't change the surface.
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

// Calls sceGxmTextureSetData on a fresh texture, and returns the result. A word of the data that
// isn't what it should be sets *wrong.
static int set_data(unsigned int format0, unsigned int base_format, unsigned int swizzle,
                    const void *data, int *wrong) {
    unsigned int words[4] = { format0 << 31, base_format << 24, 3, swizzle << 28 };
    const int result = sceGxmTextureSetData((SceGxmTexture *)words, data);
    const unsigned int stored = result == 0 ? (((unsigned int)data & ~3u) | 3u) : 3u;
    if (words[2] != stored)
        *wrong = 1;
    return result;
}

static unsigned int mask(unsigned int format0, unsigned int base_format, unsigned int swizzle) {
    const void *const data[6] = { buffer + 4, buffer + 8, buffer + 12, buffer + 16, NULL, buffer };
    int wrong = 0;
    unsigned int result = 0;
    for (int i = 0; i < 6; i++) {
        if (set_data(format0, base_format, swizzle, data[i], &wrong) == 0)
            result |= 1u << i;
    }
    return result | (wrong ? 0x40u : 0);
}

int main(void) {
    PRINT("initialize libgxm", initialize());

    for (unsigned int format0 = 0; format0 < 2; format0++) {
        for (unsigned int base = 0; base < 32; base++)
            PRINTF(mask(format0, base, 0), "extension bit %u, base format %u: data mask", format0,
                   base);
    }

    PRINT("extension bit 0, base format 0, swizzle: data mask", mask(0, 0, 7));
    PRINT("extension bit 1, base format 0, swizzle: data mask", mask(1, 0, 7));
    PRINT("extension bit 1, base format 6, swizzle: data mask", mask(1, 6, 7));
    PRINT("extension bit 0, base format 22, swizzle: data mask", mask(0, 22, 7));

    int wrong = 0;
    PRINT("base format 0, data 1 byte in", set_data(0, 0, 0, buffer + 1, &wrong));
    PRINT("base format 22, data 1 byte in", set_data(0, 22, 0, buffer + 1, &wrong));
    PRINT("those calls changed nothing", !wrong);
    PRINT("a NULL texture", sceGxmTextureSetData(NULL, buffer));

    SceGxmColorSurface surface;
    PRINT("initialize a disabled surface", sceGxmColorSurfaceInitDisabled(&surface));
    SceGxmColorSurface before = surface;
    PRINT("a disabled surface: data at the base", sceGxmColorSurfaceSetData(&surface, buffer));
    PRINT("a disabled surface: data 2 bytes in", sceGxmColorSurfaceSetData(&surface, buffer + 2));
    PRINT("a disabled surface: it didn't change", sceClibMemcmp(&surface, &before, sizeof(surface)) == 0);
    PRINT("a NULL surface", sceGxmColorSurfaceSetData(NULL, buffer));

    PRINT("terminate libgxm", sceGxmTerminate());
    test_exit();
    return 0;
}
