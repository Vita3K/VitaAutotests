// Checks that a texture samples the depth that scenes stored last, when their depth surfaces share memory or are
// next to each other. written_depth.h has the setup. The scenes store a depth of about 0.25 or 0.75:
// - "second half last": 0.25 to rows 0 to 127, then 0.75 to rows 64 to 127
// - "first half last": 0.25 to rows 0 to 127, then 0.75 to rows 0 to 63
// - "all rows last": 0.75 to rows 64 to 127, then 0.25 to rows 0 to 127
// - "one half each": 0.25 to rows 0 to 63, then 0.75 to rows 64 to 127
// - "larger without draws": the same, then a scene that draws nothing on a surface with rows 64 to 191
// - "stencil first": stencil 0xC0 to the memory of rows 0 to 63, then 0.25 to rows 0 to 127
// - "stencil first and last": the same, then the stencil scene again
// - "second half stencil last": 0.25 to rows 0 to 127, then stencil 0xC0 to the memory of rows 64 to 127
// - "second half stencil twice": 0.25 to rows 0 to 63 and to rows 64 to 127, then two scenes that write stencil 0xC0 to
//   the memory of rows 64 to 127
// - "second half color, first half last": 0.25 to rows 0 to 127, then a color scene for 0.75 to rows 64 to 127, then
//   0.25 to rows 0 to 63
// - "second half color, all rows last": the same, but with 0.25 to rows 0 to 127 at the end
// - "not stored last": 0.25 to rows 0 to 127, then a scene that draws 0.75 there and doesn't store it
// - "second half not stored last": the same, but the last scene has rows 64 to 127
// - "not stored between": 0.25 to rows 0 to 127, then a scene that draws 0.25 there and doesn't store it, then 0.75
// - "not stored, then first half": 0.25 to rows 0 to 127, then a scene that draws 0.75 there and doesn't store it, then
//   0.75 to rows 0 to 63
// - "load of another without draws": 0.25 to rows 0 to 127, then a scene that loads another surface, stores to rows 0
//   to 127 and draws nothing
// - "not stored after a transfer": 0.25 to rows 0 to 127, then a scene that draws 0.75 there after a transfer to other
//   memory and doesn't store it
#include "written_depth.h"

static const depth_case cases[] = {
    { "second half last",
      { { 0, ROWS, SCENE, NEAR_DEPTH }, { HALF_ROWS, HALF_ROWS, SCENE, FAR_DEPTH } },
      { NEAR_DEPTH, FAR_DEPTH }, LOAD_NOTHING },
    { "first half last",
      { { 0, ROWS, SCENE, NEAR_DEPTH }, { 0, HALF_ROWS, SCENE, FAR_DEPTH } },
      { FAR_DEPTH, NEAR_DEPTH }, LOAD_NOTHING },
    { "all rows last",
      { { HALF_ROWS, HALF_ROWS, SCENE, FAR_DEPTH }, { 0, ROWS, SCENE, NEAR_DEPTH } },
      { NEAR_DEPTH, NEAR_DEPTH }, LOAD_NOTHING },
    { "one half each",
      { { 0, HALF_ROWS, SCENE, NEAR_DEPTH }, { HALF_ROWS, HALF_ROWS, SCENE, FAR_DEPTH } },
      { NEAR_DEPTH, FAR_DEPTH }, LOAD_NOTHING },
    { "larger without draws",
      { { 0, HALF_ROWS, SCENE, NEAR_DEPTH },
        { HALF_ROWS, HALF_ROWS, SCENE, FAR_DEPTH },
        { HALF_ROWS, ROWS, EMPTY_SCENE, 0 } },
      { NEAR_DEPTH, FAR_DEPTH }, LOAD_NOTHING },
    { "stencil first",
      { { 0, HALF_ROWS, STENCIL_SCENE, FAR_DEPTH }, { 0, ROWS, SCENE, NEAR_DEPTH } },
      { NEAR_DEPTH, NEAR_DEPTH }, LOAD_NOTHING },
    { "stencil first and last",
      { { 0, HALF_ROWS, STENCIL_SCENE, FAR_DEPTH },
        { 0, ROWS, SCENE, NEAR_DEPTH },
        { 0, HALF_ROWS, STENCIL_SCENE, FAR_DEPTH } },
      { FAR_DEPTH, NEAR_DEPTH }, LOAD_NOTHING },
    { "second half stencil last",
      { { 0, ROWS, SCENE, NEAR_DEPTH }, { HALF_ROWS, HALF_ROWS, STENCIL_SCENE, FAR_DEPTH } },
      { NEAR_DEPTH, FAR_DEPTH }, LOAD_NOTHING },
    { "second half stencil twice",
      { { 0, HALF_ROWS, SCENE, NEAR_DEPTH },
        { HALF_ROWS, HALF_ROWS, SCENE, NEAR_DEPTH },
        { HALF_ROWS, HALF_ROWS, STENCIL_SCENE, FAR_DEPTH },
        { HALF_ROWS, HALF_ROWS, STENCIL_SCENE, FAR_DEPTH } },
      { NEAR_DEPTH, FAR_DEPTH }, LOAD_NOTHING },
    { "second half color, first half last",
      { { 0, ROWS, SCENE, NEAR_DEPTH },
        { HALF_ROWS, HALF_ROWS, COLOR_SCENE, FAR_DEPTH },
        { 0, HALF_ROWS, SCENE, NEAR_DEPTH } },
      { NEAR_DEPTH, FAR_DEPTH }, LOAD_NOTHING },
    { "second half color, all rows last",
      { { 0, ROWS, SCENE, NEAR_DEPTH },
        { HALF_ROWS, HALF_ROWS, COLOR_SCENE, FAR_DEPTH },
        { 0, ROWS, SCENE, NEAR_DEPTH } },
      { NEAR_DEPTH, NEAR_DEPTH }, LOAD_NOTHING },
    { "not stored last",
      { { 0, ROWS, SCENE, NEAR_DEPTH }, { 0, ROWS, UNSTORED_SCENE, FAR_DEPTH } },
      { NEAR_DEPTH, NEAR_DEPTH }, LOAD_NOTHING },
    { "second half not stored last",
      { { 0, ROWS, SCENE, NEAR_DEPTH }, { HALF_ROWS, HALF_ROWS, UNSTORED_SCENE, FAR_DEPTH } },
      { NEAR_DEPTH, NEAR_DEPTH }, LOAD_NOTHING },
    { "not stored between",
      { { 0, ROWS, SCENE, NEAR_DEPTH }, { 0, ROWS, UNSTORED_SCENE, NEAR_DEPTH }, { 0, ROWS, SCENE, FAR_DEPTH } },
      { FAR_DEPTH, FAR_DEPTH }, LOAD_NOTHING },
    { "not stored, then first half",
      { { 0, ROWS, SCENE, NEAR_DEPTH }, { 0, ROWS, UNSTORED_SCENE, FAR_DEPTH }, { 0, HALF_ROWS, SCENE, FAR_DEPTH } },
      { FAR_DEPTH, NEAR_DEPTH }, LOAD_NOTHING },
    { "load of another without draws",
      { { 0, ROWS, SCENE, NEAR_DEPTH }, { 0, ROWS, EMPTY_LOAD_SCENE, 0 } },
      { NEAR_DEPTH, NEAR_DEPTH }, LOAD_NOTHING },
    { "not stored after a transfer",
      { { 0, ROWS, SCENE, NEAR_DEPTH }, { 0, ROWS, UNSTORED_TRANSFER_SCENE, FAR_DEPTH } },
      { NEAR_DEPTH, NEAR_DEPTH }, LOAD_NOTHING },
};

int main(void) {
    run_cases(cases, sizeof(cases) / sizeof(cases[0]));
    return 0;
}
