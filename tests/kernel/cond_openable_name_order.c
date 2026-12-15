// sceKernelCreateCond with the openable attribute, which a condition variable can't have, when its
// name is free and when an openable semaphore holds the name. It shows which of the two the create
// looks at first, the attribute or the name. The cases:
// - an openable condition variable with a free name
// - an openable condition variable with the name of an openable semaphore
// - a plain condition variable with that name
// - an openable condition variable with that name once the semaphore is deleted
// A create prints 0 when it made an object, which the test deletes, or its error code.
//
// On a PS Vita TV on firmware 3.65 every openable create gives 0x8002000E (ILLEGAL_ATTR), with a
// free name, with the name of the openable semaphore, and with that name after the semaphore is
// deleted. The plain condition variable with the semaphore's name is created.
#include <psp2/kernel/threadmgr.h>

#include "test.h"

#define HELD_NAME "Held name"

static SceUID mutex;

static void create_cond(const char *what, const char *name, SceUInt32 attr) {
    const SceUID cond = sceKernelCreateCond(name, attr, mutex, NULL);
    PRINT(what, test_created(cond));
    if (cond >= 0)
        sceKernelDeleteCond(cond);
}

int main(void) {
    mutex = sceKernelCreateMutex("cond mutex", 0, 0, NULL);
    PRINT("create the mutex", test_created(mutex));

    create_cond("an openable condition variable with a free name", "Free name", SCE_KERNEL_ATTR_OPENABLE);

    const SceUID sema = sceKernelCreateSema(HELD_NAME, SCE_KERNEL_ATTR_OPENABLE, 0, 1, NULL);
    PRINT("create an openable semaphore", test_created(sema));
    create_cond("an openable condition variable with the semaphore's name", HELD_NAME, SCE_KERNEL_ATTR_OPENABLE);
    create_cond("a plain condition variable with the semaphore's name", HELD_NAME, 0);

    PRINT("delete the semaphore", sceKernelDeleteSema(sema));
    create_cond("an openable condition variable with the name after the delete", HELD_NAME, SCE_KERNEL_ATTR_OPENABLE);

    sceKernelDeleteMutex(mutex);
    test_exit();
    return 0;
}
