// Checks what a texture samples from memory that several scenes drew to, when the last scene on a surface only drew to
// a part of it that doesn't end on a tile, or to a part of a swizzled surface, or used another format.
//
// The cases, see smaller_redraw.h for the rest:
// - "tiled": white in a 64x32 surface in the second row of tiles of a 64x64 surface, red in all of the larger one,
//   green in the smaller one, then blue in the first 40 rows of the larger one. A 64x64 texture is sampled.
// - "linear": the same with linear surfaces, except that the last scene is on all of the larger surface with a render
//   target of 64x32
// - "linear, larger later": green in a linear 64x32 surface in the second half of the memory of a 64x64 surface, red in
//   a 64x32 surface in the first half, then blue in all of the 64x64 surface with a render target of 64x32. A 64x64
//   texture is sampled.
// - "swizzled": white in a 32x32 surface in the third quarter of the memory of a 64x64 surface, red in all of the
//   larger one, green in the smaller one, then blue in the larger one with a render target of 32x32. A 64x64 texture is
//   sampled.
// - "one column less": 0x20 in a linear 64x64 U8_R surface, 0xC0 in a 64x32 one that starts at its second row, then
//   0x40 in the larger one with a render target of 63x64. All of it is sampled as an A8B8G8R8 texture of 16x64.
// - "other format": 0xC0 in a linear S8 stencil surface of 64x64 with force store off, 0x40 in a linear 64x64 U8_R
//   surface, then 0 in a linear 64x16 U5U6U5_RGB surface, which has the memory of 32 of those rows. The last 32 rows
//   are sampled as a U8 texture.
#include "smaller_redraw.h"

static const redraw_case cases[] = {
    { "tiled",
      SCE_GXM_COLOR_SURFACE_TILED,
      { { RGBA, SURFACE_BYTES / 2, 64, 32, 64, 32, WHITE },
        { RGBA, 0, 64, 64, 64, 64, RED },
        { RGBA, SURFACE_BYTES / 2, 64, 32, 64, 32, GREEN },
        { RGBA, 0, 64, 40, 64, 40, BLUE } },
      { RGBA, 0, 64, 64, 64, 64, 0 },
      { RED, GREEN, BLUE } },
    { "linear",
      SCE_GXM_COLOR_SURFACE_LINEAR,
      { { RGBA, SURFACE_BYTES / 2, 64, 32, 64, 32, WHITE },
        { RGBA, 0, 64, 64, 64, 64, RED },
        { RGBA, SURFACE_BYTES / 2, 64, 32, 64, 32, GREEN },
        { RGBA, 0, 64, 64, 64, 32, BLUE } },
      { RGBA, 0, 64, 64, 64, 64, 0 },
      { RED, GREEN, BLUE } },
    { "linear, larger later",
      SCE_GXM_COLOR_SURFACE_LINEAR,
      { { RGBA, SURFACE_BYTES / 2, 64, 32, 64, 32, GREEN },
        { RGBA, 0, 64, 32, 64, 32, RED },
        { RGBA, 0, 64, 64, 64, 32, BLUE } },
      { RGBA, 0, 64, 64, 64, 64, 0 },
      { RED, GREEN, BLUE } },
    { "swizzled",
      SCE_GXM_COLOR_SURFACE_SWIZZLED,
      { { RGBA, SURFACE_BYTES / 2, 32, 32, 32, 32, WHITE },
        { RGBA, 0, 64, 64, 64, 64, RED },
        { RGBA, SURFACE_BYTES / 2, 32, 32, 32, 32, GREEN },
        { RGBA, 0, 64, 64, 32, 32, BLUE } },
      { RGBA, 0, 64, 64, 64, 64, 0 },
      { RED, GREEN, BLUE } },
    { "one column less",
      SCE_GXM_COLOR_SURFACE_LINEAR,
      { { U8, 0, 64, 64, 64, 64, 0x20 }, { U8, SIZE, 64, 32, 64, 32, 0xC0 }, { U8, 0, 64, 64, 63, 64, 0x40 } },
      { RGBA, 0, 16, 64, 16, 64, 0 },
      { 0x40404040, 0x20404040, 0xC0404040 } },
    { "other format",
      SCE_GXM_COLOR_SURFACE_LINEAR,
      { { STENCIL, 0, 64, 64, 64, 64, 0xC0 },
        { U8, 0, 64, 64, 64, 64, 0x40 },
        { U5U6U5, 0, 64, 16, 64, 16, BLACK } },
      { U8, 32 * SIZE, 64, 32, 64, 32, 0 },
      { 0, 0x40, 0xC0 } },
};

int main(void) {
    run_cases(cases, sizeof(cases) / sizeof(cases[0]));
    return 0;
}
