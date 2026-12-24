// Checks what U8 textures sample from memory that color scenes and S8 stencil scenes with force store on wrote to, when
// the last one only drew to the first rows of its surface. partly_redrawn.h has the rest of the setup. The scenes are:
// - "color, stencil": color in rows 0 to 127 gets 0x40, stencil in rows 64 to 127 gets 0xC0, then color in rows 0 to 31
//   gets 0x80
// - "stencil": color in rows 0 to 127 gets 0x40, stencil in rows 0 to 127 gets 0xC0, then stencil in rows 0 to 31 gets
//   0x80
#include "partly_redrawn.h"

static const redraw_case cases[] = {
    { "color, stencil",
      1,
      { { 0, 128, COLOR, 0x40 }, { 64, 64, STENCIL, 0xC0 }, { 0, 32, COLOR, 0x80 } },
      { 0x80, 0x40, 0xC0 } },
    { "stencil",
      1,
      { { 0, 128, COLOR, 0x40 }, { 0, 128, STENCIL, 0xC0 }, { 0, 32, STENCIL, 0x80 } },
      { 0x80, 0xC0, 0xC0 } },
};

int main(void) {
    run_cases(cases, sizeof(cases) / sizeof(cases[0]));
    return 0;
}
