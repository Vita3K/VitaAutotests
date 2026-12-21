// Whether a message pipe call that moves 0 bytes runs the callbacks that are pending before it
// returns, the way the calls that move bytes do. Each case has a new pipe of 4096 bytes and a new
// callback of the main thread, which is notified once before the call, so that it is pending. The
// case makes its call with a timeout of 1 second, then prints the call's result, the runs of the
// callback when the call returned, the result of sceKernelCheckCallback and the runs after it. A
// case on a pipe that holds 4 bytes first prints whether the 4 bytes went in. Every case uses its
// own pipe and callback. The cases:
// - sceKernelSendMsgPipeCB of 0 bytes in ASAP mode on an empty pipe
// - sceKernelReceiveMsgPipeCB of 0 bytes in ASAP mode on an empty pipe
// - sceKernelReceiveMsgPipeCB of 0 bytes in ASAP mode on a pipe that holds 4 bytes
// - sceKernelSendMsgPipeVectorCB with one piece of 0 bytes in ASAP mode on an empty pipe
// - sceKernelReceiveMsgPipeVectorCB with one piece of 0 bytes in ASAP mode on a pipe that holds
//   4 bytes
// Last, a send of 8 KiB into the 4 KiB pipe, which the pipe refuses for its size. The test prints
// the send's result and size, and the event pattern of the pipe after it.
//
// On a PS Vita TV on firmware 3.65 every call of 0 bytes gives 0 with a size of 0 and has run the
// callback once when it returns, and the check after it then runs nothing. The refused send gives
// 0x8002000B, leaves its size alone, and the event pattern is 0x14 after it, the 0x4 of a new pipe
// (see msgpipe_sync_events) with 0x10 added by the refused send.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define PIPE_SIZE 4096
#define HELD 4
#define NOT_WRITTEN 0xDEAD
#define TIMEOUT_US 1000000

enum Case { SEND_CB, RECEIVE_CB_EMPTY, RECEIVE_CB_HELD, SEND_VECTOR_CB, RECEIVE_VECTOR_CB };

typedef struct CaseInfo {
    const char *name;
    int kind;
} CaseInfo;

static const CaseInfo cases[] = {
    { "send CB of 0 bytes ASAP on an empty pipe", SEND_CB },
    { "receive CB of 0 bytes ASAP on an empty pipe", RECEIVE_CB_EMPTY },
    { "receive CB of 0 bytes ASAP, pipe with 4 bytes", RECEIVE_CB_HELD },
    { "vector send CB of one 0 byte piece ASAP on an empty pipe", SEND_VECTOR_CB },
    { "vector receive CB of one 0 byte piece ASAP, pipe with 4 bytes", RECEIVE_VECTOR_CB },
};

static SceUID pipe;
static char buf[PIPE_SIZE];
static char big[PIPE_SIZE * 2];
static volatile int callback_runs;

static int callback_entry(int notify_id, int count, int arg, void *common) {
    (void)notify_id;
    (void)count;
    (void)arg;
    (void)common;
    callback_runs++;
    return 0;
}

// Makes the call of the case, which moves 0 bytes with callbacks
static int transfer(int kind, SceSize *size, SceUInt32 *timeout) {
    MsgPipeVector vector = { buf, 0 };
    switch (kind) {
    case SEND_CB: return sceKernelSendMsgPipeCB(pipe, buf, 0, MSG_PIPE_MODE_ASAP, size, timeout);
    case RECEIVE_CB_EMPTY:
    case RECEIVE_CB_HELD: return sceKernelReceiveMsgPipeCB(pipe, buf, 0, MSG_PIPE_MODE_ASAP, size, timeout);
    case SEND_VECTOR_CB: return sceKernelSendMsgPipeVectorCB(pipe, &vector, 1, MSG_PIPE_MODE_ASAP, size, timeout);
    default: return sceKernelReceiveMsgPipeVectorCB(pipe, &vector, 1, MSG_PIPE_MODE_ASAP, size, timeout);
    }
}

// Creates the pipe with 4 bytes in it for the cases that receive, and runs the case
static void run_case(const char *name, int kind) {
    SceSize moved = 0;
    SceSize size = NOT_WRITTEN;
    SceUInt32 timeout = TIMEOUT_US;
    int result, runs_in_call, check, runs_after_check;
    const int held = kind == RECEIVE_CB_HELD || kind == RECEIVE_VECTOR_CB;
    int filled = 0;

    callback_runs = 0;
    pipe = sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, 0, PIPE_SIZE, NULL);
    if (held)
        filled = sceKernelTrySendMsgPipe(pipe, buf, HELD, MSG_PIPE_MODE_FULL, &moved) == 0 && moved == HELD;
    const SceUID callback = sceKernelCreateCallback("pending", 0, callback_entry, NULL);
    sceKernelNotifyCallback(callback, 1);

    result = transfer(kind, &size, &timeout);
    runs_in_call = callback_runs;
    check = sceKernelCheckCallback();
    runs_after_check = callback_runs;

    sceKernelDeleteCallback(callback);
    sceKernelDeleteMsgPipe(pipe);

    if (held)
        PRINTF(filled, "%s: the 4 bytes went in first", name);
    PRINTF(result, "%s: the call", name);
    PRINTF(size, "%s: its size", name);
    PRINTF(runs_in_call, "%s: runs of the callback when the call returned", name);
    PRINTF(check, "%s: the check's result", name);
    PRINTF(runs_after_check, "%s: runs of the callback after the check", name);
}

// A send of 8 KiB into the 4 KiB pipe, which the pipe refuses, then the pipe's event pattern
static void run_refused_send(void) {
    const char *name = "send of 8 KiB into a 4 KiB pipe";
    SceSize size = NOT_WRITTEN;
    SceUInt32 timeout = TIMEOUT_US;
    SceUInt32 pattern = NOT_WRITTEN;

    pipe = sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, 0, PIPE_SIZE, NULL);
    const int result = sceKernelSendMsgPipe(pipe, big, sizeof(big), MSG_PIPE_MODE_ASAP, &size, &timeout);
    const int pattern_result = sceKernelGetEventPattern(pipe, &pattern);
    sceKernelDeleteMsgPipe(pipe);

    PRINTF(result, "%s: the call", name);
    PRINTF(size, "%s: its size", name);
    PRINTF(pattern_result, "%s: the event pattern call", name);
    PRINTF(pattern, "%s: the event pattern after it", name);
}

int main(void) {
    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        run_case(cases[i].name, cases[i].kind);
    run_refused_send();

    test_exit();
    return 0;
}
