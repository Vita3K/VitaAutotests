// Calls that look a UID up as an object of any class before they check their other arguments, given
// thread UIDs. Each call gets a bad argument, so it shows whether the UID got past the lookup. The
// UIDs are the main thread's, a dormant thread's, an event flag's as an object of another class,
// and a UID nothing has. The calls:
// - sceKernelWaitSema, sceKernelWaitSemaCB and sceKernelPollSema with count 0
// - sceKernelSignalSema with count -1
// - sceKernelCancelRWLock with flag 2
// - sceKernelSendMsgPipeVector with mode 0xFF
// - sceDisplayUnregisterVblankStartCallback
// - sceKernelGetThreadmgrUIDClass
// Then a thread E signals a semaphore and calls sceKernelExitDeleteThread. The main thread waits for
// the semaphore and polls sceKernelGetThreadmgrUIDClass of E's UID for up to a second while it still
// gives 1, and prints what it gives last and what sceKernelWaitSema with count 0 gives for it.
//
// On a PS Vita TV on firmware 3.65 both thread UIDs get past the lookup in every call, like the
// event flag's: each gives the error of its bad argument (0x8002000F, 0x8002000A, 0x80020010) and
// the vblank start unregister gives 0x800280A3. sceKernelGetThreadmgrUIDClass gives 1 for both. The
// UID nothing has gives the unknown UID error of each call. Once E called
// sceKernelExitDeleteThread its UID is gone: the class call gives 0x80024501 and the wait 0x80028101.
#include <psp2/display.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define UNKNOWN_UID 0x7FFFFFF1

static int idle(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    return 0;
}

static SceUID exit_sema;

static int exit_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    sceKernelSignalSema(exit_sema, 1);
    sceKernelExitDeleteThread(0);
    return 0;
}

static void lookups(const char *name, SceUID uid) {
    PRINTF(sceKernelWaitSema(uid, 0, NULL), "%s: wait sema, count 0", name);
    PRINTF(sceKernelWaitSemaCB(uid, 0, NULL), "%s: wait sema CB, count 0", name);
    PRINTF(sceKernelPollSema(uid, 0), "%s: poll sema, count 0", name);
    PRINTF(sceKernelSignalSema(uid, -1), "%s: signal sema, count -1", name);
    PRINTF(sceKernelCancelRWLock(uid, NULL, NULL, 2), "%s: cancel rwlock, flag 2", name);
    char byte = 0;
    MsgPipeVector vector = { &byte, 1 };
    PRINTF(sceKernelSendMsgPipeVector(uid, &vector, 1, 0xFF, NULL, NULL), "%s: send msgpipe vector, mode 0xFF", name);
    PRINTF(sceDisplayUnregisterVblankStartCallback(uid), "%s: unregister vblank start callback", name);
    PRINTF(sceKernelGetThreadmgrUIDClass(uid), "%s: threadmgr UID class", name);
}

int main(void) {
    const SceUID dormant = sceKernelCreateThread("dormant", idle, SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x1000, 0, 0, NULL);
    PRINT("create the dormant thread", test_created(dormant));
    const SceUID flag = sceKernelCreateEventFlag("flag", 0, 0, NULL);
    PRINT("create the event flag", test_created(flag));

    lookups("the main thread", sceKernelGetThreadId());
    lookups("a dormant thread", dormant);
    lookups("an event flag", flag);
    lookups("a UID nothing has", UNKNOWN_UID);

    exit_sema = sceKernelCreateSema("exit", 0, 0, 1, NULL);
    const SceUID exiting = sceKernelCreateThread("exiting", exit_entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x1000, 0, 0, NULL);
    sceKernelStartThread(exiting, 0, NULL);
    SceUInt timeout = 1000000;
    PRINT("the exiting thread signalled", sceKernelWaitSema(exit_sema, 1, &timeout));
    int uid_class = sceKernelGetThreadmgrUIDClass(exiting);
    for (int i = 0; i < 1000 && uid_class == 1; i++) {
        sceKernelDelayThread(1000);
        uid_class = sceKernelGetThreadmgrUIDClass(exiting);
    }
    PRINT("after exit delete: threadmgr UID class", uid_class);
    PRINT("after exit delete: wait sema, count 0", sceKernelWaitSema(exiting, 0, NULL));

    sceKernelDeleteSema(exit_sema);
    sceKernelDeleteEventFlag(flag);
    sceKernelDeleteThread(dormant);
    test_exit();
    return 0;
}
