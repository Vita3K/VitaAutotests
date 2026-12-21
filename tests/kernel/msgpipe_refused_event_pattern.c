// The event pattern of a message pipe after a send or a receive that refuses its pieces, read with
// sceKernelGetEventPattern. Each case has a fresh pipe of 4096 bytes and a size word set to 0xDEAD,
// and prints the call's result, the size word and the pattern after the call. The pieces are:
// - one piece of 8 KiB, larger than the pipe
// - one piece of 4 bytes with a NULL base
// - a vector array at an address in the first page of the address space, which is unmapped
// The first two go through the plain calls, the last one through the vector calls. The forms are
// the waiting call in ASAP mode with a timeout of 1 second, the same with callbacks, the waiting
// call in ASAP mode with DONT_WAIT, and the try call in ASAP mode. A DONT_WAIT call that returns 0
// finishes later, so the test waits for the error bit 0x10 on the pipe for at most 5 seconds
// before it reads the pattern. A receive runs on the empty pipe. First the test prints the pattern
// of a new pipe.
//
// On a PS Vita TV on firmware 3.65 a new pipe holds the pattern 0x4. Every refused piece adds the
// error bit 0x10 and nothing else, so the pattern is 0x14 after it, for a send and a receive in
// every form, and the size word stays 0xDEAD. The piece of 8 KiB gives 0x8002000B, the NULL base
// 0x80020006 and the unmapped vector array 0x80022005. With DONT_WAIT the first two return 0 and
// the error bit comes after, while the unmapped vector array fails the call at once with
// 0x80022005 and adds no bit, so the pattern stays 0x4.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define PIPE_SIZE 4096
#define NOT_WRITTEN 0xDEAD
#define TIMEOUT_US 1000000
#define EVENT_ERROR 0x10

enum Form { WAIT, WAIT_CB, DONT_WAIT, TRY };
enum Piece { TOO_BIG, NULL_BASE, UNMAPPED_ARRAY };

static const char *const form_names[] = { "waiting", "waiting with callbacks", "DONT_WAIT", "try" };
static const char *const piece_names[] = { "one piece of 8 KiB", "one piece with a NULL base", "an unmapped vector array" };

static const MsgPipeVector *const unmapped = (const MsgPipeVector *)0x10;
static char big[PIPE_SIZE * 2];
// What a DONT_WAIT call may still use after it returns
static SceSize size;
static SceUInt32 timeout;

static SceUInt32 pattern_of(SceUID pipe) {
    SceUInt32 pattern = NOT_WRITTEN;
    const int result = sceKernelGetEventPattern(pipe, &pattern);
    return result < 0 ? (SceUInt32)result : pattern;
}

static int send(SceUID pipe, enum Form form, enum Piece piece) {
    void *const base = piece == TOO_BIG ? big : NULL;
    const SceSize bytes = piece == TOO_BIG ? sizeof(big) : 4;
    if (piece == UNMAPPED_ARRAY) {
        switch (form) {
        case WAIT: return sceKernelSendMsgPipeVector(pipe, unmapped, 1, MSG_PIPE_MODE_ASAP, &size, &timeout);
        case WAIT_CB: return sceKernelSendMsgPipeVectorCB(pipe, unmapped, 1, MSG_PIPE_MODE_ASAP, &size, &timeout);
        case DONT_WAIT: return sceKernelSendMsgPipeVector(pipe, unmapped, 1, MSG_PIPE_MODE_ASAP | MSG_PIPE_MODE_DONT_WAIT, &size, &timeout);
        default: return sceKernelTrySendMsgPipeVector(pipe, unmapped, 1, MSG_PIPE_MODE_ASAP, &size);
        }
    }
    switch (form) {
    case WAIT: return sceKernelSendMsgPipe(pipe, base, bytes, MSG_PIPE_MODE_ASAP, &size, &timeout);
    case WAIT_CB: return sceKernelSendMsgPipeCB(pipe, base, bytes, MSG_PIPE_MODE_ASAP, &size, &timeout);
    case DONT_WAIT: return sceKernelSendMsgPipe(pipe, base, bytes, MSG_PIPE_MODE_ASAP | MSG_PIPE_MODE_DONT_WAIT, &size, &timeout);
    default: return sceKernelTrySendMsgPipe(pipe, base, bytes, MSG_PIPE_MODE_ASAP, &size);
    }
}

static int receive(SceUID pipe, enum Form form, enum Piece piece) {
    void *const base = piece == TOO_BIG ? big : NULL;
    const SceSize bytes = piece == TOO_BIG ? sizeof(big) : 4;
    if (piece == UNMAPPED_ARRAY) {
        switch (form) {
        case WAIT: return sceKernelReceiveMsgPipeVector(pipe, unmapped, 1, MSG_PIPE_MODE_ASAP, &size, &timeout);
        case WAIT_CB: return sceKernelReceiveMsgPipeVectorCB(pipe, unmapped, 1, MSG_PIPE_MODE_ASAP, &size, &timeout);
        case DONT_WAIT: return sceKernelReceiveMsgPipeVector(pipe, unmapped, 1, MSG_PIPE_MODE_ASAP | MSG_PIPE_MODE_DONT_WAIT, &size, &timeout);
        default: return sceKernelTryReceiveMsgPipeVector(pipe, unmapped, 1, MSG_PIPE_MODE_ASAP, &size);
        }
    }
    switch (form) {
    case WAIT: return sceKernelReceiveMsgPipe(pipe, base, bytes, MSG_PIPE_MODE_ASAP, &size, &timeout);
    case WAIT_CB: return sceKernelReceiveMsgPipeCB(pipe, base, bytes, MSG_PIPE_MODE_ASAP, &size, &timeout);
    case DONT_WAIT: return sceKernelReceiveMsgPipe(pipe, base, bytes, MSG_PIPE_MODE_ASAP | MSG_PIPE_MODE_DONT_WAIT, &size, &timeout);
    default: return sceKernelTryReceiveMsgPipe(pipe, base, bytes, MSG_PIPE_MODE_ASAP, &size);
    }
}

static void run_case(int receiving, enum Form form, enum Piece piece) {
    const SceUID pipe = sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, 0, PIPE_SIZE, NULL);
    size = NOT_WRITTEN;
    timeout = TIMEOUT_US;
    const int result = receiving ? receive(pipe, form, piece) : send(pipe, form, piece);
    if (form == DONT_WAIT && result == 0)
        TEST_WAIT_FOR(pattern_of(pipe) & EVENT_ERROR);
    const SceUInt32 pattern = pattern_of(pipe);
    const SceSize size_after = size;
    sceKernelDeleteMsgPipe(pipe);

    const char *const call = receiving ? "receive" : "send";
    PRINTF(result, "%s %s of %s: the call", form_names[form], call, piece_names[piece]);
    PRINTF(size_after, "%s %s of %s: its size", form_names[form], call, piece_names[piece]);
    PRINTF(pattern, "%s %s of %s: the event pattern after it", form_names[form], call, piece_names[piece]);
}

int main(void) {
    const SceUID pipe = sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, 0, PIPE_SIZE, NULL);
    PRINT("a new pipe: the event pattern", pattern_of(pipe));
    sceKernelDeleteMsgPipe(pipe);

    for (int receiving = 0; receiving < 2; receiving++)
        for (int form = WAIT; form <= TRY; form++)
            for (int piece = TOO_BIG; piece <= UNMAPPED_ARRAY; piece++)
                run_case(receiving, (enum Form)form, (enum Piece)piece);

    test_exit();
    return 0;
}
