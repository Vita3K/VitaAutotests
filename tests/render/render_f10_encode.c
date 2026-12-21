// Checks how every half value is stored to a U2F10F10F10_ABGR color surface. A linear
// F16F16F16F16_ABGR texture of 256 by 256 texels holds at texel i (row i / 256, column i % 256) the
// half i in R, i with the sign flipped in G, (i * 0x9E37 + 0x1234) & 0xFFFF in B and i in A, so each
// channel takes all 65536 halves. A textured rectangle over the whole surface with point filtering
// and a HALF4 output copies texel i to pixel i of:
// - a linear F16F16F16F16_ABGR surface, to see which halves the texture and the output already change
// - a linear U2F10F10F10_ABGR surface, the format under test
// Each surface is at the base of its own USER_RW_UNCACHE block filled with 0x5A before the scene, the
// render target is 256 by 256 and the output register 64 bits.
// The test prints how many halves the F16 copy changes and the first ones that change. For the F10
// surface it prints, for each block of 1024 halves (one sign and exponent), the 10 bit R values of
// mantissas 0, 32 and 1023 and a hash of the block's 1024 values. Then the R values of the NaN
// halves 0x7C01 and 0x7C40, and how many positive NaN halves differ from their top 5 mantissa bits
// with bit 0 set. Then how many G and B values
// differ from the R value of the same half, and the halves where the 2 bit A changes while the half
// counts up from 0x0000 to 0x7FFF and from 0x8000 to 0xFFFF. Then two more F10 surfaces get two
// textured rectangles added (one times the source plus one times the destination) after a rectangle
// with zero times the source and the destination clears them: the texture as before, and the texture
// moved left by 16 texels with U wrapping, so pixel i gets half i plus the half 16 columns to its right
// in the same row. That pair has the same exponent and low mantissa bits that differ, so the sum
// tells whether the second add sees the first value whole or cut to 10 bits. Both adds in one scene,
// and the second add in a scene of its own. For these the test prints, for each block of 1024
// halves, the R value of mantissa 1023 and a hash of the block.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 256
#define PIXELS (SIZE * SIZE)
#define TEXTURE_BYTES (PIXELS * 8)
#define F16_BYTES (PIXELS * 8)
#define F10_BYTES (PIXELS * 4)
#define FILL_WORD 0x5A5A5A5Au
// The most changed halves of the F16 copy printed
#define MAX_REPORTED 4

#define F(name) SCE_GXM_BLEND_FACTOR_##name
#define FN(name) SCE_GXM_BLEND_FUNC_##name

static volatile unsigned int *texture_mem, *f16_mem, *f10_mem;
static SceGxmRenderTarget *target;

static unsigned int half_r(unsigned int i) {
    return i;
}

static unsigned int half_g(unsigned int i) {
    return i ^ 0x8000;
}

static unsigned int half_b(unsigned int i) {
    return (i * 0x9E37u + 0x1234u) & 0xFFFF;
}

static unsigned int half_a(unsigned int i) {
    return i;
}

static void fill(volatile unsigned int *mem, unsigned int bytes) {
    for (unsigned int w = 0; w < bytes / 4; w++)
        mem[w] = FILL_WORD;
}

// Draws the texture over the surface with each program of the list, in one scene. The rectangles from
// shift_from on sample the texture 16 texels to the right.
static int draw_list(SceGxmColorFormat format, volatile unsigned int *mem, SceGxmFragmentProgram *const *programs,
                     int count, int shift_from, const SceGxmTexture *texture, const char *name) {
    SceGxmColorSurface surface;
    const int init = sceGxmColorSurfaceInit(&surface, format, SCE_GXM_COLOR_SURFACE_LINEAR,
                                            SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT,
                                            SIZE, SIZE, SIZE, (void *)mem);
    PRINTF(init, "%s: init", name);
    if (init < 0)
        return init;
    const int begin = render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE);
    if (begin >= 0)
        for (int i = 0; i < count; i++) {
            const float u = i >= shift_from ? 16.0f / SIZE : 0.0f;
            render_textured_rect(programs[i], texture, 0, 0, SIZE, SIZE, u, 0, 1 + u, 1);
        }
    const int result = render_end_surface();
    PRINTF(begin < 0 ? begin : result, "%s: render", name);
    return begin < 0 ? begin : result;
}

static int draw(SceGxmColorFormat format, volatile unsigned int *mem, SceGxmFragmentProgram *program,
                const SceGxmTexture *texture, const char *name) {
    return draw_list(format, mem, &program, 1, 1, texture, name);
}

static void report_f16(void) {
    int changed = 0;
    for (unsigned int i = 0; i < PIXELS; i++) {
        const unsigned int lo = f16_mem[2 * i], hi = f16_mem[2 * i + 1];
        const unsigned int want_lo = half_r(i) | (half_g(i) << 16), want_hi = half_b(i) | (half_a(i) << 16);
        if (lo == want_lo && hi == want_hi)
            continue;
        if (changed < MAX_REPORTED) {
            PRINTF(lo, "F16 copy: texel %04X low word, was %08X", i, want_lo);
            PRINTF(hi, "F16 copy: texel %04X high word, was %08X", i, want_hi);
        }
        changed++;
    }
    PRINTF(changed, "F16 copy: texels changed, of %d", PIXELS);
}

static unsigned int f10_r(unsigned int i) {
    return f10_mem[i] & 0x3FF;
}

static void report_f10(void) {
    for (unsigned int block = 0; block < PIXELS / 1024; block++) {
        const unsigned int first = block * 1024;
        PRINTF(f10_r(first), "F10 R of half %04X", first);
        PRINTF(f10_r(first + 32), "F10 R of half %04X", first + 32);
        PRINTF(f10_r(first + 1023), "F10 R of half %04X", first + 1023);
        unsigned int hash = 2166136261u;
        for (unsigned int m = 0; m < 1024; m++)
            hash = (hash ^ f10_r(first + m)) * 16777619u;
        PRINTF(hash, "F10 R hash of halves %04X to %04X", first, first + 1023);
    }
    // Positive NaN halves, against their top 5 mantissa bits with the lowest bit set
    int nan_differs = 0;
    for (unsigned int h = 0x7C01; h <= 0x7FFF; h++)
        nan_differs += f10_r(h) != (0x3E0 | ((h & 0x3FF) >> 5) | 1);
    PRINTF(f10_r(0x7C01), "F10 R of half 7C01");
    PRINTF(f10_r(0x7C40), "F10 R of half 7C40");
    PRINTF(nan_differs, "F10 positive NaN halves not stored as their top mantissa bits with bit 0 set, of 1023");
    // R takes every half once, so R at pixel h is the stored value of half h
    int g_differs = 0, b_differs = 0;
    for (unsigned int i = 0; i < PIXELS; i++) {
        const unsigned int word = f10_mem[i];
        g_differs += ((word >> 10) & 0x3FF) != f10_r(half_g(i));
        b_differs += ((word >> 20) & 0x3FF) != f10_r(half_b(i));
    }
    PRINTF(g_differs, "F10 G values that differ from R of the same half, of %d", PIXELS);
    PRINTF(b_differs, "F10 B values that differ from R of the same half, of %d", PIXELS);
    // A at pixel i is from half i
    for (unsigned int start = 0; start < PIXELS; start += 0x8000) {
        PRINTF(f10_mem[start] >> 30, "F10 A of half %04X", start);
        for (unsigned int i = start + 1; i < start + 0x8000; i++)
            if ((f10_mem[i] >> 30) != (f10_mem[i - 1] >> 30))
                PRINTF(f10_mem[i] >> 30, "F10 A changes at half %04X", i);
    }
}

static void report_added(const char *name) {
    for (unsigned int block = 0; block < PIXELS / 1024; block++) {
        const unsigned int first = block * 1024;
        PRINTF(f10_r(first + 1023), "%s: R of half %04X", name, first + 1023);
        unsigned int hash = 2166136261u;
        for (unsigned int m = 0; m < 1024; m++)
            hash = (hash ^ f10_r(first + m)) * 16777619u;
        PRINTF(hash, "%s: R hash of halves %04X to %04X", name, first, first + 1023);
    }
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    const int target_result = render_create_target(SIZE, SIZE, &target);
    PRINT("make the render target", target_result);
    if (target_result < 0)
        test_exit();

    int error = 0;
    texture_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, TEXTURE_BYTES, &error);
    PRINT("make the texture memory", error);
    f16_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, F16_BYTES, &error);
    PRINT("make the F16 surface memory", error);
    f10_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, F10_BYTES, &error);
    PRINT("make the F10 surface memory", error);
    if (texture_mem == NULL || f16_mem == NULL || f10_mem == NULL)
        test_exit();

    for (unsigned int i = 0; i < PIXELS; i++) {
        texture_mem[2 * i] = half_r(i) | (half_g(i) << 16);
        texture_mem[2 * i + 1] = half_b(i) | (half_a(i) << 16);
    }
    SceGxmTexture texture;
    const int texture_init = sceGxmTextureInitLinear(&texture, (void *)texture_mem,
                                                     SCE_GXM_TEXTURE_FORMAT_F16F16F16F16_ABGR, SIZE, SIZE, 0);
    PRINT("init the texture", texture_init);
    if (texture_init < 0)
        test_exit();
    sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    PRINT("set the texture U wrap", sceGxmTextureSetUAddrMode(&texture, SCE_GXM_TEXTURE_ADDR_REPEAT));

    SceGxmFragmentProgram *program = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, &error);
    PRINT("make the texture program", error);
    if (program == NULL)
        test_exit();

    fill(f16_mem, F16_BYTES);
    if (draw(SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR, f16_mem, program, &texture, "F16 copy") >= 0)
        report_f16();
    fill(f10_mem, F10_BYTES);
    if (draw(SCE_GXM_COLOR_FORMAT_U2F10F10F10_ABGR, f10_mem, program, &texture, "F10") >= 0)
        report_f10();

    static const SceGxmBlendInfo zero = { SCE_GXM_COLOR_MASK_ALL, FN(ADD), FN(ADD), F(ZERO),
                                          F(ZERO), F(ZERO), F(ZERO) };
    static const SceGxmBlendInfo add = { SCE_GXM_COLOR_MASK_ALL, FN(ADD), FN(ADD), F(ONE), F(ONE), F(ONE), F(ONE) };
    SceGxmFragmentProgram *zero_program =
        render_texture_program_output(&zero, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, &error);
    PRINT("make the clearing program", error);
    SceGxmFragmentProgram *add_program =
        render_texture_program_output(&add, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, &error);
    PRINT("make the adding program", error);
    if (zero_program == NULL || add_program == NULL)
        test_exit();
    const SceGxmColorFormat f10 = SCE_GXM_COLOR_FORMAT_U2F10F10F10_ABGR;
    SceGxmFragmentProgram *const one_scene[3] = { zero_program, add_program, add_program };
    fill(f10_mem, F10_BYTES);
    if (draw_list(f10, f10_mem, one_scene, 3, 2, &texture, "F10 added twice in one scene") >= 0)
        report_added("F10 added twice in one scene");
    fill(f10_mem, F10_BYTES);
    if (draw_list(f10, f10_mem, one_scene, 2, 2, &texture, "F10 added once") >= 0 &&
        draw_list(f10, f10_mem, one_scene + 1, 1, 0, &texture, "F10 added moved in a second scene") >= 0)
        report_added("F10 added in two scenes");

    test_exit();
    return 0;
}
