// A thread event handler that unregisters handlers from inside its own run. A target has two
// handlers for START and EXIT. During the START run and the EXIT run of the first handler it
// unregisters its own UID and then the second handler's UID, and the main thread unregisters both
// once the target ended.
//
// On a PS Vita TV on firmware 3.65 both unregisters give 0x80027101 in both runs, since the call
// refuses inside a handler before it looks at what the UID is, so both handlers stay registered and
// run for START and EXIT. After the target ended the main thread's unregisters both give 0.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

static SceUID first, second;
static volatile int runs[2][2];
static volatile SceInt32 own_result[2], other_result[2];

static int first_handler(SceInt32 type, SceUID thread_id, SceInt32 arg, void *common) {
    (void)thread_id;
    (void)arg;
    (void)common;
    const int kind = type == SCE_KERNEL_THREAD_EVENT_TYPE_START ? 0 : 1;
    runs[0][kind]++;
    own_result[kind] = sceKernelUnregisterThreadEventHandler(first);
    other_result[kind] = sceKernelUnregisterThreadEventHandler(second);
    return 0;
}

static int second_handler(SceInt32 type, SceUID thread_id, SceInt32 arg, void *common) {
    (void)thread_id;
    (void)arg;
    (void)common;
    runs[1][type == SCE_KERNEL_THREAD_EVENT_TYPE_START ? 0 : 1]++;
    return 0;
}

static int target_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    return 0;
}

int main(void) {
    own_result[0] = own_result[1] = other_result[0] = other_result[1] = 0xDEAD;
    const SceUID target = sceKernelCreateThread("target", target_entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x4000, 0, 0, NULL);
    const SceUInt32 mask = SCE_KERNEL_THREAD_EVENT_TYPE_START | SCE_KERNEL_THREAD_EVENT_TYPE_EXIT;
    first = sceKernelRegisterThreadEventHandler("first", target, mask, first_handler, NULL);
    second = sceKernelRegisterThreadEventHandler("second", target, mask, second_handler, NULL);
    sceKernelStartThread(target, 0, NULL);
    SceUInt32 timeout = TEST_WAIT_US;
    const SceInt32 wait_result = sceKernelWaitThreadEnd(target, NULL, &timeout);
    const SceInt32 main_first = sceKernelUnregisterThreadEventHandler(first);
    const SceInt32 main_second = sceKernelUnregisterThreadEventHandler(second);
    sceKernelDeleteThread(target);

    PRINT("register the first handler", test_created(first));
    PRINT("register the second handler", test_created(second));
    PRINT("the wait for the end", wait_result);
    PRINT("START run: unregister its own UID", own_result[0]);
    PRINT("START run: unregister the other handler", other_result[0]);
    PRINT("EXIT run: unregister its own UID", own_result[1]);
    PRINT("EXIT run: unregister the other handler", other_result[1]);
    PRINT("first handler START runs", runs[0][0]);
    PRINT("first handler EXIT runs", runs[0][1]);
    PRINT("second handler START runs", runs[1][0]);
    PRINT("second handler EXIT runs", runs[1][1]);
    PRINT("unregister the first handler from the main thread", main_first);
    PRINT("unregister the second handler from the main thread", main_second);

    test_exit();
    return 0;
}
