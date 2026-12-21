// Message pipe vector sends and receives of two pieces of 3072 bytes each, which each fit the pipe
// of 4096 bytes but together don't. Each case has a fresh pipe and a size word set to 0xDEAD. The
// pipe is empty, or holds 4 bytes from a try send with its event bits cleared after it. The forms
// are the waiting call in ASAP mode with a timeout of 1 second, the same with callbacks, the
// waiting call in ASAP mode with DONT_WAIT, and the try call in ASAP mode. A DONT_WAIT call that
// returns 0 finishes later, so the test waits for the error bit 0x10 on the pipe for at most 5
// seconds first. Each case prints the event pattern before the call, the call's result, the size
// word, the event pattern after the call, read with sceKernelGetEventPattern, and the bytes the
// pipe holds after it.
//
// On a PS Vita TV on firmware 3.65 every call is refused with 0x8002000B, or returns 0 with
// DONT_WAIT and is refused after, and the size word stays 0xDEAD. No byte moves, the pipe holds 0
// or its 4 bytes after. Still the refused pair adds the send bit 0x1 or the receive bit 0x2, with
// the error bit 0x10, the same in every form. A send also adds 0x10000 when the pipe holds bytes.
// So on an empty pipe, which starts with 0x4, a send leaves 0x15 and a receive 0x16, and on the
// pipe with 4 bytes and no bits a send leaves 0x10011 and a receive 0x12.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define PIPE_SIZE 4096
#define PIECE_SIZE 3072
#define HELD 4
#define NOT_WRITTEN 0xDEAD
#define TIMEOUT_US 1000000
#define EVENT_ERROR 0x10

enum Form { WAIT, WAIT_CB, DONT_WAIT, TRY };

static const char *const form_names[] = { "waiting", "waiting with callbacks", "DONT_WAIT", "try" };

static char first[PIECE_SIZE];
static char second[PIECE_SIZE];
static char four[HELD];
// What a DONT_WAIT call may still use after it returns
static const MsgPipeVector pieces[] = { { first, PIECE_SIZE }, { second, PIECE_SIZE } };
static SceSize size;
static SceUInt32 timeout;

static SceUInt32 pattern_of(SceUID pipe) {
    SceUInt32 pattern = NOT_WRITTEN;
    const int result = sceKernelGetEventPattern(pipe, &pattern);
    return result < 0 ? (SceUInt32)result : pattern;
}

static int held_bytes(SceUID pipe) {
    SceKernelMppInfo info = { .size = sizeof(info) };
    const int result = sceKernelGetMsgPipeInfo(pipe, &info);
    return result < 0 ? result : (int)(info.bufSize - info.freeSize);
}

static int send(SceUID pipe, enum Form form) {
    switch (form) {
    case WAIT: return sceKernelSendMsgPipeVector(pipe, pieces, 2, MSG_PIPE_MODE_ASAP, &size, &timeout);
    case WAIT_CB: return sceKernelSendMsgPipeVectorCB(pipe, pieces, 2, MSG_PIPE_MODE_ASAP, &size, &timeout);
    case DONT_WAIT: return sceKernelSendMsgPipeVector(pipe, pieces, 2, MSG_PIPE_MODE_ASAP | MSG_PIPE_MODE_DONT_WAIT, &size, &timeout);
    default: return sceKernelTrySendMsgPipeVector(pipe, pieces, 2, MSG_PIPE_MODE_ASAP, &size);
    }
}

static int receive(SceUID pipe, enum Form form) {
    switch (form) {
    case WAIT: return sceKernelReceiveMsgPipeVector(pipe, pieces, 2, MSG_PIPE_MODE_ASAP, &size, &timeout);
    case WAIT_CB: return sceKernelReceiveMsgPipeVectorCB(pipe, pieces, 2, MSG_PIPE_MODE_ASAP, &size, &timeout);
    case DONT_WAIT: return sceKernelReceiveMsgPipeVector(pipe, pieces, 2, MSG_PIPE_MODE_ASAP | MSG_PIPE_MODE_DONT_WAIT, &size, &timeout);
    default: return sceKernelTryReceiveMsgPipeVector(pipe, pieces, 2, MSG_PIPE_MODE_ASAP, &size);
    }
}

static void run_case(int receiving, enum Form form, int holding) {
    const SceUID pipe = sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, 0, PIPE_SIZE, NULL);
    int filled = 0;
    if (holding) {
        SceSize moved = 0;
        filled = sceKernelTrySendMsgPipe(pipe, four, HELD, MSG_PIPE_MODE_FULL, &moved) == 0 && moved == HELD;
        sceKernelClearEvent(pipe, 0);
    }
    const SceUInt32 before = pattern_of(pipe);
    size = NOT_WRITTEN;
    timeout = TIMEOUT_US;
    const int result = receiving ? receive(pipe, form) : send(pipe, form);
    if (form == DONT_WAIT && result == 0)
        TEST_WAIT_FOR(pattern_of(pipe) & EVENT_ERROR);
    const SceUInt32 pattern = pattern_of(pipe);
    const int held = held_bytes(pipe);
    const SceSize size_after = size;
    sceKernelDeleteMsgPipe(pipe);

    const char *const call = receiving ? "receive" : "send";
    const char *const pipe_name = holding ? "a pipe with 4 bytes" : "an empty pipe";
    if (holding)
        PRINTF(filled, "%s %s on %s: the 4 bytes went in first", form_names[form], call, pipe_name);
    PRINTF(before, "%s %s on %s: the event pattern before", form_names[form], call, pipe_name);
    PRINTF(result, "%s %s on %s: the call", form_names[form], call, pipe_name);
    PRINTF(size_after, "%s %s on %s: its size", form_names[form], call, pipe_name);
    PRINTF(pattern, "%s %s on %s: the event pattern after it", form_names[form], call, pipe_name);
    PRINTF(held, "%s %s on %s: the bytes the pipe holds after it", form_names[form], call, pipe_name);
}

int main(void) {
    for (int receiving = 0; receiving < 2; receiving++)
        for (int holding = 0; holding < 2; holding++)
            for (int form = WAIT; form <= TRY; form++)
                run_case(receiving, (enum Form)form, holding);

    test_exit();
    return 0;
}
