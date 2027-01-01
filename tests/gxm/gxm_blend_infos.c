// Which blend infos sceGxmShaderPatcherCreateFragmentProgram takes, and which kind of program each one makes.
//
// MIN and MAX only go with the factors ONE. Other factors are refused with 0x805B0003, like values that don't exist.
// The factors of a part with the function NONE aren't checked when all four channels are written and the other part
// doesn't blend either. A program that needs the color of the surface is translucent, and when it leaves the surface
// as it is, it's disabled. A program that discards has a type of its own, and is always enabled.
//
// Each character of a line is one program. In the lines with the factors of the draw it's for one factor of the
// surface each, from ZERO to DST_ALPHA_SATURATE, and in the ones with masks for one mask each, from 0 to 15.
//   o t x  opaque, translucent, or discards
//   O T X  the same, but disabled
//   -      refused with 0x805B0003
//   ?      anything else
// Nothing is drawn.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>

#include "render.h"
#include "test.h"

#define FUNCTIONS 6
#define FACTORS 12
#define MASKS 16
#define VALUES_IN_FOUR_BITS 16
#define REFUSED 0x805B0003u

// vitasdk has no declarations of these
SceGxmPassType sceGxmFragmentProgramGetPassType(const SceGxmFragmentProgram *program);
SceBool sceGxmFragmentProgramIsEnabled(const SceGxmFragmentProgram *program);

// The fields of a blend info in the same order, so that they can be set by number
enum field { MASK, COLOR_FUNC, ALPHA_FUNC, COLOR_SRC, COLOR_DST, ALPHA_SRC, ALPHA_DST, FIELDS };

typedef struct blend {
    unsigned int fields[FIELDS];
} blend;

enum part { COLOR, ALPHA, BOTH };

static const char *const part_names[] = { "color", "alpha", "both" };
static const char *const function_names[FUNCTIONS] = { "NONE", "ADD", "SUBTRACT", "REVERSE_SUBTRACT", "MIN", "MAX" };
static const char *const factor_names[FACTORS] = {
    "ZERO",
    "ONE",
    "SRC_COLOR",
    "ONE_MINUS_SRC_COLOR",
    "SRC_ALPHA",
    "ONE_MINUS_SRC_ALPHA",
    "DST_COLOR",
    "ONE_MINUS_DST_COLOR",
    "DST_ALPHA",
    "ONE_MINUS_DST_ALPHA",
    "SRC_ALPHA_SATURATE",
    "DST_ALPHA_SATURATE",
};

static int discards;

// Writes all four channels without blending
static blend no_blend(void) {
    const blend none = { { SCE_GXM_COLOR_MASK_ALL, SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FUNC_NONE,
                           SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE,
                           SCE_GXM_BLEND_FACTOR_ZERO } };
    return none;
}

static void set_part(blend *blend, enum part part, SceGxmBlendFunc func, unsigned int src, unsigned int dst) {
    if (part != ALPHA) {
        blend->fields[COLOR_FUNC] = func;
        blend->fields[COLOR_SRC] = src;
        blend->fields[COLOR_DST] = dst;
    }
    if (part != COLOR) {
        blend->fields[ALPHA_FUNC] = func;
        blend->fields[ALPHA_SRC] = src;
        blend->fields[ALPHA_DST] = dst;
    }
}

// Makes the program, gives it back and returns its character
static char kind_of(const blend *blend) {
    const unsigned int *const fields = blend->fields;
    const SceGxmBlendInfo info = { fields[MASK],      fields[COLOR_FUNC], fields[ALPHA_FUNC], fields[COLOR_SRC],
                                   fields[COLOR_DST], fields[ALPHA_SRC],  fields[ALPHA_DST] };
    const SceGxmOutputRegisterFormat output = SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4;
    int error = 0;
    SceGxmFragmentProgram *const program = discards ? render_discard_program_output(&info, output, &error)
                                                    : render_color_program_output(&info, output, &error);
    if (program == NULL)
        return (unsigned int)error == REFUSED ? '-' : '?';
    const SceGxmPassType type = sceGxmFragmentProgramGetPassType(program);
    const int enabled = sceGxmFragmentProgramIsEnabled(program);
    if (render_release_program(program) != 0)
        return '?';
    switch (type) {
    case SCE_GXM_PASS_TYPE_OPAQUE: return enabled ? 'o' : 'O';
    case SCE_GXM_PASS_TYPE_TRANSLUCENT: return enabled ? 't' : 'T';
    case SCE_GXM_PASS_TYPE_DISCARD: return enabled ? 'x' : 'X';
    default: return '?';
    }
}

// Prints a line with one program for each value of a field
static void print_values(const char *name, blend blend, enum field field, unsigned int first, unsigned int count) {
    char kinds[MASKS + 1];
    for (unsigned int i = 0; i < count; i++) {
        blend.fields[field] = first + i;
        kinds[i] = kind_of(&blend);
    }
    kinds[count] = '\0';
    char line[128];
    test_output(line, sceClibSnprintf(line, sizeof(line), "%s: %s\n", name, kinds));
}

// All factors of a function. The other part isn't blended
static void print_factors(enum part part, SceGxmBlendFunc func) {
    for (unsigned int src = 0; src < FACTORS; src++) {
        char kinds[FACTORS + 1];
        for (unsigned int dst = 0; dst < FACTORS; dst++) {
            blend blend = no_blend();
            set_part(&blend, part, func, src, dst);
            kinds[dst] = kind_of(&blend);
        }
        kinds[FACTORS] = '\0';
        char line[128];
        test_output(line, sceClibSnprintf(line, sizeof(line), "%s, %s, %s: %s\n", part_names[part],
                                          function_names[func], factor_names[src], kinds));
    }
}

// The 16 masks, from no channel to all of them, where the lowest bit is for alpha
static void print_masks(void) {
    static const struct {
        const char *name;
        enum part part;
        SceGxmBlendFunc func;
        SceGxmBlendFactor src, dst;
    } rows[] = {
        { "not blended", BOTH, SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ZERO },
        { "the same with ADD", BOTH, SCE_GXM_BLEND_FUNC_ADD, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ZERO },
        { "squared", BOTH, SCE_GXM_BLEND_FUNC_ADD, SCE_GXM_BLEND_FACTOR_SRC_COLOR, SCE_GXM_BLEND_FACTOR_ZERO },
        { "added", BOTH, SCE_GXM_BLEND_FUNC_ADD, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ONE },
        { "the smallest", BOTH, SCE_GXM_BLEND_FUNC_MIN, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ONE },
        { "kept", BOTH, SCE_GXM_BLEND_FUNC_ADD, SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE },
        { "only the color is kept", COLOR, SCE_GXM_BLEND_FUNC_ADD, SCE_GXM_BLEND_FACTOR_ZERO,
          SCE_GXM_BLEND_FACTOR_ONE },
        { "only alpha is kept", ALPHA, SCE_GXM_BLEND_FUNC_ADD, SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE },
    };
    for (unsigned int i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
        blend blend = no_blend();
        set_part(&blend, rows[i].part, rows[i].func, rows[i].src, rows[i].dst);
        char name[64];
        sceClibSnprintf(name, sizeof(name), "%smasks, %s", discards ? "discards, " : "", rows[i].name);
        print_values(name, blend, MASK, 0, MASKS);
    }
}

// Values that don't exist, one field at a time
static void print_missing_values(void) {
    static const char *const names[FIELDS] = { NULL, "color function", "alpha function", "color source factor",
                                               "color surface factor", "alpha source factor", "alpha surface factor" };
    blend added = no_blend(), only_red = no_blend();
    set_part(&added, BOTH, SCE_GXM_BLEND_FUNC_ADD, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ONE);
    only_red.fields[MASK] = SCE_GXM_COLOR_MASK_R;
    for (int bit = 4; bit < 8; bit++) {
        char name[64];
        sceClibSnprintf(name, sizeof(name), "mask 0x%02X, not blended and added", 1 << bit);
        blend row[2] = { no_blend(), added };
        row[0].fields[MASK] = row[1].fields[MASK] = 1 << bit;
        const char kinds[] = { kind_of(&row[0]), kind_of(&row[1]), '\0' };
        char line[128];
        test_output(line, sceClibSnprintf(line, sizeof(line), "%s: %s\n", name, kinds));
    }
    for (int field = COLOR_FUNC; field < FIELDS; field++) {
        const unsigned int first = field <= ALPHA_FUNC ? FUNCTIONS : FACTORS;
        char name[64];
        sceClibSnprintf(name, sizeof(name), "%s from %u on, added", names[field], first);
        print_values(name, added, field, first, VALUES_IN_FOUR_BITS - first);
        if (field <= ALPHA_FUNC)
            continue;
        sceClibSnprintf(name, sizeof(name), "%s from %u on, not blended", names[field], first);
        print_values(name, no_blend(), field, first, VALUES_IN_FOUR_BITS - first);
        sceClibSnprintf(name, sizeof(name), "%s from %u on, not blended, only red", names[field], first);
        print_values(name, only_red, field, first, VALUES_IN_FOUR_BITS - first);
        const int is_color = field == COLOR_SRC || field == COLOR_DST;
        blend other_added = no_blend();
        set_part(&other_added, is_color ? ALPHA : COLOR, SCE_GXM_BLEND_FUNC_ADD, SCE_GXM_BLEND_FACTOR_ONE,
                 SCE_GXM_BLEND_FACTOR_ONE);
        sceClibSnprintf(name, sizeof(name), "%s from %u on, only %s added", names[field], first,
                        is_color ? "alpha" : "the color");
        print_values(name, other_added, field, first, VALUES_IN_FOUR_BITS - first);
    }
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    for (int part = COLOR; part <= BOTH; part++)
        for (int func = 0; func < FUNCTIONS; func++)
            print_factors(part, func);
    print_masks();
    print_missing_values();
    discards = 1;
    print_masks();
    test_exit();
    return 0;
}
