// Checks that a texture samples the depth that scenes stored last, when their depth surfaces share memory or are
// next to each other. written_depth.h has the setup. The scenes store a depth of about 0.25 or 0.75:
// - "second half last": 0.25 to rows 0 to 127, then 0.75 to rows 64 to 127
// - "first half last": 0.25 to rows 0 to 127, then 0.75 to rows 0 to 63
// - "all rows last": 0.75 to rows 64 to 127, then 0.25 to rows 0 to 127
// - "one half each": 0.25 to rows 0 to 63, then 0.75 to rows 64 to 127
#include "written_depth.h"

static const depth_case cases[] = {
    { "second half last",
      { { 0, ROWS, 0, NEAR_DEPTH }, { HALF_ROWS, HALF_ROWS, 0, FAR_DEPTH } },
      { NEAR_DEPTH, FAR_DEPTH } },
    { "first half last", { { 0, ROWS, 0, NEAR_DEPTH }, { 0, HALF_ROWS, 0, FAR_DEPTH } }, { FAR_DEPTH, NEAR_DEPTH } },
    { "all rows last",
      { { HALF_ROWS, HALF_ROWS, 0, FAR_DEPTH }, { 0, ROWS, 0, NEAR_DEPTH } },
      { NEAR_DEPTH, NEAR_DEPTH } },
    { "one half each",
      { { 0, HALF_ROWS, 0, NEAR_DEPTH }, { HALF_ROWS, HALF_ROWS, 0, FAR_DEPTH } },
      { NEAR_DEPTH, FAR_DEPTH } },
};

int main(void) {
    run_cases(cases, sizeof(cases) / sizeof(cases[0]));
    return 0;
}
