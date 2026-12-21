// Which error sceGxmCreateRenderTarget gives for each kind of bad argument, which check wins when a
// call fails two, and what sceGxmDestroyRenderTarget gives. No scene starts. The valid parameters
// are 960 by 544 pixels, one scene per frame, no multisampling, multisampleLocations 0, no flags
// and driverMemBlock -1. libgxm is initialized with a display queue 2 deep, and the test prints
// the result of sceGxmInitialize and of sceGxmGetRenderTargetMemSize for the valid parameters.
// Each case changes the valid parameters as it says and prints the result of the create. Each
// render target that is made is destroyed, with the result printed. The cases:
// - before sceGxmInitialize: the valid parameters, flags 0x4, flags 0x10, a width of 0 and
//   driverMemBlock 0
// - sizes: a width of 0 and a height of 0, 1 by 1, 4096 by 4096, 4096 by 1, 1 by 4096, a width
//   and a height of 4097, and a width of 65535
// - multisample modes 2X and 4X, 3 and 0xFFFF, 2X and 4X at 4096 by 4096, 4X with a width of
//   4097, and flags 0x2202 (2 by 2 macrotiles) at 1024 by 1024 with no multisampling and with 4X
// - 0, 8, 9 and 0xFFFF scenes per frame
// - flags 0x1, 0x10, 0x2 alone, 0x4, 0x8, 0x20, 0x40, 0x80, 0x100 (a macrotile count without 0x2),
//   0x10000 and 0x80000000
// - driverMemBlock 0, 1, 0x1234 and -2, and blocks from sceKernelAllocMemBlock of the size
//   sceGxmGetRenderTargetMemSize gives for the valid parameters: a USER_RW_UNCACHE block of that
//   size, a cached USER_RW block of that size, and a USER_RW_UNCACHE and a USER_RW block 4 KiB
//   smaller. The allocation and the free of each block are printed too.
// - a render target destroyed twice: the create, both destroys, and
//   sceGxmRenderTargetGetDriverMemBlock after the second destroy
// Then the NULL pointers: NULL parameters, a NULL render target pointer with the valid parameters,
// with a width of 0, with flags 0x4, with driverMemBlock 0 and with a USER_RW_UNCACHE block 4 KiB
// smaller (its allocation and free printed), and a destroy of NULL. Last, the result of
// sceGxmTerminate, then after it a create with NULL parameters, one with a NULL render target
// pointer and a destroy of NULL.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400

static void display_callback(const void *data) {
    (void)data;
}

static int initialize(void) {
    SceGxmInitializeParams init = { 0 };
    init.displayQueueMaxPendingCount = 2;
    init.displayQueueCallback = display_callback;
    init.displayQueueCallbackDataSize = 4;
    init.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
    return sceGxmInitialize(&init);
}

static SceGxmRenderTargetParams valid_params(void) {
    SceGxmRenderTargetParams params = { 0 };
    params.flags = 0;
    params.width = 960;
    params.height = 544;
    params.scenesPerFrame = 1;
    params.multisampleMode = SCE_GXM_MULTISAMPLE_NONE;
    params.multisampleLocations = 0;
    params.driverMemBlock = -1;
    return params;
}

// Makes a render target with the parameters, prints the result and destroys one that was made
static void create_once(const char *what, const SceGxmRenderTargetParams *params) {
    SceGxmRenderTarget *target = NULL;
    const int created = sceGxmCreateRenderTarget(params, &target);
    PRINT(what, created);
    if (created == 0)
        PRINTF(sceGxmDestroyRenderTarget(target), "%s: destroy it", what);
}

// The valid parameters with these changed
typedef struct {
    const char *what;
    unsigned int flags;
    uint16_t width, height, scenes, multisample;
} param_case;

static const param_case before_init_cases[] = {
    { "before initialize: the valid parameters", 0, 960, 544, 1, 0 },
    { "before initialize: flags 0x4", 0x4, 960, 544, 1, 0 },
    { "before initialize: flags 0x10", 0x10, 960, 544, 1, 0 },
    { "before initialize: a width of 0", 0, 0, 544, 1, 0 },
};

static const param_case cases[] = {
    { "the valid parameters", 0, 960, 544, 1, 0 },
    { "a width of 0", 0, 0, 544, 1, 0 },
    { "a height of 0", 0, 960, 0, 1, 0 },
    { "1 by 1", 0, 1, 1, 1, 0 },
    { "4096 by 4096", 0, 4096, 4096, 1, 0 },
    { "4096 by 1", 0, 4096, 1, 1, 0 },
    { "1 by 4096", 0, 1, 4096, 1, 0 },
    { "a width of 4097", 0, 4097, 544, 1, 0 },
    { "a height of 4097", 0, 960, 4097, 1, 0 },
    { "a width of 65535", 0, 65535, 544, 1, 0 },
    { "multisample 2X", 0, 960, 544, 1, SCE_GXM_MULTISAMPLE_2X },
    { "multisample 4X", 0, 960, 544, 1, SCE_GXM_MULTISAMPLE_4X },
    { "multisample mode 3", 0, 960, 544, 1, 3 },
    { "multisample mode 0xFFFF", 0, 960, 544, 1, 0xFFFF },
    { "4096 by 4096 with 2X", 0, 4096, 4096, 1, SCE_GXM_MULTISAMPLE_2X },
    { "4096 by 4096 with 4X", 0, 4096, 4096, 1, SCE_GXM_MULTISAMPLE_4X },
    { "a width of 4097 with 4X", 0, 4097, 544, 1, SCE_GXM_MULTISAMPLE_4X },
    { "flags 0x2202 at 1024 by 1024", 0x2202, 1024, 1024, 1, 0 },
    { "flags 0x2202 at 1024 by 1024 with 4X", 0x2202, 1024, 1024, 1, SCE_GXM_MULTISAMPLE_4X },
    { "0 scenes per frame", 0, 960, 544, 0, 0 },
    { "8 scenes per frame", 0, 960, 544, 8, 0 },
    { "9 scenes per frame", 0, 960, 544, 9, 0 },
    { "0xFFFF scenes per frame", 0, 960, 544, 0xFFFF, 0 },
    { "flags 0x1", 0x1, 960, 544, 1, 0 },
    { "flags 0x10", 0x10, 960, 544, 1, 0 },
    { "flags 0x2", 0x2, 960, 544, 1, 0 },
    { "flags 0x4", 0x4, 960, 544, 1, 0 },
    { "flags 0x8", 0x8, 960, 544, 1, 0 },
    { "flags 0x20", 0x20, 960, 544, 1, 0 },
    { "flags 0x40", 0x40, 960, 544, 1, 0 },
    { "flags 0x80", 0x80, 960, 544, 1, 0 },
    { "flags 0x100", 0x100, 960, 544, 1, 0 },
    { "flags 0x10000", 0x10000, 960, 544, 1, 0 },
    { "flags 0x80000000", 0x80000000, 960, 544, 1, 0 },
};

static void run_cases(const param_case *list, unsigned int count) {
    for (unsigned int i = 0; i < count; i++) {
        SceGxmRenderTargetParams params = valid_params();
        params.flags = list[i].flags;
        params.width = list[i].width;
        params.height = list[i].height;
        params.scenesPerFrame = list[i].scenes;
        params.multisampleMode = list[i].multisample;
        create_once(list[i].what, &params);
    }
}

static void bad_uids(void) {
    static const struct {
        const char *what;
        SceUID uid;
    } uids[] = {
        { "driverMemBlock 0", 0 },
        { "driverMemBlock 1", 1 },
        { "driverMemBlock 0x1234", 0x1234 },
        { "driverMemBlock -2", -2 },
    };
    for (unsigned int i = 0; i < sizeof(uids) / sizeof(uids[0]); i++) {
        SceGxmRenderTargetParams params = valid_params();
        params.driverMemBlock = uids[i].uid;
        create_once(uids[i].what, &params);
    }
}

// Allocates a block, or ends the test when that fails
static SceUID alloc(const char *what, SceUInt32 type, SceSize size) {
    const SceUID block = sceKernelAllocMemBlock("gxm render target", type, size, NULL);
    PRINTF(test_created(block), "%s: allocate it", what);
    if (block < 0)
        test_exit();
    return block;
}

// Makes a render target in a new block of the type and size, then frees the block
static void in_block(const char *what, SceUInt32 type, SceSize size) {
    const SceUID block = alloc(what, type, size);
    SceGxmRenderTargetParams params = valid_params();
    params.driverMemBlock = block;
    create_once(what, &params);
    PRINTF(sceKernelFreeMemBlock(block), "%s: free it", what);
}

static void blocks(SceSize size) {
    in_block("an uncached block of the size", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, size);
    in_block("a cached block of the size", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, size);
    // A wrong implementation may write past the end of these
    in_block("an uncached block 4 KiB smaller", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
             size - 4 * KIB);
    in_block("a cached block 4 KiB smaller", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, size - 4 * KIB);
}

static void destroy_twice(void) {
    const SceGxmRenderTargetParams params = valid_params();
    SceGxmRenderTarget *target = NULL;
    const int created = sceGxmCreateRenderTarget(&params, &target);
    PRINT("destroy twice: create", created);
    if (created != 0)
        return;
    PRINT("destroy twice: the first destroy", sceGxmDestroyRenderTarget(target));
    PRINT("destroy twice: the second destroy", sceGxmDestroyRenderTarget(target));
    SceUID block = 0;
    PRINT("destroy twice: get its block after the second destroy",
          sceGxmRenderTargetGetDriverMemBlock(target, &block));
}

// A create with a NULL render target pointer and the parameters
static void null_target(const char *what, const SceGxmRenderTargetParams *params) {
    PRINT(what, sceGxmCreateRenderTarget(params, NULL));
}

static void null_pointers(SceSize size) {
    SceGxmRenderTarget *target = NULL;
    PRINT("NULL parameters", sceGxmCreateRenderTarget(NULL, &target));
    SceGxmRenderTargetParams params = valid_params();
    null_target("a NULL render target pointer", &params);
    params.width = 0;
    null_target("a NULL render target pointer with a width of 0", &params);
    params = valid_params();
    params.flags = 0x4;
    null_target("a NULL render target pointer with flags 0x4", &params);
    params = valid_params();
    params.driverMemBlock = 0;
    null_target("a NULL render target pointer with driverMemBlock 0", &params);

    const char *const small = "a NULL render target pointer with an uncached block 4 KiB smaller";
    const SceUID block = alloc(small, SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, size - 4 * KIB);
    params = valid_params();
    params.driverMemBlock = block;
    null_target(small, &params);
    PRINTF(sceKernelFreeMemBlock(block), "%s: free it", small);

    PRINT("destroy NULL", sceGxmDestroyRenderTarget(NULL));
}

int main(void) {
    run_cases(before_init_cases, sizeof(before_init_cases) / sizeof(before_init_cases[0]));
    SceGxmRenderTargetParams params = valid_params();
    params.driverMemBlock = 0;
    create_once("before initialize: driverMemBlock 0", &params);

    const int initialized = initialize();
    PRINT("initialize libgxm", initialized);
    if (initialized != 0)
        test_exit();
    params = valid_params();
    unsigned int size = 0;
    const int sized = sceGxmGetRenderTargetMemSize(&params, &size);
    PRINT("the size for the valid parameters", sized);
    // Blocks are made in 4 KiB units, and one 4 KiB smaller must not be empty
    if (sized != 0 || size % (4 * KIB) != 0 || size < 8 * KIB)
        test_exit();

    run_cases(cases, sizeof(cases) / sizeof(cases[0]));
    bad_uids();
    blocks(size);
    destroy_twice();

    // NULL pointers go last, so an implementation that crashes on them loses nothing else
    null_pointers(size);

    PRINT("terminate libgxm", sceGxmTerminate());
    SceGxmRenderTarget *target = NULL;
    PRINT("after terminate: NULL parameters", sceGxmCreateRenderTarget(NULL, &target));
    params = valid_params();
    null_target("after terminate: a NULL render target pointer", &params);
    PRINT("after terminate: destroy NULL", sceGxmDestroyRenderTarget(NULL));
    test_exit();
    return 0;
}
