// The semaphore create of the old SDKs, sceKernelCreateSema_16XX, next to the plain create with the
// same arguments, and a semaphore with a maximum count of 0 made by it. The cases:
// - a maximum of 0 with an initial count of 0 and of 1, a maximum of -1, an initial count of -1
//   with a maximum of 0 and of 1
// - attributes 0x2000 and 0x80, which both creates take, and 0x8000, 0x4000, 0x8080 and 0x80000000
// - a bad attribute with a bad count, an option of size 8 with a valid count, with a maximum of 0
//   and with a bad attribute
// - the create reached directly through the syscall with a maximum of 0 and with attribute 0x8000
// - on a semaphore with a maximum of 0: info, poll for 0 and 1, wait for 0 and 1 with and without
//   callbacks, signal 0 and 1, and a waiter for 0
// - on a semaphore with attribute 0x8000 and a maximum of 1: signal, wait and poll
// - last, the syscall with no block, an unmapped block, an unmapped option and a NULL name
//
// On a PS Vita TV on firmware 3.65 the two creates differ in three places. A maximum of 0 with a
// count of 0 gives 0x8002000F with the plain create and succeeds with the 16XX create. Attributes
// 0x8000 and 0x8080 give 0x8002000E with the plain create and succeed with the 16XX create. With
// an option of size 8, a maximum of 0 gives 0x8002000F with the plain create and 0x8002000B with
// the 16XX create. Attribute 0x8000 with a maximum of 0 gives 0x8002000E with the plain create and
// succeeds with the 16XX create. Both give the same in every other case. They succeed with
// attribute 0, 0x2000 and 0x80 and with an option of size 4. They give 0x8002000F for a maximum of
// 0 with a count of 1, a maximum of -1, a count of -1 and a count of 2 with a maximum of 1. They
// give 0x8002000E for attributes 0x4000 and 0x80000000, also with a count of -1, and with an
// option of size 8. An option of size 8 with a valid count gives 0x8002000B. The syscall succeeds
// with a maximum of 0, with attribute 0x8000 and with a maximum of 1.
//
// The semaphore with a maximum of 0 reports counts and a maximum of 0 with no waiting threads. Poll
// for 0 and for 1 and wait for 0 and for 1, with and without callbacks, give 0x8002000F. Signal 0
// gives 0, signal 1 gives 0x80028103, and the counts stay 0. A thread that waits for 0 gets
// 0x8002000F. The semaphore with attribute 0x8000 and a maximum of 1 takes a signal of 1, gives
// 0x80028103 for the next one, and a wait for 1 gives 0. A poll after that gives 0x80028102. The
// syscall with no block, an unmapped block and an unmapped option gives 0x80022005. A NULL name
// gives 0x80020006 through the syscall and through the export.
#include <psp2/kernel/threadmgr.h>

#include "syscalls.h"
#include "test.h"

typedef struct CreateCase {
    const char *label;
    SceUInt32 attr;
    SceInt32 init;
    SceInt32 max;
} CreateCase;

static SceUID sema;
static volatile int waiter_result = 0xDEAD;

static int waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = TEST_WAIT_US;
    waiter_result = sceKernelWaitSema(sema, 0, &timeout);
    return 0;
}

static void print_create(const char *label, SceUID plain, SceUID old) {
    PRINTF(test_created(plain), "%s with the plain create", label);
    PRINTF(test_created(old), "%s with the 16XX create", label);
    if (plain >= 0)
        sceKernelDeleteSema(plain);
    if (old >= 0)
        sceKernelDeleteSema(old);
}

static void print_info(const char *label, SceUID id) {
    SceKernelSemaInfo info = { .size = sizeof(info) };
    PRINTF(sceKernelGetSemaInfo(id, &info), "%s: info", label);
    PRINTF(info.initCount, "%s: initial count", label);
    PRINTF(info.currentCount, "%s: current count", label);
    PRINTF(info.maxCount, "%s: maximum count", label);
    PRINTF(info.numWaitThreads, "%s: waiting threads", label);
}

int main(void) {
    static const CreateCase cases[] = {
        { "attribute 0, count 1 of 1", 0, 1, 1 },
        { "maximum 0 with count 0", 0, 0, 0 },
        { "maximum 0 with count 1", 0, 1, 0 },
        { "maximum -1 with count 0", 0, 0, -1 },
        { "count -1 with maximum 0", 0, -1, 0 },
        { "count -1 with maximum 1", 0, -1, 1 },
        { "count 2 with maximum 1", 0, 2, 1 },
        { "attribute 0x2000", 0x2000, 0, 1 },
        { "attribute 0x80", 0x80, 0, 1 },
        { "attribute 0x8000", 0x8000, 0, 1 },
        { "attribute 0x4000", 0x4000, 0, 1 },
        { "attribute 0x8080", 0x8080, 0, 1 },
        { "attribute 0x80000000", 0x80000000, 0, 1 },
        { "attribute 0x80000000 with count -1", 0x80000000, -1, 1 },
        { "attribute 0x8000 with maximum 0", 0x8000, 0, 0 },
    };
    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        print_create(cases[i].label,
            sceKernelCreateSema("plain", cases[i].attr, cases[i].init, cases[i].max, NULL),
            create_sema_16xx("old", cases[i].attr, cases[i].init, cases[i].max, NULL));

    // Option sizes
    SceKernelSemaOptParam opt = { .size = 4 };
    print_create("option size 4", sceKernelCreateSema("plain", 0, 0, 1, &opt),
        create_sema_16xx("old", 0, 0, 1, &opt));
    opt.size = 8;
    print_create("option size 8", sceKernelCreateSema("plain", 0, 0, 1, &opt),
        create_sema_16xx("old", 0, 0, 1, &opt));
    print_create("option size 8 with maximum 0", sceKernelCreateSema("plain", 0, 0, 0, &opt),
        create_sema_16xx("old", 0, 0, 0, &opt));
    print_create("option size 8 with attribute 0x80000000", sceKernelCreateSema("plain", 0x80000000, 0, 1, &opt),
        create_sema_16xx("old", 0x80000000, 0, 1, &opt));

    // The syscall itself
    const CreateSemaBlock max_zero = { 0, NULL };
    const CreateSemaBlock one = { 1, NULL };
    SceUID direct = syscall_create_sema_16xx("direct", 0, 0, &max_zero);
    PRINT("syscall with maximum 0", test_created(direct));
    sceKernelDeleteSema(direct);
    direct = syscall_create_sema_16xx("direct", 0x8000, 0, &one);
    PRINT("syscall with attribute 0x8000", test_created(direct));
    sceKernelDeleteSema(direct);
    direct = syscall_create_sema_16xx("direct", 0, 0, &one);
    PRINT("syscall with maximum 1", test_created(direct));
    sceKernelDeleteSema(direct);

    // A semaphore with a maximum of 0
    sema = create_sema_16xx("zero", 0, 0, 0, NULL);
    PRINT("create the semaphore with maximum 0", test_created(sema));
    print_info("maximum 0", sema);
    PRINT("poll for 0", sceKernelPollSema(sema, 0));
    PRINT("poll for 1", sceKernelPollSema(sema, 1));
    SceUInt32 timeout = 1000;
    PRINT("wait for 0", sceKernelWaitSema(sema, 0, &timeout));
    timeout = 1000;
    PRINT("wait for 1", sceKernelWaitSema(sema, 1, &timeout));
    timeout = 1000;
    PRINT("wait for 0 with callbacks", sceKernelWaitSemaCB(sema, 0, &timeout));
    timeout = 1000;
    PRINT("wait for 1 with callbacks", sceKernelWaitSemaCB(sema, 1, &timeout));
    PRINT("signal 0", sceKernelSignalSema(sema, 0));
    PRINT("signal 1", sceKernelSignalSema(sema, 1));
    print_info("after the calls", sema);

    const SceUID thread = test_start_thread(waiter);
    test_join_thread(thread);
    PRINT("the waiter for 0", waiter_result);
    PRINT("delete it", sceKernelDeleteSema(sema));

    // A semaphore with attribute 0x8000
    sema = create_sema_16xx("big", 0x8000, 0, 1, NULL);
    PRINT("create the semaphore with attribute 0x8000", test_created(sema));
    PRINT("signal it", sceKernelSignalSema(sema, 1));
    PRINT("signal it past the maximum", sceKernelSignalSema(sema, 1));
    timeout = 1000;
    PRINT("wait for it", sceKernelWaitSema(sema, 1, &timeout));
    PRINT("poll it empty", sceKernelPollSema(sema, 1));
    PRINT("delete it", sceKernelDeleteSema(sema));

    // Bad pointers last, so an implementation that crashes on them loses nothing else
    PRINT("syscall with no block", test_created(syscall_create_sema_16xx("none", 0, 0, NULL)));
    PRINT("syscall with an unmapped block", test_created(syscall_create_sema_16xx("unmapped", 0, 0, (const CreateSemaBlock *)0x10)));
    const CreateSemaBlock bad_option = { 1, (const SceKernelSemaOptParam *)0x10 };
    PRINT("syscall with an unmapped option", test_created(syscall_create_sema_16xx("option", 0, 0, &bad_option)));
    PRINT("syscall with a NULL name", test_created(syscall_create_sema_16xx(NULL, 0, 0, &one)));
    PRINT("export with a NULL name", test_created(create_sema_16xx(NULL, 0, 0, 1, NULL)));

    test_exit();
    return 0;
}
