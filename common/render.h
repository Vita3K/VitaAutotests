// Drawing with libgxm for the render tests, with the shaders of vita2d: a full screen clear to a
// uniform color, vertex colors, and a texture. A test draws a frame between render_begin() and
// render_end(), which shows it on the display, then captures it with test_capture_display().
//
// Positions are in pixels from the top left of the 960x544 frame, with a depth from 0 to 1. A frame
// starts with depth 1 and stencil 0 everywhere, and render_begin() sets the same state each time: no
// culling, no two sided mode, the depth test always passes and doesn't write, the stencil test always
// passes and keeps the stencil, the viewport covers the frame, and positions are in pixels.
#pragma once

#include <psp2/gxm.h>

#define RENDER_WIDTH 960
#define RENDER_HEIGHT 544
// The most vertices a single draw takes
#define RENDER_MAX_VERTICES 4096

// The shader binaries, from shaders.c, which the build makes from common/shaders/
extern const SceGxmProgram *const clear_v_gxp;
extern const SceGxmProgram *const clear_f_gxp;
extern const SceGxmProgram *const color_v_gxp;
extern const SceGxmProgram *const color_f_gxp;
extern const SceGxmProgram *const texture_v_gxp;
extern const SceGxmProgram *const texture_f_gxp;
extern const SceGxmProgram *const discard_f_gxp;
extern const SceGxmProgram *const value_v_gxp;
extern const SceGxmProgram *const value_f_gxp;
// Their sizes in bytes, for copies that don't depend on what sceGxmProgramGetSize() returns
extern const unsigned int clear_v_gxp_size, clear_f_gxp_size, color_v_gxp_size, color_f_gxp_size, texture_v_gxp_size;
extern const unsigned int texture_f_gxp_size, discard_f_gxp_size, value_v_gxp_size, value_f_gxp_size;

// A color is 0xAABBGGRR, as A8B8G8R8 holds it
typedef struct render_color_vertex {
    float x, y, z;
    unsigned int color;
} render_color_vertex;

typedef struct render_texture_vertex {
    float x, y, z;
    float u, v;
} render_texture_vertex;

extern SceGxmContext *render_context;

// Sets up libgxm, the frame buffers and the shaders. Returns 0, or the first error, after it printed
// which step failed.
int render_init(void);

// Fragment programs for the color and texture shaders, which blend as blend says, or not at all
// for NULL. A program that can't be made is NULL, and its error is what render_end() returns.
SceGxmFragmentProgram *render_color_program(const SceGxmBlendInfo *blend);
SceGxmFragmentProgram *render_texture_program(const SceGxmBlendInfo *blend);

// The same programs with output registers of format instead of UCHAR4, for surfaces of other formats.
// They return NULL and set *error when the program can't be made.
SceGxmFragmentProgram *render_color_program_output(const SceGxmBlendInfo *blend, SceGxmOutputRegisterFormat output,
                                                   int *error);
SceGxmFragmentProgram *render_texture_program_output(const SceGxmBlendInfo *blend, SceGxmOutputRegisterFormat output,
                                                     int *error);

// A program that draws with fragment, a program for the texture vertex program. fragment has to stay in memory. It
// returns NULL and sets *error when the program can't be made.
SceGxmFragmentProgram *render_texture_program_from(const SceGxmProgram *fragment, SceGxmOutputRegisterFormat output,
                                                   int *error);

// A program that draws with fragment, a program for the color vertex program, to output registers of format. fragment
// has to stay in memory. It returns NULL and sets *error when the program can't be made.
SceGxmFragmentProgram *render_color_program_from(const SceGxmProgram *fragment, SceGxmOutputRegisterFormat output,
                                                 int *error);

// The same, made with blend info, or without for NULL
SceGxmFragmentProgram *render_color_program_blend_from(const SceGxmProgram *fragment, const SceGxmBlendInfo *blend,
                                                       SceGxmOutputRegisterFormat output, int *error);

// A program for the color vertex program that discards every fragment, with output registers of
// format. It returns NULL and sets *error when the program can't be made.
SceGxmFragmentProgram *render_discard_program_output(const SceGxmBlendInfo *blend, SceGxmOutputRegisterFormat output,
                                                     int *error);

// The color program with UCHAR4 output for a render target of the multisample mode. It returns NULL
// and sets *error when the program can't be made.
SceGxmFragmentProgram *render_color_program_multisample(const SceGxmBlendInfo *blend, SceGxmMultisampleMode multisample,
                                                        int *error);

// The discarding program with UCHAR4 output for a render target of the multisample mode. It returns
// NULL and sets *error when the program can't be made.
SceGxmFragmentProgram *render_discard_program_multisample(const SceGxmBlendInfo *blend,
                                                          SceGxmMultisampleMode multisample, int *error);

// Gives back a program that one of these functions made, for tests that make more than the patcher has memory for
int render_release_program(SceGxmFragmentProgram *program);

// A program that sets the mask bit of the samples it covers, to 0 with the stencil function NEVER and to 1 with ALWAYS.
// It returns NULL and sets *error when the program can't be made.
SceGxmFragmentProgram *render_mask_update_program(int *error);

// The vertex program of the textured draws, for tests that make them on their own. It takes a render_texture_vertex
// from stream 0, and the matrix wvp of texture_v from its default uniform buffer.
SceGxmVertexProgram *render_texture_vertex_program(void);

// Programs that take four values from the attribute aColor to the output registers. A vertex color is limited to 0 to 1
// on the way, these values are not. The test sets up the attributes and streams of value_v and makes the draws itself.
// They return NULL and set *error when the program can't be made.
SceGxmVertexProgram *render_value_vertex_program(const SceGxmVertexAttribute *attributes, int attribute_count,
                                                 const SceGxmVertexStream *streams, int stream_count, int *error);
SceGxmFragmentProgram *render_value_program_output(const SceGxmBlendInfo *blend, SceGxmOutputRegisterFormat output,
                                                   int *error);

// A program that draws with fragment, a program for the vertex program above, which gives it the four values as texture
// coordinate 0. fragment has to stay in memory. It returns NULL and sets *error when the program can't be made.
SceGxmFragmentProgram *render_value_program_from(const SceGxmProgram *fragment, SceGxmOutputRegisterFormat output,
                                                 int *error);

// A vertex program of the test, and a program that draws with fragment for it and the multisample mode. The test makes
// the draws itself, and both have to stay in memory. They return NULL and set *error when the program can't be made.
SceGxmVertexProgram *render_vertex_program_from(const SceGxmProgram *vertex, const SceGxmVertexAttribute *attributes,
                                                int attribute_count, const SceGxmVertexStream *streams,
                                                int stream_count, int *error);
SceGxmFragmentProgram *render_program_from(const SceGxmProgram *fragment, const SceGxmProgram *vertex,
                                           SceGxmOutputRegisterFormat output, SceGxmMultisampleMode multisample,
                                           int *error);

// Memory the GPU reads, for textures. Returns NULL when it's used up.
void *render_texture_memory(unsigned int size);

// Starts a frame, and sets the state above
int render_begin(void);

// Sends the draws that follow to context, a deferred context between sceGxmBeginCommandList() and
// sceGxmEndCommandList(), and sets the state render_begin() sets on it. NULL sends them back to the
// frame's context. render_begin() sends them back too.
void render_draw_into(SceGxmContext *context);

// Ends the command list that context records, and gives it. A result of 0 becomes -1 when the call didn't write the
// list. *list stays as it was when that fails
int render_end_list(SceGxmContext *context, SceGxmCommandList *list);

// The draws after it map positions with matrix, 16 floats a row vector times it, until the next frame
// or a call with NULL, which goes back to pixels. render_perspective takes a vertex (x * w, y * w, w),
// where w is the clip space w, to the pixel (x, y) at a depth of 0.5, so a draw can give each vertex
// its own w and have attributes interpolated in perspective.
void render_set_transform(const float *matrix);
extern const float render_perspective[16];

// Fills the frame with color, drawn with the state as it is
void render_clear(unsigned int color);

// Draws vertices with vertex colors
void render_colored(SceGxmFragmentProgram *program, SceGxmPrimitiveType type, const render_color_vertex *vertices,
                    int count);

// Draws a rectangle from (x0, y0) to (x1, y1), in one color
void render_rect(SceGxmFragmentProgram *program, float x0, float y0, float x1, float y1, float z, unsigned int color);

// Draws vertices with texture coordinates, sampling texture
void render_textured(SceGxmFragmentProgram *program, const SceGxmTexture *texture, SceGxmPrimitiveType type,
                     const render_texture_vertex *vertices, int count);

// Draws texture over the rectangle from (x0, y0) to (x1, y1), from (u0, v0) to (u1, v1) of it
void render_textured_rect(SceGxmFragmentProgram *program, const SceGxmTexture *texture, float x0, float y0, float x1,
                          float y1, float u0, float v0, float u1, float v1);

// Ends the frame, waits for the GPU and shows the frame on the display. Returns 0, or the first error
// of a call since the last render_end(). When it can't be ended or shown, the test prints why and ends.
int render_end(void);

// The display queue calls callback instead of showing a frame, until a call with NULL. The entries a test
// adds need RENDER_DISPLAY_DATA_SIZE bytes of data, which the callback doesn't get.
#define RENDER_DISPLAY_DATA_SIZE 64
void render_set_display_callback(void (*callback)(void));

// Scenes on surfaces of any size, layout and format that the display never shows, for tests that read
// what the GPU wrote to memory. A draw between render_begin_surface() and render_end_surface() takes
// positions in pixels of that surface.

// Memory for a surface, a block of type mapped with READ and WRITE, its size rounded up to what the
// type needs. Returns NULL and sets *error when it can't be made.
void *render_surface_memory(unsigned int type, unsigned int size, int *error);

// Creates a render target of width by height pixels, for one scene a frame and no multisampling. *target is NULL when
// that fails
int render_create_target(unsigned int width, unsigned int height, SceGxmRenderTarget **target);

// The same with the multisample mode, for width by height pixels of that many samples each
int render_create_target_multisample(unsigned int width, unsigned int height, SceGxmMultisampleMode multisample,
                                     SceGxmRenderTarget **target);

// Starts a scene on color, a surface of width by height pixels, with depth a depth stencil surface or
// NULL and region a valid region or NULL. target is a render target of the same size. It sets the
// state render_begin() sets, with the viewport over the surface.
int render_begin_surface(SceGxmRenderTarget *target, const SceGxmValidRegion *region, const SceGxmColorSurface *color,
                         const SceGxmDepthStencilSurface *depth, unsigned int width, unsigned int height);

// The same with a depth stencil surface to load from and one to store to.
int render_begin_surface_load(SceGxmRenderTarget *target, const SceGxmValidRegion *region,
                              const SceGxmColorSurface *color, const SceGxmDepthStencilSurface *load,
                              const SceGxmDepthStencilSurface *store, unsigned int width, unsigned int height);

// vitasdk has a stub for it but no prototype
int sceGxmBeginSceneEx(SceGxmContext *context, unsigned int flags, const SceGxmRenderTarget *renderTarget,
                       const SceGxmValidRegion *validRegion, SceGxmSyncObject *vertexSyncObject,
                       SceGxmSyncObject *fragmentSyncObject, const SceGxmColorSurface *colorSurface,
                       const SceGxmDepthStencilSurface *loadDepthStencil,
                       const SceGxmDepthStencilSurface *storeDepthStencil);

// Ends the scene of render_begin_surface() and waits until the GPU is done with sceGxmFinish().
// Returns 0, or the first error of a call since the scene began, also when that is the error of
// render_begin_surface() and there is no scene. When a scene can't be ended, the test prints why and ends,
// because the GPU may still use its memory.
int render_end_surface(void);

// The same without the wait, with the notifications of the scene or NULL. The GPU has to be done with the scene
// before render_begin_surface() starts another one, because the scenes share the memory for vertices.
int render_end_surface_notify(const SceGxmNotification *vertex, const SceGxmNotification *fragment);
