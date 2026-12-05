// What opening and freeing a system font block does to the app's free main memory. The shell keeps
// the fonts in shared blocks, and an app opens one by name with flags 0x10. The test first takes
// one measure of the free main memory that it throws away, since it may pay for setting up the
// probes. A control checks that the measure sees a 4 KiB block the test allocates and frees. Then
// for each font it measures the free main memory to the page before the open, after the open, after
// a free of the opened UID, and after a second open and its free. A second free of the freed UID
// shows whether it is still valid. Then it opens both fonts at once and frees them in the reverse
// order. Every measure is printed as a comparison with the first one, and the output is
// written after all of them, so the output file takes no memory in between.
//
// On a PS Vita TV on firmware 3.65 the control's 4 KiB block drops the measure by 4 KiB and its
// free brings it back. Neither an open nor a free of a font changes the free main memory, for one
// font or both at once. A second free of the freed UID gives 0x80024501, and the font opens again
// after the free.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define PROBES 320
#define FONT_FLAGS 0x10

static const char *const fonts[] = { "SceSysDefaultLtnFont", "SceSysDefaultJpnFont" };

static SceUID probes[PROBES];

// The free main memory the system reports, in whole MiB, or -1 if the query fails
static int reported_main(void) {
    SceKernelFreeMemorySizeInfo sizes = { .size = sizeof(sizes) };
    if (sceKernelGetFreeMemorySize(&sizes) < 0)
        return -1;
    return sizes.size_user;
}

// The free main memory to the page, or -1 if a query or a free fails or the reported size doesn't
// drop
static int measure(void) {
    const int start = reported_main();
    int made = 0, now = start;
    while (start >= 0 && made < PROBES && now == start) {
        const SceUID block = sceKernelAllocMemBlock("free probe", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 4 * KIB, NULL);
        if (block < 0)
            break;
        probes[made++] = block;
        now = reported_main();
    }
    int freed = 1;
    for (int i = 0; i < made; i++)
        if (sceKernelFreeMemBlock(probes[i]) < 0)
            freed = 0;
    return !freed || start < 0 || now < 0 || now >= start ? -1 : start + (made - 1) * 4 * KIB;
}

// Whether both measures succeeded and are equal
static int same(int a, int b) {
    return a > 0 && b > 0 && a == b;
}

// Whether both measures succeeded and a is larger
static int larger(int a, int b) {
    return a > 0 && b > 0 && a > b;
}

typedef struct FontCase {
    int open;
    int before;
    int after_open;
    int free;
    int after_free;
    int free_again;
    int reopen;
    int after_reopen;
    int free_reopened;
    int after_second_free;
} FontCase;

static FontCase cases[2];

static void run_font(const char *name, FontCase *c) {
    c->before = measure();
    const SceUID uid = sceKernelOpenMemBlock(name, FONT_FLAGS);
    c->open = test_created(uid);
    c->after_open = measure();
    c->free = sceKernelFreeMemBlock(uid);
    c->after_free = measure();
    c->free_again = sceKernelFreeMemBlock(uid);
    const SceUID again = sceKernelOpenMemBlock(name, FONT_FLAGS);
    c->reopen = test_created(again);
    c->after_reopen = measure();
    c->free_reopened = sceKernelFreeMemBlock(again);
    c->after_second_free = measure();
}

static void print_font(const char *name, const FontCase *c) {
    PRINTF(c->before > 0, "%s: the free main memory is measured", name);
    PRINTF(c->open, "%s: open", name);
    PRINTF(same(c->after_open, c->before), "%s: the open leaves the free main memory", name);
    PRINTF(larger(c->before, c->after_open), "%s: the open takes free main memory", name);
    PRINTF(c->free, "%s: free the opened UID", name);
    PRINTF(same(c->after_free, c->before), "%s: after the free the free main memory is as before the open", name);
    PRINTF(larger(c->after_free, c->before), "%s: after the free there is more free main memory than before the open", name);
    PRINTF(c->free_again, "%s: free the same UID again", name);
    PRINTF(c->reopen, "%s: open again", name);
    PRINTF(same(c->after_reopen, c->after_open), "%s: the second open leaves what the first one left", name);
    PRINTF(c->free_reopened, "%s: free the second UID", name);
    PRINTF(same(c->after_second_free, c->before), "%s: then the free main memory is as before the first open", name);
}

int main(void) {
    // The first measure may pay for setting up the probes once, so it isn't a baseline
    measure();

    // A control: the measure sees a 4 KiB block that the test holds, and sees it go again
    const int control_before = measure();
    const SceUID control = sceKernelAllocMemBlock("control", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 4 * KIB, NULL);
    const int control_held = measure();
    const int control_free = sceKernelFreeMemBlock(control);
    const int control_after = measure();
    for (int i = 0; i < 2; i++)
        run_font(fonts[i], &cases[i]);

    // Both fonts open at once, freed in the reverse order
    const int before = measure();
    const SceUID ltn = sceKernelOpenMemBlock(fonts[0], FONT_FLAGS);
    const SceUID jpn = sceKernelOpenMemBlock(fonts[1], FONT_FLAGS);
    const int both_open = measure();
    const int free_jpn = sceKernelFreeMemBlock(jpn);
    const int free_ltn = sceKernelFreeMemBlock(ltn);
    const int after = measure();

    PRINTF(test_created(control), "control: allocate 4 KiB");
    PRINTF(control_before > 0 && control_held > 0 && control_before - control_held == 4 * KIB, "control: the measure drops by 4 KiB");
    PRINTF(control_free, "control: free it");
    PRINTF(same(control_after, control_before), "control: then the measure is as before");
    for (int i = 0; i < 2; i++)
        print_font(fonts[i], &cases[i]);
    PRINTF(test_created(ltn), "both: open SceSysDefaultLtnFont");
    PRINTF(test_created(jpn), "both: open SceSysDefaultJpnFont");
    PRINTF(same(both_open, before), "both: the two opens leave the free main memory");
    PRINTF(free_jpn, "both: free SceSysDefaultJpnFont");
    PRINTF(free_ltn, "both: free SceSysDefaultLtnFont");
    PRINTF(same(after, before), "both: after the frees the free main memory is as before the opens");
    test_exit();
    return 0;
}
