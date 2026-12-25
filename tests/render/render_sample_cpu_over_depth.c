// Checks that a texture samples what the CPU wrote over the memory of a depth surface. written_depth.h has the setup.
// The depths are about 0.25 and 0.75:
// - "second half by the CPU": a scene stores 0.25 to rows 0 to 127, then the CPU writes 0.75 to rows 64 to 127
// - "all rows by the CPU": the same, but the CPU writes rows 0 to 127
// - "all rows by the CPU, then not stored": the same, then a scene draws 0.25 there and doesn't store it
// - "no draws, CPU, then not stored": the same, but the first scene draws nothing
// - "no draws, CPU, no draws, then not stored": the same, with another scene that draws nothing after the CPU
#include "written_depth.h"

static const depth_case cases[] = {
    { "second half by the CPU",
      { { 0, ROWS, SCENE, NEAR_DEPTH }, { HALF_ROWS, HALF_ROWS, CPU, FAR_DEPTH } },
      { NEAR_DEPTH, FAR_DEPTH }, LOAD_NOTHING },
    { "all rows by the CPU",
      { { 0, ROWS, SCENE, NEAR_DEPTH }, { 0, ROWS, CPU, FAR_DEPTH } },
      { FAR_DEPTH, FAR_DEPTH }, LOAD_NOTHING },
    { "all rows by the CPU, then not stored",
      { { 0, ROWS, SCENE, NEAR_DEPTH }, { 0, ROWS, CPU, FAR_DEPTH }, { 0, ROWS, UNSTORED_SCENE, NEAR_DEPTH } },
      { FAR_DEPTH, FAR_DEPTH }, LOAD_NOTHING },
    { "no draws, CPU, then not stored",
      { { 0, ROWS, EMPTY_SCENE, 0 }, { 0, ROWS, CPU, FAR_DEPTH }, { 0, ROWS, UNSTORED_SCENE, NEAR_DEPTH } },
      { FAR_DEPTH, FAR_DEPTH }, LOAD_NOTHING },
    { "no draws, CPU, no draws, then not stored",
      { { 0, ROWS, EMPTY_SCENE, 0 },
        { 0, ROWS, CPU, FAR_DEPTH },
        { 0, ROWS, EMPTY_SCENE, 0 },
        { 0, ROWS, UNSTORED_SCENE, NEAR_DEPTH } },
      { FAR_DEPTH, FAR_DEPTH }, LOAD_NOTHING },
};

int main(void) {
    run_cases(cases, sizeof(cases) / sizeof(cases[0]));
    return 0;
}
