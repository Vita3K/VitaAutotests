// How long a vector list a DONT_WAIT message pipe send takes, and whether a send that waits takes the
// same list. The test allocates a 4 MiB memory block and fills it with a list of 0x80000 pieces. The
// first piece is 1 byte 'A' and every other piece has size 0, all pointing at a valid buffer, so
// the call moves 1 byte whatever the count. For each count of 0x10000, 0x20000, 0x40000 and 0x80000
// pieces the test runs two cases on fresh 4 KiB pipes:
// - a DONT_WAIT FULL send of the first count pieces. It prints the result, and when that is 0 it
//   waits for the pipe's IN or error event for at most 2 s and prints its result, bits and the two
//   halves of its user data. Then it receives what the pipe holds with a try receive and prints the
//   size. When the call fails the wait is skipped and those lines print their preset values.
// - a try send of the same pieces with FULL. It prints the result and the size, then the result
//   and the size a try receive gets.
// Every DONT_WAIT request ends before the next one starts, since the test waits for its event.
//
// On a PS Vita TV on firmware 3.65 the DONT_WAIT send returns 0 for 0x10000, 0x20000 and 0x40000
// pieces (512 KiB, 1 MiB and 2 MiB) and fails with 0x8002710B (NO_MEMORY) for 0x80000 pieces
// (4 MiB).
// Each send that returns 0 leaves the IN event with the user data 0x0000000100000000, and the try
// receive gets the 1 byte. The send that fails queues nothing, so its try receive returns
// 0x80028223 with size 0. The try send returns 0 and sends 1 byte for every count, 0x80000
// included, and the try receive after it gets that 1 byte.
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define PIPE_SIZE 0x1000
#define MAX_COUNT 0x80000
#define NOT_RUN 0xDEAD
#define EVENT_ERROR 0x10

static char piece_buf[4] = { 'A', 'B', 'C', 'D' };
static SceSize send_size;
static SceSize try_size;
static SceSize receive_size;
static char receive_buf[16];

static void run_count(const MsgPipeVector *list, int count) {
    // The DONT_WAIT send
    SceUID pipe = sceKernelCreateMsgPipe("async", MSG_PIPE_TYPE_USER, 0, PIPE_SIZE, NULL);
    PRINTF(test_created(pipe), "count 0x%X: create the pipe", count);
    send_size = NOT_RUN;
    const int ret = sceKernelSendMsgPipeVector(pipe, list, count, MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, &send_size, NULL);
    int wait_ret = NOT_RUN;
    SceUInt32 pattern = NOT_RUN;
    SceUInt64 user_data = 0xDEADDEADDEADDEADull;
    if (ret == 0) {
        SceUInt32 timeout = TEST_WAIT_US;
        wait_ret = sceKernelWaitEvent(pipe, EVENT_IN | EVENT_ERROR, &pattern, &user_data, &timeout);
    }
    receive_size = NOT_RUN;
    const int receive_ret = sceKernelTryReceiveMsgPipe(pipe, receive_buf, sizeof(receive_buf), MSG_PIPE_MODE_ASAP, &receive_size);
    PRINTF(ret, "count 0x%X: DONT_WAIT FULL send", count);
    PRINTF(wait_ret, "count 0x%X: DONT_WAIT send, wait for the event", count);
    PRINTF(pattern, "count 0x%X: DONT_WAIT send, the event's bits", count);
    PRINTF((int)(user_data & 0xFFFFFFFF), "count 0x%X: DONT_WAIT send, the low half of its user data", count);
    PRINTF((int)(user_data >> 32), "count 0x%X: DONT_WAIT send, the high half of its user data", count);
    PRINTF(receive_ret, "count 0x%X: DONT_WAIT send, try receive", count);
    PRINTF(receive_size, "count 0x%X: DONT_WAIT send, bytes received", count);
    PRINTF(sceKernelDeleteMsgPipe(pipe), "count 0x%X: delete the pipe", count);

    // The send that waits, called without waiting
    pipe = sceKernelCreateMsgPipe("try", MSG_PIPE_TYPE_USER, 0, PIPE_SIZE, NULL);
    PRINTF(test_created(pipe), "count 0x%X: create the second pipe", count);
    try_size = NOT_RUN;
    PRINTF(sceKernelTrySendMsgPipeVector(pipe, list, count, MSG_PIPE_MODE_FULL, &try_size), "count 0x%X: try send", count);
    PRINTF(try_size, "count 0x%X: try send, bytes sent", count);
    receive_size = NOT_RUN;
    const int receive_ret2 = sceKernelTryReceiveMsgPipe(pipe, receive_buf, sizeof(receive_buf), MSG_PIPE_MODE_ASAP, &receive_size);
    PRINTF(receive_ret2, "count 0x%X: try send, try receive", count);
    PRINTF(receive_size, "count 0x%X: try send, bytes received", count);
    PRINTF(sceKernelDeleteMsgPipe(pipe), "count 0x%X: delete the second pipe", count);
}

int main(void) {
    const SceUID block = sceKernelAllocMemBlock("list", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, MAX_COUNT * sizeof(MsgPipeVector), NULL);
    if (block < 0) {
        test_skip("no 4 MiB memory block");
        return 0;
    }
    MsgPipeVector *list = NULL;
    sceKernelGetMemBlockBase(block, (void **)&list);
    for (int i = 0; i < MAX_COUNT; i++) {
        list[i].base = piece_buf;
        list[i].size = i == 0 ? 1 : 0;
    }

    for (int count = 0x10000; count <= MAX_COUNT; count *= 2)
        run_count(list, count);

    PRINT("free the block", sceKernelFreeMemBlock(block));
    test_exit();
    return 0;
}
