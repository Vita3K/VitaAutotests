// A DONT_WAIT message pipe send that is still queued when the UID it was made through goes away.
// All 8 of the pipes' background workers are first kept busy by 8 DONT_WAIT FULL receives on a
// blocker pipe, so the send waits in the queue. Then the test ends the UID, frees exactly one worker
// by sending 4 bytes to the blocker pipe, and lets that worker run the send. A second DONT_WAIT send
// to a separate sentinel pipe is queued right behind the first, and the one free worker runs the two
// in order, so when the sentinel's IN event shows, the first send is over. The test then prints the
// pipe's event pattern and what a try receive of up to 16 bytes gets through a UID that is left. The
// first send carries "ABCD", and the cases are:
//
// - the send goes through an opened UID of an openable pipe, and that opened UID is closed. The
//   pipe is read through the creating UID.
// - the send goes through an opened UID, and the creating UID is deleted. The opened UID keeps the
//   pipe alive and is read.
// - the send goes through the creating UID, and the creating UID is deleted while an opened UID
//   keeps the pipe alive. The opened UID is read.
// - the send goes through the only UID of the pipe, which is deleted. A new pipe is made with the
//   same name, and it is read.
//
// No UID is printed. Every wait has a timeout of 2 seconds, and every case cleans up by canceling
// and deleting the blocker pipe and deleting the other pipes.
//
// On a PS Vita TV on firmware 3.65 the send still happens in the first three cases and is lost
// only in the fourth. After the open UID is closed, or the creating UID is deleted while an opened
// UID keeps the pipe alive, the pipe gets the data and the send's event. The pattern is 0x10305 in
// the first case and 0x1010D in the second and third, and the try receive returns 0 with size 4 and
// the bytes "ABCD". In the fourth case the only UID of the pipe is deleted, and the new pipe with
// the same name stays empty with the pattern 0x4. Its try receive returns 0x80028223. The closes
// and deletes return 0, and the sentinel's wait returns 0 in every case.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define WORKERS 8
#define CAPACITY 0x1000
#define NOT_SET 0xDEAD

enum Variant { CLOSE_OPENED, DELETE_VIA_OPENED, DELETE_VIA_CREATOR, DELETE_ONLY };

// Buffers and words a queued call may still use after it returned
static char blocker_bufs[WORKERS][4];
static char data[4] = { 'A', 'B', 'C', 'D' };
static char sentinel_data[4] = { 's', 'e', 'n', 't' };
static char release_data[4] = { 'f', 'r', 'e', 'e' };

static int waiting_receivers(SceUID pipe) {
    SceKernelMppInfo info = { .size = sizeof(info) };
    if (sceKernelGetMsgPipeInfo(pipe, &info) < 0)
        return -1;
    return info.numReceiveWaitThreads;
}

static SceUInt32 pattern_of(SceUID pipe) {
    SceUInt32 pattern = NOT_SET;
    const int result = sceKernelGetEventPattern(pipe, &pattern);
    return result < 0 ? (SceUInt32)result : pattern;
}

// Prints a try receive of up to 16 bytes through pipe and whether it got the data
static void print_receive(const char *name, SceUID pipe) {
    char buf[16];
    sceClibMemset(buf, 0, sizeof(buf));
    SceSize size = NOT_SET;
    const int result = sceKernelTryReceiveMsgPipe(pipe, buf, sizeof(buf), MSG_PIPE_MODE_ASAP, &size);
    PRINTF(result, "%s: try receive", name);
    if (result == 0) {
        PRINTF(size, "%s: the size it got", name);
        PRINTF(sceClibMemcmp(buf, data, sizeof(data)) == 0, "%s: the bytes start with ABCD", name);
    }
}

static void run_case(const char *name, enum Variant variant) {
    static int made;
    char pipe_name[32];
    sceClibSnprintf(pipe_name, sizeof(pipe_name), "AsyncClosed %d", ++made);

    const SceUID pipe = sceKernelCreateMsgPipe(pipe_name, MSG_PIPE_TYPE_USER, SCE_KERNEL_ATTR_OPENABLE, CAPACITY, NULL);
    PRINTF(test_created(pipe), "%s: create the pipe", name);
    SceUID opened = -1;
    if (variant != DELETE_ONLY) {
        opened = sceKernelOpenMsgPipe(pipe_name);
        PRINTF(test_created(opened), "%s: open it", name);
    }
    const SceUID sentinel = sceKernelCreateMsgPipe("AsyncClosed sentinel", MSG_PIPE_TYPE_USER, 0, CAPACITY, NULL);
    const SceUID blocker = sceKernelCreateMsgPipe("AsyncClosed blocker", MSG_PIPE_TYPE_USER, 0, CAPACITY, NULL);
    for (int i = 0; i < WORKERS; i++)
        sceKernelReceiveMsgPipe(blocker, blocker_bufs[i], sizeof(blocker_bufs[i]), MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, NULL, NULL);
    TEST_WAIT_FOR(waiting_receivers(blocker) == WORKERS);
    PRINTF(waiting_receivers(blocker), "%s: receivers waiting on the blocker pipe", name);

    const SceUID through = (variant == CLOSE_OPENED || variant == DELETE_VIA_OPENED) ? opened : pipe;
    PRINTF(sceKernelSendMsgPipe(through, data, sizeof(data), MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, NULL, NULL), "%s: DONT_WAIT FULL send of 4", name);
    if (variant == CLOSE_OPENED)
        PRINTF(sceKernelCloseMsgPipe(opened), "%s: close the opened UID", name);
    else
        PRINTF(sceKernelDeleteMsgPipe(pipe), "%s: delete the creating UID", name);

    PRINTF(sceKernelSendMsgPipe(sentinel, sentinel_data, sizeof(sentinel_data), MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, NULL, NULL), "%s: DONT_WAIT FULL send of 4 to the sentinel pipe", name);
    PRINTF(sceKernelTrySendMsgPipe(blocker, release_data, sizeof(release_data), MSG_PIPE_MODE_FULL, NULL), "%s: free one worker", name);
    SceUInt32 bits = NOT_SET, timeout = TEST_WAIT_US;
    SceUInt64 user_data;
    PRINTF(sceKernelWaitEvent(sentinel, EVENT_IN, &bits, &user_data, &timeout), "%s: wait for the sentinel's event", name);

    SceUID read_uid = opened;
    if (variant == CLOSE_OPENED) {
        read_uid = pipe;
    } else if (variant == DELETE_ONLY) {
        read_uid = sceKernelCreateMsgPipe(pipe_name, MSG_PIPE_TYPE_USER, SCE_KERNEL_ATTR_OPENABLE, CAPACITY, NULL);
        PRINTF(test_created(read_uid), "%s: create a new pipe with the name", name);
    }
    PRINTF(pattern_of(read_uid), "%s: the pattern of the pipe that is left", name);
    print_receive(name, read_uid);

    int senders = NOT_SET, receivers = NOT_SET;
    sceKernelCancelMsgPipe(blocker, &senders, &receivers);
    TEST_WAIT_FOR(waiting_receivers(blocker) == 0);
    sceKernelDeleteMsgPipe(blocker);
    sceKernelDeleteMsgPipe(sentinel);
    if (variant == CLOSE_OPENED || variant == DELETE_ONLY) {
        sceKernelDeleteMsgPipe(read_uid);
    } else {
        sceKernelCloseMsgPipe(opened);
    }
}

int main(void) {
    run_case("close the opened UID", CLOSE_OPENED);
    run_case("delete the creating UID, send through the opened UID", DELETE_VIA_OPENED);
    run_case("delete the creating UID, send through it", DELETE_VIA_CREATOR);
    run_case("delete the only UID", DELETE_ONLY);

    test_exit();
    return 0;
}
