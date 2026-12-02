// DONT_WAIT message pipe sends and receives given arguments that point at unmapped memory. The calls
// are the direct system calls with a block {mode, result, timeout, unused}, and the mode is FULL
// with DONT_WAIT. Unmapped means the address after the block of block_past_end.h, and the NULL
// result word is the last case of each call. Every case gets a fresh 4 KiB pipe, made before the
// block is found. Whatever a call may write later has static storage. For a send and for a receive
// the cases are:
// - a normal call on a pipe where the call can end at once (an empty pipe for a send, a pipe with
//   the 4 bytes "ABCD" for a receive)
// - the same with an unmapped timeout pointer
// - a normal call on a pipe where the call has to wait (a full pipe for a send, an empty pipe for
//   a receive), with no timeout
// - the same with an unmapped timeout pointer
// - an unmapped vector array
// - a mapped vector array whose piece buffer is unmapped
// - an unmapped result word
// - a NULL result word
// The pipe's prefill leaves an IN event, which the test clears first. The test prints what the
// call returns, then waits for the pipe's event of the call (IN for a send, OUT for a receive, or the
// error bit 0x10) for at most half a second, and prints its result and bits. Then it prints how
// many bytes the pipe holds, how many threads wait to send and to receive, the result word, and for
// a receive whether the buffer got the bytes. Where the call could end at once, the test then empties the pipe, makes
// another DONT_WAIT send of 4 bytes "WXYZ" to the same pipe, waits for the pipe to hold them by
// reading its info, and receives them, to show whether the pipe still works. Where the call has to
// wait, the pipe is deleted after the info, with its result printed.
//
// On a PS Vita TV on firmware 3.65 only an unmapped vector array fails the call, with 0x80022005 and
// no event. Every other call returns 0 and the rest happens after it: an unmapped timeout or piece
// buffer leaves the error bit 0x10 with nothing moved, also for a call that could end at once, and a
// call that has to wait shows as a waiting thread. The result word is never written. The later send
// on the same pipe works in every case that makes one.

#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "block_past_end.h"
#include "syscalls.h"
#include "test.h"
#include "threadmgr_extra.h"

#define PIPE_SIZE 0x1000
#define NOT_WRITTEN 0xDEAD
#define EVENT_ERROR 0x10
// How long the test waits for an event the call may or may not leave
#define EVENT_WAIT_US 500000

typedef enum Kind {
    READY,
    READY_BAD_TIMEOUT,
    BLOCKED,
    BLOCKED_BAD_TIMEOUT,
    BAD_ARRAY,
    BAD_PIECE,
    BAD_RESULT,
    NULL_RESULT,
    KIND_COUNT
} Kind;

static const char *const kind_names[KIND_COUNT] = {
    "a normal call that can end at once",
    "an unmapped timeout, call that can end at once",
    "a normal call that has to wait",
    "an unmapped timeout, call that has to wait",
    "an unmapped vector array",
    "an unmapped piece buffer",
    "an unmapped result word",
    "a NULL result word",
};

static SceUID pipes[2][KIND_COUNT];
static char fill[PIPE_SIZE];
static char drain[PIPE_SIZE];
static char abcd[4] = { 'A', 'B', 'C', 'D' };
static char wxyz[4] = { 'W', 'X', 'Y', 'Z' };
// The buffers, vectors, result words and the block of each call, which may be used after it returns
static char bufs[2][KIND_COUNT][4];
static MsgPipeVector vectors[2][KIND_COUNT];
static SceSize results[2][KIND_COUNT];
static MsgPipeWaitBlock blocks[2][KIND_COUNT];

static int held(SceUID pipe, SceKernelMppInfo *info) {
    info->size = sizeof(*info);
    const int ret = sceKernelGetMsgPipeInfo(pipe, info);
    return ret < 0 ? ret : (int)(info->bufSize - info->freeSize);
}

static void run_case(int receive, Kind kind) {
    const char *const form = receive ? "receive" : "send";
    const char *const what = kind_names[kind];
    const SceUID pipe = pipes[receive][kind];
    char *const buf = bufs[receive][kind];
    MsgPipeVector *const vector = &vectors[receive][kind];
    SceSize *const result = &results[receive][kind];
    MsgPipeWaitBlock *const block = &blocks[receive][kind];
    const int waits = kind == BLOCKED || kind == BLOCKED_BAD_TIMEOUT;

    // The pipe's contents
    if (receive) {
        if (!waits)
            sceKernelTrySendMsgPipe(pipe, abcd, sizeof(abcd), MSG_PIPE_MODE_FULL, NULL);
        sceClibMemset(buf, 0, sizeof(abcd));
    } else {
        if (waits)
            sceKernelTrySendMsgPipe(pipe, fill, sizeof(fill), MSG_PIPE_MODE_FULL, NULL);
        sceClibMemcpy(buf, abcd, sizeof(abcd));
    }

    // The prefill leaves the pipe's IN event set, so every bit is cleared and the wait below sees
    // only what the call leaves
    PRINTF(sceKernelClearEvent(pipe, 0), "%s, %s: clear the prefill's event", form, what);

    vector->base = buf;
    vector->size = sizeof(abcd);
    *result = NOT_WRITTEN;
    block->mode = MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT;
    block->result = result;
    block->timeout = NULL;
    block->unused = 0;
    const MsgPipeVector *array = vector;
    if (kind == READY_BAD_TIMEOUT || kind == BLOCKED_BAD_TIMEOUT)
        block->timeout = (SceUInt32 *)past_end_end();
    else if (kind == BAD_ARRAY)
        array = (const MsgPipeVector *)past_end_end();
    else if (kind == BAD_PIECE)
        vector->base = past_end_end();
    else if (kind == BAD_RESULT)
        block->result = (SceSize *)past_end_end();
    else if (kind == NULL_RESULT)
        block->result = NULL;

    const int ret = receive ? syscall_receive_msg_pipe_vector(pipe, array, 1, block) : syscall_send_msg_pipe_vector(pipe, array, 1, block);
    PRINTF(ret, "%s, %s: the call", form, what);

    SceUInt32 pattern = 0xDEAD;
    SceUInt64 user_data = 0xDEADDEADDEADDEADull;
    SceUInt32 timeout = EVENT_WAIT_US;
    PRINTF(sceKernelWaitEvent(pipe, (receive ? EVENT_OUT : EVENT_IN) | EVENT_ERROR, &pattern, &user_data, &timeout), "%s, %s: wait for an event", form, what);
    PRINTF(pattern, "%s, %s: the event's bits", form, what);

    SceKernelMppInfo info;
    PRINTF(held(pipe, &info), "%s, %s: bytes in the pipe", form, what);
    PRINTF(info.numSendWaitThreads, "%s, %s: threads waiting to send", form, what);
    PRINTF(info.numReceiveWaitThreads, "%s, %s: threads waiting to receive", form, what);
    if (kind != NULL_RESULT && kind != BAD_RESULT)
        PRINTF(*result, "%s, %s: the result word", form, what);
    if (receive)
        PRINTF(sceClibMemcmp(buf, abcd, sizeof(abcd)) == 0, "%s, %s: the buffer got the bytes", form, what);

    if (waits) {
        PRINTF(sceKernelDeleteMsgPipe(pipe), "%s, %s: delete the pipe", form, what);
        return;
    }

    // Empty the pipe, then a send and a receive that end at once on it
    SceSize size = NOT_WRITTEN;
    PRINTF(sceKernelTryReceiveMsgPipe(pipe, drain, sizeof(drain), MSG_PIPE_MODE_ASAP, &size), "%s, %s: empty the pipe", form, what);
    PRINTF(size, "%s, %s: the bytes it took", form, what);
    static SceSize probe_size;
    probe_size = NOT_WRITTEN;
    PRINTF(sceKernelSendMsgPipe(pipe, wxyz, sizeof(wxyz), MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, &probe_size, NULL), "%s, %s: a later DONT_WAIT send", form, what);
    TEST_WAIT_FOR(held(pipe, &info) == (int)sizeof(wxyz));
    PRINTF(held(pipe, &info) == (int)sizeof(wxyz), "%s, %s: the later send ended", form, what);
    char out[4] = { 0 };
    PRINTF(sceKernelTryReceiveMsgPipe(pipe, out, sizeof(out), MSG_PIPE_MODE_FULL, NULL), "%s, %s: receive it", form, what);
    PRINTF(sceClibMemcmp(out, wxyz, sizeof(wxyz)) == 0, "%s, %s: it got the bytes", form, what);
    PRINTF(sceKernelDeleteMsgPipe(pipe), "%s, %s: delete the pipe", form, what);
}

int main(void) {
    int made = 1;
    for (int receive = 0; receive < 2; receive++) {
        for (int kind = 0; kind < KIND_COUNT; kind++) {
            pipes[receive][kind] = sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, 0, PIPE_SIZE, NULL);
            made &= pipes[receive][kind] >= 0;
        }
    }
    PRINT("make the pipes", made);

    const int found = past_end_open();
    if (found <= 0) {
        if (found == 0)
            test_skip_late("no block has 64 KiB in no block after it");
        else
            test_exit();
        return 0;
    }

    for (int kind = 0; kind < KIND_COUNT; kind++)
        for (int receive = 0; receive < 2; receive++)
            run_case(receive, kind);

    past_end_close();
    test_exit();
    return 0;
}
