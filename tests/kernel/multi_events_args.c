// The argument checks of the wait on several events, through the libkernel calls and through the
// syscalls behind them, and a wait whose callback deletes one of its events. The events are simple
// events and no wait blocks for long: each has a timeout, and the events it waits for are set before
// the call or end in the callback. A memory block's end is where the next page isn't mapped. Cases:
// - a NULL list with 65 events and mode 4, then a list with 65 events and mode 4
// - a result array of 2 entries with the second entry past the end of its page, for OR and AND, for
//   the call with and without callbacks, and a result array whose only entry is cut by the page end
// - the syscall with a NULL block, a block at 0x10 and a block cut by the page end, each with a
//   good list and with a NULL list, then with a result array that isn't mapped, with a timeout that
//   isn't mapped and with a good block
// - 0 events with no result array, and with a result array, with a timeout of 0 and of 1 ms, for
//   OR and AND, with and without callbacks, and the timeout value after each
// - a wait with callbacks where a notified callback deletes one of the events: OR where the deleted
//   event is the first, OR where it is the first and the second is set, and AND where it is the
//   second, each with the entries it reports
//
// On a PS Vita TV on firmware 3.65 a NULL list gives 0x80020006, 65 events give 0x8002000B and mode
// 4 with 2 events gives 0x80020010. A result entry past the page, or cut by it, gives 0x80022005,
// and the call still writes into the mapped part of the result array. The syscall gives 0x80022005
// for a block at the page end and for an unmapped timeout or result array, and a block 0x10 from
// the page end works. 0 events give 0 and leave the timeout as it was. When a callback deletes an
// event, the first entry is for that event and reports 0x80028201 and the bits it waited for. The
// second entry is filled only when the other event is set. The two OR waits give 1 and 2, and the
// AND wait gives 0x80028005.

#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "syscalls.h"
#include "test.h"
#include "threadmgr_extra.h"

#define ENTRY_SIZE sizeof(ResultEvent)
#define DELETED_EVENT 0x80028201

static SceUID victim;
static volatile int callback_runs;

// Tells if any memory block or other mapping holds addr, by both lookups
static int is_mapped(void *addr) {
    SceKernelMemBlockInfo info;
    info.size = sizeof(info);
    return sceKernelFindMemBlockByAddr(addr, 0) >= 0 || sceKernelGetMemBlockInfoByAddr(addr, &info) >= 0;
}

static int deleting_callback(int notify_id, int count, int arg, void *common) {
    (void)notify_id;
    (void)count;
    (void)arg;
    (void)common;
    callback_runs++;
    sceKernelDeleteSimpleEvent(victim);
    return 0;
}

// Prints one call through both libkernel entries
static void both(const char *label, WaitEvent *list, SceUInt32 count, SceUInt32 mode, ResultEvent *results) {
    SceUInt32 timeout = 1000;
    PRINTF(sceKernelWaitMultipleEvents(list, count, mode, results, &timeout), "%s", label);
    timeout = 1000;
    PRINTF(sceKernelWaitMultipleEventsCB(list, count, mode, results, &timeout), "%s with callbacks", label);
}

// Whether the len bytes at p are all 0
static int all_zero(const char *p, SceSize len) {
    for (SceSize i = 0; i < len; i++)
        if (p[i])
            return 0;
    return 1;
}

// Prints one call through both entry points with results in the last len bytes before the page end,
// cleared before each call, and whether each call left them as they were
static void both_writes(const char *label, WaitEvent *list, SceUInt32 count, SceUInt32 mode, char *results, SceSize len) {
    SceUInt32 timeout = 1000;
    sceClibMemset(results, 0, len);
    PRINTF(sceKernelWaitMultipleEvents(list, count, mode, (ResultEvent *)results, &timeout), "%s", label);
    PRINTF(all_zero(results, len), "%s: nothing was written", label);
    timeout = 1000;
    sceClibMemset(results, 0, len);
    PRINTF(sceKernelWaitMultipleEventsCB(list, count, mode, (ResultEvent *)results, &timeout), "%s with callbacks", label);
    PRINTF(all_zero(results, len), "%s with callbacks: nothing was written", label);
}

// Prints one call through both syscalls
static void both_syscalls(const char *label, const WaitEvent *list, SceUInt32 count, SceUInt32 mode, const WaitMultipleEventsBlock *block) {
    PRINTF(syscall_wait_multiple_events(list, count, mode, block), "%s", label);
    PRINTF(syscall_wait_multiple_events_cb(list, count, mode, block), "%s with callbacks", label);
}

int main(void) {
    // Pages are placed where the allocator likes, so take the first one with no page mapped after it
    SceUID blocks[16];
    SceUID block = -1;
    char *page = NULL;
    int count = 0;
    while (count < 16 && block < 0) {
        blocks[count] = sceKernelAllocMemBlock("page", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 0x1000, NULL);
        if (blocks[count] < 0) {
            PRINT("allocate a page", blocks[count]);
            test_exit();
            return 0;
        }
        void *base = NULL;
        sceKernelGetMemBlockBase(blocks[count], &base);
        if (!is_mapped((char *)base + 0x1000)) {
            block = blocks[count];
            page = base;
        }
        count++;
    }
    for (int i = 0; i < count; i++)
        if (blocks[i] != block)
            sceKernelFreeMemBlock(blocks[i]);
    if (block < 0) {
        test_skip("no page with nothing mapped after it");
        return 0;
    }

    const SceUID set = sceKernelCreateSimpleEvent("set", EVENT_ATTR_MANUAL_RESET, EVENT_BIT_A, NULL);
    const SceUID set_two = sceKernelCreateSimpleEvent("set two", EVENT_ATTR_MANUAL_RESET, EVENT_BIT_A, NULL);
    static ResultEvent many_results[65];
    static WaitEvent many[65];
    for (unsigned int i = 0; i < 65; i++)
        many[i] = (WaitEvent){ set, EVENT_BIT_A };
    WaitEvent pair[2] = { { set, EVENT_BIT_A }, { set_two, EVENT_BIT_A } };
    ResultEvent results[2];
    SceUInt32 timeout;

    // The order of the checks on the list, the count and the mode
    both("NULL list, 65 events, mode 4", NULL, 65, 4, many_results);
    both("65 events, mode 4", many, 65, 4, many_results);
    both("NULL list, 2 events, mode 4", NULL, 2, 4, results);
    both("2 events, mode 4", pair, 2, 4, results);

    // The result array with its second entry past the end of its page
    char *const split = page + 0x1000 - ENTRY_SIZE;
    char *const cut = page + 0x1000 - 0x10;
    both_writes("OR with the second result entry past the page", pair, 2, EVENT_WAIT_MODE_OR, split, ENTRY_SIZE);
    both_writes("AND with the second result entry past the page", pair, 2, EVENT_WAIT_MODE_AND, split, ENTRY_SIZE);
    both_writes("one result entry cut by the page end", pair, 1, EVENT_WAIT_MODE_OR, cut, 0x10);
    sceClibMemset(page, 0, 0x1000);
    PRINT("the event keeps its bit", sceKernelPollEvent(set, EVENT_BIT_A, &(SceUInt32){ 0 }, NULL));

    // The syscalls with bad argument blocks
    char *const block_end = page + 0x1000 - 8;
    char *const block_inside = page + 0x1000 - 0x10;
    const WaitMultipleEventsBlock good = { results, NULL };
    both_syscalls("syscall with the block", pair, 2, EVENT_WAIT_MODE_OR, &good);
    sceClibMemset(page, 0, 0x1000);
    both_syscalls("syscall with the block at the page end", pair, 2, EVENT_WAIT_MODE_OR, (const WaitMultipleEventsBlock *)block_end);
    both_syscalls("syscall with the block 0x10 from the page end, no timeout", pair, 2, EVENT_WAIT_MODE_OR, (const WaitMultipleEventsBlock *)block_inside);
    both_syscalls("syscall with a NULL list and the block at the page end", NULL, 2, EVENT_WAIT_MODE_OR, (const WaitMultipleEventsBlock *)block_end);
    both_syscalls("syscall with 65 events and the block at the page end", many, 65, 4, (const WaitMultipleEventsBlock *)block_end);
    both_syscalls("syscall with 65 events", many, 65, 4, &good);
    const WaitMultipleEventsBlock bad_timeout = { results, (SceUInt32 *)0x10 };
    both_syscalls("syscall with an unmapped timeout", pair, 2, EVENT_WAIT_MODE_OR, &bad_timeout);
    const WaitMultipleEventsBlock bad_results = { (ResultEvent *)0x10, NULL };
    both_syscalls("syscall with an unmapped result array", pair, 2, EVENT_WAIT_MODE_OR, &bad_results);
    both_syscalls("syscall with a NULL list", NULL, 2, EVENT_WAIT_MODE_OR, &good);

    // Waits on no events
    static const SceUInt32 modes[] = { EVENT_WAIT_MODE_OR, EVENT_WAIT_MODE_AND };
    static const char *const mode_names[] = { "OR", "AND" };
    static const SceUInt32 timeouts[] = { 0, 1000 };
    for (int mode = 0; mode < 2; mode++) {
        for (int t = 0; t < 2; t++) {
            timeout = timeouts[t];
            PRINTF(sceKernelWaitMultipleEvents(pair, 0, modes[mode], NULL, &timeout), "%s on 0 events, no results, timeout %u", mode_names[mode], (unsigned)timeouts[t]);
            PRINTF(timeout, "the timeout after it");
            timeout = timeouts[t];
            PRINTF(sceKernelWaitMultipleEventsCB(pair, 0, modes[mode], NULL, &timeout), "%s on 0 events with callbacks, no results, timeout %u", mode_names[mode], (unsigned)timeouts[t]);
            PRINTF(timeout, "the timeout after it");
            timeout = timeouts[t];
            PRINTF(sceKernelWaitMultipleEvents(pair, 0, modes[mode], results, &timeout), "%s on 0 events, results, timeout %u", mode_names[mode], (unsigned)timeouts[t]);
        }
    }
    sceClibMemset(results, 0xAA, sizeof(results));
    timeout = 1000;
    PRINT("1 set event with no results", sceKernelWaitMultipleEvents(pair, 1, EVENT_WAIT_MODE_OR, NULL, &timeout));
    PRINTF(results[0].eventId == (SceUID)0xAAAAAAAA, "the results are left alone");

    // A wait with callbacks where the callback deletes one of its events
    const SceUID cb = sceKernelCreateCallback("deleting", 0, deleting_callback, NULL);
    for (int variant = 0; variant < 3; variant++) {
        const SceUID plain = sceKernelCreateSimpleEvent("plain", EVENT_ATTR_MANUAL_RESET, variant == 1 ? EVENT_BIT_A : 0, NULL);
        victim = sceKernelCreateSimpleEvent("victim", EVENT_ATTR_MANUAL_RESET, 0, NULL);
        const SceUID victim_uid = victim;
        WaitEvent list[2];
        SceUInt32 mode = variant == 2 ? EVENT_WAIT_MODE_AND : EVENT_WAIT_MODE_OR;
        if (variant == 2) {
            list[0] = (WaitEvent){ plain, EVENT_BIT_A };
            list[1] = (WaitEvent){ victim_uid, EVENT_BIT_A };
        } else {
            list[0] = (WaitEvent){ victim_uid, EVENT_BIT_A };
            list[1] = (WaitEvent){ plain, EVENT_BIT_A };
        }
        static const char *const names[] = { "OR, the first deleted", "OR, the first deleted and the second set", "AND, the second deleted" };
        const char *name = names[variant];
        sceClibMemset(results, 0xAA, sizeof(results));
        callback_runs = 0;
        sceKernelNotifyCallback(cb, 1);
        timeout = 20000;
        PRINTF(sceKernelWaitMultipleEventsCB(list, 2, mode, results, &timeout), "%s: the wait", name);
        PRINTF(callback_runs, "%s: runs of the callback", name);
        // An entry the wait didn't fill holds whatever was there before, so only a filled entry, one for
        // an event of this wait, has its fields printed. A result is printed when it is 0 or an
        // error, and as 1 when it holds anything else.
        for (int i = 0; i < 2; i++) {
            const int deleted = results[i].eventId == victim_uid;
            const int other = results[i].eventId == plain;
            PRINTF(deleted, "%s: entry %d is for the deleted event", name, i);
            PRINTF(other, "%s: entry %d is for the other event", name, i);
            if (!deleted && !other)
                continue;
            PRINTF(results[i].result <= 0 ? results[i].result : 1, "%s: entry %d result", name, i);
            PRINTF(results[i].resultPattern, "%s: entry %d bits", name, i);
        }
        sceKernelDeleteSimpleEvent(plain);
    }
    sceKernelDeleteCallback(cb);

    sceKernelDeleteSimpleEvent(set);
    sceKernelDeleteSimpleEvent(set_two);
    sceKernelFreeMemBlock(block);
    test_exit();
    return 0;
}
