// Points whose size comes from the vertex program. Each scene draws to a surface of 64 by 64 pixels that starts as 0
// everywhere, and its line has the first and the last column and row of the pixels that were drawn, and how many there
// are. The size of a point and its place are in hundredths of a pixel.
//
// With the mode POINT all pixels of a point read the texture at the coordinate of its vertex. With the two sprite modes
// a program can read it at a coordinate that goes over the point. Their lines have the texels in the corners of the
// drawn pixels: top left, top right, bottom left, bottom right. The texture has 8 by 8 texels, the lowest digit of one
// is its column and the third one its row. A program can also take this coordinate itself, then the last two digits are
// the first part of it and the two before them the second part, from 00 for 0 to FF for 1.
//
// The multisampled surface has 128 by 128 pixels, one for each of the four samples of a pixel.
//
// Lines and the corners of triangles in the mode TRIANGLE_POINT are as wide as sceGxmSetFrontPointLineWidth says, which
// is five pixels here. This changes nothing for points.
//
// The vertex program is value_v, whose last value becomes the size.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>
#include <string.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define SAMPLES (2 * SIZE)
#define TEXELS 8
#define MAX_POINTS 3
#define LINE_WIDTH 5

// Where value_v has its outputs: the registers and what is in them, and the parts of texture coordinate 0. These are
// its position, the size of the point and a coordinate with three parts.
#define OUTPUTS 0xA8
#define POINT_OUTPUTS 0x08001100
#define COORDINATES 0xAC
#define THREE_PARTS 3
// Where texture_f says at which coordinate it reads the texture. This is the one that goes over a point.
#define INPUT 0xAC
#define SPRITE_INPUT 0xFD00
// The same place in value_f, for what it takes from the vertex program, and where its count of registers is. This takes
// the two parts of the coordinate that goes over a point.
#define SPRITE_VALUES 0x4E40000F
#define REGISTERS 0xB4
#define TWO_REGISTERS 0x10

typedef struct point {
    float x, y, z;
    float u, v, unused, size;
} point;

typedef struct point_case {
    const char *name;
    // In hundredths
    int x, y, size;
} point_case;

// What a draw goes to, and how many pixels a side of it has
typedef struct render_output {
    SceGxmRenderTarget *target;
    SceGxmColorSurface surface;
    volatile unsigned int *pixels;
    int size;
} render_output;

static render_output plain, multisampled;
static SceGxmVertexProgram *vertex_program;
static SceGxmFragmentProgram *at_vertex, *at_vertex_multisampled, *at_sprite, *sprite_values;
static const SceGxmProgramParameter *transform;
static SceGxmTexture texture;
static point *points;
static unsigned short *indices;

static void check(const char *step, int result) {
    if (result >= 0)
        return;
    PRINT(step, result);
    test_exit();
}

static void *allocate(unsigned int size) {
    void *memory = render_texture_memory(size);
    check("allocate memory for the GPU", memory == NULL ? -1 : 0);
    return memory;
}

static void set_word(unsigned char *program, int offset, unsigned int word) {
    memcpy(program + offset, &word, sizeof(word));
}

static SceGxmFragmentProgram *make_program(const SceGxmProgram *fragment, const SceGxmProgram *vertex,
                                           SceGxmMultisampleMode multisample) {
    int error = 0;
    SceGxmFragmentProgram *made = render_program_from(fragment, vertex, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                                                      multisample, &error);
    check("make a fragment program", error);
    return made;
}

static void make_programs(void) {
    static unsigned char vertex[512] __attribute__((aligned(16)));
    static unsigned char texture_read[512] __attribute__((aligned(16)));
    static unsigned char values[512] __attribute__((aligned(16)));
    memcpy(vertex, value_v_gxp, sceGxmProgramGetSize(value_v_gxp));
    memcpy(texture_read, texture_f_gxp, sceGxmProgramGetSize(texture_f_gxp));
    memcpy(values, value_f_gxp, sceGxmProgramGetSize(value_f_gxp));
    set_word(vertex, OUTPUTS, POINT_OUTPUTS);
    set_word(vertex, COORDINATES, THREE_PARTS);
    set_word(texture_read, INPUT, SPRITE_INPUT);
    set_word(values, INPUT, SPRITE_VALUES);
    set_word(values, REGISTERS, TWO_REGISTERS);

    const SceGxmProgram *const program = (const SceGxmProgram *)vertex;
    const SceGxmProgramParameter *const position = sceGxmProgramFindParameterByName(program, "aPosition");
    const SceGxmProgramParameter *const value = sceGxmProgramFindParameterByName(program, "aColor");
    const SceGxmVertexAttribute attributes[2] = {
        { 0, 0, SCE_GXM_ATTRIBUTE_FORMAT_F32, 3, sceGxmProgramParameterGetResourceIndex(position) },
        { 0, 12, SCE_GXM_ATTRIBUTE_FORMAT_F32, 4, sceGxmProgramParameterGetResourceIndex(value) },
    };
    const SceGxmVertexStream stream = { sizeof(point), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    int error = 0;
    vertex_program = render_vertex_program_from(program, attributes, 2, &stream, 1, &error);
    check("make the vertex program", error);
    at_vertex = make_program(texture_f_gxp, program, SCE_GXM_MULTISAMPLE_NONE);
    at_vertex_multisampled = make_program(texture_f_gxp, program, SCE_GXM_MULTISAMPLE_4X);
    at_sprite = make_program((const SceGxmProgram *)texture_read, program, SCE_GXM_MULTISAMPLE_NONE);
    sprite_values = make_program((const SceGxmProgram *)values, program, SCE_GXM_MULTISAMPLE_NONE);
    transform = sceGxmProgramFindParameterByName(program, "wvp");
}

static void draw(const render_output *output, SceGxmFragmentProgram *program, SceGxmPolygonMode mode,
                 SceGxmCullMode cull, const point_case *cases, int count) {
    static const float matrix[16] = { 2.0f / SIZE, 0, 0, 0, 0, -2.0f / SIZE, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1 };
    for (int i = 0; i < output->size * output->size; i++)
        output->pixels[i] = 0;
    for (int i = 0; i < count; i++) {
        // The texel in column 5 and row 2
        points[i] = (point){ cases[i].x / 100.0f, cases[i].y / 100.0f, 0.5f, 5.5f / TEXELS, 2.5f / TEXELS, 0,
                             cases[i].size / 100.0f };
    }
    check("begin the scene", render_begin_surface(output->target, NULL, &output->surface, NULL, SIZE, SIZE));
    sceGxmSetFrontPolygonMode(render_context, mode);
    sceGxmSetFrontPointLineWidth(render_context, LINE_WIDTH);
    sceGxmSetCullMode(render_context, cull);
    sceGxmSetVertexProgram(render_context, vertex_program);
    sceGxmSetFragmentProgram(render_context, program);
    void *uniforms;
    check("reserve the uniforms", sceGxmReserveVertexDefaultUniformBuffer(render_context, &uniforms));
    check("set the uniforms", sceGxmSetUniformDataF(uniforms, transform, 0, 16, matrix));
    check("set the texture", sceGxmSetFragmentTexture(render_context, 0, &texture));
    check("set the vertices", sceGxmSetVertexStream(render_context, 0, points));
    const SceGxmPrimitiveType type = mode == SCE_GXM_POLYGON_MODE_TRIANGLE_POINT ? SCE_GXM_PRIMITIVE_TRIANGLES
                                                                                 : SCE_GXM_PRIMITIVE_POINTS;
    check("draw", sceGxmDraw(render_context, type, SCE_GXM_INDEX_FORMAT_U16, indices, count));
    sceGxmSetFrontPolygonMode(render_context, SCE_GXM_POLYGON_MODE_TRIANGLE_FILL);
    sceGxmSetFrontPointLineWidth(render_context, 1);
    check("end the scene", render_end_surface());
}

// Prints what was drawn, and the digits of its corners when there are some
static void print(const render_output *output, const char *name, const point_case *c, int digits) {
    const int size = output->size;
    const volatile unsigned int *const pixels = output->pixels;
    int left = size, right = -1, top = size, bottom = -1, count = 0;
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            if (pixels[y * size + x] == 0)
                continue;
            left = x < left ? x : left;
            right = x > right ? x : right;
            top = y < top ? y : top;
            bottom = y > bottom ? y : bottom;
            count++;
        }
    }
    char line[256];
    int length = sceClibSnprintf(line, sizeof(line), "%s%s, size %d at %d %d:", name, c->name, c->size, c->x, c->y);
    if (count == 0)
        length += sceClibSnprintf(line + length, sizeof(line) - length, " nothing");
    else
        length += sceClibSnprintf(line + length, sizeof(line) - length, " columns %d to %d, rows %d to %d, %d pixels",
                                  left, right, top, bottom, count);
    if (count != 0 && digits != 0) {
        const unsigned int corners[4] = { pixels[top * size + left], pixels[top * size + right],
                                          pixels[bottom * size + left], pixels[bottom * size + right] };
        for (int i = 0; i < 4; i++)
            length += sceClibSnprintf(line + length, sizeof(line) - length, "%s %0*x", i == 0 ? "," : "", digits,
                                      corners[i] & ((1u << (4 * digits)) - 1));
    }
    length += sceClibSnprintf(line + length, sizeof(line) - length, "\n");
    test_output(line, length);
}

static void draw_sizes(void) {
    static const point_case cases[] = {
        { "whole", 3250, 3250, 100 },
        { "whole", 3200, 3200, 200 },
        { "whole", 3250, 3250, 300 },
        { "whole", 3200, 3200, 400 },
        { "whole", 3200, 3200, 800 },
        { "whole", 3250, 3250, 3100 },
        { "fraction", 3250, 3250, 150 },
        { "fraction", 3250, 3250, 250 },
        { "fraction", 3225, 3225, 325 },
        { "fraction", 3200, 3200, 550 },
        { "below a pixel", 3250, 3250, 75 },
        { "below a pixel", 3210, 3210, 75 },
        { "below a pixel", 3250, 3250, 25 },
        { "below a pixel", 3210, 3210, 25 },
        { "none", 3250, 3250, 0 },
        { "none", 3210, 3210, 0 },
        { "edges in the middle of pixels", 3200, 3200, 100 },
        { "edges in the middle of pixels", 3200, 3200, 300 },
        { "over the left edge", 200, 3200, 1600 },
        { "over the right edge", 6200, 3200, 1600 },
        { "over the top edge", 3200, 200, 1600 },
        { "over the bottom edge", 3200, 6200, 1600 },
        { "middle left of the surface", -200, 3200, 1600 },
        { "middle right of the surface", 6600, 3200, 1600 },
        { "middle above the surface", 3200, -200, 1600 },
        { "middle below the surface", 3200, 6600, 1600 },
    };
    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        draw(&plain, at_vertex, SCE_GXM_POLYGON_MODE_POINT, SCE_GXM_CULL_NONE, &cases[i], 1);
        print(&plain, "", &cases[i], 0);
    }
}

static void draw_others(void) {
    static const point_case culled = { "", 3200, 3200, 400 };
    draw(&plain, at_vertex, SCE_GXM_POLYGON_MODE_POINT, SCE_GXM_CULL_CW, &culled, 1);
    print(&plain, "cull clockwise", &culled, 3);
    draw(&plain, at_vertex, SCE_GXM_POLYGON_MODE_POINT, SCE_GXM_CULL_CCW, &culled, 1);
    print(&plain, "cull counterclockwise", &culled, 3);
    static const point_case both[2] = { { "", 1050, 1050, 300 }, { "", 4050, 4050, 900 } };
    draw(&plain, at_vertex, SCE_GXM_POLYGON_MODE_POINT, SCE_GXM_CULL_NONE, both, 2);
    print(&plain, "two in a draw, the first one", &both[0], 3);
    static const point_case corners[3] = { { "", 1650, 1650, 900 }, { "", 4850, 1650, 900 }, { "", 1650, 4850, 900 } };
    draw(&plain, at_vertex, SCE_GXM_POLYGON_MODE_TRIANGLE_POINT, SCE_GXM_CULL_NONE, corners, 3);
    print(&plain, "corners of a triangle, the first one", &corners[0], 3);
}

static void draw_multisampled(void) {
    static const point_case cases[] = {
        { "", 3250, 3250, 100 },
        { "", 3200, 3200, 400 },
        { "", 3250, 3250, 500 },
        { "", 200, 6200, 1600 },
    };
    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        draw(&multisampled, at_vertex_multisampled, SCE_GXM_POLYGON_MODE_POINT, SCE_GXM_CULL_NONE, &cases[i], 1);
        print(&multisampled, "multisampled", &cases[i], 3);
    }
}

static void draw_sprites(const char *name, SceGxmPolygonMode mode) {
    static const point_case cases[] = {
        { "whole", 3200, 3200, 800 },
        { "whole", 3200, 3200, 1600 },
        { "a quarter of a pixel further", 3225, 3225, 800 },
        { "over the top left corner", 200, 200, 1600 },
        { "over the bottom right corner", 6200, 6200, 1600 },
    };
    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        draw(&plain, at_sprite, mode, SCE_GXM_CULL_NONE, &cases[i], 1);
        print(&plain, name, &cases[i], 3);
    }
    for (int i = 0; i < 3; i++) {
        draw(&plain, sprite_values, mode, SCE_GXM_CULL_NONE, &cases[i], 1);
        print(&plain, "values of ", &cases[i], 4);
    }
}

static void make_output(render_output *output, SceGxmMultisampleMode multisample, int size) {
    int error = 0;
    void *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, size * size * 4, &error);
    check("allocate a surface", error);
    output->pixels = memory;
    output->size = size;
    check("create a render target", render_create_target_multisample(SIZE, SIZE, multisample, &output->target));
    check("init a surface",
          sceGxmColorSurfaceInit(&output->surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, size, size, size,
                                 memory));
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    make_output(&plain, SCE_GXM_MULTISAMPLE_NONE, SIZE);
    make_output(&multisampled, SCE_GXM_MULTISAMPLE_4X, SAMPLES);
    make_programs();
    points = allocate(MAX_POINTS * sizeof(*points));
    indices = allocate(MAX_POINTS * sizeof(*indices));
    for (int i = 0; i < MAX_POINTS; i++)
        indices[i] = i;
    unsigned int *texels = allocate(TEXELS * TEXELS * 4);
    for (int i = 0; i < TEXELS * TEXELS; i++)
        texels[i] = 0xFF000000 | (i / TEXELS) << 8 | i % TEXELS;
    check("init the texture",
          sceGxmTextureInitLinear(&texture, texels, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, TEXELS, TEXELS, 0));
    check("set the min filter", sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT));
    check("set the mag filter", sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT));

    draw_sizes();
    draw_others();
    draw_multisampled();
    draw_sprites("sprite 01UV, ", SCE_GXM_POLYGON_MODE_POINT_01UV);
    draw_sprites("sprite 10UV, ", SCE_GXM_POLYGON_MODE_POINT_10UV);
    test_exit();
    return 0;
}
