// What a FULL receive does when its buffer goes away while it waits, a send leaves its bytes in the
// pipe, and the buffer is mapped again before the next send. A receiver W waits for 16 bytes with a
// FULL receive on a 4 KiB pipe, with its buffer in a 4 KiB USER_RW block and a timeout of 3 s. The
// main thread frees the block, sends "abcdefgh" with a FULL send, allocates a block of the same
// size again, which takes the same address, fills it with '.', and sends "ijklmnop" with a FULL
// send. Then it joins W. It prints the result of each send and its size, whether the new block has
// the same address, W's result and size, bytes 1, 8, 9 and 16 of W's buffer, and what is left in
// the pipe, taken by a try receive of 4096 afterwards, with its first and eighth byte.
//
// On a PS Vita TV on firmware 3.65 the first send gives 0x80022005 and leaves its size as it was,
// and its 8 bytes stay in the pipe. The new block has the same address. The second send gives 0
// with size 8: W gets the 8 bytes of the first send, but none of the second, keeps waiting and
// times out with 0x80028005 and size 8. The second send's "ijklmnop" is left in the pipe.

#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define CAPACITY 4096
#define BLOCK_SIZE 0x1000
#define WAITER_TIMEOUT 3000000
#define NOT_DONE 0xDEAD

static SceUID pipe;
static char *block_base;
static SceSize waiter_size = NOT_DONE;
static volatile int waiter_ret = NOT_DONE;
static volatile int waiter_done;

static int waiter_thread(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt timeout = WAITER_TIMEOUT;
    waiter_ret = sceKernelReceiveMsgPipe(pipe, block_base, 16, MSG_PIPE_MODE_FULL, &waiter_size, &timeout);
    __atomic_store_n(&waiter_done, 1, __ATOMIC_RELEASE);
    return 0;
}

static SceUID alloc_block(void) {
    const SceUID block = sceKernelAllocMemBlock("remapped", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, BLOCK_SIZE, NULL);
    void *base = NULL;
    sceKernelGetMemBlockBase(block, &base);
    block_base = base;
    sceClibMemset(block_base, '.', BLOCK_SIZE);
    return block;
}

static int send(const char *bytes, SceSize *size) {
    static char buffer[8];
    sceClibMemcpy(buffer, bytes, 8);
    *size = NOT_DONE;
    SceUInt timeout = WAITER_TIMEOUT;
    return sceKernelSendMsgPipe(pipe, buffer, 8, MSG_PIPE_MODE_FULL, size, &timeout);
}

int main(void) {
    pipe = sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, 0, CAPACITY, NULL);
    const SceUID first = alloc_block();
    char *const first_base = block_base;

    const SceUID thread = sceKernelCreateThread("waiter", waiter_thread, SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x4000, 0, 0, NULL);
    sceKernelStartThread(thread, 0, NULL);
    TEST_WAIT_FOR(__atomic_load_n(&waiter_done, __ATOMIC_ACQUIRE) || test_in_wait(thread, WAIT_TYPE_MSG_PIPE, pipe));
    const int waiter_waits = test_in_wait(thread, WAIT_TYPE_MSG_PIPE, pipe);
    const int freed = sceKernelFreeMemBlock(first);

    SceSize first_size;
    const int first_ret = send("abcdefgh", &first_size);
    const SceUID second = alloc_block();
    const int same_address = block_base == first_base;
    SceSize second_size;
    const int second_ret = same_address ? send("ijklmnop", &second_size) : NOT_DONE;
    test_join_thread(thread);

    const char received[4] = { block_base[0], block_base[7], block_base[8], block_base[15] };
    static char left[CAPACITY];
    sceClibMemset(left, '.', sizeof(left));
    SceSize left_size = NOT_DONE;
    const int left_ret = sceKernelTryReceiveMsgPipe(pipe, left, CAPACITY, MSG_PIPE_MODE_ASAP, &left_size);
    sceKernelFreeMemBlock(second);
    sceKernelDeleteMsgPipe(pipe);

    PRINT("the waiter waits on the pipe", waiter_waits);
    PRINT("free the block", freed);
    PRINT("the first send's result", first_ret);
    PRINT("the first send's size", first_size);
    PRINT("the new block has the same address", same_address);
    if (same_address) {
        PRINT("the second send's result", second_ret);
        PRINT("the second send's size", second_size);
        PRINT("the waiter's result", waiter_ret);
        PRINT("the waiter's size", waiter_size);
        PRINT("the waiter's byte 1", received[0]);
        PRINT("the waiter's byte 8", received[1]);
        PRINT("the waiter's byte 9", received[2]);
        PRINT("the waiter's byte 16", received[3]);
        PRINT("the try receive of what is left", left_ret);
        PRINT("its size", left_size);
        PRINT("its first byte", left[0]);
        PRINT("its eighth byte", left[7]);
    }
    test_exit();
    return 0;
}
