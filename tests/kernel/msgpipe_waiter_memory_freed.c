// What a message pipe call does when the memory a waiting thread gave it goes away while that
// thread waits. Each case uses a fresh 4 KiB pipe and a memory block of 4 KiB USER_RW, which the
// main thread frees after the waiter is in its wait on the pipe, and before it makes its own call.
// The waiter has a timeout of 3 s and is joined at the end. Everything is printed after the join:
// the return of the main thread's call and the size it reports, for a receive how many of the 8
// bytes it asked for it wrote over a '#' fill and how many are the pipe's '.', the waiter's return,
// the size it reports when that word is not in the freed block, and the bytes left in the pipe,
// taken by a try receive of 4096 afterwards, with how many of them are not '.' and the first of
// those. The cases:
// - a receiver waits with its buffer in the block and its result word elsewhere, and the main
//   thread sends 8 bytes with a FULL send
// - a sender of 8 bytes waits on a full pipe with its buffer in the block and its result word
//   elsewhere, and the main thread receives 8 bytes with an ASAP receive
// - a receiver waits with its result word in the block and its buffer elsewhere, and the main
//   thread sends 8 bytes
// - a sender waits on a full pipe with its result word in the block and its buffer elsewhere, and
//   the main thread receives 8 bytes
// The cases that free a result word go last, since a call that writes the freed word may crash.
//
// On a PS Vita TV on firmware 3.65 the main thread's call gives 0x80022005 in every case and leaves
// its own size as it was, and the waiter isn't woken and times out. A size word of the waiter that
// stays mapped reads 0. The bytes the call moved before it reached the freed memory stay moved: the
// 8 bytes sent to a receiver whose buffer went away stay in the pipe, and a receive from a sender
// whose buffer went away still took 8 bytes out of the pipe and wrote them to its buffer.

#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define CAPACITY 4096
#define BLOCK_SIZE 0x1000
#define WAITER_TIMEOUT 3000000
#define NOT_DONE 0xDEAD
#define SEEN_MAX 16

typedef struct Case {
    const char *name;
    // Whether the waiter sends, so the main thread receives
    int waiter_sends;
    // Whether the freed block holds the waiter's result word, otherwise its buffer
    int free_result;
} Case;

static const Case cases[] = {
    { "a receiver's buffer freed", 0, 0 },
    { "a sender's buffer freed", 1, 0 },
    { "a receiver's result word freed", 0, 1 },
    { "a sender's result word freed", 1, 1 },
};

static const Case *current;
static SceUID pipe;
static char *block_base;
static SceSize *waiter_result;
static char *waiter_buffer;
static SceSize waiter_size_static;
static char waiter_buffer_static[16];
static volatile int waiter_ret = NOT_DONE;
static volatile int waiter_done;

static int waiter_thread(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt timeout = WAITER_TIMEOUT;
    if (current->waiter_sends)
        waiter_ret = sceKernelSendMsgPipe(pipe, waiter_buffer, 8, MSG_PIPE_MODE_FULL, waiter_result, &timeout);
    else
        waiter_ret = sceKernelReceiveMsgPipe(pipe, waiter_buffer, 8, MSG_PIPE_MODE_FULL, waiter_result, &timeout);
    __atomic_store_n(&waiter_done, 1, __ATOMIC_RELEASE);
    return 0;
}

// Counts the bytes of buf other than '.', and copies the first ones into seen
static int count_others(const char *buf, SceSize size, char *seen) {
    int others = 0;
    for (SceSize i = 0; i < size; i++) {
        if (buf[i] == '.')
            continue;
        if (others < SEEN_MAX)
            seen[others] = buf[i];
        others++;
    }
    return others;
}

static void run_case(const Case *c) {
    current = c;
    waiter_ret = NOT_DONE;
    waiter_done = 0;
    waiter_size_static = NOT_DONE;
    sceClibMemset(waiter_buffer_static, '.', sizeof(waiter_buffer_static));

    pipe = sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, 0, CAPACITY, NULL);
    const SceUID block = sceKernelAllocMemBlock("freed", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, BLOCK_SIZE, NULL);
    void *base = NULL;
    sceKernelGetMemBlockBase(block, &base);
    block_base = base;
    sceClibMemset(block_base, '.', BLOCK_SIZE);

    // The sender's bytes are 'S', in whichever place its buffer is
    char *waiter_data = c->free_result ? waiter_buffer_static : block_base;
    waiter_result = c->free_result ? (SceSize *)(void *)(block_base + 0x100) : &waiter_size_static;
    if (c->free_result)
        *waiter_result = NOT_DONE;
    waiter_buffer = waiter_data;
    if (c->waiter_sends)
        sceClibMemset(waiter_buffer, 'S', 8);

    static char fill[CAPACITY];
    sceClibMemset(fill, '.', sizeof(fill));
    if (c->waiter_sends) {
        // A full pipe, so the sender waits
        SceSize filled = 0;
        sceKernelTrySendMsgPipe(pipe, fill, CAPACITY, MSG_PIPE_MODE_FULL, &filled);
    }

    const SceUID thread = sceKernelCreateThread("waiter", waiter_thread, SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x4000, 0, 0, NULL);
    sceKernelStartThread(thread, 0, NULL);
    TEST_WAIT_FOR(__atomic_load_n(&waiter_done, __ATOMIC_ACQUIRE) || test_in_wait(thread, WAIT_TYPE_MSG_PIPE, pipe));
    const int waiter_waits = test_in_wait(thread, WAIT_TYPE_MSG_PIPE, pipe);
    const int freed = sceKernelFreeMemBlock(block);

    // A mark the pipe's bytes don't use, so the receive shows each byte it wrote
    static char main_buffer[CAPACITY];
    sceClibMemset(main_buffer, '#', sizeof(main_buffer));
    SceSize main_size = NOT_DONE;
    SceUInt timeout = WAITER_TIMEOUT;
    int main_ret;
    if (c->waiter_sends) {
        main_ret = sceKernelReceiveMsgPipe(pipe, main_buffer, 8, MSG_PIPE_MODE_ASAP, &main_size, &timeout);
    } else {
        sceClibMemcpy(main_buffer, "abcdefgh", 8);
        main_ret = sceKernelSendMsgPipe(pipe, main_buffer, 8, MSG_PIPE_MODE_FULL, &main_size, &timeout);
    }
    test_join_thread(thread);

    // What is left in the pipe
    static char left[CAPACITY];
    sceClibMemset(left, '.', sizeof(left));
    SceSize left_size = NOT_DONE;
    const int left_ret = sceKernelTryReceiveMsgPipe(pipe, left, CAPACITY, MSG_PIPE_MODE_ASAP, &left_size);
    char seen[SEEN_MAX + 1] = { 0 };
    const int left_others = left_size <= CAPACITY ? count_others(left, left_size, seen) : -1;
    // The 8 bytes the receive asked for, whatever size it reports
    int main_written = 0;
    int main_dots = 0;
    for (int i = 0; i < 8; i++) {
        main_written += main_buffer[i] != '#';
        main_dots += main_buffer[i] == '.';
    }
    sceKernelDeleteMsgPipe(pipe);

    PRINTF(waiter_waits, "%s: the waiter waits on the pipe", c->name);
    PRINTF(freed, "%s: free the block", c->name);
    PRINTF(main_ret, "%s: the main call's result", c->name);
    PRINTF(main_size, "%s: the main call's size", c->name);
    if (c->waiter_sends) {
        PRINTF(main_written, "%s: bytes of the 8 the main call wrote", c->name);
        PRINTF(main_dots, "%s: how many of them are the pipe's '.'", c->name);
        PRINTF(main_buffer[0], "%s: the first of them", c->name);
    }
    PRINTF(waiter_ret, "%s: the waiter's result", c->name);
    if (!c->free_result)
        PRINTF(waiter_size_static, "%s: the waiter's size", c->name);
    if (!c->waiter_sends && c->free_result) {
        PRINTF(waiter_buffer_static[0], "%s: the receiver's first byte", c->name);
        PRINTF(waiter_buffer_static[7], "%s: the receiver's eighth byte", c->name);
    }
    PRINTF(left_ret, "%s: the try receive of what is left", c->name);
    PRINTF(left_size, "%s: its size", c->name);
    PRINTF(left_others, "%s: its bytes other than '.'", c->name);
    PRINTF(seen[0], "%s: the first of them", c->name);
    PRINTF(seen[7], "%s: the eighth of them", c->name);
}

int main(void) {
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        run_case(&cases[i]);
    test_exit();
    return 0;
}
