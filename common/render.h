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
// color_f with its COLOR0 input declared in another format, writing nothing to its output register,
// so that the output is the input as iterated; made by tools/color_input_shaders.py
extern const SceGxmProgram *const color_float_raw_f_gxp;
extern const SceGxmProgram *const color_half_raw_f_gxp;
extern const SceGxmProgram *const color_fixed_raw_f_gxp;
extern const SceGxmProgram *const color_uchar_raw_f_gxp;
// texture_f with its texture query returning another type, made by tools/texture_query_shaders.py
extern const SceGxmProgram *const texture_float_query_f_gxp;
extern const SceGxmProgram *const texture_half_query_f_gxp;
extern const SceGxmProgram *const texture_type1_query_f_gxp;
extern const SceGxmProgram *const texture_type0_query_f_gxp;

// A color is 0xAABBGGRR, as A8B8G8R8 holds it
typedef struct render_color_vertex {
    float x, y, z;
    unsigned int color;
} render_color_vertex;

// A vertex color with float channels, which can be outside 0 to 1
typedef struct render_float_color_vertex {
    float x, y, z;
    float r, g, b, a;
} render_float_color_vertex;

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

// The color program with UCHAR4 output for a render target of the multisample mode. It returns NULL
// and sets *error when the program can't be made.
SceGxmFragmentProgram *render_color_program_multisample(const SceGxmBlendInfo *blend, SceGxmMultisampleMode multisample,
                                                        int *error);

// Fragment programs for the clear and color shaders, unblended, that write format, for a color surface
// of another format than the frame's
SceGxmFragmentProgram *render_clear_program_format(SceGxmOutputRegisterFormat format);
SceGxmFragmentProgram *render_color_program_format(SceGxmOutputRegisterFormat format);
// A fragment program from another fragment shader that takes the color of color_v, or NULL
SceGxmFragmentProgram *render_color_program_from(const SceGxmProgram *fragment, SceGxmOutputRegisterFormat format);
// A fragment program from another fragment shader that takes the texture coordinates of texture_v, or NULL
SceGxmFragmentProgram *render_texture_program_from(const SceGxmProgram *fragment, SceGxmOutputRegisterFormat format);
SceGxmFragmentProgram *render_texture_program_format(SceGxmOutputRegisterFormat format);

// Memory the GPU writes and the CPU reads, uncached, for color surfaces of the full frame size.
// Returns NULL, after it printed the error, when it can't be had.
void *render_uncached_surface_memory(unsigned int size);

// Memory the GPU reads, for textures. Returns NULL when it's used up.
void *render_texture_memory(unsigned int size);

// Starts a frame, and sets the state above
int render_begin(void);

// Sends the draws that follow to context, a deferred context between sceGxmBeginCommandList() and
// sceGxmEndCommandList(), and sets the state render_begin() sets on it. NULL sends them back to the
// frame's context. render_begin() sends them back too.
void render_draw_into(SceGxmContext *context);

// The draws after it map positions with matrix, 16 floats a row vector times it, until the next frame
// or a call with NULL, which goes back to pixels. render_perspective takes a vertex (x * w, y * w, w),
// where w is the clip space w, to the pixel (x, y) at a depth of 0.5, so a draw can give each vertex
// its own w and have attributes interpolated in perspective.
void render_set_transform(const float *matrix);
extern const float render_perspective[16];

// Starts a scene that draws into surface, a color surface of the frame's size, with the state of
// render_begin(). render_end_surface() ends it and waits for the GPU, without showing anything.
int render_begin_full_surface(SceGxmColorSurface *surface);

// Fills the frame with color, drawn with the state as it is
void render_clear(unsigned int color);

// Fills the frame with rgba, with a fragment program of render_clear_program_format()
void render_clear_float(SceGxmFragmentProgram *program, const float rgba[4]);

// Draws vertices with vertex colors
void render_colored(SceGxmFragmentProgram *program, SceGxmPrimitiveType type, const render_color_vertex *vertices,
                    int count);

// Draws vertices with float vertex colors
void render_float_colored(SceGxmFragmentProgram *program, SceGxmPrimitiveType type,
                          const render_float_color_vertex *vertices, int count);

// Draws a rectangle from (x0, y0) to (x1, y1), in one color
void render_rect(SceGxmFragmentProgram *program, float x0, float y0, float x1, float y1, float z, unsigned int color);

// Draws vertices with texture coordinates, sampling texture
void render_textured(SceGxmFragmentProgram *program, const SceGxmTexture *texture, SceGxmPrimitiveType type,
                     const render_texture_vertex *vertices, int count);

// Draws texture over the rectangle from (x0, y0) to (x1, y1), from (u0, v0) to (u1, v1) of it
void render_textured_rect(SceGxmFragmentProgram *program, const SceGxmTexture *texture, float x0, float y0, float x1,
                          float y1, float u0, float v0, float u1, float v1);

// Ends the frame, waits for the GPU and shows the frame on the display. Returns 0, or the first error
// of a call since the last render_end().
int render_end(void);

// Scenes on surfaces of any size, layout and format that the display never shows, for tests that read
// what the GPU wrote to memory. A draw between render_begin_surface() and render_end_surface() takes
// positions in pixels of that surface.

// Memory for a surface, a block of type mapped with READ and WRITE, its size rounded up to what the
// type needs. Returns NULL and sets *error when it can't be made.
void *render_surface_memory(unsigned int type, unsigned int size, int *error);

// Creates a render target of width by height pixels, for one scene a frame and no multisampling
int render_create_target(unsigned int width, unsigned int height, SceGxmRenderTarget **target);

// The same with the multisample mode, for width by height pixels of that many samples each
int render_create_target_multisample(unsigned int width, unsigned int height, SceGxmMultisampleMode multisample,
                                     SceGxmRenderTarget **target);

// Starts a scene on color, a surface of width by height pixels, with depth a depth stencil surface or
// NULL and region a valid region or NULL. target is a render target of the same size. It sets the
// state render_begin() sets, with the viewport over the surface.
int render_begin_surface(SceGxmRenderTarget *target, const SceGxmValidRegion *region, const SceGxmColorSurface *color,
                         const SceGxmDepthStencilSurface *depth, unsigned int width, unsigned int height);

// Ends the scene of render_begin_surface() and waits until the GPU is done with sceGxmFinish().
// Returns 0, or the first error of a call since the scene began.
int render_end_surface(void);
