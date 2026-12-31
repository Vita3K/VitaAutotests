// What scenes read from textures after the CPU changed their memory, a level of them or their palette, and from the
// same memory as textures of other formats, sizes and layouts. The GPU is done with each scene before the CPU writes
// again.
//
// Each line has the colors of pixels that were drawn in one scene, as 0xAABBGGRR. Each of them has one texel, with
// point filters. The steps of a case change one thing after the other. The cube has a pixel for each of its faces.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>
#include <string.h>

#include "render.h"
#include "test.h"

#define WIDTH 32
#define HEIGHT 8
// What a pixel has when a scene doesn't draw it. No texel has this color.
#define NOT_DRAWN 0x12345678

typedef struct cube_vertex {
    float x, y, z;
    float direction[4];
} cube_vertex;

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;
static SceGxmColorSurface surface;
static volatile unsigned int *pixels;
static int drawn, first_error;

static void keep_error(int error) {
    if (first_error == 0 && error < 0)
        first_error = error;
}

static void begin(void) {
    drawn = 0;
    for (int i = 0; i < WIDTH; i++)
        pixels[i] = NOT_DRAWN;
    keep_error(render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT));
}

// Draws the next pixel with the texel at (column, row) of a level with width by height texels
static void sample_level(const SceGxmTexture *texture, int column, int row, int width, int height) {
    const float u = (float)column / width, v = (float)row / height;
    render_textured_rect(program, texture, drawn, 0, drawn + 1, 1, u, v, u + 1.0f / width, v + 1.0f / height);
    drawn++;
}

static void sample(const SceGxmTexture *texture, int column, int row) {
    sample_level(texture, column, row, sceGxmTextureGetWidth(texture), sceGxmTextureGetHeight(texture));
}

static void end(const char *name) {
    keep_error(render_end_surface());
    char line[400];
    int length = sceClibSnprintf(line, sizeof(line), "%s: 0x%08x,", name, first_error);
    for (int i = 0; i < drawn; i++)
        length += sceClibSnprintf(line + length, sizeof(line) - length, " %08x", pixels[i]);
    length += sceClibSnprintf(line + length, sizeof(line) - length, "\n");
    test_output(line, length);
    first_error = 0;
}

static void init_linear(SceGxmTexture *texture, const void *data, SceGxmTextureFormat format, int width, int height) {
    keep_error(sceGxmTextureInitLinear(texture, data, format, width, height, 0));
    keep_error(sceGxmTextureSetMinFilter(texture, SCE_GXM_TEXTURE_FILTER_POINT));
    keep_error(sceGxmTextureSetMagFilter(texture, SCE_GXM_TEXTURE_FILTER_POINT));
}

static unsigned int get_color(unsigned int i, unsigned int seed) {
    return 0xFF000000 | (i * 0x010307 + seed * 0x112233);
}

static void draw_corners(const SceGxmTexture *texture, const char *name) {
    begin();
    sample(texture, 0, 0);
    sample(texture, 127, 0);
    sample(texture, 64, 64);
    sample(texture, 0, 127);
    sample(texture, 127, 127);
    end(name);
}

static void change_texels(void) {
    unsigned int *data = render_texture_memory(128 * 128 * 4);
    for (unsigned int i = 0; i < 128 * 128; i++)
        data[i] = get_color(i, 1);
    SceGxmTexture texture;
    init_linear(&texture, data, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 128, 128);
    draw_corners(&texture, "texels, new");
    draw_corners(&texture, "texels, the same again");
    data[64 * 128 + 64] = 0xFF0000AA;
    draw_corners(&texture, "texels, middle changed");
    data[128 * 128 - 1] = 0xFF0000BB;
    draw_corners(&texture, "texels, last changed");
    data[0] = 0xFF0000CC;
    draw_corners(&texture, "texels, first changed");
    for (unsigned int i = 0; i < 128 * 128; i++)
        data[i] = get_color(i, 2);
    draw_corners(&texture, "texels, all changed");
}

static void draw_large(const SceGxmTexture *textures, const char *name) {
    begin();
    for (int i = 0; i < 2; i++) {
        sample(&textures[i], 0, 0);
        sample(&textures[i], 100, 100);
        sample(&textures[i], 255, 255);
    }
    end(name);
}

// Textures of many pages that start and end in the middle of one, the second one with a palette
static void change_large(void) {
    // The memory of a texture starts at a multiple of 256 bytes
    unsigned int *data = render_texture_memory(256 * 256 * 4 + 4096 + 256);
    data = (unsigned int *)((((unsigned int)data + 4095) & ~4095) + 256);
    unsigned char *indices = render_texture_memory(256 * 256 + 4096 + 256);
    indices = (unsigned char *)((((unsigned int)indices + 4095) & ~4095) + 256);
    unsigned int *palette = render_texture_memory(256 * sizeof(*palette));
    for (unsigned int i = 0; i < 256 * 256; i++) {
        data[i] = get_color(i, 12);
        indices[i] = i / 256 + i % 256;
    }
    for (int i = 0; i < 256; i++)
        palette[i] = get_color(i, 13);
    SceGxmTexture textures[2];
    init_linear(&textures[0], data, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 256, 256);
    init_linear(&textures[1], indices, SCE_GXM_TEXTURE_FORMAT_P8_ABGR, 256, 256);
    keep_error(sceGxmTextureSetPalette(&textures[1], palette));
    draw_large(textures, "large, new");
    data[0] = 0xFF0000AA;
    indices[0] = 1;
    draw_large(textures, "large, first changed");
    data[256 * 256 - 1] = 0xFF0000BB;
    indices[256 * 256 - 1] = 2;
    draw_large(textures, "large, last changed");
    data[100 * 256 + 100] = 0xFF0000CC;
    indices[100 * 256 + 100] = 3;
    draw_large(textures, "large, middle changed");
    palette[2] = 0xFF00DD00;
    draw_large(textures, "large, palette changed");
}

static void draw_palettes(const SceGxmTexture *textures, const char *name) {
    begin();
    for (int i = 0; i < 2; i++) {
        sample(&textures[i], 0, 0);
        sample(&textures[i], 1, 0);
        sample(&textures[i], 15, 15);
    }
    end(name);
}

// Two textures with the same texels and two palettes next to each other
static void change_palettes(SceGxmTextureFormat format, int colors, const char *const names[5]) {
    unsigned char *data = render_texture_memory(16 * 16);
    unsigned int *palettes = render_texture_memory(2 * colors * sizeof(*palettes));
    for (int i = 0; i < 16 * 16; i++)
        data[i] = i;
    // The first two texels have the first two colors, and the last one has the last color
    if (colors == 16) {
        data[0] = 0x10;
        data[16 * 16 / 2 - 1] = 0xF0;
    }
    for (int i = 0; i < 2 * colors; i++)
        palettes[i] = get_color(i, 3);
    SceGxmTexture textures[2];
    for (int i = 0; i < 2; i++) {
        init_linear(&textures[i], data, format, 16, 16);
        keep_error(sceGxmTextureSetPalette(&textures[i], palettes + i * colors));
    }
    draw_palettes(textures, names[0]);
    palettes[1] = 0xFF00AA00;
    draw_palettes(textures, names[1]);
    palettes[2 * colors - 1] = 0xFF00BB00;
    draw_palettes(textures, names[2]);
    data[0] ^= 1;
    draw_palettes(textures, names[3]);
    keep_error(sceGxmTextureSetPalette(&textures[0], palettes + colors));
    draw_palettes(textures, names[4]);
}

static void draw_kinds(const SceGxmTexture *textures, int count, const char *name) {
    begin();
    for (int i = 0; i < count; i++) {
        sample(&textures[i], 0, 0);
        sample(&textures[i], 5, 3);
    }
    end(name);
}

// The same memory as textures of other formats, component orders, sizes and layouts in one scene
static void change_shared_memory(void) {
    unsigned int *data = render_texture_memory(64 * 64 * 4);
    for (unsigned int i = 0; i < 64 * 64; i++)
        data[i] = get_color(i * 5, 4);
    static const struct {
        SceGxmTextureFormat format;
        int width;
    } kinds[] = {
        { SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 64 }, { SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ARGB, 64 },
        { SCE_GXM_TEXTURE_FORMAT_X8U8U8U8_1BGR, 64 }, { SCE_GXM_TEXTURE_FORMAT_U5U6U5_RGB, 128 },
        { SCE_GXM_TEXTURE_FORMAT_U5U6U5_BGR, 128 },   { SCE_GXM_TEXTURE_FORMAT_U8_1RRR, 256 },
        { SCE_GXM_TEXTURE_FORMAT_U8_R000, 256 },      { SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 32 },
    };
    SceGxmTexture textures[10];
    for (int i = 0; i < 8; i++)
        init_linear(&textures[i], data, kinds[i].format, kinds[i].width, 64);
    keep_error(sceGxmTextureInitSwizzled(&textures[8], data, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 64, 64, 0));
    keep_error(sceGxmTextureInitTiled(&textures[9], data, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 64, 64, 0));
    draw_kinds(textures, 10, "shared memory, new");
    data[0] = 0xFF123456;
    draw_kinds(textures, 10, "shared memory, first changed");
    for (unsigned int i = 0; i < 64 * 64; i++)
        data[i] = get_color(i * 9, 5);
    draw_kinds(textures, 10, "shared memory, all changed");
}

// Textures of 8 by 8 texels that are in the same page
static void change_neighbors(void) {
    unsigned int *data = render_texture_memory(3 * 8 * 8 * 4);
    SceGxmTexture textures[3];
    for (unsigned int i = 0; i < 3 * 8 * 8; i++)
        data[i] = get_color(i, 6);
    for (int i = 0; i < 3; i++)
        init_linear(&textures[i], data + i * 8 * 8, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 8, 8);
    draw_kinds(textures, 3, "neighbors, new");
    data[8 * 8] = 0xFFAA0000;
    draw_kinds(textures, 3, "neighbors, second changed");
    data[0] = 0xFFBB0000;
    data[2 * 8 * 8] = 0xFFCC0000;
    draw_kinds(textures, 3, "neighbors, first and third changed");
}

// The texels of each level all have the same color
static void set_level(unsigned int *data, int level, unsigned int color) {
    int offset = 0;
    for (int i = 0; i < level; i++)
        offset += (32 >> i) * (32 >> i);
    for (int i = 0; i < (32 >> level) * (32 >> level); i++)
        data[offset + i] = color;
}

static void draw_levels(const SceGxmTexture *texture, const char *name) {
    begin();
    for (int level = 0; level < 6; level++)
        sample_level(texture, 0, 0, 32 >> level, 32 >> level);
    end(name);
}

static void change_levels(void) {
    unsigned int *data = render_texture_memory(2 * 32 * 32 * 4);
    for (int i = 0; i < 6; i++)
        set_level(data, i, get_color(i, 7));
    SceGxmTexture texture;
    keep_error(sceGxmTextureInitSwizzled(&texture, data, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 32, 32, 6));
    keep_error(sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT));
    keep_error(sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT));
    keep_error(sceGxmTextureSetMipFilter(&texture, SCE_GXM_TEXTURE_MIP_FILTER_ENABLED));
    draw_levels(&texture, "levels, new");
    set_level(data, 2, 0xFF00AAAA);
    draw_levels(&texture, "levels, third changed");
    set_level(data, 5, 0xFF00BBBB);
    draw_levels(&texture, "levels, last changed");
    keep_error(sceGxmTextureSetMipmapCount(&texture, 2));
    draw_levels(&texture, "levels, only two left");
}

// The planes of the two levels of a YUV420 texture, which are as far apart as in a texture whose sides are the next
// powers of two. A plane has rows of stride bytes, and starts offset bytes into the texture.
static const struct plane {
    int offset, stride, rows;
} yuv_planes[2][2][3] = {
    { { { 0, 32, 20 }, { 1024, 32, 10 } }, { { 1536, 16, 10 }, { 1792, 16, 5 } } },
    { { { 0, 32, 20 }, { 1024, 16, 10 }, { 1280, 16, 10 } }, { { 1536, 16, 10 }, { 1792, 8, 5 }, { 1856, 8, 5 } } },
};

// Draws the corners of the second level, and prints which of them were drawn and which have another color than before,
// with one bit each: top left, top right, bottom left, bottom right. The colors of YUV textures are tested elsewhere.
static void compare_yuv_corners(const SceGxmTexture *texture, unsigned int *before, const char *format,
                                const char *step) {
    begin();
    // Without a scene there is nothing to draw to
    for (int i = 0; i < 4 && first_error == 0; i++)
        sample_level(texture, i % 2 * 15, i / 2 * 9, 16, 10);
    keep_error(render_end_surface());
    int visible = 0, different = 0;
    for (int i = 0; i < 4; i++) {
        visible |= (pixels[i] != NOT_DRAWN) << i;
        different |= (pixels[i] != before[i]) << i;
        before[i] = pixels[i];
    }
    PRINTF(first_error, "%s, %s: draw", format, step);
    PRINTF(visible, "%s, %s: corners that were drawn", format, step);
    PRINTF(different, "%s, %s: corners that look different", format, step);
    first_error = 0;
}

// A YUV420 texture with two levels, where only single values in the last plane of the second one change
static void change_yuv_level(void) {
    static const char *const names[2] = { "YVU420P2", "YUV420P3" };
    static const SceGxmTextureFormat formats[2] = { SCE_GXM_TEXTURE_FORMAT_YVU420P2_CSC0,
                                                    SCE_GXM_TEXTURE_FORMAT_YUV420P3_CSC0 };
    for (int i = 0; i < 2; i++) {
        unsigned char *data = render_texture_memory(2048);
        for (int level = 0; level < 2; level++)
            for (int plane = 0; plane < 2 + i; plane++)
                for (int j = 0; j < yuv_planes[i][level][plane].stride * yuv_planes[i][level][plane].rows; j++)
                    data[yuv_planes[i][level][plane].offset + j] = 120;
        SceGxmTexture texture;
        int error = sceGxmTextureInitLinear(&texture, data, formats[i], 32, 20, 2);
        if (error == 0)
            error = sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
        if (error == 0)
            error = sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
        if (error == 0)
            error = sceGxmTextureSetMipFilter(&texture, SCE_GXM_TEXTURE_MIP_FILTER_ENABLED);
        PRINTF(error, "%s: init", names[i]);
        if (error != 0)
            continue;
        unsigned int colors[4] = { NOT_DRAWN, NOT_DRAWN, NOT_DRAWN, NOT_DRAWN };
        compare_yuv_corners(&texture, colors, names[i], "new");
        // The last V of a row is a single byte with two planes too. The one of the last row is the end of the texture.
        const struct plane *last = &yuv_planes[i][1][1 + i];
        data[last->offset + last->rows * last->stride - 1] = 200;
        compare_yuv_corners(&texture, colors, names[i], "end of the last row changed");
        data[last->offset + last->stride - 1] = 200;
        compare_yuv_corners(&texture, colors, names[i], "end of the first row changed");
    }
}

// texture_f reads its texture at .xy of coordinate 0. This makes it a cube that is read at .xyz.
static SceGxmFragmentProgram *make_cube_program(void) {
    static unsigned char shader[512] __attribute__((aligned(16)));
    memcpy(shader, texture_f_gxp, sceGxmProgramGetSize(texture_f_gxp));
    shader[0xAD] |= 0x3;
    shader[0xD7] |= 0x10;
    int error = 0;
    SceGxmFragmentProgram *cube_program = render_value_program_from(
        (const SceGxmProgram *)shader, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    keep_error(error);
    return cube_program;
}

static SceGxmVertexProgram *make_cube_vertex_program(void) {
    const SceGxmProgramParameter *position = sceGxmProgramFindParameterByName(value_v_gxp, "aPosition");
    const SceGxmProgramParameter *direction = sceGxmProgramFindParameterByName(value_v_gxp, "aColor");
    const SceGxmVertexAttribute attributes[2] = {
        { 0, 0, SCE_GXM_ATTRIBUTE_FORMAT_F32, 3, sceGxmProgramParameterGetResourceIndex(position) },
        { 0, 12, SCE_GXM_ATTRIBUTE_FORMAT_F32, 4, sceGxmProgramParameterGetResourceIndex(direction) },
    };
    const SceGxmVertexStream stream = { sizeof(cube_vertex), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    int error = 0;
    SceGxmVertexProgram *cube_program = render_value_vertex_program(attributes, 2, &stream, 1, &error);
    keep_error(error);
    return cube_program;
}

// A pixel for each face, with the texel in its middle
static void draw_faces(SceGxmVertexProgram *vertex_program, SceGxmFragmentProgram *fragment_program,
                       const SceGxmTexture *texture, const char *name) {
    static const float directions[6][3] = { { 1, 0, 0 },  { -1, 0, 0 }, { 0, 1, 0 },
                                            { 0, -1, 0 }, { 0, 0, 1 },  { 0, 0, -1 } };
    static const float matrix[16] = { 2.0f / WIDTH, 0, 0, 0, 0, -2.0f / HEIGHT, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1 };
    cube_vertex *vertices = render_texture_memory(6 * 4 * sizeof(*vertices));
    unsigned short *indices = render_texture_memory(4 * sizeof(*indices));
    begin();
    sceGxmSetVertexProgram(render_context, vertex_program);
    sceGxmSetFragmentProgram(render_context, fragment_program);
    void *uniforms;
    keep_error(sceGxmReserveVertexDefaultUniformBuffer(render_context, &uniforms));
    keep_error(sceGxmSetUniformDataF(uniforms, sceGxmProgramFindParameterByName(value_v_gxp, "wvp"), 0, 16, matrix));
    keep_error(sceGxmSetFragmentTexture(render_context, 0, texture));
    for (int face = 0; face < 6; face++) {
        for (int i = 0; i < 4; i++) {
            indices[i] = i;
            cube_vertex *vertex = &vertices[face * 4 + i];
            *vertex = (cube_vertex){ drawn + i % 2, i / 2, 0.5f, { 0.1f, 0.1f, 0.1f, 1 } };
            for (int j = 0; j < 3; j++)
                vertex->direction[j] += directions[face][j];
        }
        keep_error(sceGxmSetVertexStream(render_context, 0, &vertices[face * 4]));
        keep_error(
            sceGxmDraw(render_context, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, indices, 4));
        drawn++;
    }
    end(name);
}

static void set_face(unsigned int *data, int face, unsigned int color) {
    for (int i = 0; i < 64 * 64; i++)
        data[face * 64 * 64 + i] = color;
}

static void change_faces(void) {
    SceGxmFragmentProgram *fragment_program = make_cube_program();
    SceGxmVertexProgram *vertex_program = make_cube_vertex_program();
    // The next line of the output has the error
    if (fragment_program == NULL || vertex_program == NULL)
        return;
    unsigned int *data = render_texture_memory(6 * 64 * 64 * 4);
    for (int i = 0; i < 6; i++)
        set_face(data, i, get_color(i * 7, 11));
    SceGxmTexture texture;
    keep_error(sceGxmTextureInitCube(&texture, data, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 64, 64, 0));
    draw_faces(vertex_program, fragment_program, &texture, "faces, new");
    set_face(data, 3, 0xFFAA00AA);
    draw_faces(vertex_program, fragment_program, &texture, "faces, fourth changed");
    set_face(data, 5, 0xFFBB00BB);
    draw_faces(vertex_program, fragment_program, &texture, "faces, last changed");
}

// One texture with other wraps and with gamma in one scene
static void change_samplers(void) {
    unsigned int *data = render_texture_memory(8 * 8 * 4);
    for (unsigned int i = 0; i < 8 * 8; i++)
        data[i] = get_color(i * 21, 8);
    static const SceGxmTextureAddrMode modes[] = { SCE_GXM_TEXTURE_ADDR_REPEAT, SCE_GXM_TEXTURE_ADDR_CLAMP,
                                                   SCE_GXM_TEXTURE_ADDR_MIRROR };
    SceGxmTexture textures[4];
    for (int i = 0; i < 4; i++) {
        keep_error(sceGxmTextureInitSwizzled(&textures[i], data, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 8, 8, 0));
        if (i < 3)
            keep_error(sceGxmTextureSetUAddrMode(&textures[i], modes[i]));
        else
            keep_error(sceGxmTextureSetGammaMode(&textures[i], SCE_GXM_TEXTURE_GAMMA_BGR));
    }
    begin();
    for (int i = 0; i < 4; i++) {
        sample(&textures[i], 1, 0);
        sample(&textures[i], 10, 0);
    }
    end("samplers");
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    void *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, WIDTH * HEIGHT * 4, &error);
    PRINT("allocate the surface", error);
    pixels = memory;
    PRINT("create the render target", render_create_target(WIDTH, HEIGHT, &target));
    program = render_texture_program(NULL);
    PRINT("initialize the surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH, HEIGHT,
                                 WIDTH, memory));
    if (memory == NULL || program == NULL)
        test_exit();

    change_texels();
    change_large();
    static const char *const names_p8[5] = { "P8, new", "P8, first palette changed", "P8, second palette changed",
                                             "P8, texel changed", "P8, both with the second palette" };
    change_palettes(SCE_GXM_TEXTURE_FORMAT_P8_ABGR, 256, names_p8);
    static const char *const names_p4[5] = { "P4, new", "P4, first palette changed", "P4, second palette changed",
                                             "P4, texel changed", "P4, both with the second palette" };
    change_palettes(SCE_GXM_TEXTURE_FORMAT_P4_ABGR, 16, names_p4);
    change_shared_memory();
    change_neighbors();
    change_levels();
    change_yuv_level();
    change_faces();
    change_samplers();
    test_exit();
    return 0;
}
