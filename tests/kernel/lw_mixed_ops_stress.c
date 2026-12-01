// A lightweight mutex under contention from every way to take and free it. Three threads, each
// pinned to one user core, loop over the same mutex, and each turn takes it in one of four ways:
// a lock with a 10 s timeout, a lock with a timeout of 0, a try lock, or a lock that runs callbacks,
// and frees it with an unlock or an unlock2 in turn. A take that is refused skips the section. In
// each section a thread checks that word 0 names it, reads a shared counter and writes it back one
// higher. Each run uses a fresh mutex, and the threads of a run are joined before the test reads
// anything. Two runs: a FIFO mutex, and a recursive mutex with the priority queue attribute.
//
// A thread stops at the first call that gives an unexpected result, and a worker that can't be
// made, started or waited for counts as one. The test prints the info call's result and
// comparisons only: whether the counter equals the number of sections, whether every worker ran
// sections, whether a
// section ever overlapped, whether word 0 ever named another thread in a section, whether any call
// gave a result other than 0, a timeout of the 0 timeout lock or a refused try lock, and the words
// and the info at the end. The wait count word is not printed, since a stale value there is
// allowed.
//
// On a PS Vita TV on firmware 3.65 every comparison holds in both runs, and the mutex ends with no
// owner and no waiter.
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define WORKERS 3
#define ITERATIONS 3000
#define LOCK_TIMEOUT_US 10000000

static SceKernelLwMutexWork mutex;
static volatile int counter, sections, in_section, overlaps, wrong_owner, odd_results;
static volatile int worker_sections[WORKERS];

static volatile unsigned int *words(void) { return (volatile unsigned int *)&mutex; }

// Takes the mutex the way turn picks, and returns whether it got it
static int take(int turn) {
    SceUInt32 timeout = LOCK_TIMEOUT_US;
    SceUInt32 zero = 0;
    int r;
    switch (turn % 4) {
    case 0:
        r = sceKernelLockLwMutex(&mutex, 1, &timeout);
        break;
    case 1:
        r = sceKernelLockLwMutex(&mutex, 1, &zero);
        if (r == (int)0x80028005)
            return 0;
        break;
    case 2:
        r = sceKernelTryLockLwMutex(&mutex, 1);
        if (r == (int)0x80028185)
            return 0;
        break;
    default:
        r = sceKernelLockLwMutexCB(&mutex, 1, &timeout);
        break;
    }
    if (r != 0) {
        __atomic_add_fetch(&odd_results, 1, __ATOMIC_SEQ_CST);
        return 0;
    }
    return 1;
}

static int worker(SceSize args, void *argp) {
    (void)args;
    const int id = *(const int *)argp;
    const unsigned int self = (unsigned int)sceKernelGetThreadId();
    // A worker stops at the first unexpected result, so a mutex left held can't stall the others
    for (int i = 0; i < ITERATIONS && !__atomic_load_n(&odd_results, __ATOMIC_SEQ_CST); i++) {
        const int turn = i + id;
        if (!take(turn))
            continue;
        if (__atomic_add_fetch(&in_section, 1, __ATOMIC_SEQ_CST) != 1)
            __atomic_add_fetch(&overlaps, 1, __ATOMIC_SEQ_CST);
        if (words()[0] != self)
            __atomic_add_fetch(&wrong_owner, 1, __ATOMIC_SEQ_CST);
        const int seen = counter;
        counter = seen + 1;
        __atomic_add_fetch(&sections, 1, __ATOMIC_SEQ_CST);
        worker_sections[id]++;
        __atomic_sub_fetch(&in_section, 1, __ATOMIC_SEQ_CST);
        const int r = (turn / 4) % 2 ? sceKernelUnlockLwMutex2(&mutex, 1) : sceKernelUnlockLwMutex(&mutex, 1);
        if (r != 0)
            __atomic_add_fetch(&odd_results, 1, __ATOMIC_SEQ_CST);
    }
    return 0;
}

static void run_phase(const char *name, SceUInt32 attr) {
    static const SceUInt32 masks[WORKERS] = {
        SCE_KERNEL_CPU_MASK_USER_0,
        SCE_KERNEL_CPU_MASK_USER_1,
        SCE_KERNEL_CPU_MASK_USER_2,
    };
    counter = sections = in_section = overlaps = wrong_owner = odd_results = 0;
    for (int i = 0; i < WORKERS; i++)
        worker_sections[i] = 0;
    sceKernelCreateLwMutex(&mutex, "mixed", attr, 0, NULL);
    SceUID workers[WORKERS];
    for (int i = 0; i < WORKERS; i++) {
        workers[i] = sceKernelCreateThread("worker", worker, SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x4000, 0, masks[i], NULL);
        // A worker that can't be made or started counts as an unexpected result
        if (workers[i] < 0 || sceKernelStartThread(workers[i], sizeof(i), &i) != 0)
            __atomic_add_fetch(&odd_results, 1, __ATOMIC_SEQ_CST);
    }
    for (int i = 0; i < WORKERS; i++) {
        if (workers[i] >= 0 && sceKernelWaitThreadEnd(workers[i], NULL, NULL) < 0)
            __atomic_add_fetch(&odd_results, 1, __ATOMIC_SEQ_CST);
        sceKernelDeleteThread(workers[i]);
    }
    int every_worker_ran = 1;
    for (int i = 0; i < WORKERS; i++)
        every_worker_ran &= worker_sections[i] > 0;

    PRINTF(counter == sections, "%s: the counter equals the sections", name);
    PRINTF(every_worker_ran, "%s: every worker ran sections", name);
    PRINTF(overlaps == 0, "%s: never two inside the section", name);
    PRINTF(wrong_owner == 0, "%s: word 0 always named the thread inside", name);
    PRINTF(odd_results == 0, "%s: no call gave another result", name);

    LwMutexInfo info = { .size = sizeof(info) };
    PRINTF(sceKernelGetLwMutexInfo(&mutex, &info), "%s: the info", name);
    PRINTF(words()[0] == 0, "%s: word 0 is 0", name);
    PRINTF(words()[2] == 0, "%s: word 2 is 0", name);
    PRINTF(info.currentOwnerId == 0, "%s: no owner", name);
    PRINTF(info.numWaitThreads == 0, "%s: no waiters", name);
    sceKernelDeleteLwMutex(&mutex);
}

int main(void) {
    run_phase("FIFO", 0);
    run_phase("recursive, priority queue", LW_MUTEX_ATTR_RECURSIVE | SCE_KERNEL_ATTR_THREAD_PRIO);
    test_exit();
    return 0;
}
