// Checks that a texture samples what the CPU wrote over depth that a scene stored. written_depth.h has the setup.
// A scene stores a depth of about 0.25 to rows 0 to 127, then the CPU writes about 0.75:
// - "second half by the CPU": to rows 64 to 127
// - "all rows by the CPU": to rows 0 to 127
#include "written_depth.h"

static const depth_case cases[] = {
    { "second half by the CPU",
      { { 0, ROWS, SCENE, NEAR_DEPTH }, { HALF_ROWS, HALF_ROWS, CPU, FAR_DEPTH } },
      { NEAR_DEPTH, FAR_DEPTH } },
    { "all rows by the CPU",
      { { 0, ROWS, SCENE, NEAR_DEPTH }, { 0, ROWS, CPU, FAR_DEPTH } },
      { FAR_DEPTH, FAR_DEPTH } },
};

int main(void) {
    run_cases(cases, sizeof(cases) / sizeof(cases[0]));
    return 0;
}
