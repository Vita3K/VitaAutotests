// sceKernelGetProcessTitleId with each length from 0 to 33, -1 and a NULL buffer. The buffer is
// filled with '#' first, and the test prints it after.
//
// On a PS Vita TV on firmware 3.65 the call copies the title id and its terminator up to the
// length, so with a length of 9 there is no terminator, and returns the characters of the title id
// it copied: 0 for a length of 0, then the length up to 9. A length over 32, -1 among them, and a
// NULL buffer fail with 0x80020005.
#include <psp2/kernel/processmgr.h>

#include "test.h"

// vitasdk has a stub for it but no prototype
int sceKernelGetProcessTitleId(char *title_id, int len);

static void title_case(int len, int null) {
    char out[48];
    for (int i = 0; i < 47; i++)
        out[i] = '#';
    out[47] = 0;
    PRINTF(sceKernelGetProcessTitleId(null ? NULL : out, len), "length %d%s: [%s]", len, null ? " with a NULL buffer" : "", out);
}

int main(void) {
    for (int len = 0; len <= 33; len++)
        title_case(len, 0);
    title_case(-1, 0);
    title_case(10, 1);
    test_exit();
    return 0;
}
