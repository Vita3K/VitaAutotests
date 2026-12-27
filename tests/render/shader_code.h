// Fragment programs made of a few instructions of the GPU, for what a shader compiler gives no control over. Most are
// color_f with other instructions, for the color vertex program. Such a program starts with the four parts of the
// vertex color in pa0 to pa3 as floats, may only use these registers, and its color is what it leaves in pa0 and pa1.
// shader_texture() makes the others, texture_f with another texture read.
#pragma once

#include <psp2/gxm.h>
#include <string.h>

#include "render.h"

#define SHADER_CODE_MAX 16

// Where the program header has its size, its count of instructions, and the offset of the first one from that field
#define SHADER_SIZE 0x8
#define SHADER_COUNT 0x3C
#define SHADER_CODE_OFFSET 0x40

typedef struct shader_code {
    unsigned char program[512] __attribute__((aligned(16)));
    int count;
    unsigned long long code[SHADER_CODE_MAX];
} shader_code;

// Starts a program with the first instruction of color_f, which only starts its phase
static inline void shader_begin(shader_code *shader) {
    unsigned int offset;
    memcpy(&offset, (const unsigned char *)color_f_gxp + SHADER_CODE_OFFSET, sizeof(offset));
    memcpy(&shader->code[0], (const unsigned char *)color_f_gxp + SHADER_CODE_OFFSET + offset, sizeof(shader->code[0]));
    shader->count = 1;
}

static inline void shader_add(shader_code *shader, unsigned long long instruction) {
    shader->code[shader->count++] = instruction;
}

// pa[reg] = value. An AND with 0, then an OR with each half of the value.
static inline void shader_load(shader_code *shader, int reg, unsigned int value) {
    const unsigned long long registers = ((unsigned long long)reg << 21) | ((unsigned long long)reg << 7);
    shader_add(shader, 0x50810002A0000000ull | registers);
    for (int half = 0; half < 2; half++) {
        const unsigned long long bits = half ? value >> 16 : value & 0xFFFF;
        shader_add(shader, 0x5081000AA0000000ull | registers | ((unsigned long long)(half * 16) << 38) |
                               ((bits >> 14) << 36) | (((bits >> 7) & 0x7F) << 14) | (bits & 0x7F));
    }
}

// Writes the program with its instructions into shader->program
static inline void shader_make(shader_code *shader) {
    const unsigned int start = (sceGxmProgramGetSize(color_f_gxp) + 15) & ~15u;
    const unsigned int size = start + shader->count * sizeof(shader->code[0]);
    const unsigned int offset = start - SHADER_CODE_OFFSET;
    memset(shader->program, 0, sizeof(shader->program));
    memcpy(shader->program, color_f_gxp, sceGxmProgramGetSize(color_f_gxp));
    memcpy(shader->program + start, shader->code, shader->count * sizeof(shader->code[0]));
    memcpy(shader->program + SHADER_SIZE, &size, sizeof(size));
    memcpy(shader->program + SHADER_COUNT, &shader->count, sizeof(shader->count));
    memcpy(shader->program + SHADER_CODE_OFFSET, &offset, sizeof(offset));
}

// Makes the program. shader has to stay in memory. Returns NULL and sets *error when it can't be made.
static inline SceGxmFragmentProgram *shader_end(shader_code *shader, SceGxmOutputRegisterFormat output, int *error) {
    shader_make(shader);
    return render_color_program_from((const SceGxmProgram *)shader->program, output, error);
}

// How a shader reads a texture: each component as a 32 bit float, or as it is in memory
typedef enum shader_read {
    SHADER_READ_FLOAT,
    SHADER_READ_BITS,
} shader_read;

// Where the header of texture_f has the size of its texture read in registers and what it reads, 4 half floats
#define SHADER_READ_SIZE 0xB4
#define SHADER_READ_TYPE 0xB8

// texture_f with another read, for the texture vertex program. With a HALF4 output an F16F16F16F16 surface gets the
// first 64 bits of what it reads as they are. Returns NULL and sets *error when it can't be made.
static inline SceGxmFragmentProgram *shader_texture(shader_code *shader, shader_read read, int *error) {
    const unsigned int size = 0xC0, type = read == SHADER_READ_FLOAT ? 0x30 : 0;
    memcpy(shader->program, texture_f_gxp, sceGxmProgramGetSize(texture_f_gxp));
    memcpy(shader->program + SHADER_READ_SIZE, &size, sizeof(size));
    memcpy(shader->program + SHADER_READ_TYPE, &type, sizeof(type));
    return render_texture_program_from((const SceGxmProgram *)shader->program, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4,
                                       error);
}
