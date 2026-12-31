// Checks that threads can create and destroy deferred contexts at the same time, each one with memory of its own.
// Three threads, one on each core of an app, wait for the same semaphore. When all of them wait they are released
// together, and each one creates a deferred context and destroys it again, 5000 times. For each thread the test prints
// how many times that failed, and the first error.
#include <psp2/gxm.h>
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define THREADS 3
#define ROUNDS 5000

static const int cores[THREADS] = { SCE_KERNEL_CPU_MASK_USER_0, SCE_KERNEL_CPU_MASK_USER_1,
                                    SCE_KERNEL_CPU_MASK_USER_2 };
static char host_memory[THREADS][SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE] __attribute__((aligned(64)));
static SceUID start;
static int failed[THREADS], first_error[THREADS];

// No list begins, so no context asks for memory
static void *no_memory(void *user_data, SceSize minimum, SceSize *size) {
    (void)user_data;
    (void)minimum;
    *size = 0;
    return NULL;
}

static int use_context(char *memory) {
    SceGxmDeferredContextParams params = { 0 };
    params.hostMem = memory;
    params.hostMemSize = SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE;
    params.vdmCallback = no_memory;
    params.vertexCallback = no_memory;
    params.fragmentCallback = no_memory;
    SceGxmContext *context = NULL;
    const int error = sceGxmCreateDeferredContext(&params, &context);
    if (error != 0)
        return error;
    return context == NULL ? -1 : sceGxmDestroyDeferredContext(context);
}

static int entry(SceSize args, void *argp) {
    (void)args;
    const int thread = *(const int *)argp;
    SceUInt timeout = TEST_WAIT_US;
    int error = sceKernelWaitSema(start, 1, &timeout);
    for (int i = 0; i < ROUNDS; i++) {
        if (error == 0)
            error = use_context(host_memory[thread]);
        if (error != 0) {
            if (failed[thread]++ == 0)
                first_error[thread] = error;
            error = 0;
        }
    }
    return 0;
}

int main(void) {
    SceGxmInitializeParams init = { 0 };
    init.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
    PRINT_NEEDED(sceGxmInitialize(&init), "initialize libgxm");
    start = sceKernelCreateSema("start", 0, 0, THREADS, NULL);
    PRINT_NEEDED(start < 0 ? start : 0, "create the semaphore");

    SceUID threads[THREADS];
    for (int i = 0; i < THREADS; i++) {
        threads[i] = sceKernelCreateThread("contexts", entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x4000, 0, cores[i],
                                           NULL);
        PRINT_NEEDED(threads[i] < 0 ? threads[i] : sceKernelStartThread(threads[i], sizeof(i), &i),
                     "start thread %d", i);
    }
    for (int i = 0; i < THREADS; i++) {
        TEST_WAIT_FOR(test_in_wait(threads[i], WAIT_TYPE_SEMA, start));
        PRINT_NEEDED(test_in_wait(threads[i], WAIT_TYPE_SEMA, start) ? 0 : -1, "thread %d waits for the semaphore", i);
    }
    PRINT_NEEDED(sceKernelSignalSema(start, THREADS), "let them run");
    for (int i = 0; i < THREADS; i++) {
        PRINT_NEEDED(sceKernelWaitThreadEnd(threads[i], NULL, NULL), "wait for thread %d", i);
        PRINTF(failed[i], "thread %d: rounds that failed", i);
        PRINTF(first_error[i], "thread %d: first error", i);
    }

    test_exit();
    return 0;
}
