// Frames with lines of text, drawn like a game does it that keeps each line in a small surface of its own.
//
// The CPU writes the glyphs of the lines that change in a frame to a large texture, each glyph to a new place. For each
// of these lines a scene clears a small surface to a yellow without alpha and draws the glyphs over it, white with
// alpha. The last scene of a frame draws all lines over a blue background, each from its surface as a texture. Nothing
// waits for the GPU inside of a group of frames, and nothing writes to memory that the GPU still needs.
//
// The lines of the output have the first error and how many pixels of all frames are right: white where the glyphs of
// the line are at that time, and blue around them.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define GLYPH_SIZE 16
#define ATLAS_SIZE 512
#define GLYPHS_PER_ROW (ATLAS_SIZE / GLYPH_SIZE)
// Glyphs of a line, lines of a frame, and lines that change in each frame
#define GLYPHS 8
#define LINES 16
#define CHANGES 5
#define WIDTH (GLYPHS * GLYPH_SIZE)
#define HEIGHT (LINES * GLYPH_SIZE)
#define GROUPS 5
#define FRAMES 4
// The lines on the screen, and the ones that change while the GPU still draws the frames before
#define SURFACES (LINES + CHANGES * FRAMES)
#define SURFACE_BYTES (WIDTH * GLYPH_SIZE * 2)
#define BLUE 0xFFFF0000u
#define WHITE 0xFFFFFFFFu
#define YELLOW_WITHOUT_ALPHA 0x0000FFFFu
// What a pixel has when no scene draws it
#define NOT_DRAWN 0x12345678u

static SceGxmRenderTarget *line_target, *frame_target;
static SceGxmFragmentProgram *program;
static unsigned char *atlas;
static unsigned int *frames[FRAMES];
static SceGxmTexture atlas_texture, line_textures[SURFACES];
static SceGxmColorSurface line_surfaces[SURFACES], frame_surfaces[FRAMES];
static int first_error;

// The first glyph of the text of a line, and the surface that has the line
typedef struct line {
    int glyph, surface;
} line;

static void keep_error(int error) {
    if (first_error == 0 && error < 0)
        first_error = error;
}

// Whether glyph number glyph has a pixel at (x, y). Each glyph looks different.
static int has_pixel(unsigned int glyph, unsigned int x, unsigned int y) {
    unsigned int bits = (glyph + 1) * 0x9E3779B1u + (y * GLYPH_SIZE + x) * 0x85EBCA77u;
    bits ^= bits >> 15;
    bits *= 0xC2B2AE3Du;
    return bits >> 31;
}

static void write_glyph(int glyph) {
    const int column = glyph % GLYPHS_PER_ROW * GLYPH_SIZE, row = glyph / GLYPHS_PER_ROW * GLYPH_SIZE;
    for (int y = 0; y < GLYPH_SIZE; y++) {
        for (int x = 0; x < GLYPH_SIZE; x++)
            atlas[(row + y) * ATLAS_SIZE + column + x] = has_pixel(glyph, x, y) ? 0xFF : 0;
    }
}

static void begin(SceGxmRenderTarget *target, const SceGxmColorSurface *surface, int height) {
    static float matrix[16];
    const float scale[16] = { 2.0f / WIDTH, 0, 0, 0, 0, -2.0f / height, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1 };
    sceClibMemcpy(matrix, scale, sizeof(matrix));
    keep_error(sceGxmBeginScene(render_context, 0, target, NULL, NULL, NULL, surface, NULL));
    render_draw_into(render_context);
    sceGxmSetViewport(render_context, WIDTH / 2.0f, WIDTH / 2.0f, height / 2.0f, -(height / 2.0f), 0.0f, 1.0f);
    render_set_transform(matrix);
}

static void draw_line(const line *text) {
    for (int i = 0; i < GLYPHS; i++)
        write_glyph(text->glyph + i);
    begin(line_target, &line_surfaces[text->surface], GLYPH_SIZE);
    render_clear(YELLOW_WITHOUT_ALPHA);
    for (int i = 0; i < GLYPHS; i++) {
        const int glyph = text->glyph + i;
        const float size = 1.0f / GLYPHS_PER_ROW;
        const float u = glyph % GLYPHS_PER_ROW * size, v = glyph / GLYPHS_PER_ROW * size;
        render_textured_rect(program, &atlas_texture, i * GLYPH_SIZE, 0, (i + 1) * GLYPH_SIZE, GLYPH_SIZE, u, v,
                             u + size, v + size);
    }
    keep_error(sceGxmEndScene(render_context, NULL, NULL));
}

static void draw_frame(const line *lines, const SceGxmColorSurface *surface) {
    begin(frame_target, surface, HEIGHT);
    render_clear(BLUE);
    for (int i = 0; i < LINES; i++)
        render_textured_rect(program, &line_textures[lines[i].surface], 0, i * GLYPH_SIZE, WIDTH, (i + 1) * GLYPH_SIZE,
                             0, 0, 1, 1);
    keep_error(sceGxmEndScene(render_context, NULL, NULL));
}

static int count_right(const line *lines, const volatile unsigned int *pixels) {
    int right = 0;
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            const int glyph = lines[y / GLYPH_SIZE].glyph + x / GLYPH_SIZE;
            right += pixels[y * WIDTH + x] == (has_pixel(glyph, x % GLYPH_SIZE, y % GLYPH_SIZE) ? WHITE : BLUE);
        }
    }
    return right;
}

static void test_format(const char *name, unsigned char *memory, SceGxmColorFormat color, SceGxmTextureFormat texture) {
    for (int i = 0; i < ATLAS_SIZE * ATLAS_SIZE; i++)
        atlas[i] = 0;
    for (int i = 0; i < SURFACES; i++) {
        keep_error(sceGxmColorSurfaceInit(&line_surfaces[i], color, SCE_GXM_COLOR_SURFACE_LINEAR,
                                          SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH,
                                          GLYPH_SIZE, WIDTH, memory + i * SURFACE_BYTES));
        keep_error(
            sceGxmTextureInitLinear(&line_textures[i], memory + i * SURFACE_BYTES, texture, WIDTH, GLYPH_SIZE, 0));
    }
    line lines[LINES], shown[FRAMES][LINES];
    int glyph = 0, texts = 0, right = 0;
    for (int group = 0; group < GROUPS; group++) {
        // The GPU is done with the group before
        for (int i = 0; i < FRAMES * WIDTH * HEIGHT; i++)
            frames[0][i] = NOT_DRAWN;
        for (int frame = 0; frame < FRAMES; frame++) {
            const int changes = texts == 0 ? LINES : CHANGES;
            for (int i = 0; i < changes; i++, texts++, glyph += GLYPHS) {
                lines[texts % LINES] = (line){ glyph, texts % SURFACES };
                draw_line(&lines[texts % LINES]);
            }
            draw_frame(lines, &frame_surfaces[frame]);
            sceClibMemcpy(shown[frame], lines, sizeof(lines));
        }
        sceGxmFinish(render_context);
        for (int frame = 0; frame < FRAMES; frame++)
            right += count_right(shown[frame], frames[frame]);
    }
    char text[100];
    test_output(text, sceClibSnprintf(text, sizeof(text), "%s: 0x%08x, %d of %d\n", name, first_error, right,
                                      GROUPS * FRAMES * WIDTH * HEIGHT));
    first_error = 0;
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    const SceKernelMemBlockType type = SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE;
    int atlas_error = 0, lines_error = 0, frames_error = 0;
    atlas = render_surface_memory(type, ATLAS_SIZE * ATLAS_SIZE, &atlas_error);
    unsigned char *lines = render_surface_memory(type, SURFACES * SURFACE_BYTES, &lines_error);
    unsigned int *pixels = render_surface_memory(type, FRAMES * WIDTH * HEIGHT * 4, &frames_error);
    PRINT("allocate the glyphs", atlas_error);
    PRINT("allocate the lines", lines_error);
    PRINT("allocate the frames", frames_error);
    PRINT("create the target of the lines", render_create_target(WIDTH, GLYPH_SIZE, &line_target));
    PRINT("create the target of the frames", render_create_target(WIDTH, HEIGHT, &frame_target));
    static const SceGxmBlendInfo blend = {
        .colorMask = SCE_GXM_COLOR_MASK_ALL,
        .colorFunc = SCE_GXM_BLEND_FUNC_ADD,
        .alphaFunc = SCE_GXM_BLEND_FUNC_ADD,
        .colorSrc = SCE_GXM_BLEND_FACTOR_SRC_ALPHA,
        .colorDst = SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        .alphaSrc = SCE_GXM_BLEND_FACTOR_ONE,
        .alphaDst = SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
    };
    int program_error = 0;
    program = render_texture_program_output(&blend, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &program_error);
    PRINT("create the program", program_error);
    if (atlas == NULL || lines == NULL || pixels == NULL || line_target == NULL || frame_target == NULL
        || program == NULL)
        test_exit();
    keep_error(
        sceGxmTextureInitLinear(&atlas_texture, atlas, SCE_GXM_TEXTURE_FORMAT_U8_RRRR, ATLAS_SIZE, ATLAS_SIZE, 0));
    for (int i = 0; i < FRAMES; i++) {
        frames[i] = pixels + i * WIDTH * HEIGHT;
        keep_error(sceGxmColorSurfaceInit(&frame_surfaces[i], SCE_GXM_COLOR_FORMAT_A8B8G8R8,
                                          SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                          SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH, HEIGHT, WIDTH, frames[i]));
    }

    test_format("U1U5U5U5", lines, SCE_GXM_COLOR_FORMAT_U1U5U5U5_ARGB, SCE_GXM_TEXTURE_FORMAT_U1U5U5U5_ARGB);
    test_format("U4U4U4U4", lines, SCE_GXM_COLOR_FORMAT_U4U4U4U4_ARGB, SCE_GXM_TEXTURE_FORMAT_U4U4U4U4_ARGB);
    test_exit();
    return 0;
}
