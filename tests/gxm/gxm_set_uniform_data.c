// What sceGxmSetUniformDataF writes for each type of a uniform, for one vector and for arrays.
//
// The elements of an array start at 32 bit boundaries, and vectors of floats and halves at 64 bit ones. The call writes
// only the components and leaves the gaps between the elements as they are.
//
// A line has the bytes from the start of the uniform on, in groups of four. Those that the call didn't write are "--".
// The first two parts write whole uniforms with 1.75, 2.75, 3.75 and so on, the third one writes parts of arrays, and
// the fourth one has numbers that most of the types can't hold, with NaN and infinity. The last part has the calls that
// give an error and write nothing. The parameters are made by the test and are no part of a program.
#include <math.h>
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <string.h>

#include "test.h"

#define COUNT(array) (int)(sizeof(array) / sizeof((array)[0]))

// A parameter as it is in a program
typedef struct parameter {
    int name;
    // Four bits each for the category, the type, the components of a vector and the uniform buffer, the lowest first
    unsigned short kind;
    unsigned char semantic, semantic_index;
    unsigned int array_size;
    // In units of 4 bytes
    unsigned int resource_index;
} parameter;

static const struct {
    const char *name;
    SceGxmParameterType type;
} types[] = {
    { "F32", SCE_GXM_PARAMETER_TYPE_F32 }, { "F16", SCE_GXM_PARAMETER_TYPE_F16 }, { "U32", SCE_GXM_PARAMETER_TYPE_U32 },
    { "S32", SCE_GXM_PARAMETER_TYPE_S32 }, { "U16", SCE_GXM_PARAMETER_TYPE_U16 }, { "S16", SCE_GXM_PARAMETER_TYPE_S16 },
    { "U8", SCE_GXM_PARAMETER_TYPE_U8 },   { "S8", SCE_GXM_PARAMETER_TYPE_S8 },
};

// A NaN with some of the bits set that a half has too
#define NAN_WITH_BITS __builtin_nanf("0x12000")

#define RESOURCE_INDEX 2
#define VALUES 16
// The largest uniform of this test has 48 bytes. A call that writes too much still stays in the buffer.
#define SHOWN 64
#define BUFFER 1024

static float values[VALUES];
static char line[256];
static int length;

#define ADD(...) length += sceClibSnprintf(line + length, sizeof(line) - length, __VA_ARGS__)

static void end_line(void) {
    ADD("\n");
    test_output(line, length);
    length = 0;
}

static parameter make_parameter(int category, int type, int components, unsigned int array_size) {
    return (parameter){ .kind = category | type << 4 | components << 8,
                        .array_size = array_size,
                        .resource_index = RESOURCE_INDEX };
}

// Makes the call with two buffers that have other bytes before it, and adds its result and what it wrote to the line
static void write_values(const parameter *p, unsigned int offset, unsigned int count, const float *source) {
    static unsigned char buffers[2][BUFFER] __attribute__((aligned(16)));
    int result = 0;
    for (int i = 0; i < 2; i++) {
        memset(buffers[i], i == 0 ? 0xAA : 0x55, sizeof(buffers[i]));
        result = sceGxmSetUniformDataF(buffers[i], (const SceGxmProgramParameter *)p, offset, count, source);
    }
    if (result != 0)
        ADD(" 0x%08X", (unsigned int)result);
    int written[BUFFER], last = -1;
    for (int i = 0; i < BUFFER; i++) {
        written[i] = buffers[0][i] != 0xAA || buffers[1][i] != 0x55;
        if (written[i])
            last = i;
    }
    const int start = RESOURCE_INDEX * 4;
    int before = 0;
    for (int i = 0; i < start; i++)
        before += written[i];
    if (before != 0)
        ADD(" wrote %d bytes before the uniform", before);
    if (last < start)
        ADD(" nothing");
    if (last >= start + SHOWN) {
        ADD(" wrote %d bytes", last + 1 - start);
        last = start + SHOWN - 1;
    }
    for (int i = start; i <= (last | 3) && last >= start; i++) {
        if (i % 4 == 0)
            ADD(" ");
        if (written[i])
            ADD("%02X", buffers[0][i]);
        else
            ADD("--");
    }
}

static void whole_uniforms(unsigned int array_size) {
    for (int t = 0; t < COUNT(types); t++) {
        for (int components = 1; components <= 4; components++) {
            const parameter p =
                make_parameter(SCE_GXM_PARAMETER_CATEGORY_UNIFORM, types[t].type, components, array_size);
            if (array_size == 1)
                ADD("%s, %d:", types[t].name, components);
            else
                ADD("%s, %d x %d:", types[t].name, array_size, components);
            write_values(&p, 0, components * array_size, values);
            end_line();
        }
    }
}

static void parts_of_arrays(void) {
    static const struct {
        int components, offset, count;
    } parts[] = {
        // From the middle of a vector on, up to the middle of a vector, both, a whole one, and the last component
        { 3, 1, 5 }, { 3, 2, 7 }, { 3, 0, 4 }, { 3, 0, 8 }, { 3, 1, 1 },  { 3, 2, 3 }, { 3, 3, 3 }, { 3, 8, 1 },
        { 4, 1, 7 }, { 4, 0, 5 }, { 4, 6, 4 }, { 2, 1, 4 }, { 2, 3, 2 },  { 1, 1, 2 }, { 1, 2, 1 },
        // Nothing, also at the end
        { 3, 0, 0 }, { 3, 9, 0 },
    };
    static const int part_types[] = { 0, 1, 2, 5, 6 };
    for (int t = 0; t < COUNT(part_types); t++) {
        for (int i = 0; i < COUNT(parts); i++) {
            const parameter p = make_parameter(SCE_GXM_PARAMETER_CATEGORY_UNIFORM, types[part_types[t]].type,
                                               parts[i].components, 3);
            ADD("%s, 3 x %d, %d from %d:", types[part_types[t]].name, parts[i].components, parts[i].count,
                parts[i].offset);
            write_values(&p, parts[i].offset, parts[i].count, values);
            end_line();
        }
    }
}

static void numbers(void) {
    // Floats are copied bit by bit, also a NaN and numbers that are too small for a normal float
    static const float floats[] = { NAN_WITH_BITS, -NAN_WITH_BITS, 1e-40f, -1e-40f, INFINITY, -INFINITY, -0.0f };
    // Fractions are cut. The 32 bit integer is clamped, and smaller types get the lower bits of it. NaN becomes 0.
    static const float integers[] = { 0.99f, -0.99f, -1, -1.75f, 127, 128, 200, 255.5f, 256, 300, -128, -129, 32768,
                                      65535, 65536, 70000, -32769, 3e9f, 4.5e9f, -3e9f, 1e20f, -1e20f, 16777216, NAN,
                                      -NAN, INFINITY, -INFINITY };
    // Halves are rounded to the nearest one, to an even one in the middle, and become infinite from 65520 on. Every NaN
    // becomes the same positive one.
    static const float halves[] = { 0.1f, 1.0f / 3, -2.0f / 3, 2049, 2051, 65504, 65519, 65520, -65520, 1e10f, -1e10f,
                                    0x1p-14f, 0x1p-24f, 0x1p-25f, 0x1.8p-25f, 0x1p-30f, 0x1.8p-24f, -0.0f, INFINITY,
                                    -INFINITY, NAN, -NAN, NAN_WITH_BITS };
    for (int t = 0; t < COUNT(types); t++) {
        const float *list = integers;
        int count = COUNT(integers);
        if (types[t].type == SCE_GXM_PARAMETER_TYPE_F32) {
            list = floats;
            count = COUNT(floats);
        } else if (types[t].type == SCE_GXM_PARAMETER_TYPE_F16) {
            list = halves;
            count = COUNT(halves);
        }
        const parameter p = make_parameter(SCE_GXM_PARAMETER_CATEGORY_UNIFORM, types[t].type, 4, 1);
        for (int first = 0; first < count; first += 4) {
            const int n = count - first < 4 ? count - first : 4;
            ADD("%s, numbers %d to %d:", types[t].name, first, first + n - 1);
            write_values(&p, 0, n, &list[first]);
            end_line();
        }
    }
}

static void errors(void) {
    static const struct {
        const char *name;
        int category, type, components, array_size, offset, count;
    } cases[] = {
        { "one component too many", 1, 0, 3, 1, 0, 4 },
        { "one too many from the middle", 1, 0, 3, 1, 2, 2 },
        { "one too many for an array", 1, 1, 3, 3, 0, 10 },
        { "starts after the end", 1, 0, 4, 2, 9, 0 },
        { "an attribute", 0, 0, 4, 1, 0, 4 },
        { "a sampler", 2, 0, 4, 1, 0, 4 },
        { "an auxiliary surface", 3, 0, 4, 1, 0, 4 },
        { "a uniform buffer", 4, 0, 4, 1, 0, 4 },
        { "type C10", 1, 2, 4, 1, 0, 4 },
        { "type C10 and one too many", 1, 2, 4, 1, 0, 5 },
        { "type C10 and no component", 1, 2, 4, 1, 0, 0 },
        { "an aggregate", 1, 9, 4, 1, 0, 4 },
    };
    for (int i = 0; i < COUNT(cases); i++) {
        const parameter p =
            make_parameter(cases[i].category, cases[i].type, cases[i].components, cases[i].array_size);
        ADD("%s:", cases[i].name);
        write_values(&p, cases[i].offset, cases[i].count, values);
        end_line();
    }
    const parameter uniform = make_parameter(SCE_GXM_PARAMETER_CATEGORY_UNIFORM, SCE_GXM_PARAMETER_TYPE_F32, 4, 1);
    const parameter sampler = make_parameter(SCE_GXM_PARAMETER_CATEGORY_SAMPLER, SCE_GXM_PARAMETER_TYPE_F32, 4, 1);
    static float buffer[8];
    PRINT("no buffer", sceGxmSetUniformDataF(NULL, (const SceGxmProgramParameter *)&uniform, 0, 4, values));
    PRINT("no values", sceGxmSetUniformDataF(buffer, (const SceGxmProgramParameter *)&uniform, 0, 4, NULL));
    PRINT("no values and none to write",
          sceGxmSetUniformDataF(buffer, (const SceGxmProgramParameter *)&uniform, 0, 0, NULL));
    PRINT("no buffer and a sampler",
          sceGxmSetUniformDataF(NULL, (const SceGxmProgramParameter *)&sampler, 0, 4, values));
}

int main(void) {
    for (int i = 0; i < VALUES; i++)
        values[i] = i + 1.75f;
    // The getters agree with how the test makes a parameter
    const parameter p = make_parameter(SCE_GXM_PARAMETER_CATEGORY_UNIFORM, SCE_GXM_PARAMETER_TYPE_S16, 3, 5);
    const SceGxmProgramParameter *const made = (const SceGxmProgramParameter *)&p;
    PRINT("category", sceGxmProgramParameterGetCategory(made));
    PRINT("type", sceGxmProgramParameterGetType(made));
    PRINT("components", sceGxmProgramParameterGetComponentCount(made));
    PRINT("array size", sceGxmProgramParameterGetArraySize(made));
    PRINT("resource index", sceGxmProgramParameterGetResourceIndex(made));
    whole_uniforms(1);
    whole_uniforms(3);
    parts_of_arrays();
    numbers();
    errors();
    test_exit();
    return 0;
}
