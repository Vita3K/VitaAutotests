// What happens to a block for code made once 32 of them are live, which only the UID -1 lets an app
// reach within the 16 MiB the blocks share. The test keeps a 1 MiB block A. Then 31 times it makes
// a 1 MiB block T, frees T with sceKernelFreeMemBlockForVM, calls that free with -1, which takes
// T's size off the shared space a second time, and makes a 1 MiB block it keeps. It prints in how
// many of the 31 rounds every call gave what the first round gave, and the results of the first
// round. Then, with 32 blocks live, it makes one more 1 MiB block X, frees X with
// sceKernelFreeMemBlockForVM, calls that free with -1, and frees X with sceKernelFreeMemBlock, and
// prints each result. It frees what it made. It stands alone, since a later test in the same
// process would find the space changed.
//
// On a PS Vita TV on firmware 3.65 every round gives the same results: T is made, freed with 0, the
// free of -1 gives 0x80020005 (INVALID_ARGUMENT), and the kept block is made. X is made too, but
// sceKernelFreeMemBlockForVM gives 0x80020005 for X and for -1, and sceKernelFreeMemBlock frees X
// with 0.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define MIB 0x100000
#define ROUNDS 31

// vitasdk has a stub for it but no prototype
int sceKernelFreeMemBlockForVM(SceUID uid);

static SceUID kept[ROUNDS];

int main(void) {
    const SceUID a = sceKernelAllocMemBlockForVM("vm a", MIB);
    PRINT("make A", test_created(a));

    int first_t = 0, first_free_t = 0, first_free_minus_one = 0, first_kept = 0;
    int same = 0;
    for (int i = 0; i < ROUNDS; i++) {
        const SceUID t = sceKernelAllocMemBlockForVM("vm t", MIB);
        const int free_t = t >= 0 ? sceKernelFreeMemBlockForVM(t) : t;
        const int free_minus_one = sceKernelFreeMemBlockForVM(-1);
        kept[i] = sceKernelAllocMemBlockForVM("vm kept", MIB);
        if (i == 0) {
            first_t = test_created(t);
            first_free_t = free_t;
            first_free_minus_one = free_minus_one;
            first_kept = test_created(kept[i]);
        }
        if (test_created(t) == first_t && free_t == first_free_t
            && free_minus_one == first_free_minus_one && test_created(kept[i]) == first_kept)
            same++;
    }
    PRINT("the first round: make T", first_t);
    PRINT("the first round: free T", first_free_t);
    PRINT("the first round: free the UID -1", first_free_minus_one);
    PRINT("the first round: make the kept block", first_kept);
    PRINT("rounds like the first", same);

    const SceUID x = sceKernelAllocMemBlockForVM("vm x", MIB);
    PRINT("with 32 live: make X", test_created(x));
    PRINT("free X with the call for code", x >= 0 ? sceKernelFreeMemBlockForVM(x) : x);
    PRINT("free the UID -1", sceKernelFreeMemBlockForVM(-1));
    PRINT("free X with the usual call", x >= 0 ? sceKernelFreeMemBlock(x) : x);

    for (int i = 0; i < ROUNDS; i++) {
        if (kept[i] >= 0)
            sceKernelFreeMemBlockForVM(kept[i]);
    }
    if (a >= 0)
        sceKernelFreeMemBlockForVM(a);
    test_exit();
    return 0;
}
