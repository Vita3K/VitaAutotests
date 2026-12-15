// The test measures how an openable object uses the process's openable slots while one of its
// opened UIDs is open. The test creates openable semaphores named cap000 upward until a create
// fails, at most 257 times, and prints the error and whether the count is at most 256. Then it
// opens the first one by its name and deletes its creating UID while that opened UID is open.
// The cases:
// - the fill: the error of the create that stopped it, and whether the count is at most 256
// - an open of the first semaphore by its name, as a valid UID or not
// - the delete of its creating UID while the opened UID is open
// - one more openable create while the opened UID is open
// - a close of the opened UID
// - one more openable create after that close, and its delete
// - the delete of the semaphores of the fill that are left
// A create prints 0 when it made an object and the error when it failed, so no UID is printed.
//
// On a PS Vita TV on firmware 3.65 the fill stops with 0x8002450D (UID_RL_OVERFLOW) and makes
// at most 256 objects. The open by name, the delete of the creating UID while the opened UID is
// open, and the close of the opened UID all print 0. A create made while the opened UID is still
// open fails with 0x8002450D, and a create after the close works and prints 0. The delete of the
// semaphores left after the fill prints 0x00000001, which means every delete returned 0.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

// The most openable semaphores the fill tries to make
#define LIMIT 257

static SceUID uids[LIMIT];

// Creates an openable semaphore with the given name
static SceUID create_openable(const char *name) {
    return sceKernelCreateSema(name, SCE_KERNEL_ATTR_OPENABLE, 0, 1, NULL);
}

// Creates openable semaphores until one fails or LIMIT are made. Returns how many were made, and
// writes the error of the failed create to error, or 0 when none failed.
static int fill(int *error) {
    int count = 0;
    *error = 0;
    while (count < LIMIT) {
        char name[16];
        sceClibSnprintf(name, sizeof(name), "cap%03d", count);
        const SceUID id = create_openable(name);
        if (id < 0) {
            *error = id;
            break;
        }
        uids[count++] = id;
    }
    return count;
}

// Deletes the semaphores uids[first] up to uids[count - 1], and returns whether every delete worked
static int delete_from(int first, int count) {
    int all_deleted = 1;
    for (int i = first; i < count; i++)
        all_deleted &= sceKernelDeleteSema(uids[i]) == 0;
    return all_deleted;
}

int main(void) {
    int fill_error;
    const int count = fill(&fill_error);
    PRINT("the error that stopped the fill", fill_error);
    PRINT("the fill made at most 256", count <= 256);

    // The creating UID of the first semaphore is -1 when the fill made nothing
    const SceUID creator = count > 0 ? uids[0] : -1;
    const SceUID opened = sceKernelOpenSema("cap000");
    PRINT("open the first semaphore by its name", test_created(opened));
    const int creator_result = sceKernelDeleteSema(creator);
    PRINT("delete its creating UID while the opened UID is open", creator_result);

    const SceUID blocked = create_openable("cap next");
    PRINT("create one more openable semaphore with the slot held", test_created(blocked));
    if (blocked >= 0)
        sceKernelDeleteSema(blocked);

    PRINT("close the opened UID", sceKernelCloseSema(opened));
    const SceUID after = create_openable("cap next");
    PRINT("create one more openable semaphore after the close", test_created(after));
    if (after >= 0)
        sceKernelDeleteSema(after);

    // The creating UID was deleted above unless that delete failed, so this frees what is left
    PRINT("delete the semaphores of the fill that are left",
        delete_from(creator_result == 0 ? 1 : 0, count));
    test_exit();
    return 0;
}
