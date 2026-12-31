// Checks that threads can create render targets and sync objects of their own at the same time, and that all threads
// together get at least as many as one thread alone. The limit of render targets is not exact when several threads
// create them at once: a Vita sometimes gives them one more, so the test does not print that. Three threads, one on
// each core of an app, wait for the same semaphore. When all of them wait they are released together, and each one
// creates objects until that fails. When all of them wait again they are released to destroy their objects, also at the
// same time. That is one round, and there are 20 of them for each kind of object.
#include <psp2/gxm.h>
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define THREADS 3
#define KINDS 2
#define ROUNDS 20
// libgxm holds less than these of a kind at once, which gxm_render_target_limits and gxm_sync_objects show
#define MAX 64

struct kind {
    const char *name;
    int (*create)(void **object);
    int (*destroy)(void *object);
};

struct objects {
    void *list[MAX];
    int count;
    // The error of the create that failed, or 0 when none did
    int error;
    int failed_destroys;
};

static int create_render_target(void **object) {
    const SceGxmRenderTargetParams params = {
        .width = 32,
        .height = 32,
        .scenesPerFrame = 1,
        .multisampleMode = SCE_GXM_MULTISAMPLE_NONE,
        .driverMemBlock = -1,
    };
    SceGxmRenderTarget *target = NULL;
    const int error = sceGxmCreateRenderTarget(&params, &target);
    *object = target;
    return error;
}

static int destroy_render_target(void *object) {
    return sceGxmDestroyRenderTarget(object);
}

static int create_sync_object(void **object) {
    SceGxmSyncObject *sync_object = NULL;
    const int error = sceGxmSyncObjectCreate(&sync_object);
    *object = sync_object;
    return error;
}

static int destroy_sync_object(void *object) {
    return sceGxmSyncObjectDestroy(object);
}

static const struct kind kinds[KINDS] = { { "render targets", create_render_target, destroy_render_target },
                                          { "sync objects", create_sync_object, destroy_sync_object } };
static const int cores[THREADS] = { SCE_KERNEL_CPU_MASK_USER_0, SCE_KERNEL_CPU_MASK_USER_1,
                                    SCE_KERNEL_CPU_MASK_USER_2 };
static SceUID threads[THREADS], start, done;
static struct objects alone, of_thread[THREADS];

static void create_objects(const struct kind *kind, struct objects *objects) {
    objects->count = 0;
    objects->error = 0;
    while (objects->count < MAX) {
        objects->error = kind->create(&objects->list[objects->count]);
        if (objects->error != 0)
            break;
        objects->count++;
    }
}

static void destroy_objects(const struct kind *kind, struct objects *objects) {
    objects->failed_destroys = 0;
    for (int i = 0; i < objects->count; i++)
        objects->failed_destroys += kind->destroy(objects->list[i]) != 0;
}

static int entry(SceSize args, void *argp) {
    (void)args;
    struct objects *const own = &of_thread[*(const int *)argp];
    for (int i = 0; i < KINDS * ROUNDS; i++) {
        const struct kind *const kind = &kinds[i / ROUNDS];
        sceKernelWaitSema(start, 1, NULL);
        create_objects(kind, own);
        sceKernelSignalSema(done, 1);
        sceKernelWaitSema(start, 1, NULL);
        destroy_objects(kind, own);
        sceKernelSignalSema(done, 1);
    }
    return 0;
}

// Releases the threads when all of them wait, and waits until all of them are done. The test ends when that takes too
// long
static void run_threads(const char *what) {
    for (int i = 0; i < THREADS; i++) {
        TEST_WAIT_FOR(test_in_wait(threads[i], WAIT_TYPE_SEMA, start));
        if (!test_in_wait(threads[i], WAIT_TYPE_SEMA, start))
            PRINT_NEEDED(-1, "%s: thread %d waits", what, i);
    }
    SceUInt timeout = TEST_WAIT_US;
    int error = sceKernelSignalSema(start, THREADS);
    if (error == 0)
        error = sceKernelWaitSema(done, THREADS, &timeout);
    if (error != 0)
        PRINT_NEEDED(error, "%s: run the threads", what);
}

// Returns how many objects the threads have together, and adds the ones that were given out twice to repeated
static int count_objects(int *repeated) {
    static void *all[THREADS * MAX];
    int count = 0;
    for (int thread = 0; thread < THREADS; thread++) {
        for (int i = 0; i < of_thread[thread].count; i++) {
            void *const object = of_thread[thread].list[i];
            for (int j = 0; j < count; j++)
                *repeated += all[j] == object;
            all[count++] = object;
        }
    }
    return count;
}

static void test_kind(const struct kind *kind) {
    create_objects(kind, &alone);
    destroy_objects(kind, &alone);
    PRINTF(alone.count > 0 && alone.count < MAX, "%s: one thread gets some, but not %d", kind->name, MAX);
    PRINTF(alone.error, "%s: its error", kind->name);
    PRINTF(alone.failed_destroys, "%s: its failed destroys", kind->name);

    int fewer = 0, repeated = 0, other_errors = 0, failed_destroys = 0;
    for (int round = 0; round < ROUNDS; round++) {
        run_threads(kind->name);
        fewer += count_objects(&repeated) < alone.count;
        run_threads(kind->name);
        for (int i = 0; i < THREADS; i++) {
            other_errors += of_thread[i].error != alone.error;
            failed_destroys += of_thread[i].failed_destroys;
        }
    }
    PRINTF(fewer, "%s: rounds in which all threads together got fewer", kind->name);
    PRINTF(repeated, "%s: given out twice", kind->name);
    PRINTF(other_errors, "%s: threads with another error", kind->name);
    PRINTF(failed_destroys, "%s: failed destroys", kind->name);
}

int main(void) {
    const SceGxmInitializeParams params = { .parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE };
    PRINT_NEEDED(sceGxmInitialize(&params), "initialize");
    start = sceKernelCreateSema("start", 0, 0, THREADS, NULL);
    PRINT_NEEDED(start < 0 ? start : 0, "create the semaphore that starts the threads");
    done = sceKernelCreateSema("done", 0, 0, THREADS, NULL);
    PRINT_NEEDED(done < 0 ? done : 0, "create the semaphore for the end of their work");
    for (int i = 0; i < THREADS; i++) {
        threads[i] = sceKernelCreateThread("objects", entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x4000, 0, cores[i],
                                           NULL);
        PRINT_NEEDED(threads[i] < 0 ? threads[i] : sceKernelStartThread(threads[i], sizeof(i), &i),
                     "start thread %d", i);
    }

    for (int i = 0; i < KINDS; i++)
        test_kind(&kinds[i]);

    for (int i = 0; i < THREADS; i++) {
        SceUInt timeout = TEST_WAIT_US;
        PRINTF(sceKernelWaitThreadEnd(threads[i], NULL, &timeout), "wait for thread %d", i);
    }
    PRINT("terminate", sceGxmTerminate());
    test_exit();
    return 0;
}
