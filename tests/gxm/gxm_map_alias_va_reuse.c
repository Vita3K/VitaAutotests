// Whether a new block can take the address of an original that was freed while only the block
// opened from it is GXM mapped, and whether it still can after that mapping is undone. Each
// original is 64 KiB of USER_RW with ENABLE_OPEN, opened with 0x30, under a name that ends with
// the system time, so it is new on every run, since a block freed while mapped keeps its name.
// Each case prints the KiB of main memory the free gives back, then makes up to 8 new 64 KiB
// USER_RW blocks and prints how many were made, whether any of them has the freed original's
// base and whether any of them lies in the opened block's range. A freed range isn't always
// reused, so the checks cover all the new blocks and not one block in particular. The cases:
// - nothing mapped: the original freed while the opened block lives, then the new blocks, then
//   the opened block closed
// - the opened block mapped with READ and WRITE: the original freed, then the new blocks, then
//   the opened block unmapped, the new blocks again, and the opened block closed
// The mapped case comes last, and its lines are printed before the unmap, since a wrong
// implementation that frees the mapped range may crash on the unmap.
//
// On a PS Vita TV on firmware 3.65 the free of the original works in both cases and gives back
// 64 KiB, and a new block takes the freed original's base, also while the opened block is mapped.
// No new block lands in the opened block's range. After the unmap a new block takes the original's
// base again.
#include <stdint.h>

#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"

#define KIB 0x400
#define ENABLE_OPEN 0x4000
#define SIZE (64 * KIB)
#define PROBES 320
#define MAX_NOTES 96
#define NEW_BLOCKS 8

#define RW (SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE)

// The option struct games pass, which ends at strBaseBlockName
typedef struct AllocOpt {
    SceSize size;
    SceUInt32 attr;
    SceSize alignment;
    SceUInt32 reserved;
    const char *baseBlockName;
} AllocOpt;

static SceUID probes[PROBES];
static char note_labels[MAX_NOTES][112];
static int note_values[MAX_NOTES], note_count;

// Keeps a line of output, to print with the others once the case ends
__attribute__((format(printf, 2, 3))) static void note(int value, const char *fmt, ...) {
    if (note_count == MAX_NOTES)
        return;
    va_list args;
    va_start(args, fmt);
    sceClibVsnprintf(note_labels[note_count], sizeof(note_labels[0]), fmt, args);
    va_end(args);
    note_values[note_count++] = value;
}

static void print_notes(void) {
    for (int i = 0; i < note_count; i++)
        PRINT(note_labels[i], note_values[i]);
    note_count = 0;
}

static int reported(void) {
    SceKernelFreeMemorySizeInfo sizes = { .size = sizeof(sizes) };
    sceKernelGetFreeMemorySize(&sizes);
    return sizes.size_user;
}

// The main free size to the page, or -1 if it never drops
static int measure(void) {
    const int start = reported();
    int made = 0, now = start;
    while (made < PROBES && now == start) {
        const SceUID block
            = sceKernelAllocMemBlock("free probe", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 4 * KIB, NULL);
        if (block < 0)
            break;
        probes[made++] = block;
        now = reported();
    }
    for (int i = 0; i < made; i++)
        sceKernelFreeMemBlock(probes[i]);
    return now == start ? -1 : start + (made - 1) * 4 * KIB;
}

// The KiB of main memory that came back between two measures, or -1 if either failed
static int kib_gained(int before, int after) {
    return before < 0 || after < 0 ? -1 : (after - before) / KIB;
}

static char *base_of(SceUID block) {
    void *base = NULL;
    sceKernelGetMemBlockBase(block, &base);
    return base;
}

// Whether base lies in the SIZE bytes from start
static int in_range(const char *base, const char *start) {
    const uintptr_t value = (uintptr_t)base, first = (uintptr_t)start;
    return value >= first && value - first < SIZE;
}

static SceUID alloc_openable(const char *name) {
    AllocOpt opt = { .size = sizeof(opt), .attr = ENABLE_OPEN };
    return sceKernelAllocMemBlock(name, SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, SIZE,
                                  (SceKernelAllocMemBlockOpt *)&opt);
}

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

// Allocates up to NEW_BLOCKS new 64 KiB USER_RW blocks, notes how many were made, whether any
// has the freed original's base and whether any lies in the opened block's range, then frees them
static void new_blocks(const char *how, const char *freed, const char *opened) {
    SceUID blocks[NEW_BLOCKS];
    int made = 0, takes_base = 0, in_opened = 0;
    while (made < NEW_BLOCKS) {
        blocks[made] = sceKernelAllocMemBlock("gxm va reuse new", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW,
                                              SIZE, NULL);
        if (blocks[made] < 0)
            break;
        const char *const base = base_of(blocks[made]);
        takes_base |= base == freed;
        in_opened |= in_range(base, opened);
        made++;
    }
    note(made, "%s: new blocks made", how);
    note(takes_base, "%s: a new block has the freed original's base", how);
    note(in_opened, "%s: a new block is in the opened block's range", how);
    for (int i = 0; i < made; i++)
        sceKernelFreeMemBlock(blocks[i]);
}

// The original freed while the opened block lives, with nothing mapped
static void case_nothing_mapped(void) {
    char name[32];
    sceClibSnprintf(name, sizeof(name), "gxm va reuse a %016llX", sceKernelGetSystemTimeWide());
    const SceUID original = alloc_openable(name);
    note(test_created(original), "nothing mapped: allocate the original");
    if (original < 0) {
        print_notes();
        return;
    }
    char *const original_base = base_of(original);
    const SceUID opened = sceKernelOpenMemBlock(name, 0x30);
    note(test_created(opened), "nothing mapped: open it with 0x30");
    if (opened < 0) {
        sceKernelFreeMemBlock(original);
        print_notes();
        return;
    }
    char *const opened_base = base_of(opened);

    const int before = measure();
    const int freed = sceKernelFreeMemBlock(original);
    const int after = measure();
    note(freed, "nothing mapped: free the original");
    note(kib_gained(before, after), "nothing mapped: KiB of main memory the free gives back");

    new_blocks("nothing mapped", original_base, opened_base);
    note(sceKernelCloseMemBlock(opened), "nothing mapped: close the opened block");
    print_notes();
}

// The original freed while the opened block is mapped, then the opened block unmapped and closed
static void case_opened_mapped(void) {
    char name[32];
    sceClibSnprintf(name, sizeof(name), "gxm va reuse b %016llX", sceKernelGetSystemTimeWide());
    const SceUID original = alloc_openable(name);
    note(test_created(original), "opened block mapped: allocate the original");
    if (original < 0) {
        print_notes();
        return;
    }
    char *const original_base = base_of(original);
    const SceUID opened = sceKernelOpenMemBlock(name, 0x30);
    note(test_created(opened), "opened block mapped: open it with 0x30");
    if (opened < 0) {
        sceKernelFreeMemBlock(original);
        print_notes();
        return;
    }
    char *const opened_base = base_of(opened);

    const int mapped = sceGxmMapMemory(opened_base, SIZE, RW);
    note(mapped, "opened block mapped: map the opened block");

    const int before = measure();
    const int freed = sceKernelFreeMemBlock(original);
    const int after = measure();
    note(freed, "opened block mapped: free the original");
    note(kib_gained(before, after), "opened block mapped: KiB of main memory the free gives back");

    new_blocks("opened block mapped", original_base, opened_base);
    print_notes();
    if (mapped == 0)
        note(sceGxmUnmapMemory(opened_base), "opened block mapped: unmap the opened block");
    new_blocks("after the unmap", original_base, opened_base);
    note(sceKernelCloseMemBlock(opened), "opened block mapped: close the opened block");
    // An original whose free failed is still there, so it is freed here
    if (freed < 0)
        note(sceKernelFreeMemBlock(original), "opened block mapped: free the original again");
    print_notes();
}

int main(void) {
    PRINT("initialize libgxm", initialize());
    // The first measure only warms up
    measure();
    case_nothing_mapped();
    // Last, since a wrong implementation that frees the mapped range may crash on the unmap
    case_opened_mapped();
    PRINT("terminate libgxm", sceGxmTerminate());
    test_exit();
    return 0;
}
