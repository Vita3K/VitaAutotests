// Which registers a texture read in the header of a fragment program writes. A program has as many of them as the
// components of the texture need. A read that writes more components than the texture has overwrites what comes next.
//
// Each line has what the program got from the texture and how many of the 1024 pixels have the same. For floats and
// halves it's the first component in hundredths. Bits are the components as they are in memory. When the read has an
// even count of registers, another input comes after them, which is always 0.75 (0x3F400000). After an odd count there
// is none, because inputs start at even registers.
//
// The programs are texture_f with the inputs and instructions of this test. They take the two parts of texture
// coordinate 0, read the texture there, and take the two parts of coordinate 1. The vertex program is value_v, whose
// one coordinate with four parts is two coordinates with two parts here.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>
#include <string.h>

#include "render.h"
#include "test.h"

#define SIZE 32
#define TEXELS 8

// Where value_v has its outputs: the registers and what is in them, here only the position, and the parts of the
// texture coordinates
#define OUTPUTS 0xA8
#define POSITION_ONLY 0x08001000
#define COORDINATES 0xAC
#define TWO_AND_TWO 0x9

// The header of texture_f: its size, which kinds of inputs it has, its registers, its instructions and where they are,
// and its inputs and where these are. A place is counted from the word that has it.
#define PROGRAM_SIZE 0x8
#define FLAGS 0x14
#define TEXTURES_AND_INPUTS 0x1801
#define REGISTERS 0x30
#define INSTRUCTIONS 0x3C
#define FIRST_INSTRUCTION 0x40
#define INPUTS 0xA4
#define ONE_TEXTURE 0x00010000
#define FIRST_INPUT 0xA8

// An input has four words. The first one says what it is, the third one has the registers of the coordinate and of the
// texture minus one, the last one how the texture is read.
#define COORDINATE_0_AND_TEXTURE 0x0C400900
#define COORDINATE_1 0x0C40100F
#define LAST_INPUT 0x02000000
#define TWO_REGISTERS 0x10
static const unsigned int read_types[] = { 0x30, 0x20, 0x00 };
static const char *const read_names[] = { "floats", "halves", "bits" };
enum { FLOATS, HALVES, BITS, READS };

typedef struct vertex {
    float x, y, z;
    float u, v, other_u, other_v;
} vertex;

typedef struct format_case {
    const char *name;
    SceGxmTextureFormat format;
    // Of a texel, or of a block of 4 by 4 texels
    int bytes;
    int blocks;
    unsigned char texel[16];
    int components;
    // The reads that give what the format has
    int reads;
} format_case;

#define FORMAT(f) #f, SCE_GXM_TEXTURE_FORMAT_##f
#define F (1 << FLOATS)
#define H (1 << HALVES)
#define B (1 << BITS)

static const format_case cases[] = {
    { FORMAT(U8_R), 1, 0, { 0x40 }, 1, F | H | B },
    { FORMAT(S8_R), 1, 0, { 0x40 }, 1, F | H | B },
    { FORMAT(U16_R), 2, 0, { 0x00, 0x40 }, 1, F | B },
    { FORMAT(S16_R), 2, 0, { 0x00, 0x40 }, 1, F | B },
    { FORMAT(F16_R), 2, 0, { 0x00, 0x34 }, 1, F | H | B },
    { FORMAT(F32_R), 4, 0, { 0x00, 0x00, 0x80, 0x3E }, 1, F | B },
    { FORMAT(F32M_R), 4, 0, { 0x00, 0x00, 0x80, 0x3E }, 1, F | B },
    { FORMAT(X8U24_SD), 4, 0, { 0x00, 0x00, 0x40, 0x00 }, 1, F },
    { FORMAT(UBC4_R), 8, 1, { 0x40, 0x40 }, 1, F | H | B },
    { FORMAT(SBC4_R), 8, 1, { 0x40, 0x40 }, 1, F | H | B },
    { FORMAT(U8U8_GR), 2, 0, { 0x40, 0x80 }, 2, F | H | B },
    { FORMAT(S8S8_GR), 2, 0, { 0x40, 0x30 }, 2, F | H | B },
    { FORMAT(U16U16_GR), 4, 0, { 0x00, 0x40, 0x00, 0x80 }, 2, F | B },
    { FORMAT(S16S16_GR), 4, 0, { 0x00, 0x40, 0x00, 0x30 }, 2, F | B },
    { FORMAT(F16F16_GR), 4, 0, { 0x00, 0x34, 0x00, 0x38 }, 2, F | H | B },
    { FORMAT(F32F32_GR), 8, 0, { 0x00, 0x00, 0x80, 0x3E, 0x00, 0x00, 0x00, 0x3F }, 2, F | B },
    { FORMAT(UBC5_GR), 16, 1, { 0x40, 0x40, 0, 0, 0, 0, 0, 0, 0x80, 0x80 }, 2, F | H | B },
    { FORMAT(SBC5_GR), 16, 1, { 0x40, 0x40, 0, 0, 0, 0, 0, 0, 0x30, 0x30 }, 2, F | H | B },
    // Other orders of the components and other formats always have four
    { FORMAT(U8_1RRR), 1, 0, { 0x40 }, 4, F | H },
    { FORMAT(U8U8_GRGR), 2, 0, { 0x40, 0x80 }, 4, F | H | B },
    { FORMAT(UBC4_1RRR), 8, 1, { 0x40, 0x40 }, 4, F | H },
    { FORMAT(UBC5_GRGR), 16, 1, { 0x40, 0x40, 0, 0, 0, 0, 0, 0, 0x80, 0x80 }, 4, F | H | B },
    { FORMAT(U8U8U8U8_ABGR), 4, 0, { 0x40, 0x80, 0xC0, 0x30 }, 4, F | H | B },
};

typedef struct program_code {
    unsigned char bytes[512] __attribute__((aligned(16)));
    SceGxmFragmentProgram *program;
} program_code;

static unsigned char vertex_code[512] __attribute__((aligned(16)));
static SceGxmVertexProgram *vertex_program;
static const SceGxmProgramParameter *transform;

static void check(const char *step, int result) {
    if (result >= 0)
        return;
    PRINT(step, result);
    test_exit();
}

static void set_word(unsigned char *program, int offset, unsigned int word) {
    memcpy(program + offset, &word, sizeof(word));
}

static unsigned int get_word(const void *program, int offset) {
    unsigned int word;
    memcpy(&word, (const unsigned char *)program + offset, sizeof(word));
    return word;
}

// pa[to] = pa[from] | 0
static unsigned long long move(int to, int from) {
    return 0x5081000AA0000000ull | (unsigned long long)to << 21 | (unsigned long long)from << 7;
}

static void make_vertex_program(void) {
    memcpy(vertex_code, value_v_gxp, sceGxmProgramGetSize(value_v_gxp));
    set_word(vertex_code, OUTPUTS, POSITION_ONLY);
    set_word(vertex_code, COORDINATES, TWO_AND_TWO);
    const SceGxmProgram *const program = (const SceGxmProgram *)vertex_code;
    const SceGxmProgramParameter *const position = sceGxmProgramFindParameterByName(program, "aPosition");
    const SceGxmProgramParameter *const value = sceGxmProgramFindParameterByName(program, "aColor");
    const SceGxmVertexAttribute attributes[2] = {
        { 0, 0, SCE_GXM_ATTRIBUTE_FORMAT_F32, 3, sceGxmProgramParameterGetResourceIndex(position) },
        { 0, 12, SCE_GXM_ATTRIBUTE_FORMAT_F32, 4, sceGxmProgramParameterGetResourceIndex(value) },
    };
    const SceGxmVertexStream stream = { sizeof(vertex), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    int error = 0;
    vertex_program = render_vertex_program_from(program, attributes, 2, &stream, 1, &error);
    check("make the vertex program", error);
    transform = sceGxmProgramFindParameterByName(program, "wvp");
}

// A program that has this many registers for the texture. Its color is the first of them and the input after them, or
// the first part of coordinate 0 when there is none.
static void make_program(program_code *made, int texture_registers, unsigned int read) {
    const int texture = 2, after = texture + texture_registers, input_count = texture_registers % 2 ? 1 : 2;
    unsigned int inputs[2][4] = {
        { COORDINATE_0_AND_TEXTURE, 0, TWO_REGISTERS | (unsigned int)(texture_registers - 1) << 6, read },
        { COORDINATE_1, 0, TWO_REGISTERS, 0 },
    };
    inputs[input_count - 1][0] |= LAST_INPUT;
    // Register 1 is written first, it may come from register 0
    unsigned long long code[3] = { 0, move(1, input_count == 2 ? after : 0), move(0, texture) };
    // The first instruction of color_f only starts its phase
    memcpy(&code[0], (const unsigned char *)color_f_gxp + FIRST_INSTRUCTION + get_word(color_f_gxp, FIRST_INSTRUCTION),
           sizeof(code[0]));
    const unsigned int code_start = (sceGxmProgramGetSize(texture_f_gxp) + 15) & ~15u;
    const unsigned int inputs_start = code_start + sizeof(code) + 8;
    unsigned char *const bytes = made->bytes;
    memcpy(bytes, texture_f_gxp, sceGxmProgramGetSize(texture_f_gxp));
    memcpy(bytes + code_start, code, sizeof(code));
    memcpy(bytes + inputs_start, inputs, sizeof(inputs));
    set_word(bytes, PROGRAM_SIZE, inputs_start + sizeof(inputs));
    set_word(bytes, FLAGS, TEXTURES_AND_INPUTS);
    set_word(bytes, REGISTERS, (get_word(bytes, REGISTERS) & 0xFFFF0000) | (input_count == 2 ? after + 2 : after));
    set_word(bytes, INSTRUCTIONS, 3);
    set_word(bytes, FIRST_INSTRUCTION, code_start - FIRST_INSTRUCTION);
    set_word(bytes, INPUTS, ONE_TEXTURE | input_count);
    set_word(bytes, FIRST_INPUT, inputs_start - FIRST_INPUT);
    int error = 0;
    made->program = render_program_from((const SceGxmProgram *)bytes, (const SceGxmProgram *)vertex_code,
                                        SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, SCE_GXM_MULTISAMPLE_NONE, &error);
    check("make a fragment program", error);
}

static void make_texture(SceGxmTexture *texture, const format_case *c) {
    const int count = c->blocks ? TEXELS * TEXELS / 16 : TEXELS * TEXELS;
    unsigned char *const data = render_texture_memory(count * c->bytes);
    check("allocate memory for a texture", data == NULL ? -1 : 0);
    for (int i = 0; i < count; i++)
        memcpy(data + i * c->bytes, c->texel, c->bytes);
    check("make a texture", c->blocks ? sceGxmTextureInitSwizzled(texture, data, c->format, TEXELS, TEXELS, 0)
                                      : sceGxmTextureInitLinear(texture, data, c->format, TEXELS, TEXELS, 0));
}

static int to_hundredths(unsigned int bits, int is_half) {
    float value;
    if (is_half)
        bits = (bits & 0x7FFF) == 0 ? 0 : (bits & 0x8000) << 16 | ((bits & 0x7FFF) + (112 << 10)) << 13;
    memcpy(&value, &bits, sizeof(value));
    return (int)(value * 100 + (value < 0 ? -0.5f : 0.5f));
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    make_vertex_program();
    // With 1, 2 or 4 registers for the texture. Only floats need more than two.
    static program_code programs[READS][5];
    for (int read = 0; read < READS; read++) {
        for (int registers = 1; registers <= (read == FLOATS ? 4 : 2); registers *= 2)
            make_program(&programs[read][registers], registers, read_types[read]);
    }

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
    vertex *const vertices = render_texture_memory(4 * sizeof(vertex));
    unsigned short *const indices = render_texture_memory(4 * sizeof(unsigned short));
    check("allocate the vertices", vertices == NULL || indices == NULL ? -1 : 0);
    for (int i = 0; i < 4; i++) {
        vertices[i] = (vertex){ i & 1 ? SIZE : 0, i & 2 ? SIZE : 0, 0.5f, 0.5f, 0.5f, 0.75f, 0.75f };
        indices[i] = i;
    }
    static const float matrix[16] = { 2.0f / SIZE, 0, 0, 0, 0, -2.0f / SIZE, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1 };

    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        const format_case *const c = &cases[i];
        SceGxmTexture texture;
        make_texture(&texture, c);
        // The bits of a texel fit into one register, only F32F32 needs two
        const int registers[READS] = { c->components, (c->components + 1) / 2, c->blocks || c->bytes <= 4 ? 1 : 2 };
        for (int read = 0; read < READS; read++) {
            if ((c->reads & 1 << read) == 0)
                continue;
            for (int j = 0; j < SIZE * SIZE * 2; j++)
                pixels[j] = 0;
            check("begin the scene", render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE));
            sceGxmSetVertexProgram(render_context, vertex_program);
            sceGxmSetFragmentProgram(render_context, programs[read][registers[read]].program);
            void *uniforms;
            check("reserve the uniforms", sceGxmReserveVertexDefaultUniformBuffer(render_context, &uniforms));
            check("set the uniforms", sceGxmSetUniformDataF(uniforms, transform, 0, 16, matrix));
            check("set the texture", sceGxmSetFragmentTexture(render_context, 0, &texture));
            check("set the vertices", sceGxmSetVertexStream(render_context, 0, vertices));
            check("draw", sceGxmDraw(render_context, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16,
                                     indices, 4));
            check("end the scene", render_end_surface());
            // Of a half only the lower 16 bits count, the others belong to the next component
            const unsigned int mask = read == HALVES ? 0xFFFF : 0xFFFFFFFF;
            int same = 0;
            for (int j = 0; j < SIZE * SIZE; j++)
                same += (pixels[j * 2] & mask) == (pixels[0] & mask) && pixels[j * 2 + 1] == pixels[1];
            char line[160];
            int length = sceClibSnprintf(line, sizeof(line), "%s, %s: ", c->name, read_names[read]);
            if (read == BITS)
                length += sceClibSnprintf(line + length, sizeof(line) - length, "0x%08X", pixels[0]);
            else
                length += sceClibSnprintf(line + length, sizeof(line) - length, "%d",
                                          to_hundredths(pixels[0] & mask, read == HALVES));
            if (registers[read] % 2 == 0)
                length += sceClibSnprintf(line + length, sizeof(line) - length, ", then 0x%08X", pixels[1]);
            length += sceClibSnprintf(line + length, sizeof(line) - length, ", %d pixels\n", same);
            test_output(line, length);
        }
    }
    test_exit();
    return 0;
}
