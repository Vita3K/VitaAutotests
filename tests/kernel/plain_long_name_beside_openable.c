// A plain semaphore with a 32 character name, made beside an openable semaphore whose name is the
// first 31 characters of it, in both orders. The cases, for each order:
// - whether the openable semaphore and the plain one were created
// - the semaphore an open of the 31 character name gives
// - the result of an open of the 32 character name
// - the result of an open of the 31 character name once the openable semaphore is deleted
// Each semaphore an open gives is told apart by its count, 1 for the openable one and 2 for the
// plain one, and an open that fails prints its error code.
//
// On a PS Vita TV on firmware 3.65, in both orders, both creates work and the open of the 31
// character name gives the openable semaphore. The open of the 32 character name gives 0x80024002
// (UID_NAME_TOO_LONG). Once the openable semaphore is deleted the open of the 31 character name
// gives 0x8002450A (UID_CANNOT_FIND_BY_NAME), so it never finds the plain semaphore.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

// 31 characters, the longest name an openable object may have
#define NAME_31 "abcdefghijklmnopqrstuvwxyz01234"
// 32 characters, which a plain object may have and an open rejects
#define NAME_32 NAME_31 "5"

// Returns 1 or 2 for the semaphore an open of name gives, by its count, 0 when neither count shows,
// or the open's error
static int open_which(const char *name) {
    const SceUID opened = sceKernelOpenSema(name);
    if (opened < 0)
        return opened;
    SceKernelSemaInfo info = { .size = sizeof(info) };
    int which = 0;
    const int count = sceKernelGetSemaInfo(opened, &info) == 0 ? info.currentCount : 0;
    if (count == 1 || count == 2)
        which = count;
    sceKernelCloseSema(opened);
    return which;
}

int main(void) {
    // The openable semaphore is made first
    SceUID openable = sceKernelCreateSema(NAME_31, SCE_KERNEL_ATTR_OPENABLE, 1, 4, NULL);
    PRINT("openable first: create the openable semaphore", test_created(openable));
    SceUID plain = sceKernelCreateSema(NAME_32, 0, 2, 4, NULL);
    PRINT("openable first: create the plain semaphore with the 32 character name", test_created(plain));
    PRINT("openable first: the semaphore an open of the 31 character name gives", open_which(NAME_31));
    PRINT("openable first: an open of the 32 character name", open_which(NAME_32));
    if (openable >= 0)
        sceKernelDeleteSema(openable);
    PRINT("openable first: an open of the 31 character name once the openable one is deleted", open_which(NAME_31));
    if (plain >= 0)
        sceKernelDeleteSema(plain);

    // The plain semaphore is made first
    plain = sceKernelCreateSema(NAME_32, 0, 2, 4, NULL);
    PRINT("plain first: create the plain semaphore with the 32 character name", test_created(plain));
    openable = sceKernelCreateSema(NAME_31, SCE_KERNEL_ATTR_OPENABLE, 1, 4, NULL);
    PRINT("plain first: create the openable semaphore", test_created(openable));
    PRINT("plain first: the semaphore an open of the 31 character name gives", open_which(NAME_31));
    PRINT("plain first: an open of the 32 character name", open_which(NAME_32));
    if (openable >= 0)
        sceKernelDeleteSema(openable);
    PRINT("plain first: an open of the 31 character name once the openable one is deleted", open_which(NAME_31));
    if (plain >= 0)
        sceKernelDeleteSema(plain);

    test_exit();
    return 0;
}
