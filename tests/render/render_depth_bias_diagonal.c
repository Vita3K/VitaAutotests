// Checks the depth bias in factors of a triangle whose depth changes along x and y. The bias is the factor times the
// sum of both changes over one pixel, not times the larger one.
#include <stdio.h>

#include "depth_bias.h"

int main(void) {
    bias_setup();
    static const float slopes[][2] = { { 1, 1 }, { 1, -1 }, { -1, 1 }, { 1, 3 }, { 2, 2 } };
    static const int factors[] = { -8, -4, 0, 4 };
    for (unsigned int s = 0; s < sizeof(slopes) / sizeof(slopes[0]); s++) {
        for (unsigned int f = 0; f < sizeof(factors) / sizeof(factors[0]); f++) {
            char name[64];
            snprintf(name, sizeof(name), "slope %d right, %d down, factor %d", (int)slopes[s][0], (int)slopes[s][1],
                     factors[f]);
            bias_run_slope(name, slopes[s][0], slopes[s][1], factors[f], 0, SCE_GXM_TWO_SIDED_DISABLED, 0);
        }
    }
    test_exit();
    return 0;
}
