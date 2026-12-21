// Whether the callback forms of the vector sends and receives run callbacks after a DONT_WAIT call
// that fails. The test makes a callback that counts its runs. Before each case it runs any pending
// callback with sceKernelCheckCallback, resets the count, and notifies the callback with
// sceKernelNotifyCallback so one run is pending. Then it makes one call of sceKernelSendMsgPipeVectorCB
// or sceKernelReceiveMsgPipeVectorCB with a mode of FULL and DONT_WAIT and one 1 byte piece, and
// prints what the call returned and how many times the callback ran during it. The cases, for the
// send and then for the receive:
// - a count of 0
// - a mode with the unknown bit 0x200 added
// - a call that works (a send to an empty pipe, a receive from a pipe that holds 1 byte), after
//   which the test waits for the pipe's event, so the request is over
// - a call while 255 DONT_WAIT receives are pending, so the process is at its limit of pending
//   calls. The test makes those receives first on an empty pipe, then runs this case for the send
//   and the receive, then deletes the pipe to end them and waits until a DONT_WAIT send to another
//   pipe is accepted again.
// - last, a NULL list with a count of 1, and a list at address 0x10, where nothing is mapped
// Whatever the cases do afterwards, the callback's pending run is cleared and the pipes deleted.
//
// On a PS Vita TV on firmware 3.65 the send and the receive give the same results. The callback
// does not run for the three argument errors: the NULL list returns 0x80020006, the count of 0
// returns 0x8002000F and the extra mode bit returns 0x80020010, each with 0 runs. The callback runs
// once for every other call: the unmapped list returns 0x80022005, the call that works returns 0
// and the call with 255 receives pending returns 0x80028225. All 255 pending receives are accepted.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define PIPE_SIZE 0x1000
#define LIMIT 255
#define NOT_RUN 0xDEAD
#define EVENT_ERROR 0x10
#define MODE (MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT)

static volatile int runs;
static SceUID callback;
static char piece_buf[4] = { 'A', 'B', 'C', 'D' };
static char receive_buf[4];
// Nothing is mapped at the first page
static const MsgPipeVector *const unmapped = (const MsgPipeVector *)0x10;
static MsgPipeVector piece = { piece_buf, 1 };
static MsgPipeVector receive_piece = { receive_buf, 1 };
static SceSize sizes[2][8];
static SceUInt32 pending_timeout = 5000000;
static char pending_buf[LIMIT][1];
static SceSize pending_size;

static int counting_callback(int notify_id, int count, int arg, void *common) {
    (void)notify_id;
    (void)count;
    (void)arg;
    (void)common;
    runs++;
    return 0;
}

static const char *const form_names[2] = { "send", "receive" };

// Makes one call and prints its result and the callback's runs
static void run_call(int receive, int index, const char *what, SceUID pipe, const MsgPipeVector *list, int count, SceUInt32 mode) {
    sceKernelCheckCallback();
    runs = 0;
    sceKernelNotifyCallback(callback, 1);
    sizes[receive][index] = NOT_RUN;
    SceInt32 ret;
    if (receive)
        ret = sceKernelReceiveMsgPipeVectorCB(pipe, list, count, mode, &sizes[receive][index], NULL);
    else
        ret = sceKernelSendMsgPipeVectorCB(pipe, list, count, mode, &sizes[receive][index], NULL);
    const int ran = runs;
    sceKernelCheckCallback();
    PRINTF(ret, "%s, %s: the call", form_names[receive], what);
    PRINTF(ran, "%s, %s: runs of the callback during it", form_names[receive], what);
}

static SceUID make_pipe(void) {
    return sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, 0, PIPE_SIZE, NULL);
}

// Waits for the event of the pipe's request, for at most 2 s, and prints its result
static void wait_end(const char *form, const char *what, SceUID pipe, SceUInt32 bits) {
    SceUInt32 pattern = NOT_RUN;
    SceUInt64 user_data;
    SceUInt32 timeout = TEST_WAIT_US;
    PRINTF(sceKernelWaitEvent(pipe, bits | EVENT_ERROR, &pattern, &user_data, &timeout), "%s, %s: wait for the event", form, what);
}

static int plain_send_accepted(SceUID pipe) {
    static SceSize size;
    return sceKernelSendMsgPipe(pipe, piece_buf, 1, MODE, &size, NULL) == 0;
}

int main(void) {
    callback = sceKernelCreateCallback("count", 0, counting_callback, NULL);
    PRINT("create the callback", test_created(callback));

    for (int receive = 0; receive < 2; receive++) {
        const MsgPipeVector *list = receive ? &receive_piece : &piece;
        SceUID pipe = make_pipe();
        run_call(receive, 1, "a count of 0", pipe, list, 0, MODE);
        run_call(receive, 2, "an unknown mode bit", pipe, list, 1, MODE | 0x200);
        PRINTF(sceKernelDeleteMsgPipe(pipe), "%s: delete the pipe", form_names[receive]);

        pipe = make_pipe();
        if (receive)
            sceKernelTrySendMsgPipe(pipe, piece_buf, 1, MSG_PIPE_MODE_FULL, NULL);
        run_call(receive, 4, "a call that works", pipe, list, 1, MODE);
        wait_end(form_names[receive], "a call that works", pipe, receive ? EVENT_OUT : EVENT_IN);
        PRINTF(sceKernelDeleteMsgPipe(pipe), "%s: delete the second pipe", form_names[receive]);
    }

    // The limit: 255 receives pending on an empty pipe
    const SceUID blocker = make_pipe();
    int accepted = 0;
    for (int i = 0; i < LIMIT; i++)
        accepted += sceKernelReceiveMsgPipe(blocker, pending_buf[i], 1, MODE, &pending_size, &pending_timeout) == 0;
    PRINT("pending receives accepted", accepted);
    const SceUID other = make_pipe();
    for (int receive = 0; receive < 2; receive++)
        run_call(receive, 5, "255 calls pending", other, receive ? &receive_piece : &piece, 1, MODE);
    PRINT("delete the pipe the receives wait on", sceKernelDeleteMsgPipe(blocker));
    TEST_WAIT_FOR(plain_send_accepted(other));
    wait_end("end", "the requests", other, EVENT_IN);
    PRINT("delete the last pipe", sceKernelDeleteMsgPipe(other));

    // The lists a call can't read go last
    for (int receive = 0; receive < 2; receive++) {
        const SceUID pipe = make_pipe();
        run_call(receive, 0, "a NULL list", pipe, NULL, 1, MODE);
        run_call(receive, 3, "an unmapped list", pipe, unmapped, 1, MODE);
        PRINTF(sceKernelDeleteMsgPipe(pipe), "%s: delete the pipe of the unreadable lists", form_names[receive]);
    }

    PRINT("delete the callback", sceKernelDeleteCallback(callback));
    test_exit();
    return 0;
}
