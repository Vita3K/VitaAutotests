// Where the levels and the cube faces of textures are in memory. Every texel holds its place in the texture, counted
// from the start of its memory in texels, or in blocks for UBC1. Each level is drawn on its own with point filters, one
// pixel for each texel. sceGxmTextureSetLodMin() picks the level, since the lowest LOD bias puts what the GPU derives
// from the size on the screen below it.
//
// A line has the size of the level, how many of its texels are where the rules below put them, and the places of the
// first and the last one. For cubes it has these three numbers for each of the six faces.
// - A level has half the size of the one before, rounded down, and at least 1 texel.
// - Swizzled levels have their texels in Morton order, for the size of the level with both sides rounded up to powers
//   of two. The next level starts after the memory of the texture with both sides rounded up to powers of two, halved
//   for each level. A level of UBC1 has at least one block.
// - Linear levels have rows of a multiple of 8 texels. The next level starts after the memory of the sides rounded up
//   to powers of two and halved for each level, at least 8 texels wide.
// - Tiled levels have whole tiles of 32x32 texels. The next level starts after the memory of the sides rounded up to
//   powers of two and halved for each level, at least one tile.
// - The faces of a cube with a mip count of 1 or more are as far from each other as faces with all levels would be.
//   They start at a multiple of 2048 bytes when their size rounded up to a power of two is 8x8 or more with texels of
//   64 bits, 16x16 or more with 32, 24 and 16 bits, or 32x32 or more with 8 bits and less. The faces of a cube with a
//   mip count of 0 follow each other.
// U8 and P4 textures are drawn once for each 8 or 4 bits of the places. UBC1 has the place in both colors of a block.
// Faces of U8U8U8 can start between two texels, so their places are counted from the start of the face, plus 65536 for
// each face before it.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>
#include <string.h>

#include "render.h"
#include "test.h"

#define SURFACE_SIZE 256
#define DATA_BYTES (8 * 1024 * 1024)
#define FACES 6

// vitasdk has stubs for them but no prototypes
int sceGxmTextureInitCubeArbitrary(SceGxmTexture *texture, const void *data, SceGxmTextureFormat format,
                                   unsigned int width, unsigned int height, unsigned int mipCount);
int sceGxmTextureSetLodMin(SceGxmTexture *texture, unsigned int lodMin);

enum layout { LINEAR, TILED, SWIZZLED, ARBITRARY, CUBE, CUBE_ARBITRARY };
enum texel { U8U8U8U8, U8, P4, UBC1, U5U6U5, U8U8U8, F16F16F16F16 };

static const struct texture_case {
    enum layout layout;
    enum texel texel;
    unsigned short width, height;
    unsigned char mip_count;
} cases[] = {
    { SWIZZLED, U8U8U8U8, 32, 32, 6 },
    { SWIZZLED, U8U8U8U8, 64, 8, 7 },
    { SWIZZLED, U8U8U8U8, 8, 64, 7 },
    { ARBITRARY, U8U8U8U8, 62, 33, 6 },
    { ARBITRARY, U8U8U8U8, 33, 62, 6 },
    { ARBITRARY, U8U8U8U8, 100, 20, 7 },
    { ARBITRARY, U8U8U8U8, 20, 100, 7 },
    { LINEAR, U8U8U8U8, 64, 32, 7 },
    { LINEAR, U8U8U8U8, 50, 20, 6 },
    { LINEAR, U8U8U8U8, 9, 70, 7 },
    { TILED, U8U8U8U8, 128, 64, 2 },
    { TILED, U8U8U8U8, 100, 70, 2 },
    { TILED, U8U8U8U8, 130, 200, 3 },
    { CUBE, U8U8U8U8, 16, 16, 0 },
    { CUBE, U8U8U8U8, 16, 16, 1 },
    { CUBE, U8U8U8U8, 16, 16, 3 },
    { CUBE, U8U8U8U8, 16, 16, 5 },
    { CUBE, U8U8U8U8, 8, 8, 1 },
    { CUBE, U8U8U8U8, 8, 8, 4 },
    { CUBE_ARBITRARY, U8U8U8U8, 24, 24, 5 },
    { CUBE_ARBITRARY, U8U8U8U8, 17, 17, 5 },
    { CUBE_ARBITRARY, U8U8U8U8, 10, 10, 4 },
    { CUBE_ARBITRARY, U8U8U8U8, 7, 7, 3 },
    { SWIZZLED, U8, 32, 16, 6 },
    { ARBITRARY, U8, 62, 33, 6 },
    { LINEAR, U8, 50, 20, 6 },
    { CUBE, U8, 16, 16, 5 },
    { CUBE, U8, 32, 32, 6 },
    { SWIZZLED, UBC1, 32, 32, 6 },
    { SWIZZLED, UBC1, 64, 16, 7 },
    { ARBITRARY, UBC1, 62, 33, 6 },
    { CUBE, UBC1, 16, 16, 5 },
    { CUBE, UBC1, 32, 32, 6 },
    { SWIZZLED, P4, 16, 16, 5 },
    { SWIZZLED, P4, 32, 8, 6 },
    { ARBITRARY, P4, 33, 14, 6 },
    { LINEAR, P4, 50, 20, 6 },
    { CUBE, U5U6U5, 8, 8, 4 },
    { CUBE, U5U6U5, 16, 16, 5 },
    { CUBE_ARBITRARY, U5U6U5, 10, 10, 4 },
    { CUBE, U8U8U8, 8, 8, 4 },
    { CUBE, U8U8U8, 16, 16, 5 },
    { CUBE, F16F16F16F16, 4, 4, 3 },
    { CUBE, F16F16F16F16, 8, 8, 4 },
    { CUBE_ARBITRARY, F16F16F16F16, 5, 5, 3 },
};

static const char *const layout_names[] = { "linear",       "tiled", "swizzled", "swizzled arbitrary", "cube",
                                            "cube arbitrary" };

static const struct {
    const char *name;
    SceGxmTextureFormat format;
    int bits, passes;
} texels[] = {
    { "U8U8U8U8", SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 32, 1 },
    { "U8", SCE_GXM_TEXTURE_FORMAT_U8_RRRR, 8, 2 },
    { "P4", SCE_GXM_TEXTURE_FORMAT_P4_ABGR, 4, 4 },
    { "UBC1", SCE_GXM_TEXTURE_FORMAT_UBC1_ABGR, 64, 1 },
    { "U5U6U5", SCE_GXM_TEXTURE_FORMAT_U5U6U5_RGB, 16, 1 },
    { "U8U8U8", SCE_GXM_TEXTURE_FORMAT_U8U8U8_BGR, 24, 1 },
    { "F16F16F16F16", SCE_GXM_TEXTURE_FORMAT_F16F16F16F16_ABGR, 64, 1 },
};

struct vertex {
    float position[3], coordinates[4];
};

static volatile unsigned int *pixels;
static unsigned int places[SURFACE_SIZE * SURFACE_SIZE];
static unsigned char *data;
static unsigned int data_used;
static unsigned int *palette;
static unsigned short *indices;
static SceGxmColorSurface surface;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program, *cube_program;
static SceGxmVertexProgram *cube_vertex_program;
static unsigned char cube_shader[512] __attribute__((aligned(16)));

static unsigned int max(unsigned int a, unsigned int b) {
    return a > b ? a : b;
}

static unsigned int align(unsigned int value, unsigned int alignment) {
    return (value + alignment - 1) / alignment * alignment;
}

static unsigned int next_power_of_two(unsigned int x) {
    unsigned int p = 1;
    while (p < x)
        p *= 2;
    return p;
}

// Morton order with y in bit 0 over squares of the smaller side, one square after the other
static unsigned int morton(unsigned int x, unsigned int y, unsigned int width, unsigned int height) {
    const unsigned int side = width < height ? width : height;
    unsigned int place = (x / side + y / side) * side * side;
    for (unsigned int bit = 0; (1u << bit) < side; bit++)
        place |= (y >> bit & 1) << (2 * bit) | (x >> bit & 1) << (2 * bit + 1);
    return place;
}

// 32x32 tiles with their texels in rows
static unsigned int tiled(unsigned int x, unsigned int y, unsigned int tiles_in_row) {
    return (y / 32 * tiles_in_row + x / 32) * 32 * 32 + y % 32 * 32 + x % 32;
}

static int is_cube(const struct texture_case *c) {
    return c->layout == CUBE || c->layout == CUBE_ARBITRARY;
}

static unsigned int block_size(const struct texture_case *c) {
    return c->texel == UBC1 ? 4 : 1;
}

// How many texels or blocks the memory of a level has
static unsigned int level_memory(const struct texture_case *c, int level) {
    const unsigned int block = block_size(c);
    const unsigned int least_width = c->layout == LINEAR ? 8 : c->layout == TILED ? 32 : block;
    const unsigned int least_height = c->layout == LINEAR ? 1 : least_width;
    return max(next_power_of_two(c->width) >> level, least_width) / block *
        (max(next_power_of_two(c->height) >> level, least_height) / block);
}

// Where a level starts in the memory of its face
static unsigned int level_start(const struct texture_case *c, int level) {
    unsigned int start = 0;
    for (int i = 0; i < level; i++)
        start += level_memory(c, i);
    return start;
}

// The bytes from one face to the next one
static unsigned int face_size(const struct texture_case *c) {
    const unsigned int bits = texels[c->texel].bits;
    if (c->mip_count == 0)
        return level_start(c, 1) * bits / 8;
    const unsigned int size = next_power_of_two(c->width);
    int all_levels = 1;
    while (size >> all_levels != 0)
        all_levels++;
    const unsigned int large = c->texel == F16F16F16F16 ? 8 : bits > 8 && c->texel != UBC1 ? 16 : 32;
    return align(level_start(c, all_levels) * bits / 8, size >= large ? 2048 : 4);
}

static unsigned int texel_place(const struct texture_case *c, int face, int level, unsigned int x, unsigned int y) {
    unsigned int start = level_start(c, level);
    if (face != 0)
        start += face * (c->texel == U8U8U8 ? 65536 : face_size(c) * 8 / texels[c->texel].bits);
    const unsigned int width = max(c->width >> level, 1), height = max(c->height >> level, 1);
    if (c->layout == LINEAR)
        return start + y * align(width, 8) + x;
    if (c->layout == TILED)
        return start + tiled(x, y, align(width, 32) / 32);
    const unsigned int block = block_size(c);
    return start + morton(x / block, y / block, max(next_power_of_two(width) / block, 1),
                          max(next_power_of_two(height) / block, 1));
}

static void *new_data(unsigned int size) {
    void *memory = data + data_used;
    data_used += align(size, 4096);
    if (data_used > DATA_BYTES) {
        PRINT("no memory left", -1);
        test_exit();
    }
    return memory;
}

// A byte as a half float from 0 to 1
static unsigned short half_of(unsigned int byte) {
    const union {
        float value;
        unsigned int bits;
    } number = { byte / 255.0f };
    return byte == 0 ? 0 : ((number.bits + 0x1000) >> 13) - (112 << 10);
}

// The memory of a texture where every texel holds some of the bits of its place
static const void *make_texture_data(const struct texture_case *c, int pass) {
    const unsigned int bits = texels[c->texel].bits;
    const unsigned int count = is_cube(c) ? FACES * face_size(c) * 8 / bits : level_start(c, max(c->mip_count, 1));
    unsigned char *bytes = new_data(count * bits / 8 + 1);
    unsigned int *words = (unsigned int *)bytes;
    for (unsigned int i = 0; i < count; i++) {
        switch (c->texel) {
        case U8U8U8U8: words[i] = 0xFF000000u | i; break;
        case U8: bytes[i] = i >> 8 * pass; break;
        case P4: bytes[i / 2] = (i & 1 ? bytes[i / 2] & 15 : 0) | (i >> 4 * pass & 15) << (i & 1) * 4; break;
        case UBC1:
            words[i * 2] = i << 16 | i;
            words[i * 2 + 1] = 0;
            break;
        case U5U6U5: ((unsigned short *)bytes)[i] = i; break;
        case U8U8U8: {
            const unsigned int face_count = face_size(c) / 3, face = i / face_count, place = i % face_count;
            if (face < FACES)
                memcpy(bytes + face * face_size(c) + place * 3, &(unsigned int){ face << 16 | place }, 3);
            break;
        }
        case F16F16F16F16:
            words[i * 2] = half_of(i >> 8 & 0xFF) << 16 | half_of(i & 0xFF);
            words[i * 2 + 1] = half_of(255) << 16 | half_of(i >> 16 & 0xFF);
            break;
        }
    }
    return bytes;
}

static int make_texture(const struct texture_case *c, const void *memory, int level, SceGxmTexture *texture) {
    const SceGxmTextureFormat format = texels[c->texel].format;
    int error = -1;
    switch (c->layout) {
    case LINEAR: error = sceGxmTextureInitLinear(texture, memory, format, c->width, c->height, c->mip_count); break;
    case TILED: error = sceGxmTextureInitTiled(texture, memory, format, c->width, c->height, c->mip_count); break;
    case SWIZZLED: error = sceGxmTextureInitSwizzled(texture, memory, format, c->width, c->height, c->mip_count); break;
    case ARBITRARY:
        error = sceGxmTextureInitSwizzledArbitrary(texture, memory, format, c->width, c->height, c->mip_count);
        break;
    case CUBE: error = sceGxmTextureInitCube(texture, memory, format, c->width, c->height, c->mip_count); break;
    case CUBE_ARBITRARY:
        error = sceGxmTextureInitCubeArbitrary(texture, memory, format, c->width, c->height, c->mip_count);
        break;
    }
    if (error == 0 && c->texel == P4)
        error = sceGxmTextureSetPalette(texture, palette);
    if (error == 0)
        error = sceGxmTextureSetMinFilter(texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = sceGxmTextureSetMagFilter(texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = sceGxmTextureSetLodBias(texture, 0);
    if (error == 0)
        error = sceGxmTextureSetLodMin(texture, level);
    return error;
}

// Draws a face over size by size pixels, with the directions that go to its corners
static int draw_face(const SceGxmTexture *texture, int face, float left, float top, unsigned int size) {
    struct vertex *vertices = new_data(4 * sizeof(*vertices));
    for (int i = 0; i < 4; i++) {
        const float s = i & 1 ? 1 : -1, t = i & 2 ? 1 : -1;
        const float directions[FACES][3] = {
            { 1, -t, -s }, { -1, -t, s }, { s, 1, t }, { s, -1, -t }, { s, -t, 1 }, { -s, -t, -1 },
        };
        vertices[i] = (struct vertex){
            { left + (i & 1 ? size : 0), top + (i & 2 ? size : 0), 0.5f },
            { directions[face][0], directions[face][1], directions[face][2], 1 },
        };
    }
    static const float matrix[16] = {
        2.0f / SURFACE_SIZE, 0, 0, 0, 0, -2.0f / SURFACE_SIZE, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1,
    };
    sceGxmSetVertexProgram(render_context, cube_vertex_program);
    sceGxmSetFragmentProgram(render_context, cube_program);
    void *uniforms;
    int error = sceGxmReserveVertexDefaultUniformBuffer(render_context, &uniforms);
    if (error == 0)
        error = sceGxmSetUniformDataF(uniforms, sceGxmProgramFindParameterByName(value_v_gxp, "wvp"), 0, 16, matrix);
    if (error == 0)
        error = sceGxmSetFragmentTexture(render_context, 0, texture);
    if (error == 0)
        error = sceGxmSetVertexStream(render_context, 0, vertices);
    if (error == 0)
        error = sceGxmDraw(render_context, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, indices, 4);
    return error;
}

// The bits of a place that a pixel has
static unsigned int bits_of(enum texel texel, unsigned int color) {
    switch (texel) {
    case U8U8U8U8:
    case U8U8U8:
    case F16F16F16F16: return color & 0xFFFFFF;
    case U8: return color & 0xFF;
    case P4: return color & 15;
    default: return (color >> 3 & 31) << 11 | (color >> 10 & 63) << 5 | (color >> 19 & 31);
    }
}

static void print_level(const struct texture_case *c, const char *name, int level, unsigned int left) {
    const unsigned int width = max(c->width >> level, 1), height = max(c->height >> level, 1);
    char line[400];
    int length = sceClibSnprintf(line, sizeof(line), "%s, level %d, %ux%u:", name, level, width, height);
    for (int face = 0; face < (is_cube(c) ? FACES : 1); face++) {
        const unsigned int *first = &places[face * c->height * SURFACE_SIZE + left];
        int right = 0;
        for (unsigned int y = 0; y < height; y++)
            for (unsigned int x = 0; x < width; x++)
                right += first[y * SURFACE_SIZE + x] == texel_place(c, face, level, x, y);
        length += sceClibSnprintf(line + length, sizeof(line) - length, "%s %d %u %u", face == 0 ? "" : ",", right,
                                  first[0], first[(height - 1) * SURFACE_SIZE + width - 1]);
    }
    length += sceClibSnprintf(line + length, sizeof(line) - length, "\n");
    test_output(line, length);
}

static void run_case(const struct texture_case *c) {
    const int levels = max(c->mip_count, 1);
    char name[80];
    sceClibSnprintf(name, sizeof(name), "%s, %s, %dx%d, mip count %d", texels[c->texel].name, layout_names[c->layout],
                    c->width, c->height, c->mip_count);
    data_used = 0;
    memset(places, 0, sizeof(places));

    int error = 0;
    for (int pass = 0; pass < texels[c->texel].passes && error == 0; pass++) {
        const void *memory = make_texture_data(c, pass);
        SceGxmTexture textures[8];
        for (int level = 0; level < levels && error == 0; level++)
            error = make_texture(c, memory, level, &textures[level]);
        if (error != 0)
            break;
        for (int i = 0; i < SURFACE_SIZE * SURFACE_SIZE; i++)
            pixels[i] = 0;
        render_begin_surface(target, NULL, &surface, NULL, SURFACE_SIZE, SURFACE_SIZE);
        unsigned int left = 0;
        for (int level = 0; level < levels; level++) {
            const unsigned int width = max(c->width >> level, 1), height = max(c->height >> level, 1);
            if (is_cube(c)) {
                for (int face = 0; face < FACES && error == 0; face++)
                    error = draw_face(&textures[level], face, left, face * c->height, width);
            } else {
                render_textured_rect(program, &textures[level], left, 0, left + width, height, 0, 0, 1, 1);
            }
            left += width;
        }
        const int scene_error = render_end_surface();
        if (error == 0)
            error = scene_error;
        for (int i = 0; i < SURFACE_SIZE * SURFACE_SIZE; i++)
            places[i] |= bits_of(c->texel, pixels[i]) << (c->texel == P4 ? 4 : 8) * pass;
    }
    if (error != 0) {
        PRINTF(error, "%s", name);
        return;
    }
    unsigned int left = 0;
    for (int level = 0; level < levels; level++) {
        print_level(c, name, level, left);
        left += max(c->width >> level, 1);
    }
}

// texture_f reads its texture at .xy of coordinate 0. This makes it a cube that is read at .xyz.
static void make_cube_programs(int *error) {
    memcpy(cube_shader, texture_f_gxp, sceGxmProgramGetSize(texture_f_gxp));
    cube_shader[0xAD] |= 0x3;
    cube_shader[0xD7] |= 0x10;
    cube_program = render_value_program_from((const SceGxmProgram *)cube_shader, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                                             error);
    if (cube_program == NULL)
        return;
    const SceGxmProgramParameter *position = sceGxmProgramFindParameterByName(value_v_gxp, "aPosition");
    const SceGxmProgramParameter *coordinates = sceGxmProgramFindParameterByName(value_v_gxp, "aColor");
    const SceGxmVertexAttribute attributes[2] = {
        { 0, 0, SCE_GXM_ATTRIBUTE_FORMAT_F32, 3, sceGxmProgramParameterGetResourceIndex(position) },
        { 0, 12, SCE_GXM_ATTRIBUTE_FORMAT_F32, 4, sceGxmProgramParameterGetResourceIndex(coordinates) },
    };
    const SceGxmVertexStream stream = { sizeof(struct vertex), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    cube_vertex_program = render_value_vertex_program(attributes, 2, &stream, 1, error);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    int error = 0;
    pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SURFACE_SIZE * SURFACE_SIZE * 4, &error);
    data = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, DATA_BYTES, &error);
    PRINT("make the memory", error);
    if (pixels == NULL || data == NULL)
        test_exit();
    PRINT("make the surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SURFACE_SIZE,
                                 SURFACE_SIZE, SURFACE_SIZE, (void *)pixels));
    PRINT("make the render target", render_create_target(SURFACE_SIZE, SURFACE_SIZE, &target));
    program = render_texture_program(NULL);
    make_cube_programs(&error);
    PRINT("make the programs for cubes", error);
    palette = render_texture_memory(16 * sizeof(*palette));
    indices = render_texture_memory(4 * sizeof(*indices));
    if (target == NULL || program == NULL || cube_program == NULL || cube_vertex_program == NULL || palette == NULL ||
        indices == NULL)
        test_exit();
    for (int i = 0; i < 16; i++)
        palette[i] = 0xFF000000u | i;
    for (int i = 0; i < 4; i++)
        indices[i] = i;

    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        run_case(&cases[i]);

    test_exit();
    return 0;
}
