// Checks which depth bias a triangle gets. In two sided mode a front facing one gets the front bias and a back facing
// one the back bias. Without it both get the front bias.
#include "depth_bias.h"

int main(void) {
    bias_setup();
    bias_run_slope("one sided, clockwise", 1, 0, 8, -8, SCE_GXM_TWO_SIDED_DISABLED, 0);
    bias_run_slope("one sided, counterclockwise", 1, 0, 8, -8, SCE_GXM_TWO_SIDED_DISABLED, 1);
    bias_run_slope("two sided, clockwise", 1, 0, 8, -8, SCE_GXM_TWO_SIDED_ENABLED, 0);
    bias_run_slope("two sided, counterclockwise", 1, 0, 8, -8, SCE_GXM_TWO_SIDED_ENABLED, 1);
    test_exit();
    return 0;
}
