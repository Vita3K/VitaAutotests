// Checks what a texture samples from the memory of a stencil surface inside a swizzled color surface, after a scene on
// the color surface that only drew to another part of its memory.
//
// The case, see smaller_redraw.h for the rest:
// - "swizzled, stencil": red in a swizzled 64x64 surface, 0xC0 in a linear S8 stencil surface of 64x64 in the second
//   quarter of its memory with force store on, then blue in the color surface with a render target of 32x32, which only
//   has the first quarter. The memory of the stencil is sampled as a U8 texture.
#include "smaller_redraw.h"

static const redraw_case cases[] = {
    { "swizzled, stencil",
      SCE_GXM_COLOR_SURFACE_SWIZZLED,
      { { RGBA, 0, 64, 64, 64, 64, RED },
        { STENCIL_STORED, SURFACE_BYTES / 4, 64, 64, 64, 64, 0xC0 },
        { RGBA, 0, 64, 64, 32, 32, BLUE } },
      { U8, SURFACE_BYTES / 4, 64, 64, 64, 64, 0 },
      { 0, 0xC0, 0xFF } },
};

int main(void) {
    run_cases(cases, sizeof(cases) / sizeof(cases[0]));
    return 0;
}
