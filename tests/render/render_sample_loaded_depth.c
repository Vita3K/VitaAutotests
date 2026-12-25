// Checks that a texture samples the depth in memory when its scene also loads depth. written_depth.h has the setup.
// The depths are about 0.25 and 0.75. The scene with the texture loads the same rows, or another surface, or
// the same rows for its own surface in other memory:
// - "written by the CPU": the CPU writes 0.75 to rows 0 to 127
// - "stored by a scene": a scene stores 0.25 to rows 0 to 127
// - "stored, then written": the same, then the CPU writes 0.75 there
// - "written, then drawn": the CPU writes 0.75 there, then a scene draws 0.25 and doesn't store it
#include "written_depth.h"

#define WRITTEN                                                                                                       \
    { { 0, ROWS, CPU, FAR_DEPTH } }, { FAR_DEPTH, FAR_DEPTH }
#define STORED                                                                                                        \
    { { 0, ROWS, SCENE, NEAR_DEPTH } }, { NEAR_DEPTH, NEAR_DEPTH }
#define STORED_THEN_WRITTEN                                                                                           \
    { { 0, ROWS, SCENE, NEAR_DEPTH }, { 0, ROWS, CPU, FAR_DEPTH } }, { FAR_DEPTH, FAR_DEPTH }
#define WRITTEN_THEN_DRAWN                                                                                            \
    { { 0, ROWS, CPU, FAR_DEPTH }, { 0, ROWS, UNSTORED_SCENE, NEAR_DEPTH } }, { FAR_DEPTH, FAR_DEPTH }

static const depth_case cases[] = {
    { "written by the CPU, same rows loaded", WRITTEN, LOAD_ROWS },
    { "stored by a scene, same rows loaded", STORED, LOAD_ROWS },
    { "stored, then written, same rows loaded", STORED_THEN_WRITTEN, LOAD_ROWS },
    { "written by the CPU, another surface loaded", WRITTEN, LOAD_OTHER },
    { "stored by a scene, another surface loaded", STORED, LOAD_OTHER },
    { "stored, then written, another surface loaded", STORED_THEN_WRITTEN, LOAD_OTHER },
    { "written, then drawn, same rows loaded", WRITTEN_THEN_DRAWN, LOAD_ROWS },
    { "written by the CPU, rows loaded for another surface", WRITTEN, LOAD_ROWS_TO_OTHER },
    { "stored by a scene, rows loaded for another surface", STORED, LOAD_ROWS_TO_OTHER },
    { "stored, then written, rows loaded for another surface", STORED_THEN_WRITTEN, LOAD_ROWS_TO_OTHER },
    { "written, then drawn, rows loaded for another surface", WRITTEN_THEN_DRAWN, LOAD_ROWS_TO_OTHER },
};

int main(void) {
    run_cases(cases, sizeof(cases) / sizeof(cases[0]));
    return 0;
}
