// The six message pipe vector syscalls, called directly with the argument blocks libkernel builds
// for them: send, send with callbacks and try send, receive, receive with callbacks and try receive.
// The wait forms take {mode, result, timeout, unused}, the try forms {mode, result, unused, unused}.
// Unmapped means the first page of the address space, or the address after the block of
// block_past_end.h. Each case prints the result and how many bytes the pipe holds after, and a
// receive also prints whether its buffer got the 4 bytes "ABCD". Each case gets a pipe of its own,
// made before the block is found. A receive starts with those 4 bytes in the pipe, a send with an
// empty pipe, and every wait has a timeout, so a call that waits ends. The cases, for each of the
// six calls:
// - garbage in the unused words of the block, and the block 0x10 bytes before the end of a memory
//   block, which works
// - a NULL block, also with an id of no object
// - the block in the last 12 bytes before the block end for the wait calls, in the last 8 for the
//   try calls, where the fields they use are mapped but the 0x10 bytes the kernel copies aren't
// - an unmapped timeout with an id of no object, with a semaphore and with a live pipe
// - a vector array with two elements whose second one is unmapped, once with a NULL base in the
//   first element and once with a valid base
// - an unmapped result word and a read only result word, on a call that moves the bytes
// - the receives with mode PEEK (0x100) and the second element unmapped, and with mode 0x110, which
//   is PEEK with DONT_WAIT, and PEEK with an unmapped vector array
// - last, the two calls with callbacks given a pending callback, with a valid block and with a NULL
//   block, and whether the callback ran by the end of the call
//
// On a PS Vita TV on firmware 3.65 the six calls give the same result in each case, except for mode
// 0x110 below. A valid block, garbage in the unused words and the block 0x10 bytes from the end
// give 0 and move the 4 bytes. A block in the last 12 bytes (8 for the try calls), a NULL block, an
// unmapped block and a NULL block with an id of no object give 0x80022005, and nothing moves. An
// unmapped timeout gives 0x80028221 with an id of no object and with a semaphore, and 0x80022005
// with a pipe, where nothing moves. A NULL base in the first vector element gives 0x80020006. A
// valid first element with an unmapped second one, and an unmapped array, give 0x80022005 and
// nothing moves. An unmapped and a read only result word give 0x80022005 after the bytes moved, and
// the read only word doesn't change. A peek with the second element unmapped and one with an
// unmapped array give 0x80022005 and leave the 4 bytes in the pipe. A plain peek gives 0, fills the
// buffer and leaves the 4 bytes in the pipe. Mode 0x110 gives 0 for both receives that wait. The
// wait for the pipe's event then gives 0, the buffer has the bytes, the pipe keeps its 4 bytes and
// the result word is still 0xDEAD. Try receive gives 0x80020010 and moves nothing. With a pending
// callback, a valid block runs the callback before the call ends, and a NULL block gives 0x80022005
// and runs it only at the next sceKernelCheckCallback.
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "block_past_end.h"
#include "syscalls.h"
#include "test.h"

#define KIB 0x400
#define ENABLE_OPEN 0x4000
#define MARKER 0xA5A5A5A5
#define NOT_WRITTEN 0xDEAD

// The option struct games pass, which ends at strBaseBlockName
typedef struct AllocOpt {
    SceSize size;
    SceUInt32 attr;
    SceSize alignment;
    SceUInt32 reserved;
    const char *baseBlockName;
} AllocOpt;

// The four words of either block
typedef struct Block {
    SceUInt32 word[4];
} Block;

typedef struct Form {
    const char *name;
    SceInt32 (*call)(SceUID, const MsgPipeVector *, SceUInt32, const void *);
    int is_try;
    int receives;
    int callbacks;
} Form;

#define FORM_CALL(fn, block_type)                                                                  \
    static SceInt32 call_##fn(SceUID id, const MsgPipeVector *vectors, SceUInt32 count, const void *block) { \
        return syscall_##fn(id, vectors, count, (const block_type *)block);                        \
    }

FORM_CALL(send_msg_pipe_vector, MsgPipeWaitBlock)
FORM_CALL(send_msg_pipe_vector_cb, MsgPipeWaitBlock)
FORM_CALL(try_send_msg_pipe_vector, MsgPipeTryBlock)
FORM_CALL(receive_msg_pipe_vector, MsgPipeWaitBlock)
FORM_CALL(receive_msg_pipe_vector_cb, MsgPipeWaitBlock)
FORM_CALL(try_receive_msg_pipe_vector, MsgPipeTryBlock)

static const Form forms[] = {
    { "send", call_send_msg_pipe_vector, 0, 0, 0 },
    { "send with callbacks", call_send_msg_pipe_vector_cb, 0, 0, 1 },
    { "try send", call_try_send_msg_pipe_vector, 1, 0, 0 },
    { "receive", call_receive_msg_pipe_vector, 0, 1, 0 },
    { "receive with callbacks", call_receive_msg_pipe_vector_cb, 0, 1, 1 },
    { "try receive", call_try_receive_msg_pipe_vector, 1, 1, 0 },
};
#define FORM_COUNT (sizeof(forms) / sizeof(forms[0]))

static const void *const unmapped = (const void *)0x10;

static char message[4] = { 'A', 'B', 'C', 'D' };
static char out[8];
static SceUInt32 wait_us;
// The first byte after the block of block_past_end.h
static char *page_end;
// Every pipe is made before the block is found, so no pipe takes the addresses after it
#define PIPE_COUNT 160
static SceUID pipes[PIPE_COUNT];
static unsigned int pipes_taken;
static char *readable, *writable;
static volatile int callback_runs;

static int callback_entry(int notify_id, int count, int arg, void *common) {
    (void)notify_id;
    (void)count;
    (void)arg;
    (void)common;
    callback_runs++;
    return 0;
}

// Makes the pipes the cases take, and returns whether all of them were made
static int make_pipes(void) {
    for (unsigned int i = 0; i < PIPE_COUNT; i++) {
        pipes[i] = sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, 0, 0x100, NULL);
        if (pipes[i] < 0)
            return 0;
    }
    return 1;
}

// Returns a pipe no case used yet, holding the 4 bytes when the call receives
static SceUID fresh_pipe(const Form *f) {
    if (pipes_taken == PIPE_COUNT) {
        PRINT("a pipe is left", 0);
        return -1;
    }
    const SceUID pipe = pipes[pipes_taken++];
    if (f->receives)
        sceKernelTrySendMsgPipe(pipe, message, sizeof(message), MSG_PIPE_MODE_FULL, NULL);
    return pipe;
}

// Takes what the pipe holds out and returns how much it was
static int drain(SceUID pipe) {
    char scratch[0x100];
    SceSize got = 0;
    sceKernelTryReceiveMsgPipe(pipe, scratch, sizeof(scratch), MSG_PIPE_MODE_ASAP, &got);
    return (int)got;
}

// Makes the block of form f with the timeout the wait calls get
static Block block_of(const Form *f, SceUInt32 mode, SceSize *result) {
    Block block = { { mode, (SceUInt32)result, f->is_try ? 0 : (SceUInt32)&wait_us, 0 } };
    return block;
}

// The vector of one 4 byte piece, the message for a send and the buffer for a receive
static MsgPipeVector piece_of(const Form *f) {
    MsgPipeVector piece = { f->receives ? (void *)out : (void *)message, sizeof(message) };
    return piece;
}

// The size of the block a form's call uses before the block end
static SceSize used_size(const Form *f) {
    return f->is_try ? 8 : 12;
}

// Calls form f and prints its result, and when pipe isn't -1 what the pipe holds after and whether a
// receive filled its buffer.
static int call_case(const Form *f, const char *what, SceUID id, SceUID pipe, const MsgPipeVector *vectors, SceUInt32 count, const void *block) {
    sceClibMemset(out, 0, sizeof(out));
    wait_us = TEST_WAIT_US;
    const int ret = f->call(id, vectors, count, block);
    PRINTF(ret, "%s, %s", f->name, what);
    if (pipe >= 0) {
        if (f->receives)
            PRINTF(sceClibMemcmp(out, message, sizeof(message)) == 0, "%s, %s: the buffer got the bytes", f->name, what);
        PRINTF(drain(pipe), "%s, %s: bytes left in the pipe", f->name, what);
    }
    return ret;
}

// A call on a fresh pipe with the given vectors
static void vectors_case(const Form *f, const char *what, const MsgPipeVector *vectors, SceUInt32 count, const void *block) {
    const SceUID pipe = fresh_pipe(f);
    call_case(f, what, pipe, pipe, vectors, count, block);
    sceKernelDeleteMsgPipe(pipe);
}

// A call on a fresh pipe with the vector of one piece
static void pipe_case(const Form *f, const char *what, const void *block) {
    const MsgPipeVector piece = piece_of(f);
    vectors_case(f, what, &piece, 1, block);
}

static void block_cases(const Form *f) {
    Block block = block_of(f, MSG_PIPE_MODE_FULL, NULL);
    pipe_case(f, "valid block", &block);

    if (f->is_try)
        block.word[2] = 0xDEADBEEF;
    block.word[3] = 0xDEADBEEF;
    pipe_case(f, "garbage in the unused words", &block);

    block = block_of(f, MSG_PIPE_MODE_FULL, NULL);
    char *const inside = page_end - 0x10;
    sceClibMemcpy(inside, &block, sizeof(block));
    pipe_case(f, "block 0x10 bytes from the end", inside);
}

static void block_bad_cases(const Form *f) {
    Block block = block_of(f, MSG_PIPE_MODE_FULL, NULL);
    char *const end = page_end - used_size(f);
    sceClibMemcpy(end, &block, used_size(f));
    pipe_case(f, "block at the end", end);
    pipe_case(f, "no block", NULL);
    pipe_case(f, "unmapped block", unmapped);
    const MsgPipeVector piece = piece_of(f);
    call_case(f, "no block with an id of no object", -1, -1, &piece, 1, NULL);
}

static void timeout_cases(const Form *f) {
    if (f->is_try)
        return;
    Block block = { { MSG_PIPE_MODE_FULL, 0, (SceUInt32)unmapped, 0 } };
    const MsgPipeVector piece = piece_of(f);
    call_case(f, "unmapped timeout with an id of no object", -1, -1, &piece, 1, &block);
    const SceUID sema = sceKernelCreateSema("sema", 0, 0, 1, NULL);
    call_case(f, "unmapped timeout with a semaphore", sema, -1, &piece, 1, &block);
    sceKernelDeleteSema(sema);
    pipe_case(f, "unmapped timeout with a pipe", &block);
}

// The vector array in the last 8 bytes of the block, so its second element is unmapped
static void vector_cases(const Form *f) {
    Block block = block_of(f, MSG_PIPE_MODE_FULL, NULL);
    MsgPipeVector *const array = (MsgPipeVector *)(page_end - sizeof(MsgPipeVector));
    array[0].base = NULL;
    array[0].size = sizeof(message);
    vectors_case(f, "second element unmapped, first with a NULL base", array, 2, &block);
    array[0] = piece_of(f);
    vectors_case(f, "second element unmapped, first valid", array, 2, &block);
    vectors_case(f, "array unmapped", unmapped, 1, &block);
}

static void result_cases(const Form *f) {
    SceSize size = NOT_WRITTEN;
    Block block = block_of(f, MSG_PIPE_MODE_FULL, &size);
    pipe_case(f, "result word", &block);
    PRINTF(size, "%s, result word: its value", f->name);

    block = block_of(f, MSG_PIPE_MODE_FULL, (SceSize *)unmapped);
    pipe_case(f, "unmapped result word", &block);

    if (readable == NULL)
        return;
    SceSize *const view = (SceSize *)(readable + 0x100);
    *(volatile SceSize *)(writable + 0x100) = MARKER;
    block = block_of(f, MSG_PIPE_MODE_FULL, view);
    pipe_case(f, "read only result word", &block);
    PRINTF(*(volatile SceSize *)(writable + 0x100) != MARKER, "%s, read only result word: the word changed", f->name);
}

// A receive in PEEK mode, then in mode 0x110, which only a receive takes
static void peek_cases(const Form *f) {
    if (!f->receives)
        return;
    MsgPipeVector *const array = (MsgPipeVector *)(page_end - sizeof(MsgPipeVector));
    Block block = block_of(f, MSG_PIPE_MODE_DONT_REMOVE, NULL);
    array[0] = piece_of(f);
    vectors_case(f, "peek with the second element unmapped", array, 2, &block);
    vectors_case(f, "peek with the array unmapped", unmapped, 1, &block);
    const MsgPipeVector piece = piece_of(f);
    vectors_case(f, "peek", &piece, 1, &block);

    // PEEK with DONT_WAIT finishes later, so the call is followed by a wait for the pipe's event
    static SceSize size;
    size = NOT_WRITTEN;
    block = block_of(f, MSG_PIPE_MODE_DONT_REMOVE | MSG_PIPE_MODE_DONT_WAIT, &size);
    const SceUID pipe = fresh_pipe(f);
    call_case(f, "mode 0x110", pipe, -1, &piece, 1, &block);
    if (!f->is_try) {
        SceUInt32 pattern = 0;
        SceUInt64 user_data = 0;
        SceUInt32 timeout = TEST_WAIT_US;
        PRINTF(sceKernelWaitEvent(pipe, EVENT_OUT, &pattern, &user_data, &timeout), "%s, mode 0x110: wait for the event", f->name);
    }
    PRINTF(size, "%s, mode 0x110: its result word", f->name);
    PRINTF(sceClibMemcmp(out, message, sizeof(message)) == 0, "%s, mode 0x110: the buffer got the bytes", f->name);
    PRINTF(drain(pipe), "%s, mode 0x110: bytes left in the pipe", f->name);
    sceKernelDeleteMsgPipe(pipe);
}

// Runs the callback of the thread and tells how many times it ran by the end of the call
static void callback_case(const Form *f, SceUID callback, const char *what, const void *block) {
    callback_runs = 0;
    sceKernelNotifyCallback(callback, 1);
    const SceUID pipe = fresh_pipe(f);
    const MsgPipeVector piece = piece_of(f);
    call_case(f, what, pipe, pipe, &piece, 1, block);
    PRINTF(callback_runs, "%s, %s: callback runs by the end of the call", f->name, what);
    sceKernelCheckCallback();
    PRINTF(callback_runs, "%s, %s: callback runs after a check", f->name, what);
    sceKernelDeleteMsgPipe(pipe);
}

int main(void) {
    // The same 64 KiB block twice, the second mapping read only
    AllocOpt opt = { .size = sizeof(opt), .attr = ENABLE_OPEN };
    const SceUID original = sceKernelAllocMemBlock("msgpipe ro", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 64 * KIB, (SceKernelAllocMemBlockOpt *)&opt);
    const SceUID opened = original >= 0 ? sceKernelOpenMemBlock("msgpipe ro", 0x10) : original;
    PRINT("open the read only view", test_created(opened));
    if (opened >= 0) {
        sceKernelGetMemBlockBase(original, (void **)&writable);
        sceKernelGetMemBlockBase(opened, (void **)&readable);
    }
    PRINT("make the pipes", make_pipes());
    const SceUID callback = sceKernelCreateCallback("callback", 0, callback_entry, NULL);
    const int found = past_end_open();
    if (found <= 0) {
        if (found == 0)
            test_skip_late("no block has 64 KiB in no block after it");
        else
            test_exit();
        return 0;
    }
    page_end = past_end_end();
    sceClibMemset(page_end - PAST_END_AREA, 0, PAST_END_AREA);

    for (unsigned int i = 0; i < FORM_COUNT; i++)
        block_cases(&forms[i]);
    for (unsigned int i = 0; i < FORM_COUNT; i++)
        peek_cases(&forms[i]);
    for (unsigned int i = 0; i < FORM_COUNT; i++)
        result_cases(&forms[i]);

    // Calls that may crash an implementation go last
    for (unsigned int i = 0; i < FORM_COUNT; i++)
        block_bad_cases(&forms[i]);
    for (unsigned int i = 0; i < FORM_COUNT; i++)
        timeout_cases(&forms[i]);
    for (unsigned int i = 0; i < FORM_COUNT; i++)
        vector_cases(&forms[i]);

    for (unsigned int i = 0; i < FORM_COUNT; i++) {
        if (!forms[i].callbacks)
            continue;
        Block valid = block_of(&forms[i], MSG_PIPE_MODE_FULL, NULL);
        callback_case(&forms[i], callback, "valid block", &valid);
        callback_case(&forms[i], callback, "no block", NULL);
    }
    sceKernelDeleteCallback(callback);

    if (opened >= 0)
        sceKernelCloseMemBlock(opened);
    if (original >= 0)
        sceKernelFreeMemBlock(original);
    for (unsigned int i = pipes_taken; i < PIPE_COUNT; i++)
        sceKernelDeleteMsgPipe(pipes[i]);
    past_end_close();
    test_exit();
    return 0;
}
