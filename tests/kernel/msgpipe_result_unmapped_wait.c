// A message pipe send or receive that has to wait, given a result word that isn't all mapped. Each
// case has its own pipe of one page, 0x1000 bytes, and a thread W that makes the call with a timeout of 2
// seconds. The main thread waits until W is waiting or ended, and then makes the opposite call with
// a result word of its own: a send of the 8 bytes "ABCDEFGH" for a receive, a receive of 8 bytes for
// a send. A receive starts with an empty pipe, a send with a pipe full of 'x'. So the call has to
// wait, and the main thread's call serves it if it does. The calls are the syscalls with the
// argument blocks libkernel builds. The result word of W is, by case:
// - mapped, as the control
// - the first byte after a memory block (block_past_end.h), so none of its 4 bytes is mapped
// - 2 bytes before the end of the block, so its first 2 bytes are mapped
// - in a memory block of its own that the main thread frees while W waits, before it makes its call
// Each case prints whether W waits, W's return and whether it timed out, for a receive whether its
// buffer got the 8 bytes, how many bytes of its result area changed (and for the half mapped word
// which of the 2 mapped bytes), W's result word when it is a mapped one, then the return and result
// word of the main thread's call, for its receive how many of the 8 bytes it asked for it wrote over
// a '#' fill and how many are the pipe's 'x', and how many bytes the pipe holds after both calls.
// The wait modes are ASAP and FULL. Last come the same calls with an unmapped result word that don't
// have to wait, a receive with the 8 bytes in the pipe and a send with room, which print the same
// lines but the main thread makes no call after them.
//
// On a PS Vita TV on firmware 3.65 the result word is written before the call waits, so with a word
// that isn't all mapped W never waits and gives 0x80022005, with the mapped bytes of a half mapped
// word written. With the bytes there or room to send, the bytes move first and the call then gives
// 0x80022005. When the word goes away while W waits, the main thread's call moves the bytes, gives
// 0x80022005 and leaves its own result word as it was, and W isn't woken and times out.

#include <psp2/kernel/clib.h>
#include <psp2/kernel/error.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "block_past_end.h"
#include "syscalls.h"
#include "test.h"
#include "threadmgr_extra.h"

#define CAPACITY 0x1000
#define W_PRIORITY 0x80
#define MARKER 0xA5
#define NOT_WRITTEN 0xDEAD
#define GONE_SIZE 0x1000

typedef enum Kind {
    KIND_MAPPED,
    KIND_END,
    KIND_HALF,
    KIND_GONE,
} Kind;

typedef struct Case {
    const char *name;
    int receives;
    SceUInt32 mode;
    Kind kind;
    // Whether the call has to wait, so the main thread makes the opposite call
    int waits;
} Case;

static const Case cases[] = {
    { "receive, ASAP, mapped result", 1, MSG_PIPE_MODE_ASAP, KIND_MAPPED, 1 },
    { "receive, FULL, mapped result", 1, MSG_PIPE_MODE_FULL, KIND_MAPPED, 1 },
    { "send, ASAP, mapped result", 0, MSG_PIPE_MODE_ASAP, KIND_MAPPED, 1 },
    { "send, FULL, mapped result", 0, MSG_PIPE_MODE_FULL, KIND_MAPPED, 1 },
    { "receive, ASAP, result at the block end", 1, MSG_PIPE_MODE_ASAP, KIND_END, 1 },
    { "receive, FULL, result at the block end", 1, MSG_PIPE_MODE_FULL, KIND_END, 1 },
    { "send, ASAP, result at the block end", 0, MSG_PIPE_MODE_ASAP, KIND_END, 1 },
    { "send, FULL, result at the block end", 0, MSG_PIPE_MODE_FULL, KIND_END, 1 },
    { "receive, ASAP, half mapped result", 1, MSG_PIPE_MODE_ASAP, KIND_HALF, 1 },
    { "receive, FULL, half mapped result", 1, MSG_PIPE_MODE_FULL, KIND_HALF, 1 },
    { "send, ASAP, half mapped result", 0, MSG_PIPE_MODE_ASAP, KIND_HALF, 1 },
    { "send, FULL, half mapped result", 0, MSG_PIPE_MODE_FULL, KIND_HALF, 1 },
    { "receive, ASAP, result freed while it waits", 1, MSG_PIPE_MODE_ASAP, KIND_GONE, 1 },
    { "receive, FULL, result freed while it waits", 1, MSG_PIPE_MODE_FULL, KIND_GONE, 1 },
    { "send, ASAP, result freed while it waits", 0, MSG_PIPE_MODE_ASAP, KIND_GONE, 1 },
    { "send, FULL, result freed while it waits", 0, MSG_PIPE_MODE_FULL, KIND_GONE, 1 },
    { "receive with the bytes there, ASAP, result at the block end", 1, MSG_PIPE_MODE_ASAP, KIND_END, 0 },
    { "receive with the bytes there, FULL, result at the block end", 1, MSG_PIPE_MODE_FULL, KIND_END, 0 },
    { "send with room, ASAP, result at the block end", 0, MSG_PIPE_MODE_ASAP, KIND_END, 0 },
    { "send with room, FULL, result at the block end", 0, MSG_PIPE_MODE_FULL, KIND_END, 0 },
    { "receive with the bytes there, ASAP, half mapped result", 1, MSG_PIPE_MODE_ASAP, KIND_HALF, 0 },
    { "send with room, ASAP, half mapped result", 0, MSG_PIPE_MODE_ASAP, KIND_HALF, 0 },
};
#define CASE_COUNT (sizeof(cases) / sizeof(cases[0]))

// Everything is made before the block is found, so no object takes the addresses after it
static SceUID pipes[CASE_COUNT];
static SceUID threads[CASE_COUNT];
static SceUID gone_blocks[CASE_COUNT];
static SceSize *gone_results[CASE_COUNT];

// What W does and records
static const Case *w_case;
static SceUID w_pipe;
static SceSize *w_result;
static SceUInt32 w_timeout;
static volatile int w_done;
static volatile int w_ret;
static char w_buf[8];
static const char message[8] = { 'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H' };

static int w_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    MsgPipeWaitBlock block = { w_case->mode, w_result, &w_timeout, 0 };
    const MsgPipeVector piece = { w_case->receives ? (void *)w_buf : (void *)message, sizeof(message) };
    w_ret = w_case->receives ? syscall_receive_msg_pipe_vector(w_pipe, &piece, 1, &block)
                             : syscall_send_msg_pipe_vector(w_pipe, &piece, 1, &block);
    __atomic_store_n(&w_done, 1, __ATOMIC_RELEASE);
    return 0;
}

// Takes what the pipe holds out and returns how much it was
static int drain(SceUID pipe) {
    static char scratch[CAPACITY];
    SceSize got = 0;
    sceKernelTryReceiveMsgPipe(pipe, scratch, sizeof(scratch), MSG_PIPE_MODE_ASAP, &got);
    return (int)got;
}

// Fills the pipe with 'x'
static void fill(SceUID pipe) {
    static char bytes[CAPACITY];
    sceClibMemset(bytes, 'x', sizeof(bytes));
    sceKernelTrySendMsgPipe(pipe, bytes, sizeof(bytes), MSG_PIPE_MODE_FULL, NULL);
}

static void run_case(unsigned int index) {
    const Case *c = &cases[index];
    const SceUID pipe = pipes[index];
    const SceUID thread = threads[index];
    SceSize *const gone = gone_results[index];

    // A receive that has to wait finds the pipe empty, a send that has to wait finds it full
    if (!c->receives && c->waits)
        fill(pipe);
    if (c->receives && !c->waits)
        sceKernelTrySendMsgPipe(pipe, (void *)message, sizeof(message), MSG_PIPE_MODE_FULL, NULL);

    past_end_fill(MARKER);
    SceSize *result = NULL;
    if (c->kind == KIND_MAPPED) {
        static SceSize mapped_result;
        mapped_result = NOT_WRITTEN;
        result = &mapped_result;
    } else if (c->kind == KIND_END) {
        result = (SceSize *)past_end_end();
    } else if (c->kind == KIND_HALF) {
        result = (SceSize *)(past_end_end() - 2);
    } else {
        *gone = NOT_WRITTEN;
        result = gone;
    }
    sceClibMemset(w_buf, 0, sizeof(w_buf));
    w_case = c;
    w_pipe = pipe;
    w_result = result;
    w_timeout = TEST_WAIT_US;
    w_ret = NOT_WRITTEN;
    w_done = 0;
    sceKernelStartThread(thread, 0, NULL);
    TEST_WAIT_FOR(__atomic_load_n(&w_done, __ATOMIC_ACQUIRE) || test_in_wait(thread, WAIT_TYPE_MSG_PIPE, pipe));
    const int w_waits = test_in_wait(thread, WAIT_TYPE_MSG_PIPE, pipe);

    int m_ret = NOT_WRITTEN;
    SceSize m_result = NOT_WRITTEN;
    // A mark the pipe's bytes don't use, so the main thread's receive shows each byte it wrote
    char received[8];
    sceClibMemset(received, '#', sizeof(received));
    if (c->waits) {
        if (c->kind == KIND_GONE)
            sceKernelFreeMemBlock(gone_blocks[index]);
        SceUInt32 timeout = TEST_WAIT_US;
        MsgPipeWaitBlock block = { MSG_PIPE_MODE_FULL, &m_result, &timeout, 0 };
        const MsgPipeVector piece = { c->receives ? (void *)message : (void *)received, sizeof(message) };
        m_ret = c->receives ? syscall_send_msg_pipe_vector(pipe, &piece, 1, &block)
                            : syscall_receive_msg_pipe_vector(pipe, &piece, 1, &block);
    }
    // The pipe is emptied once W ended, and a wait that still goes on is cancelled so the join returns
    TEST_WAIT_FOR(__atomic_load_n(&w_done, __ATOMIC_ACQUIRE));
    const int w_ended = __atomic_load_n(&w_done, __ATOMIC_ACQUIRE);
    const int left = w_ended ? drain(pipe) : -1;
    if (!w_ended)
        sceKernelCancelMsgPipe(pipe, NULL, NULL);
    test_join_thread(thread);
    sceKernelDeleteMsgPipe(pipe);

    PRINTF(w_waits, "%s: W waits", c->name);
    PRINTF(w_ret, "%s: W's return", c->name);
    PRINTF(w_ret == (int)SCE_KERNEL_ERROR_WAIT_TIMEOUT, "%s: W timed out", c->name);
    if (c->receives)
        PRINTF(sceClibMemcmp(w_buf, message, sizeof(message)) == 0, "%s: W's buffer got the 8 bytes", c->name);
    if (c->kind == KIND_MAPPED)
        PRINTF(*result, "%s: W's result", c->name);
    if (c->kind == KIND_END)
        PRINTF(past_end_changed_count(past_end_end() - PAST_END_AREA, PAST_END_AREA, MARKER), "%s: bytes changed in the result area", c->name);
    if (c->kind == KIND_HALF) {
        PRINTF(past_end_changed(past_end_end() - 2, 2, MARKER), "%s: which of the 2 mapped bytes changed", c->name);
        PRINTF(past_end_changed_count(past_end_end() - PAST_END_AREA, PAST_END_AREA - 2, MARKER), "%s: bytes changed before them", c->name);
    }
    if (c->waits) {
        PRINTF(m_ret, "%s: the main thread's return", c->name);
        PRINTF(m_result, "%s: the main thread's result", c->name);
    }
    if (c->waits && !c->receives) {
        int written = 0;
        int filler = 0;
        for (unsigned int i = 0; i < sizeof(received); i++) {
            written += received[i] != '#';
            filler += received[i] == 'x';
        }
        PRINTF(written, "%s: bytes of the 8 the main thread's receive wrote", c->name);
        PRINTF(filler, "%s: how many of them are the pipe's 'x'", c->name);
    }
    PRINTF(left, "%s: bytes the pipe holds after", c->name);
}

int main(void) {
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_1);

    int made = 1;
    for (unsigned int i = 0; i < CASE_COUNT; i++) {
        pipes[i] = sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, 0, CAPACITY, NULL);
        threads[i] = sceKernelCreateThread("thread", w_entry, W_PRIORITY, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_0, NULL);
        made &= pipes[i] >= 0 && threads[i] >= 0;
        if (cases[i].kind == KIND_GONE) {
            gone_blocks[i] = sceKernelAllocMemBlock("gone", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, GONE_SIZE, NULL);
            void *base = NULL;
            made &= gone_blocks[i] >= 0 && sceKernelGetMemBlockBase(gone_blocks[i], &base) == 0 && base;
            gone_results[i] = base;
        }
    }
    PRINT("make the pipes, the threads and the blocks", made);
    const int found = past_end_open();
    if (found <= 0) {
        if (found == 0)
            test_skip_late("no block has 64 KiB in no block after it");
        else
            test_exit();
        return 0;
    }

    for (unsigned int i = 0; i < CASE_COUNT; i++)
        run_case(i);
    past_end_close();
    test_exit();
    return 0;
}
