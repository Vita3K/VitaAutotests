// Message pipe vector sends and receives where the array of pieces is fine but the buffer of a
// piece is unmapped. Unmapped means the address after the block of block_past_end.h, and every case
// runs on a fresh pipe with a result word of 0xA5A5A5A5. The calls are send and receive, each as the
// wait call and the try call, each in mode FULL and mode ASAP. Every call has room or bytes to
// finish, and the wait calls have a timeout, so a call that waits ends. A receive starts with the 16
// bytes "0123456789abcdef" in the pipe, a send with an empty pipe. Each case prints the result of
// the call, the result word, how many bytes the pipe holds after, and whether those bytes are the
// ones expected from the part that moved. A send prints the bytes in the pipe, and a receive prints
// the bytes the pipe still holds and whether each mapped piece got its bytes. The cases:
// - two pieces of 4 bytes, the first one mapped and the second one unmapped
// - the same with the first one unmapped and the second one mapped
// - a piece of 0 bytes with an unmapped buffer after a mapped piece of 4 bytes
// - a piece of 0 bytes with an unmapped buffer before a mapped piece of 4 bytes
// - a single piece of 0 bytes with an unmapped buffer
// - last, a single piece of 16 bytes that starts 8 bytes before the end of the block, so half of it
//   is mapped and half unmapped
//
// On a PS Vita TV on firmware 3.65 the buffers aren't checked before the call moves bytes. The pieces
// move one at a time, and the first unmapped one gives 0x80022005 with the result word left as it was,
// while the pieces before it stay moved. A send moves nothing of the half mapped piece. A receive
// writes the mapped half of it, and the 16 bytes stay in the pipe. A piece of 0 bytes never touches
// its buffer, and a single one ends like any call that moves nothing.

#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "block_past_end.h"
#include "test.h"
#include "threadmgr_extra.h"

#define MARKER 0xA5A5A5A5
#define PIPE_SIZE 0x100
#define PIECE 4
#define STRADDLE 16
#define STRADDLE_MAPPED 8

typedef struct Form {
    const char *name;
    int receives;
    int is_try;
    SceUInt32 mode;
} Form;

static const Form forms[] = {
    { "send FULL", 0, 0, MSG_PIPE_MODE_FULL },
    { "send ASAP", 0, 0, MSG_PIPE_MODE_ASAP },
    { "try send FULL", 0, 1, MSG_PIPE_MODE_FULL },
    { "try send ASAP", 0, 1, MSG_PIPE_MODE_ASAP },
    { "receive FULL", 1, 0, MSG_PIPE_MODE_FULL },
    { "receive ASAP", 1, 0, MSG_PIPE_MODE_ASAP },
    { "try receive FULL", 1, 1, MSG_PIPE_MODE_FULL },
    { "try receive ASAP", 1, 1, MSG_PIPE_MODE_ASAP },
};
#define FORM_COUNT (sizeof(forms) / sizeof(forms[0]))

// What a case gives a call: the pieces, how many bytes of the 16 the call is expected to move for
// the mapped piece in front, and which pieces are mapped buffers
#define CASE_COUNT 6
static const char *const case_names[CASE_COUNT] = {
    "mapped piece, then unmapped piece",
    "unmapped piece, then mapped piece",
    "mapped piece, then empty unmapped piece",
    "empty unmapped piece, then mapped piece",
    "single empty unmapped piece",
    "piece half mapped",
};

static const char data[STRADDLE + 1] = "0123456789abcdef";
// The buffers of the pieces: one for each mapped piece of a case
static char first[PIECE], second[PIECE];
static char scratch[0x100];
// Every pipe is made before the block is found, so no pipe takes the addresses after it
#define PIPE_COUNT (CASE_COUNT * FORM_COUNT + 4)
static SceUID pipes[PIPE_COUNT];
static unsigned int pipes_taken;

static int make_pipes(void) {
    for (unsigned int i = 0; i < PIPE_COUNT; i++) {
        pipes[i] = sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, 0, PIPE_SIZE, NULL);
        if (pipes[i] < 0)
            return 0;
    }
    return 1;
}

// Returns a pipe no case used yet, holding the 16 bytes when the call receives
static SceUID fresh_pipe(const Form *f) {
    if (pipes_taken == PIPE_COUNT) {
        PRINT("a pipe is left", 0);
        return -1;
    }
    const SceUID pipe = pipes[pipes_taken++];
    if (f->receives)
        sceKernelTrySendMsgPipe(pipe, (void *)data, STRADDLE, MSG_PIPE_MODE_FULL, NULL);
    return pipe;
}

// Takes what the pipe holds into scratch and returns how much it was
static int drain(SceUID pipe) {
    SceSize got = 0;
    sceClibMemset(scratch, 0, sizeof(scratch));
    sceKernelTryReceiveMsgPipe(pipe, scratch, sizeof(scratch), MSG_PIPE_MODE_ASAP, &got);
    return (int)got;
}

// The array a case gives a call, with the buffers of its mapped pieces set for the call. A send
// gets the data in them, a receive gets them cleared.
static int make_pieces(const Form *f, unsigned int which, MsgPipeVector *pieces) {
    char *const unmapped = past_end_end();
    char *const edge = past_end_end() - STRADDLE_MAPPED;
    if (f->receives) {
        sceClibMemset(first, 0, sizeof(first));
        sceClibMemset(second, 0, sizeof(second));
        sceClibMemset(edge, 0, STRADDLE_MAPPED);
    } else {
        sceClibMemcpy(first, data, PIECE);
        sceClibMemcpy(second, data + PIECE, PIECE);
        sceClibMemcpy(edge, data, STRADDLE_MAPPED);
    }
    switch (which) {
    case 0:
        pieces[0] = (MsgPipeVector){ first, PIECE };
        pieces[1] = (MsgPipeVector){ unmapped, PIECE };
        return 2;
    case 1:
        pieces[0] = (MsgPipeVector){ unmapped, PIECE };
        pieces[1] = (MsgPipeVector){ second, PIECE };
        return 2;
    case 2:
        pieces[0] = (MsgPipeVector){ first, PIECE };
        pieces[1] = (MsgPipeVector){ unmapped, 0 };
        return 2;
    case 3:
        pieces[0] = (MsgPipeVector){ unmapped, 0 };
        pieces[1] = (MsgPipeVector){ second, PIECE };
        return 2;
    case 4:
        pieces[0] = (MsgPipeVector){ unmapped, 0 };
        return 1;
    default:
        pieces[0] = (MsgPipeVector){ edge, STRADDLE };
        return 1;
    }
}

static void run_case(const Form *f, unsigned int which) {
    MsgPipeVector pieces[2];
    const SceUID pipe = fresh_pipe(f);
    if (pipe < 0)
        return;
    const int count = make_pieces(f, which, pieces);
    SceSize result = MARKER;
    SceUInt32 timeout = TEST_WAIT_US;
    int ret;
    if (f->receives && f->is_try)
        ret = sceKernelTryReceiveMsgPipeVector(pipe, pieces, count, f->mode, &result);
    else if (f->receives)
        ret = sceKernelReceiveMsgPipeVector(pipe, pieces, count, f->mode, &result, &timeout);
    else if (f->is_try)
        ret = sceKernelTrySendMsgPipeVector(pipe, pieces, count, f->mode, &result);
    else
        ret = sceKernelSendMsgPipeVector(pipe, pieces, count, f->mode, &result, &timeout);
    PRINTF(ret, "%s, %s", f->name, case_names[which]);
    PRINTF(result, "%s, %s: the result word", f->name, case_names[which]);
    if (f->receives) {
        const char *const edge = past_end_end() - STRADDLE_MAPPED;
        if (which == 0 || which == 2)
            PRINTF(sceClibMemcmp(first, data, PIECE) == 0, "%s, %s: the first piece got its bytes", f->name, case_names[which]);
        // After an empty first piece the second one gets the first bytes
        if (which == 1 || which == 3)
            PRINTF(sceClibMemcmp(second, data + (which == 1 ? PIECE : 0), PIECE) == 0, "%s, %s: the second piece got its bytes", f->name, case_names[which]);
        if (which == 5) {
            PRINTF(past_end_changed_count(edge, STRADDLE_MAPPED, 0), "%s, %s: bytes the mapped half got", f->name, case_names[which]);
            PRINTF(sceClibMemcmp(edge, data, STRADDLE_MAPPED) == 0, "%s, %s: the mapped half got the first bytes", f->name, case_names[which]);
        }
    }
    const int left = drain(pipe);
    PRINTF(left, "%s, %s: bytes in the pipe after", f->name, case_names[which]);
    if (f->receives)
        PRINTF(left <= STRADDLE && sceClibMemcmp(scratch, data + STRADDLE - left, left) == 0, "%s, %s: the bytes left are the end of the 16", f->name, case_names[which]);
    else
        PRINTF(left <= STRADDLE && sceClibMemcmp(scratch, data + (which == 3 ? PIECE : 0), left) == 0, "%s, %s: the bytes in the pipe are the ones sent", f->name, case_names[which]);
    sceKernelDeleteMsgPipe(pipe);
}

int main(void) {
    PRINT("make the pipes", make_pipes());
    const int found = past_end_open();
    if (found <= 0) {
        if (found == 0)
            test_skip_late("no block has 64 KiB in no block after it");
        else
            test_exit();
        return 0;
    }
    past_end_fill(0);

    // The cases that go farthest into unmapped memory come last
    for (unsigned int which = 0; which < CASE_COUNT; which++)
        for (unsigned int i = 0; i < FORM_COUNT; i++)
            run_case(&forms[i], which);

    for (unsigned int i = pipes_taken; i < PIPE_COUNT; i++)
        sceKernelDeleteMsgPipe(pipes[i]);
    past_end_close();
    test_exit();
    return 0;
}
