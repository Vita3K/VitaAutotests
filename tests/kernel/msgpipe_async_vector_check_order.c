// Vector message pipe calls with dont wait set and a bad list, count or mode. The test makes one 4
// KiB pipe, presets each size variable to 0xDEAD, and runs these cases:
// - a full vector send of one 4 byte piece with dont wait and a count of 0
// - a full vector send with mode 0x110, which adds the bit 0x100 on top of full and dont wait
// - a full vector receive of one 4 byte piece with dont wait and a count of 0
// - a vector receive with mode 0x210, which adds the bit 0x200 on top of dont wait
// The test prints whether each of those four size variables was written. Then it sends 4 other
// bytes with a try send, receives them with a try receive, and prints whether the bytes received
// are the bytes sent. Last come two vector sends with a NULL list, one with a count of 1 and one
// with a count of 0, since a NULL list may crash an implementation. The test prints whether their
// size variables were written. The pipe is deleted at the end.
//
// On a PS Vita TV on firmware 3.65 a count of 0 gives 0x8002000F (ILLEGAL_COUNT) and the extra mode
// bits give 0x80020010 (ILLEGAL_MODE), and none of these calls writes its size. The try send and
// try receive after them move the 4 bytes whole. A NULL list gives 0x80020006 (ILLEGAL_ADDR) with a
// count of 1 and with a count of 0, so the list is checked before the count, and neither writes its
// size.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

// The size preset before each call, which no call should write
#define NOT_WRITTEN 0xDEAD

int main(void) {
    char four[4] = { 'A', 'B', 'C', 'D' };
    char after[4] = { 'E', 'F', 'G', 'H' };
    char out[4] = { 0, 0, 0, 0 };
    MsgPipeVector one = { four, sizeof(four) };
    SceSize size_count0 = NOT_WRITTEN;
    SceSize size_mode110 = NOT_WRITTEN;
    SceSize size_receive_count0 = NOT_WRITTEN;
    SceSize size_receive_mode210 = NOT_WRITTEN;
    SceSize size_null_count1 = NOT_WRITTEN;
    SceSize size_null_count0 = NOT_WRITTEN;
    SceSize got = 0;

    const SceUID pipe = sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, 0, 0x1000, NULL);
    PRINT("create the pipe", test_created(pipe));

    PRINT("full send with dont wait and a count of 0", sceKernelSendMsgPipeVector(pipe, &one, 0, MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, &size_count0, NULL));
    PRINT("full send with mode 0x110 and dont wait", sceKernelSendMsgPipeVector(pipe, &one, 1, MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT | MSG_PIPE_MODE_DONT_REMOVE, &size_mode110, NULL));
    PRINT("full receive with dont wait and a count of 0", sceKernelReceiveMsgPipeVector(pipe, &one, 0, MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, &size_receive_count0, NULL));
    PRINT("receive with mode 0x210 and dont wait", sceKernelReceiveMsgPipeVector(pipe, &one, 1, 0x200 | MSG_PIPE_MODE_DONT_WAIT, &size_receive_mode210, NULL));

    PRINT("the full send with a count of 0 wrote its size", size_count0 != NOT_WRITTEN);
    PRINT("the send with mode 0x110 wrote its size", size_mode110 != NOT_WRITTEN);
    PRINT("the full receive with a count of 0 wrote its size", size_receive_count0 != NOT_WRITTEN);
    PRINT("the receive with mode 0x210 wrote its size", size_receive_mode210 != NOT_WRITTEN);

    // A try send and a try receive of other bytes, so a piece left by a bad call would come out first
    PRINT("try send of 4 bytes after the bad calls", sceKernelTrySendMsgPipe(pipe, after, sizeof(after), MSG_PIPE_MODE_ASAP, NULL));
    PRINT("try receive of 4 bytes after the bad calls", sceKernelTryReceiveMsgPipe(pipe, out, sizeof(out), MSG_PIPE_MODE_ASAP, &got));
    PRINT("the bytes received are the bytes sent", sceClibMemcmp(out, after, sizeof(after)) == 0);
    PRINT("the size received", got);

    // The NULL list cases come last, so a crash on them loses no other output
    PRINT("full send with dont wait and a NULL list and a count of 1", sceKernelSendMsgPipeVector(pipe, NULL, 1, MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, &size_null_count1, NULL));
    PRINT("full send with dont wait and a NULL list and a count of 0", sceKernelSendMsgPipeVector(pipe, NULL, 0, MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, &size_null_count0, NULL));
    PRINT("the send with a NULL list and a count of 1 wrote its size", size_null_count1 != NOT_WRITTEN);
    PRINT("the send with a NULL list and a count of 0 wrote its size", size_null_count0 != NOT_WRITTEN);

    PRINT("delete the pipe", sceKernelDeleteMsgPipe(pipe));

    test_exit();
    return 0;
}
