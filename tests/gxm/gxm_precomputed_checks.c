// The checks of the functions for precomputed states and draws.
//
// A uniform buffer, a texture or a vertex stream that the program doesn't use is accepted and ignored. A
// state knows its default uniform buffer even if its program has no uniforms, and has none at first. The
// memory of each state and draw is filled with one byte, and what is behind the size that the library asks
// for has to stay that way. Vertex programs can't read YUV textures or textures with a palette, so the
// setter of the context refuses them too. The older one, _sceGxmSetVertexTexture, takes a palette.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>

#include "render.h"
#include "test.h"

#define GUARD 256
#define FILL 0xCD
#define TOO_MANY 16

int _sceGxmSetVertexTexture(SceGxmContext *context, unsigned int index, const SceGxmTexture *texture);

// These return an error too, which the headers don't declare
static int (*const set_vertex_uniforms)(SceGxmPrecomputedVertexState *, void *) =
    (void *)sceGxmPrecomputedVertexStateSetDefaultUniformBuffer;
static int (*const set_fragment_uniforms)(SceGxmPrecomputedFragmentState *, void *) =
    (void *)sceGxmPrecomputedFragmentStateSetDefaultUniformBuffer;
static int (*const set_parameters)(SceGxmPrecomputedDraw *, SceGxmPrimitiveType, SceGxmIndexFormat, const void *,
                                   unsigned int) = (void *)sceGxmPrecomputedDrawSetParams;
static int (*const set_instances)(SceGxmPrecomputedDraw *, SceGxmPrimitiveType, SceGxmIndexFormat, const void *,
                                  unsigned int, unsigned int) = (void *)sceGxmPrecomputedDrawSetParamsInstanced;

static SceGxmVertexProgram *vertex_program;
static SceGxmFragmentProgram *textured, *colored, *mask_update;
static SceGxmTexture color_texture, palette_texture, yuv_texture;
static void *uniforms;

// Memory for a state or a draw, with GUARD bytes behind it
static unsigned char *fill_memory(unsigned int size) {
    unsigned char *const memory = render_texture_memory(size + GUARD);
    if (memory == NULL) {
        PRINT("no memory left", -1);
        test_exit();
    }
    sceClibMemset(memory, FILL, size + GUARD);
    return memory;
}

static void check_guard(const char *what, const unsigned char *memory, unsigned int size) {
    int changed = 0;
    for (unsigned int i = size; i < size + GUARD; i++)
        changed += memory[i] != FILL;
    PRINTF(changed, "%s, bytes changed behind its memory", what);
}

static int same(const void *buffer, const void *expected) {
    return buffer == expected;
}

static void check_vertex_state(void) {
    SceGxmPrecomputedVertexState state;
    sceClibMemset(&state, FILL, sizeof(state));
    const unsigned int size = sceGxmGetPrecomputedVertexStateSize(vertex_program);
    unsigned char *const memory = fill_memory(size);
    PRINT("vertex state, init, no state", sceGxmPrecomputedVertexStateInit(NULL, vertex_program, memory));
    PRINT("vertex state, init, no program", sceGxmPrecomputedVertexStateInit(&state, NULL, memory));
    PRINT("vertex state, init, no memory", sceGxmPrecomputedVertexStateInit(&state, vertex_program, NULL));
    PRINT("vertex state, init, memory at 8", sceGxmPrecomputedVertexStateInit(&state, vertex_program, memory + 8));
    const int result = sceGxmPrecomputedVertexStateInit(&state, vertex_program, memory);
    PRINT("vertex state, init", result);
    if (result < 0)
        return;

    PRINT("vertex state, no default uniforms yet",
          same(sceGxmPrecomputedVertexStateGetDefaultUniformBuffer(&state), NULL));
    PRINT("vertex state, default uniforms, no state", set_vertex_uniforms(NULL, uniforms));
    PRINT("vertex state, default uniforms, no buffer", set_vertex_uniforms(&state, NULL));
    PRINT("vertex state, default uniforms", set_vertex_uniforms(&state, uniforms));
    PRINT("vertex state, default uniforms are set",
          same(sceGxmPrecomputedVertexStateGetDefaultUniformBuffer(&state), uniforms));

    PRINT("vertex state, buffer, no state", sceGxmPrecomputedVertexStateSetUniformBuffer(NULL, 0, uniforms));
    PRINT("vertex state, buffer, no buffer", sceGxmPrecomputedVertexStateSetUniformBuffer(&state, 0, NULL));
    PRINT("vertex state, buffer 14", sceGxmPrecomputedVertexStateSetUniformBuffer(&state, 14, uniforms));
    PRINT("vertex state, buffer 14, no buffer", sceGxmPrecomputedVertexStateSetUniformBuffer(&state, 14, NULL));
    PRINT("vertex state, buffer 13, unused", sceGxmPrecomputedVertexStateSetUniformBuffer(&state, 13, uniforms));
    const void *buffers[14];
    for (int i = 0; i < 14; i++)
        buffers[i] = uniforms;
    PRINT("vertex state, all buffers, no state", sceGxmPrecomputedVertexStateSetAllUniformBuffers(NULL, buffers));
    PRINT("vertex state, all buffers, no list", sceGxmPrecomputedVertexStateSetAllUniformBuffers(&state, NULL));
    PRINT("vertex state, all buffers", sceGxmPrecomputedVertexStateSetAllUniformBuffers(&state, buffers));

    PRINT("vertex state, texture, no state", sceGxmPrecomputedVertexStateSetTexture(NULL, 0, &color_texture));
    PRINT("vertex state, texture, no texture", sceGxmPrecomputedVertexStateSetTexture(&state, 0, NULL));
    PRINT("vertex state, texture 16", sceGxmPrecomputedVertexStateSetTexture(&state, TOO_MANY, &color_texture));
    PRINT("vertex state, texture 16, no texture", sceGxmPrecomputedVertexStateSetTexture(&state, TOO_MANY, NULL));
    PRINT("vertex state, texture 15, unused", sceGxmPrecomputedVertexStateSetTexture(&state, 15, &color_texture));
    PRINT("vertex state, texture with a palette",
          sceGxmPrecomputedVertexStateSetTexture(&state, 0, &palette_texture));
    PRINT("vertex state, YUV texture", sceGxmPrecomputedVertexStateSetTexture(&state, 0, &yuv_texture));
    PRINT("vertex state, texture 16 with a palette",
          sceGxmPrecomputedVertexStateSetTexture(&state, TOO_MANY, &palette_texture));
    SceGxmTexture textures[SCE_GXM_MAX_TEXTURE_UNITS];
    for (int i = 0; i < SCE_GXM_MAX_TEXTURE_UNITS; i++)
        textures[i] = color_texture;
    PRINT("vertex state, all textures, no state", sceGxmPrecomputedVertexStateSetAllTextures(NULL, textures));
    PRINT("vertex state, all textures, no list", sceGxmPrecomputedVertexStateSetAllTextures(&state, NULL));
    PRINT("vertex state, all textures", sceGxmPrecomputedVertexStateSetAllTextures(&state, textures));
    for (int i = 0; i < SCE_GXM_MAX_TEXTURE_UNITS; i++)
        textures[i] = palette_texture;
    PRINT("vertex state, all textures with a palette, unused",
          sceGxmPrecomputedVertexStateSetAllTextures(&state, textures));
    PRINT("vertex state, default uniforms are the same",
          same(sceGxmPrecomputedVertexStateGetDefaultUniformBuffer(&state), uniforms));
    check_guard("vertex state", memory, size);
}

static void check_fragment_state(const char *name, const SceGxmFragmentProgram *program) {
    SceGxmPrecomputedFragmentState state;
    sceClibMemset(&state, FILL, sizeof(state));
    const unsigned int size = sceGxmGetPrecomputedFragmentStateSize(program);
    unsigned char *const memory = fill_memory(size);
    PRINTF(sceGxmPrecomputedFragmentStateInit(NULL, program, memory), "%s, init, no state", name);
    PRINTF(sceGxmPrecomputedFragmentStateInit(&state, NULL, memory), "%s, init, no program", name);
    PRINTF(sceGxmPrecomputedFragmentStateInit(&state, program, NULL), "%s, init, no memory", name);
    PRINTF(sceGxmPrecomputedFragmentStateInit(&state, program, memory + 8), "%s, init, memory at 8", name);
    PRINTF(sceGxmPrecomputedFragmentStateInit(&state, mask_update, NULL), "%s, init, mask update program", name);
    const int result = sceGxmPrecomputedFragmentStateInit(&state, program, memory);
    PRINTF(result, "%s, init", name);
    if (result < 0)
        return;

    PRINTF(same(sceGxmPrecomputedFragmentStateGetDefaultUniformBuffer(&state), NULL),
           "%s, no default uniforms yet", name);
    PRINTF(set_fragment_uniforms(NULL, uniforms), "%s, default uniforms, no state", name);
    PRINTF(set_fragment_uniforms(&state, NULL), "%s, default uniforms, no buffer", name);
    PRINTF(set_fragment_uniforms(&state, uniforms), "%s, default uniforms", name);
    PRINTF(same(sceGxmPrecomputedFragmentStateGetDefaultUniformBuffer(&state), uniforms),
           "%s, default uniforms are set", name);

    PRINTF(sceGxmPrecomputedFragmentStateSetUniformBuffer(NULL, 0, uniforms), "%s, buffer, no state", name);
    PRINTF(sceGxmPrecomputedFragmentStateSetUniformBuffer(&state, 0, NULL), "%s, buffer, no buffer", name);
    PRINTF(sceGxmPrecomputedFragmentStateSetUniformBuffer(&state, 14, uniforms), "%s, buffer 14", name);
    PRINTF(sceGxmPrecomputedFragmentStateSetUniformBuffer(&state, 14, NULL), "%s, buffer 14, no buffer", name);
    PRINTF(sceGxmPrecomputedFragmentStateSetUniformBuffer(&state, 13, uniforms), "%s, buffer 13, unused", name);
    const void *buffers[14];
    for (int i = 0; i < 14; i++)
        buffers[i] = uniforms;
    PRINTF(sceGxmPrecomputedFragmentStateSetAllUniformBuffers(NULL, buffers), "%s, all buffers, no state", name);
    PRINTF(sceGxmPrecomputedFragmentStateSetAllUniformBuffers(&state, NULL), "%s, all buffers, no list", name);
    PRINTF(sceGxmPrecomputedFragmentStateSetAllUniformBuffers(&state, buffers), "%s, all buffers", name);

    PRINTF(sceGxmPrecomputedFragmentStateSetTexture(NULL, 0, &color_texture), "%s, texture, no state", name);
    PRINTF(sceGxmPrecomputedFragmentStateSetTexture(&state, 0, NULL), "%s, texture, no texture", name);
    PRINTF(sceGxmPrecomputedFragmentStateSetTexture(&state, TOO_MANY, &color_texture), "%s, texture 16", name);
    PRINTF(sceGxmPrecomputedFragmentStateSetTexture(&state, TOO_MANY, NULL), "%s, texture 16, no texture", name);
    PRINTF(sceGxmPrecomputedFragmentStateSetTexture(&state, 15, &color_texture), "%s, texture 15, unused", name);
    PRINTF(sceGxmPrecomputedFragmentStateSetTexture(&state, 0, &palette_texture), "%s, texture with a palette", name);
    PRINTF(sceGxmPrecomputedFragmentStateSetTexture(&state, 0, &yuv_texture), "%s, YUV texture", name);
    SceGxmTexture textures[SCE_GXM_MAX_TEXTURE_UNITS];
    for (int i = 0; i < SCE_GXM_MAX_TEXTURE_UNITS; i++)
        textures[i] = color_texture;
    PRINTF(sceGxmPrecomputedFragmentStateSetAllTextures(NULL, textures), "%s, all textures, no state", name);
    PRINTF(sceGxmPrecomputedFragmentStateSetAllTextures(&state, NULL), "%s, all textures, no list", name);
    PRINTF(sceGxmPrecomputedFragmentStateSetAllTextures(&state, textures), "%s, all textures", name);
    PRINTF(same(sceGxmPrecomputedFragmentStateGetDefaultUniformBuffer(&state), uniforms),
           "%s, default uniforms are the same", name);
    check_guard(name, memory, size);
}

static void check_draw(void) {
    SceGxmPrecomputedDraw draw;
    const unsigned int size = sceGxmGetPrecomputedDrawSize(vertex_program);
    unsigned char *const memory = fill_memory(size);
    // Only the addresses count, nothing is drawn
    void *const indices = fill_memory(3 * sizeof(unsigned short));
    void *const vertices = fill_memory(3 * sizeof(render_texture_vertex));
    PRINT("draw, init, no draw", sceGxmPrecomputedDrawInit(NULL, vertex_program, memory));
    PRINT("draw, init, no program", sceGxmPrecomputedDrawInit(&draw, NULL, memory));
    PRINT("draw, init, no memory", sceGxmPrecomputedDrawInit(&draw, vertex_program, NULL));
    PRINT("draw, init, memory at 8", sceGxmPrecomputedDrawInit(&draw, vertex_program, memory + 8));
    const int result = sceGxmPrecomputedDrawInit(&draw, vertex_program, memory);
    PRINT("draw, init", result);
    if (result < 0)
        return;

    PRINT("draw, stream, no draw", sceGxmPrecomputedDrawSetVertexStream(NULL, 0, vertices));
    PRINT("draw, stream, no vertices", sceGxmPrecomputedDrawSetVertexStream(&draw, 0, NULL));
    PRINT("draw, stream 16", sceGxmPrecomputedDrawSetVertexStream(&draw, TOO_MANY, vertices));
    PRINT("draw, stream 16, no vertices", sceGxmPrecomputedDrawSetVertexStream(&draw, TOO_MANY, NULL));
    PRINT("draw, stream 0", sceGxmPrecomputedDrawSetVertexStream(&draw, 0, vertices));
    for (int i = 1; i < SCE_GXM_MAX_VERTEX_STREAMS; i++)
        PRINTF(sceGxmPrecomputedDrawSetVertexStream(&draw, i, vertices), "draw, stream %d, unused", i);
    const void *streams[SCE_GXM_MAX_VERTEX_STREAMS];
    for (int i = 0; i < SCE_GXM_MAX_VERTEX_STREAMS; i++)
        streams[i] = vertices;
    PRINT("draw, all streams, no draw", sceGxmPrecomputedDrawSetAllVertexStreams(NULL, streams));
    PRINT("draw, all streams", sceGxmPrecomputedDrawSetAllVertexStreams(&draw, streams));

    const SceGxmPrimitiveType type = SCE_GXM_PRIMITIVE_TRIANGLES;
    const SceGxmIndexFormat format = SCE_GXM_INDEX_FORMAT_U16;
    PRINT("draw, parameters, no draw", set_parameters(NULL, type, format, indices, 3));
    PRINT("draw, parameters, no indices", set_parameters(&draw, type, format, NULL, 3));
    PRINT("draw, parameters", set_parameters(&draw, type, format, indices, 3));
    PRINT("draw, instances, no draw", set_instances(NULL, type, format, indices, 3, 3));
    PRINT("draw, instances, no indices", set_instances(&draw, type, format, NULL, 3, 3));
    PRINT("draw, instances", set_instances(&draw, type, format, indices, 3, 3));
    check_guard("draw", memory, size);
}

static void check_context(void) {
    PRINT("context, vertex texture with a palette", sceGxmSetVertexTexture(render_context, 0, &palette_texture));
    PRINT("context, YUV vertex texture", sceGxmSetVertexTexture(render_context, 0, &yuv_texture));
    PRINT("context, vertex texture 16, YUV", sceGxmSetVertexTexture(render_context, TOO_MANY, &yuv_texture));
    PRINT("context, vertex texture", sceGxmSetVertexTexture(render_context, 0, &color_texture));
    PRINT("old setter, no context", _sceGxmSetVertexTexture(NULL, 0, &color_texture));
    PRINT("old setter, no texture", _sceGxmSetVertexTexture(render_context, 0, NULL));
    PRINT("old setter, texture with a palette", _sceGxmSetVertexTexture(render_context, 0, &palette_texture));
    PRINT("old setter, YUV texture", _sceGxmSetVertexTexture(render_context, 0, &yuv_texture));
    PRINT("old setter, texture 16, YUV", _sceGxmSetVertexTexture(render_context, TOO_MANY, &yuv_texture));
    PRINT("old setter, texture 16", _sceGxmSetVertexTexture(render_context, TOO_MANY, &color_texture));
    PRINT("old setter, texture", _sceGxmSetVertexTexture(render_context, 0, &color_texture));
    PRINT("context, fragment texture with a palette", sceGxmSetFragmentTexture(render_context, 0, &palette_texture));
    PRINT("context, YUV fragment texture", sceGxmSetFragmentTexture(render_context, 0, &yuv_texture));
}

// Last, because a missing check here ends the test
static void check_missing_streams(void) {
    SceGxmPrecomputedDraw draw;
    const unsigned int size = sceGxmGetPrecomputedDrawSize(vertex_program);
    unsigned char *const memory = fill_memory(size);
    PRINT("draw, init again", sceGxmPrecomputedDrawInit(&draw, vertex_program, memory));
    PRINT("draw, all streams, no list", sceGxmPrecomputedDrawSetAllVertexStreams(&draw, NULL));
    check_guard("draw without a list", memory, size);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int mask_error = 0;
    vertex_program = render_texture_vertex_program();
    textured = render_texture_program(NULL);
    colored = render_color_program(NULL);
    mask_update = render_mask_update_program(&mask_error);
    PRINT("make the mask update program", mask_error);
    PRINT("the other programs are there", vertex_program != NULL && textured != NULL && colored != NULL);
    if (vertex_program == NULL || textured == NULL || colored == NULL || mask_update == NULL)
        test_exit();

    void *const texels = fill_memory(64 * 64 * 4);
    void *const palette = fill_memory(256 * 4);
    uniforms = fill_memory(256);
    PRINT("init a texture",
          sceGxmTextureInitLinear(&color_texture, texels, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 64, 64, 0));
    PRINT("init a texture with a palette",
          sceGxmTextureInitLinear(&palette_texture, texels, SCE_GXM_TEXTURE_FORMAT_P8_ABGR, 64, 64, 0));
    PRINT("set the palette", sceGxmTextureSetPalette(&palette_texture, palette));
    PRINT("init a YUV texture",
          sceGxmTextureInitLinear(&yuv_texture, texels, SCE_GXM_TEXTURE_FORMAT_YUV420P2_CSC0, 64, 64, 0));

    check_vertex_state();
    check_fragment_state("state with a texture", textured);
    check_fragment_state("state without inputs", colored);
    check_draw();
    check_context();
    check_missing_streams();
    test_exit();
    return 0;
}
