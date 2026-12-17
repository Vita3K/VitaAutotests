// Waits given a timeout at an unmapped address, in the first page of the address space, for the
// waits that timeout_copy_order leaves out: the event flag wait, the lightweight mutex lock, the
// lightweight condition wait, the message pipe send and receive, plain and vector, the wait on a
// simple event and on a message pipe's event, the wait on several events, the thread end wait and
// the signal wait, each also with callbacks. For each wait the cases are:
// - an unknown id, an object that was deleted, which prints the result and the word the call
//   writes out where it has one (the bits, the size, the pattern, the result entry or the status),
//   which starts at 0xDEAD
// - a live object the wait could take at once, which prints the same, then whether the wait took
//   it: the bits of the event flag (0x1, waited for with clear), the lock count of the lightweight
//   mutex, the bytes in the pipe and its event pattern (a send of 4 bytes into an empty pipe, a
//   receive of 4 bytes from a pipe that holds 4, both with the pipe's bits cleared first), the
//   pattern of an auto reset simple event that holds the bit it is waited for, and of a new pipe
//   waited on for its bit 0x4
// A live condition has no state to take, so the main thread holds its lightweight mutex and a
// thread signals the condition after 2 seconds if the call ignores the timeout. The test prints the
// mutex's lock count after the call. The thread end wait is on a thread that has ended with the
// status 0x1234 and isn't deleted. The lightweight mutex also has a case where another thread
// holds it, so the lock can't end in the user library. The signal wait has no id, so its cases are
// a signal sent to the thread before the call, and no signal, with a thread that sends one after 2
// seconds if the call ignores the timeout. Both print whether a signal is left after the call.
// After each wait on several events the same thread makes one more on a fresh event that holds its
// bit, with a timeout of 2 seconds, and prints its result.
//
// On a PS Vita TV on firmware 3.65 every wait gives 0x80022005, also with an unknown id, and takes
// nothing, with these exceptions. The lightweight mutex lock that can take the mutex at once
// returns 0 and takes it, and so does the lock on the work area of a deleted lightweight mutex.
// Only the lock of a mutex another thread holds gives 0x80022005. The message pipe calls give
// 0x80028221 for an unknown id, and for a live pipe 0x80022005 with nothing moved and the error bit
// 0x10 added to the pipe's pattern. No call writes its out word, the signal sent before is still
// there after the call, and the lightweight mutex stays locked by the main thread after the
// condition wait. The wait on several events after one with an unmapped timeout returns 1. Without
// that wait the PS Vita TV hung once the test had printed DONE.
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/threadmgr/signal.h>

#include "test.h"
#include "threadmgr_extra.h"

#define PIPE_SIZE 4096
#define HELD 4
#define NOT_WRITTEN 0xDEAD
#define EXIT_STATUS 0x1234

enum Type { EVENT_FLAG, LW_MUTEX, LW_COND, SEND, RECEIVE, SEND_VECTOR, RECEIVE_VECTOR, EVENT, PIPE_EVENT, MULTIPLE, THREAD_END };

typedef struct Kind {
    const char *name;
    enum Type type;
    int callbacks;
} Kind;

static const Kind kinds[] = {
    { "event flag wait", EVENT_FLAG, 0 },
    { "event flag wait with callbacks", EVENT_FLAG, 1 },
    { "lightweight mutex lock", LW_MUTEX, 0 },
    { "lightweight mutex lock with callbacks", LW_MUTEX, 1 },
    { "lightweight condition wait", LW_COND, 0 },
    { "lightweight condition wait with callbacks", LW_COND, 1 },
    { "message pipe send", SEND, 0 },
    { "message pipe send with callbacks", SEND, 1 },
    { "message pipe receive", RECEIVE, 0 },
    { "message pipe receive with callbacks", RECEIVE, 1 },
    { "message pipe vector send", SEND_VECTOR, 0 },
    { "message pipe vector send with callbacks", SEND_VECTOR, 1 },
    { "message pipe vector receive", RECEIVE_VECTOR, 0 },
    { "message pipe vector receive with callbacks", RECEIVE_VECTOR, 1 },
    { "simple event wait", EVENT, 0 },
    { "simple event wait with callbacks", EVENT, 1 },
    { "message pipe event wait", PIPE_EVENT, 0 },
    { "message pipe event wait with callbacks", PIPE_EVENT, 1 },
    { "multiple events wait", MULTIPLE, 0 },
    { "multiple events wait with callbacks", MULTIPLE, 1 },
    { "thread end wait", THREAD_END, 0 },
    { "thread end wait with callbacks", THREAD_END, 1 },
};

static SceUInt32 *const unmapped = (SceUInt32 *)0x10;
static SceUID object, watchdog_stop, release, main_thread;
static SceKernelLwMutexWork lw_mutex;
static SceKernelLwCondWork lw_cond;
static char buf[HELD];
static SceUInt32 out;
static SceUInt64 user_data;
static WaitEvent events[1];
static ResultEvent results[1];
static volatile int held;

static int is_pipe_transfer(enum Type type) {
    return type == SEND || type == RECEIVE || type == SEND_VECTOR || type == RECEIVE_VECTOR;
}

// Whether the call has a word it writes out
static int has_out(enum Type type) {
    return type != LW_MUTEX && type != LW_COND;
}

static int thread_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    return EXIT_STATUS;
}

// Creates the object in a state the wait can take at once
static void create(const Kind *kind) {
    switch (kind->type) {
    case EVENT_FLAG:
        object = sceKernelCreateEventFlag("timeout copy unmapped", 0, 0x1, NULL);
        break;
    case LW_MUTEX:
        sceKernelCreateLwMutex(&lw_mutex, "timeout copy unmapped", 0, 0, NULL);
        break;
    case LW_COND:
        sceKernelCreateLwMutex(&lw_mutex, "timeout copy unmapped", 0, 0, NULL);
        sceKernelCreateLwCond(&lw_cond, "timeout copy unmapped", 0, &lw_mutex, NULL);
        break;
    case SEND:
    case SEND_VECTOR:
    case PIPE_EVENT:
        object = sceKernelCreateMsgPipe("timeout copy unmapped", MSG_PIPE_TYPE_USER, 0, PIPE_SIZE, NULL);
        if (kind->type != PIPE_EVENT)
            sceKernelClearEvent(object, 0);
        break;
    case RECEIVE:
    case RECEIVE_VECTOR:
        object = sceKernelCreateMsgPipe("timeout copy unmapped", MSG_PIPE_TYPE_USER, 0, PIPE_SIZE, NULL);
        sceKernelTrySendMsgPipe(object, buf, HELD, MSG_PIPE_MODE_FULL, NULL);
        sceKernelClearEvent(object, 0);
        break;
    case EVENT:
    case MULTIPLE:
        object = sceKernelCreateSimpleEvent("timeout copy unmapped", EVENT_ATTR_AUTO_RESET, 0, NULL);
        sceKernelSetEvent(object, EVENT_BIT_A, 0);
        break;
    case THREAD_END:
        object = test_start_thread(thread_entry);
        sceKernelWaitThreadEnd(object, NULL, NULL);
        break;
    }
}

// Deletes the object the wait is on. A condition's mutex stays until finish().
static void destroy(const Kind *kind) {
    switch (kind->type) {
    case EVENT_FLAG: sceKernelDeleteEventFlag(object); break;
    case LW_MUTEX: sceKernelDeleteLwMutex(&lw_mutex); break;
    case LW_COND: sceKernelDeleteLwCond(&lw_cond); break;
    case EVENT:
    case MULTIPLE: sceKernelDeleteSimpleEvent(object); break;
    case THREAD_END: sceKernelDeleteThread(object); break;
    default: sceKernelDeleteMsgPipe(object); break;
    }
}

static void finish(const Kind *kind) {
    if (kind->type == LW_COND)
        sceKernelDeleteLwMutex(&lw_mutex);
}

static int call(const Kind *kind, SceUInt32 *timeout) {
    const int cb = kind->callbacks;
    const MsgPipeVector vector = { buf, HELD };
    SceSize *const size = (SceSize *)&out;
    switch (kind->type) {
    case EVENT_FLAG: {
        const SceUInt32 mode = SCE_EVENT_WAITOR | SCE_EVENT_WAITCLEAR;
        return cb ? sceKernelWaitEventFlagCB(object, 0x1, mode, &out, timeout) : sceKernelWaitEventFlag(object, 0x1, mode, &out, timeout);
    }
    case LW_MUTEX:
        return cb ? sceKernelLockLwMutexCB(&lw_mutex, 1, timeout) : sceKernelLockLwMutex(&lw_mutex, 1, timeout);
    case LW_COND:
        return cb ? sceKernelWaitLwCondCB(&lw_cond, timeout) : sceKernelWaitLwCond(&lw_cond, timeout);
    case SEND:
        return cb ? sceKernelSendMsgPipeCB(object, buf, HELD, MSG_PIPE_MODE_ASAP, size, timeout)
                  : sceKernelSendMsgPipe(object, buf, HELD, MSG_PIPE_MODE_ASAP, size, timeout);
    case RECEIVE:
        return cb ? sceKernelReceiveMsgPipeCB(object, buf, HELD, MSG_PIPE_MODE_ASAP, size, timeout)
                  : sceKernelReceiveMsgPipe(object, buf, HELD, MSG_PIPE_MODE_ASAP, size, timeout);
    case SEND_VECTOR:
        return cb ? sceKernelSendMsgPipeVectorCB(object, &vector, 1, MSG_PIPE_MODE_ASAP, size, timeout)
                  : sceKernelSendMsgPipeVector(object, &vector, 1, MSG_PIPE_MODE_ASAP, size, timeout);
    case RECEIVE_VECTOR:
        return cb ? sceKernelReceiveMsgPipeVectorCB(object, &vector, 1, MSG_PIPE_MODE_ASAP, size, timeout)
                  : sceKernelReceiveMsgPipeVector(object, &vector, 1, MSG_PIPE_MODE_ASAP, size, timeout);
    case EVENT:
        return cb ? sceKernelWaitEventCB(object, EVENT_BIT_A, &out, &user_data, timeout) : sceKernelWaitEvent(object, EVENT_BIT_A, &out, &user_data, timeout);
    case PIPE_EVENT:
        return cb ? sceKernelWaitEventCB(object, 0x4, &out, &user_data, timeout) : sceKernelWaitEvent(object, 0x4, &out, &user_data, timeout);
    case MULTIPLE: {
        events[0].eventId = object;
        events[0].eventPattern = EVENT_BIT_A;
        results[0].result = NOT_WRITTEN;
        const int result = cb ? sceKernelWaitMultipleEventsCB(events, 1, EVENT_WAIT_MODE_OR, results, timeout)
                              : sceKernelWaitMultipleEvents(events, 1, EVENT_WAIT_MODE_OR, results, timeout);
        out = results[0].result;
        return result;
    }
    default:
        return cb ? sceKernelWaitThreadEndCB(object, (int *)&out, timeout) : sceKernelWaitThreadEnd(object, (int *)&out, timeout);
    }
}

static SceUInt32 pattern_of(SceUID id) {
    SceUInt32 pattern = NOT_WRITTEN;
    const int result = sceKernelGetEventPattern(id, &pattern);
    return result < 0 ? (SceUInt32)result : pattern;
}

static int lw_mutex_count(void) {
    LwMutexInfo info = { .size = sizeof(info) };
    const int result = sceKernelGetLwMutexInfo(&lw_mutex, &info);
    return result < 0 ? result : info.currentCount;
}

// Signals the condition of the main thread's wait if it is still there after 2 seconds
static int lw_cond_watchdog_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = TEST_WAIT_US;
    if (sceKernelWaitSema(watchdog_stop, 1, &timeout) < 0)
        sceKernelSignalLwCondAll(&lw_cond);
    return 0;
}

// Sends the main thread a signal if it is still waiting after 2 seconds
static int signal_watchdog_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = TEST_WAIT_US;
    if (sceKernelWaitSema(watchdog_stop, 1, &timeout) < 0)
        sceKernelSendSignal(main_thread);
    return 0;
}

static SceUID start_watchdog(SceKernelThreadEntry entry) {
    watchdog_stop = sceKernelCreateSema("timeout copy unmapped watchdog", 0, 0, 1, NULL);
    return test_start_thread(entry);
}

static void stop_watchdog(SceUID watchdog) {
    sceKernelSignalSema(watchdog_stop, 1);
    test_join_thread(watchdog);
    sceKernelDeleteSema(watchdog_stop);
}

// A multiple events wait that works, on an event that holds the bit it waits for
static int working_multiple_wait(void) {
    const SceUID event = sceKernelCreateSimpleEvent("timeout copy unmapped working", 0, 0, NULL);
    sceKernelSetEvent(event, EVENT_BIT_A, 0);
    WaitEvent wait = { event, EVENT_BIT_A };
    ResultEvent result;
    SceUInt32 timeout = TEST_WAIT_US;
    const int ret = sceKernelWaitMultipleEvents(&wait, 1, EVENT_WAIT_MODE_OR, &result, &timeout);
    sceKernelDeleteSimpleEvent(event);
    return ret;
}

static void unknown_case(const Kind *kind) {
    create(kind);
    destroy(kind);
    if (kind->type == LW_COND)
        sceKernelLockLwMutex(&lw_mutex, 1, NULL);
    out = NOT_WRITTEN;
    const int result = call(kind, unmapped);
    const int working = kind->type == MULTIPLE ? working_multiple_wait() : 0;
    if (kind->type == LW_COND)
        sceKernelUnlockLwMutex(&lw_mutex, 1);
    finish(kind);

    PRINTF(result, "%s with an unknown id", kind->name);
    if (has_out(kind->type))
        PRINTF(out, "%s with an unknown id: the word it writes out", kind->name);
    if (kind->type == MULTIPLE)
        PRINTF(working, "%s with an unknown id: the working wait after it", kind->name);
}

static void live_case(const Kind *kind) {
    create(kind);
    SceUID watchdog = -1;
    if (kind->type == LW_COND) {
        sceKernelLockLwMutex(&lw_mutex, 1, NULL);
        watchdog = start_watchdog(lw_cond_watchdog_entry);
    }
    out = NOT_WRITTEN;
    const int result = call(kind, unmapped);
    const int working = kind->type == MULTIPLE ? working_multiple_wait() : 0;
    if (watchdog >= 0)
        stop_watchdog(watchdog);

    PRINTF(result, "%s with a live object", kind->name);
    if (has_out(kind->type))
        PRINTF(out, "%s with a live object: the word it writes out", kind->name);
    if (kind->type == MULTIPLE)
        PRINTF(working, "%s with a live object: the working wait after it", kind->name);
    switch (kind->type) {
    case EVENT_FLAG: {
        SceKernelEventFlagInfo info = { .size = sizeof(info) };
        sceKernelGetEventFlagInfo(object, &info);
        PRINTF(info.currentPattern, "%s with a live object: the bits after", kind->name);
        break;
    }
    case LW_MUTEX: {
        const int count = lw_mutex_count();
        PRINTF(count, "%s with a live object: the lock count after", kind->name);
        if (count > 0)
            sceKernelUnlockLwMutex(&lw_mutex, count);
        break;
    }
    case LW_COND:
        PRINTF(lw_mutex_count(), "%s with a live object: the mutex's lock count after", kind->name);
        sceKernelUnlockLwMutex(&lw_mutex, 1);
        break;
    case EVENT:
    case PIPE_EVENT:
    case MULTIPLE:
        PRINTF(pattern_of(object), "%s with a live object: the event pattern after", kind->name);
        break;
    default:
        break;
    }
    if (is_pipe_transfer(kind->type)) {
        SceKernelMppInfo info = { .size = sizeof(info) };
        sceKernelGetMsgPipeInfo(object, &info);
        PRINTF(info.bufSize - info.freeSize, "%s with a live object: the bytes in the pipe after", kind->name);
        PRINTF(pattern_of(object), "%s with a live object: the event pattern after", kind->name);
    }
    destroy(kind);
    finish(kind);
}

// Takes the lightweight mutex and keeps it until the release semaphore is signaled
static int holder_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    sceKernelLockLwMutex(&lw_mutex, 1, NULL);
    held = 1;
    SceUInt32 timeout = TEST_WAIT_US;
    sceKernelWaitSema(release, 1, &timeout);
    sceKernelUnlockLwMutex(&lw_mutex, 1);
    return 0;
}

static void held_lw_mutex_case(const Kind *kind) {
    sceKernelCreateLwMutex(&lw_mutex, "timeout copy unmapped", 0, 0, NULL);
    release = sceKernelCreateSema("timeout copy unmapped release", 0, 0, 1, NULL);
    held = 0;
    const SceUID holder = test_start_thread(holder_entry);
    TEST_WAIT_FOR(held);
    const int result = call(kind, unmapped);
    const int count = lw_mutex_count();
    sceKernelSignalSema(release, 1);
    test_join_thread(holder);
    sceKernelDeleteSema(release);
    sceKernelDeleteLwMutex(&lw_mutex);

    PRINTF(result, "%s held by another thread", kind->name);
    PRINTF(count, "%s held by another thread: the lock count after", kind->name);
}

// Whether a signal is left for the thread, taken with a wait of 1 ms
static int signal_left(void) {
    SceUInt32 timeout = 1000;
    return sceKernelWaitSignal(0, 0, &timeout) == 0;
}

static void signal_cases(int callbacks) {
    const char *const name = callbacks ? "signal wait with callbacks" : "signal wait";

    sceKernelSendSignal(main_thread);
    int result = callbacks ? sceKernelWaitSignalCB(0, 0, unmapped) : sceKernelWaitSignal(0, 0, unmapped);
    int left = signal_left();
    PRINTF(result, "%s with a signal sent before", name);
    PRINTF(left, "%s with a signal sent before: a signal is left after", name);

    const SceUID watchdog = start_watchdog(signal_watchdog_entry);
    result = callbacks ? sceKernelWaitSignalCB(0, 0, unmapped) : sceKernelWaitSignal(0, 0, unmapped);
    stop_watchdog(watchdog);
    left = signal_left();
    PRINTF(result, "%s with no signal", name);
    PRINTF(left, "%s with no signal: a signal is left after", name);
}

int main(void) {
    main_thread = sceKernelGetThreadId();
    const int count = sizeof(kinds) / sizeof(kinds[0]);
    for (int i = 0; i < count; i++) {
        unknown_case(&kinds[i]);
        live_case(&kinds[i]);
        if (kinds[i].type == LW_MUTEX)
            held_lw_mutex_case(&kinds[i]);
    }
    signal_cases(0);
    signal_cases(1);

    test_exit();
    return 0;
}
