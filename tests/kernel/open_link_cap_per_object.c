// How many times one openable semaphore can be opened by its name before an open fails, and what a
// close gives back. The test creates an openable semaphore, then opens it by its name in a loop of
// at most 250 opens and stops at the first open that fails. Then it closes one opened UID, opens
// once more, and opens again. The cases:
// - create the openable semaphore
// - the opens that worked, counted until the first failed open or the end of the loop
// - the error of the open that failed, and whether the loop reached its end
// - a close of the first opened UID
// - an open once more after that close
// - an open at the cap
// - the close of every other opened UID left, and of the UID from the open after the close
// - the delete of the creating UID
// A create or an open prints 0 when it made a UID and the error when it failed, so no UID is
// printed.
//
// On a PS Vita TV on firmware 3.65 238 opens work and the next gives 0x8002450C (UID_MAX_OPEN).
// After one close one more open works, and the open after it gives UID_MAX_OPEN again. Every
// remaining opened UID closes and the delete of the creating UID works.
#include "test.h"
#include "threadmgr_extra.h"

// The most opens the test tries, so the loop always ends
#define LIMIT 250

static SceUID ids[LIMIT];

int main(void) {
    const SceUID sema = sceKernelCreateSema("linkcap", SCE_KERNEL_ATTR_OPENABLE, 0, 1, NULL);
    PRINT("create the openable semaphore", test_created(sema));

    int opens = 0, error = 0;
    while (opens < LIMIT) {
        const SceUID id = sceKernelOpenSema("linkcap");
        if (id < 0) {
            error = id;
            break;
        }
        ids[opens++] = id;
    }
    PRINT("opens that worked", opens);
    PRINT("the open that failed", error);
    PRINT("the loop reached its end of 250", opens == LIMIT);

    PRINT("close the first opened UID", sceKernelCloseSema(ids[0]));

    const SceUID again = sceKernelOpenSema("linkcap");
    PRINT("open once more after the close", test_created(again));

    const SceUID extra = sceKernelOpenSema("linkcap");
    PRINT("open again at the cap", test_created(extra));
    // An open at the cap should fail, but one that worked is closed here so it isn't left open
    int all_closed = 1;
    if (extra >= 0)
        all_closed &= sceKernelCloseSema(extra) == 0;

    for (int i = 1; i < opens; i++)
        all_closed &= sceKernelCloseSema(ids[i]) == 0;
    // Without the open after the close there is no UID for it, so that counts as a failed close
    if (again >= 0)
        all_closed &= sceKernelCloseSema(again) == 0;
    else
        all_closed = 0;
    PRINT("every remaining opened UID closes", all_closed);

    PRINT("delete the creating UID", sceKernelDeleteSema(sema));

    test_exit();
    return 0;
}
