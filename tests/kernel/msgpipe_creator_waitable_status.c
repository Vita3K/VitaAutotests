// sceKernelGetMsgPipeCreatorId and sceKernelCheckWaitableStatus. The cases:
// - the creator ID of an openable pipe, compared with the process ID, from the main thread and
//   from another thread, and after the pipe's creating UID was deleted while an opened UID is held
// - the creator ID of a pipe that isn't openable, of a name nothing has, of a deleted pipe and of
//   a NULL name
// - the waitable status from the main thread, from another thread, inside a callback and inside
//   a thread event handler
//
// On a PS Vita TV on firmware 3.65 the creator ID of an openable pipe is the process ID in every
// case. A name that no openable pipe has gives 0x8002450A, which includes the name of a pipe that
// isn't openable and the name of a pipe nothing holds any more, and a NULL name gives 0x80020006. The waitable
// status is 0 in all four places.
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

static volatile SceInt32 thread_status, callback_status, handler_status;
static volatile SceInt32 thread_creator;

static int check_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    thread_status = sceKernelCheckWaitableStatus();
    thread_creator = sceKernelGetMsgPipeCreatorId("creator pipe");
    return 0;
}

static int check_callback(int notify_id, int count, int arg, void *common) {
    (void)notify_id;
    (void)count;
    (void)arg;
    (void)common;
    callback_status = sceKernelCheckWaitableStatus();
    return 0;
}

static int check_handler(SceInt32 type, SceUID thread_id, SceInt32 arg, void *common) {
    (void)thread_id;
    (void)arg;
    (void)common;
    if (type == SCE_KERNEL_THREAD_EVENT_TYPE_START)
        handler_status = sceKernelCheckWaitableStatus();
    return 0;
}

int main(void) {
    const SceInt32 process = sceKernelGetProcessId();

    // Everything is read first and printed after
    const SceUID pipe = sceKernelCreateMsgPipe("creator pipe", MSG_PIPE_TYPE_USER, SCE_KERNEL_ATTR_OPENABLE, 4096, NULL);
    const SceUID plain = sceKernelCreateMsgPipe("plain pipe", MSG_PIPE_TYPE_USER, 0, 4096, NULL);
    const SceUID opened = sceKernelOpenMsgPipe("creator pipe");
    const SceInt32 main_creator = sceKernelGetMsgPipeCreatorId("creator pipe");
    thread_status = thread_creator = 0xDEAD;
    test_join_thread(test_start_thread(check_entry));
    const SceInt32 plain_creator = sceKernelGetMsgPipeCreatorId("plain pipe");
    const SceInt32 unknown_creator = sceKernelGetMsgPipeCreatorId("no such pipe");
    const SceInt32 case_creator = sceKernelGetMsgPipeCreatorId("Creator Pipe");
    const SceInt32 main_status = sceKernelCheckWaitableStatus();

    const SceUID callback = sceKernelCreateCallback("check", 0, check_callback, NULL);
    callback_status = 0xDEAD;
    sceKernelNotifyCallback(callback, 0);
    sceKernelCheckCallback();

    handler_status = 0xDEAD;
    SceUID target = sceKernelCreateThread("target", check_entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x4000, 0, 0, NULL);
    const SceUID handler = sceKernelRegisterThreadEventHandler("handler", target, SCE_KERNEL_THREAD_EVENT_TYPE_START, check_handler, NULL);
    sceKernelStartThread(target, 0, NULL);
    SceUInt32 timeout = TEST_WAIT_US;
    sceKernelWaitThreadEnd(target, NULL, &timeout);
    sceKernelUnregisterThreadEventHandler(handler);
    sceKernelDeleteThread(target);

    const SceInt32 delete_result = sceKernelDeleteMsgPipe(pipe);
    const SceInt32 held_creator = sceKernelGetMsgPipeCreatorId("creator pipe");
    const SceInt32 close_result = sceKernelCloseMsgPipe(opened);
    const SceInt32 closed_creator = sceKernelGetMsgPipeCreatorId("creator pipe");
    const SceInt32 null_creator = sceKernelGetMsgPipeCreatorId(NULL);
    sceKernelDeleteMsgPipe(plain);
    sceKernelDeleteCallback(callback);

    PRINT("create the openable pipe", test_created(pipe));
    PRINT("create the other pipe", test_created(plain));
    PRINT("open the pipe", test_created(opened));
    PRINT("creator ID of the openable pipe is the process ID", main_creator == process);
    PRINT("creator ID in another thread is the process ID", thread_creator == process);
    PRINT("creator ID of a pipe that isn't openable", plain_creator);
    PRINT("creator ID of a name nothing has", unknown_creator);
    PRINT("creator ID of a name that differs in case", case_creator);
    PRINT("waitable status in the main thread", main_status);
    PRINT("waitable status in another thread", thread_status);
    PRINT("waitable status in a callback", callback_status);
    PRINT("waitable status in a thread event handler", handler_status);
    PRINT("delete the creating UID", delete_result);
    PRINT("creator ID while an opened UID is held is the process ID", held_creator == process);
    PRINT("close the opened UID", close_result);
    PRINT("creator ID after the pipe is gone", closed_creator);
    PRINT("creator ID of a NULL name", null_creator);

    test_exit();
    return 0;
}
