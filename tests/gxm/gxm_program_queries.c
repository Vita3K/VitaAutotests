// What libgxm tells about compiled shaders, with the nine that the render tests draw with. All of it is in the header
// of a shader, so no patcher and no scene is needed, only sceGxmInitialize. The test prints:
// - for each shader its check, type, size, the size of its default uniform buffer, whether it uses discard, depth
//   replace, sprite coordinates, native color and the color of the surface, the outputs of a vertex program and the
//   inputs of a fragment program as bits, and the type and number of components of the color a fragment program writes
// - for each of its parameters all that can be asked about it
// - parameters found by their name and by their semantic
// - which shaders are equivalent
// - the result of the check of something that isn't a shader
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>

#include "render.h"
#include "test.h"

// vitasdk has stubs for them but no prototypes
int sceGxmProgramGetOutputRegisterFormat(const SceGxmProgram *program, SceGxmParameterType *type,
                                         unsigned int *component_count);
unsigned int sceGxmProgramGetVertexProgramOutputs(const SceGxmProgram *program);
unsigned int sceGxmProgramGetFragmentProgramInputs(const SceGxmProgram *program);
SceBool sceGxmProgramIsNativeColorUsed(const SceGxmProgram *program);
SceBool sceGxmProgramIsFragColorUsed(const SceGxmProgram *program);
SceBool sceGxmProgramIsEquivalent(const SceGxmProgram *a, const SceGxmProgram *b);
SceBool sceGxmProgramParameterIsRegFormat(const SceGxmProgram *program, const SceGxmProgramParameter *parameter);

#define PROGRAMS 9
#define NOT_FOUND 0xFFFFFFFFu

static const struct program {
    const char *name;
    const SceGxmProgram *const *program;
} programs[PROGRAMS] = {
    { "clear_v", &clear_v_gxp },     { "clear_f", &clear_f_gxp },     { "color_v", &color_v_gxp },
    { "color_f", &color_f_gxp },     { "texture_v", &texture_v_gxp }, { "texture_f", &texture_f_gxp },
    { "discard_f", &discard_f_gxp }, { "value_v", &value_v_gxp },     { "value_f", &value_f_gxp },
};

static char line[256];
static int length;

#define ADD(...) length += sceClibSnprintf(line + length, sizeof(line) - length, __VA_ARGS__)

static void end_line(void) {
    ADD("\n");
    test_output(line, length);
    length = 0;
}

static void print_program(const char *name, const SceGxmProgram *program) {
    ADD("%s: check %X, type %d, size %u", name, (unsigned int)sceGxmProgramCheck(program),
        (int)sceGxmProgramGetType(program), sceGxmProgramGetSize(program));
    ADD(", parameters %u", sceGxmProgramGetParameterCount(program));
    ADD(", default uniform buffer %u", sceGxmProgramGetDefaultUniformBufferSize(program));
    end_line();

    ADD("%s uses: discard %d, depth replace %d", name, sceGxmProgramIsDiscardUsed(program) != 0,
        sceGxmProgramIsDepthReplaceUsed(program) != 0);
    ADD(", sprite coordinates %d", sceGxmProgramIsSpriteCoordUsed(program) != 0);
    ADD(", native color %d", sceGxmProgramIsNativeColorUsed(program) != 0);
    ADD(", surface color %d", sceGxmProgramIsFragColorUsed(program) != 0);
    end_line();

    SceGxmParameterType type = 0xF;
    unsigned int components = 0xF;
    const int result = sceGxmProgramGetOutputRegisterFormat(program, &type, &components);
    ADD("%s: outputs %X, inputs %X", name, sceGxmProgramGetVertexProgramOutputs(program),
        sceGxmProgramGetFragmentProgramInputs(program));
    ADD(", output register %X, type %X, components %X", (unsigned int)result, (unsigned int)type, components);
    end_line();
}

static void print_parameters(const char *name, const SceGxmProgram *program) {
    const unsigned int count = sceGxmProgramGetParameterCount(program);
    for (unsigned int i = 0; i < count; i++) {
        const SceGxmProgramParameter *parameter = sceGxmProgramGetParameter(program, i);
        ADD("%s parameter %u: index %u, name %s", name, i, sceGxmProgramParameterGetIndex(program, parameter),
            sceGxmProgramParameterGetName(parameter));
        ADD(", category %d, type %d", (int)sceGxmProgramParameterGetCategory(parameter),
            (int)sceGxmProgramParameterGetType(parameter));
        ADD(", components %u, array %u", sceGxmProgramParameterGetComponentCount(parameter),
            sceGxmProgramParameterGetArraySize(parameter));
        ADD(", container %u, resource %u", sceGxmProgramParameterGetContainerIndex(parameter),
            sceGxmProgramParameterGetResourceIndex(parameter));
        end_line();
        ADD("%s parameter %u: semantic %d %u", name, i, (int)sceGxmProgramParameterGetSemantic(parameter),
            sceGxmProgramParameterGetSemanticIndex(parameter));
        ADD(", register format %d", sceGxmProgramParameterIsRegFormat(program, parameter) != 0);
        ADD(", cube %d", sceGxmProgramParameterIsSamplerCube(parameter) != 0);
        end_line();
    }
    ADD("%s: a parameter after the last is NULL: %d", name, sceGxmProgramGetParameter(program, count) == NULL);
    end_line();
}

static unsigned int index_of(const SceGxmProgram *program, const SceGxmProgramParameter *parameter) {
    return parameter == NULL ? NOT_FOUND : sceGxmProgramParameterGetIndex(program, parameter);
}

static void print_finds(const char *name, const SceGxmProgram *program) {
    static const char *const names[] = { "aPosition", "aColor", "wvp", "tex", "wv", "WVP", "" };
    ADD("%s, found by name", name);
    for (int i = 0; i < (int)(sizeof(names) / sizeof(names[0])); i++)
        ADD(", '%s': %X", names[i], index_of(program, sceGxmProgramFindParameterByName(program, names[i])));
    ADD(", NULL: %X", index_of(program, sceGxmProgramFindParameterByName(program, NULL)));
    end_line();

    // None of the attributes has a semantic, and only attributes have one
    unsigned int found = 0;
    for (int semantic = 0; semantic <= SCE_GXM_PARAMETER_SEMANTIC_TEXCOORD; semantic++)
        if (sceGxmProgramFindParameterBySemantic(program, semantic, 0) != NULL)
            found |= 1u << semantic;
    ADD("%s, found by semantic: %X", name, found);
    end_line();
}

static void print_equivalent(void) {
    static unsigned char copy[0x400] __attribute__((aligned(16)));
    for (int i = 0; i < PROGRAMS; i++) {
        const SceGxmProgram *program = *programs[i].program;
        ADD("%s is equivalent to", programs[i].name);
        for (int j = 0; j < PROGRAMS; j++)
            ADD(" %d", sceGxmProgramIsEquivalent(program, *programs[j].program) != 0);
        sceClibMemcpy(copy, program, sceGxmProgramGetSize(program));
        ADD(", to a copy %d", sceGxmProgramIsEquivalent(program, (const SceGxmProgram *)copy) != 0);
        end_line();
    }
}

static void print_checks(void) {
    static unsigned char copy[0x400] __attribute__((aligned(16)));
    const unsigned int size = sceGxmProgramGetSize(color_f_gxp);
    PRINT("check NULL", sceGxmProgramCheck(NULL));
    sceClibMemcpy(copy + 2, color_f_gxp, size);
    PRINT("check a shader at an address that isn't a multiple of 4",
          sceGxmProgramCheck((const SceGxmProgram *)(copy + 2)));
    sceClibMemcpy(copy + 4, color_f_gxp, size);
    PRINT("check a shader at an address that is only a multiple of 4",
          sceGxmProgramCheck((const SceGxmProgram *)(copy + 4)));
    sceClibMemset(copy, 0, sizeof(copy));
    PRINT("check memory with zeros", sceGxmProgramCheck((const SceGxmProgram *)copy));
}

static void display_callback(const void *callback_data) {
    (void)callback_data;
}

int main(void) {
    SceGxmInitializeParams init = { 0 };
    init.displayQueueMaxPendingCount = 2;
    init.displayQueueCallback = display_callback;
    init.displayQueueCallbackDataSize = 4;
    init.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
    PRINT("initialize libgxm", sceGxmInitialize(&init));

    for (int i = 0; i < PROGRAMS; i++) {
        const SceGxmProgram *program = *programs[i].program;
        print_program(programs[i].name, program);
        print_parameters(programs[i].name, program);
        print_finds(programs[i].name, program);
    }
    print_equivalent();
    print_checks();
    test_exit();
    return 0;
}
