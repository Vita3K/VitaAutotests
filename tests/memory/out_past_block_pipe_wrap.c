// A message pipe receive whose buffer runs past the end of a memory block when the pipe's data
// wraps around the end of its ring, so the receive moves it in two pieces. The block is found as
// in out_past_block_end (common/block_past_end.h). The pipe is made with a size of 16, which is
// rounded up to a page, so the test first sends and receives 0x1000 - 16 bytes to move the ring's
// start to 16 bytes before its end. Then it sends "ABCDEFGHIJKLMNOP", receives 8 and sends
// "abcdefgh", so the data is "IJKLMNOP" at the end of the ring and "abcdefgh" at its beginning. Then the receive of 16 bytes with
// sceKernelTryReceiveMsgPipe goes to a buffer in the block, set to 0xA5 first, and the test prints
// the result, a mask of the bytes the call changed (bit n for byte n), whether the bytes written
// match the start of the data, and the bytes left in the pipe, then receives what is left into a
// buffer that is mapped and prints whether it is the end of the data. The cases are 16 bytes
// before the end of the block, so the whole receive fits, and 12 bytes before it, so 4 bytes of the
// second piece run past it. The app itself never touches the addresses after the block.
//
// On a PS Vita TV on firmware 3.65 the receive with room for 16 bytes returns 0, writes the 16
// bytes in order and leaves the pipe empty. The receive 12 bytes before the end fails with
// 0x80022005 (INVALID_MEMORY_ACCESS) and writes "IJKLMNOP" and "abcd" (mask 0xFFF). The first piece,
// which was written whole, has left the pipe, and the second stays: the pipe holds the 8 bytes
// "abcdefgh".
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "block_past_end.h"
#include "test.h"
#include "threadmgr_extra.h"

#define MARKER 0xA5
#define RING 16

// Fills the ring up to 16 bytes before its end, since the capacity is rounded up to a page
static char filler[0x1000 - RING];

static void run_case(const char *name, SceUID pipe, unsigned int back) {
    char scratch[RING];
    char first[RING + 1] = "ABCDEFGHIJKLMNOP";
    char second[9] = "abcdefgh";
    // The ring is a page, so moving its start to 16 bytes before its end makes the data wrap
    sceKernelTrySendMsgPipe(pipe, filler, sizeof(filler), MSG_PIPE_MODE_FULL, NULL);
    sceKernelTryReceiveMsgPipe(pipe, filler, sizeof(filler), MSG_PIPE_MODE_FULL, NULL);
    sceKernelTrySendMsgPipe(pipe, first, RING, MSG_PIPE_MODE_FULL, NULL);
    sceKernelTryReceiveMsgPipe(pipe, scratch, 8, MSG_PIPE_MODE_FULL, NULL);
    sceKernelTrySendMsgPipe(pipe, second, 8, MSG_PIPE_MODE_FULL, NULL);

    past_end_fill(MARKER);
    char *const out = past_end_end() - back;
    const int result = sceKernelTryReceiveMsgPipe(pipe, out, RING, MSG_PIPE_MODE_FULL, NULL);
    PRINTF(result, "%s", name);
    const unsigned int written = back < RING ? back : RING;
    PRINTF(past_end_changed(out, written, MARKER), "%s: the bytes it changed", name);
    PRINTF(sceClibMemcmp(out, "IJKLMNOPabcdefgh", written) == 0, "%s: they are the start of the data", name);

    SceKernelMppInfo info = { .size = sizeof(info) };
    sceKernelGetMsgPipeInfo(pipe, &info);
    const int held = info.bufSize - info.freeSize;
    PRINTF(held, "%s: the bytes left in the pipe", name);
    if (held > 0) {
        PRINTF(sceKernelTryReceiveMsgPipe(pipe, scratch, held, MSG_PIPE_MODE_FULL, NULL),
            "%s: receive them", name);
        PRINTF(sceClibMemcmp(scratch, "IJKLMNOPabcdefgh" + RING - held, held) == 0, "%s: they are the end of the data", name);
    }
}

int main(void) {
    // The pipes are made before the gap is picked, so their memory can't land in it
    const SceUID pipe_a = sceKernelCreateMsgPipe("past end 1", MSG_PIPE_TYPE_USER, 0, RING, NULL);
    const SceUID pipe_b = sceKernelCreateMsgPipe("past end 2", MSG_PIPE_TYPE_USER, 0, RING, NULL);
    const int found = past_end_open();
    if (found <= 0) {
        sceKernelDeleteMsgPipe(pipe_a);
        sceKernelDeleteMsgPipe(pipe_b);
        if (found == 0)
            test_skip("no block has 64 KiB in no block after it");
        else
            test_exit();
        return 0;
    }

    run_case("receive of 16 bytes with room for them", pipe_a, 16);
    run_case("receive of 16 bytes, 12 bytes before the end", pipe_b, 12);

    past_end_close();
    sceKernelDeleteMsgPipe(pipe_a);
    sceKernelDeleteMsgPipe(pipe_b);
    test_exit();
    return 0;
}
