// Whether DONT_WAIT message pipe sends reach the pipe in the order they were made. One thread queues
// many DONT_WAIT FULL sends of 4 bytes, each holding its own index, to one pipe, and the test
// reads the indices back in the order the pipe hands them out. A call that returns the pending
// limit result is made again until it is accepted, so the order of the accepted calls is the
// order of the indices. Each case runs 5 times with a fresh pipe. The cases are:
// - a pipe that holds all 200 sends, the main thread receives them all after queueing them
// - a pipe whose one page of buffer is filled first, so the sends have to wait in the pipe, 64
//   sends, the main thread waits until 8 senders wait, receives the fill, then receives the sends
//   one at a time
// - a pipe that holds all 200 sends, with a receiver thread already waiting in a FULL receive
//   of all 200 messages before the first send
//
// On a PS Vita TV on firmware 3.65 every send is accepted and every message arrives in every run,
// but not in the order of the calls. The sends that wait in the full pipe come out of order in every
// run, most of them out of place. In the other two cases a few messages sometimes swap, from 0 to 3
// over the 5 runs, so the test prints no order for them.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define RUNS 5
#define WIDE_COUNT 200
#define NARROW_COUNT 64
#define WIDE_SIZE 0x1000
// A pipe's buffer is a whole number of pages, so a full pipe needs a page of fill
#define PAGE_SIZE 0x1000
#define PENDING_LIMIT_RESULT ((int)0x80028225)
// How long a blocking receive waits for the sends to arrive
#define RECEIVE_TIMEOUT_US 5000000

static SceUID pipe;
// Every pending call may use these after it returned, so each has its own, with static storage
static int values[WIDE_COUNT];
static SceSize send_sizes[WIDE_COUNT];
// The indices read back, in the order read
static int order[WIDE_COUNT];
static char fill[PAGE_SIZE];
static volatile SceSize received_bytes;
static volatile int receiver_result;

static int receiver(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = RECEIVE_TIMEOUT_US;
    SceSize size = 0;
    receiver_result = sceKernelReceiveMsgPipe(pipe, order, WIDE_COUNT * sizeof(int), MSG_PIPE_MODE_FULL, &size, &timeout);
    received_bytes = size;
    return 0;
}

// Queues count DONT_WAIT FULL sends in index order, repeating a call the pending limit refused.
// Returns 0 when all were accepted. A call that still gets the pending limit after all its tries
// ends the batch, so the caller can drain the pipe instead of every later call trying as long.
static int queue_sends(int count) {
    int failed = 0;
    for (int i = 0; i < count; i++) {
        values[i] = i;
        send_sizes[i] = 0;
        int result = 0;
        for (int tries = 0; tries < 5000; tries++) {
            result = sceKernelSendMsgPipe(pipe, &values[i], sizeof(int), MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, &send_sizes[i], NULL);
            if (result != PENDING_LIMIT_RESULT)
                break;
            sceKernelDelayThread(1000);
        }
        if (result == PENDING_LIMIT_RESULT)
            return failed + count - i;
        if (result != 0)
            failed++;
    }
    return failed;
}

static int waiting_senders(void) {
    SceKernelMppInfo info = { .size = sizeof(info) };
    if (sceKernelGetMsgPipeInfo(pipe, &info) < 0)
        return -1;
    return info.numSendWaitThreads;
}

static int waiting_receivers(void) {
    SceKernelMppInfo info = { .size = sizeof(info) };
    if (sceKernelGetMsgPipeInfo(pipe, &info) < 0)
        return -1;
    return info.numReceiveWaitThreads;
}

typedef struct Totals {
    int runs_all_arrived;
    int runs_all_queued;
    int out_of_place;
} Totals;

// Whether the first count entries of order hold every index from 0 to count - 1 once
static int each_index_once(int count) {
    static char seen[WIDE_COUNT];
    for (int i = 0; i < count; i++)
        seen[i] = 0;
    for (int i = 0; i < count; i++) {
        if (order[i] < 0 || order[i] >= count || seen[order[i]])
            return 0;
        seen[order[i]] = 1;
    }
    return 1;
}

// Adds what the first count entries of order show. A run counts as every message arriving only
// when each index came back once.
static void tally(Totals *totals, int count, int arrived_all) {
    if (arrived_all && each_index_once(count))
        totals->runs_all_arrived++;
    for (int i = 0; i < count; i++) {
        if (order[i] != i)
            totals->out_of_place++;
    }
}

// How many messages come out of place changes from run to run, so only whether every message arrived
// is printed, and for the sends that wait whether some came out of order
static void print_totals(const char *name, const Totals *totals) {
    PRINTF(totals->runs_all_queued, "%s: runs where every send was accepted", name);
    PRINTF(totals->runs_all_arrived, "%s: runs where every message arrived", name);
}

int main(void) {
    Totals wide = { 0 };
    Totals narrow = { 0 };
    Totals waiting = { 0 };
    int narrow_blocked_runs = 0;
    int waiting_receiver_runs = 0;

    // Case 1: all sends are queued, then received
    for (int run = 0; run < RUNS; run++) {
        pipe = sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, 0, WIDE_SIZE, NULL);
        for (int i = 0; i < WIDE_COUNT; i++)
            order[i] = -1;
        if (queue_sends(WIDE_COUNT) == 0)
            wide.runs_all_queued++;
        SceUInt32 timeout = RECEIVE_TIMEOUT_US;
        SceSize size = 0;
        const int result = sceKernelReceiveMsgPipe(pipe, order, WIDE_COUNT * sizeof(int), MSG_PIPE_MODE_FULL, &size, &timeout);
        tally(&wide, WIDE_COUNT, result == 0 && size == WIDE_COUNT * sizeof(int));
        sceKernelDeleteMsgPipe(pipe);
    }
    print_totals("sends queued first, a big pipe", &wide);

    // Case 2: the pipe is full, so the sends wait, and are received one at a time after the fill
    for (int run = 0; run < RUNS; run++) {
        pipe = sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, 0, PAGE_SIZE, NULL);
        for (int i = 0; i < NARROW_COUNT; i++)
            order[i] = -1;
        sceKernelTrySendMsgPipe(pipe, fill, sizeof(fill), MSG_PIPE_MODE_FULL, NULL);
        // The waits and receives only run once every send was accepted, so a run without them ends soon
        const int all_queued = queue_sends(NARROW_COUNT) == 0;
        if (all_queued) {
            narrow.runs_all_queued++;
            TEST_WAIT_FOR(waiting_senders() == 8);
        }
        if (waiting_senders() == 8)
            narrow_blocked_runs++;
        SceUInt32 fill_timeout = RECEIVE_TIMEOUT_US;
        if (all_queued)
            sceKernelReceiveMsgPipe(pipe, fill, sizeof(fill), MSG_PIPE_MODE_FULL, NULL, &fill_timeout);
        int arrived = 0;
        for (int i = 0; all_queued && i < NARROW_COUNT; i++) {
            SceUInt32 timeout = RECEIVE_TIMEOUT_US;
            SceSize size = 0;
            if (sceKernelReceiveMsgPipe(pipe, &order[i], sizeof(int), MSG_PIPE_MODE_FULL, &size, &timeout) != 0 || size != sizeof(int))
                break;
            arrived++;
        }
        tally(&narrow, arrived, arrived == NARROW_COUNT);
        sceKernelDeleteMsgPipe(pipe);
    }
    print_totals("sends that wait in a full pipe", &narrow);
    PRINT("sends that wait in a full pipe: some message came out of order", narrow.out_of_place > 0);
    PRINT("runs where 8 senders waited before the first receive", narrow_blocked_runs);

    // Case 3: a receiver waits before the first send
    for (int run = 0; run < RUNS; run++) {
        pipe = sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, 0, WIDE_SIZE, NULL);
        for (int i = 0; i < WIDE_COUNT; i++)
            order[i] = -1;
        received_bytes = 0;
        receiver_result = 0xDEAD;
        const SceUID thread = test_start_thread(receiver);
        TEST_WAIT_FOR(waiting_receivers() == 1);
        if (waiting_receivers() == 1)
            waiting_receiver_runs++;
        if (queue_sends(WIDE_COUNT) == 0)
            waiting.runs_all_queued++;
        test_join_thread(thread);
        tally(&waiting, WIDE_COUNT, receiver_result == 0 && received_bytes == WIDE_COUNT * sizeof(int));
        sceKernelDeleteMsgPipe(pipe);
    }
    print_totals("sends to a waiting receiver", &waiting);
    PRINT("runs where the receiver waited before the first send", waiting_receiver_runs);

    test_exit();
    return 0;
}
