// Checks what textures sample from memory that several scenes drew color to, when the last one only drew to the first rows
// of its surface. partly_redrawn.h has the rest of the setup. The scenes are:
// - "color": A8B8G8R8 surfaces, red in rows 0 to 127, green in rows 64 to 127, then blue in rows 0 to 31
// - "color, used before": the same, after white in rows 64 to 127
// - "stencil not stored": a U8_R color surface in rows 0 to 127 gets 0x40, an S8 stencil surface with force store off in
//   the same rows gets 0xC0, then a U8_R color surface in rows 0 to 31 gets 0x80
#include "partly_redrawn.h"

static const redraw_case cases[] = {
    { "color",
      0,
      { { 0, 128, COLOR, 0xFF0000FF }, { 64, 64, COLOR, 0xFF00FF00 }, { 0, 32, COLOR, 0xFFFF0000 } },
      { 0xFFFF0000, 0xFF0000FF, 0xFF00FF00 } },
    { "color, used before",
      0,
      { { 64, 64, COLOR, 0xFFFFFFFF },
        { 0, 128, COLOR, 0xFF0000FF },
        { 64, 64, COLOR, 0xFF00FF00 },
        { 0, 32, COLOR, 0xFFFF0000 } },
      { 0xFFFF0000, 0xFF0000FF, 0xFF00FF00 } },
    { "stencil not stored",
      1,
      { { 0, 128, COLOR, 0x40 }, { 0, 128, STENCIL_NOT_STORED, 0xC0 }, { 0, 32, COLOR, 0x80 } },
      { 0x80, 0x40, 0x40 } },
};

int main(void) {
    run_cases(cases, sizeof(cases) / sizeof(cases[0]));
    return 0;
}
