// The counts the display waits take, and how many vblanks they wait. Each case runs the wait on a
// helper thread W, and the main thread waits a second for W to end. A wait that is still blocked
// after the second is left there until the process ends. W first waits for a vblank without
// callbacks, so the wait under test starts right after one, and reads the vblank count before and
// after it. The first set framebuffer wait also runs on a helper with the same one second bound. The set-framebuf cases set a black 960 by 544 framebuffer in CDRAM first, like display
// does. For each case it prints whether W returned within the second, the result, and for counts of
// 1 and 2 whether at least that many vblanks passed. The cases:
// - sceDisplayWaitVblankStart, sceDisplayWaitVblankStartCB
// - sceDisplayWaitVblankStartMulti and sceDisplayWaitVblankStartMultiCB with 1 and 2
// - sceDisplayWaitSetFrameBufMulti and sceDisplayWaitSetFrameBufMultiCB with 1 and 2, each right
//   after a set for the next frame
// - sceDisplayWaitSetFrameBuf right after a set for the next frame, right after an immediate set,
//   and 3 vblanks after a set for the next frame, with whether it returned in the vblank it was
//   called in or in the next one
// - all four Multi waits with 0, 0x10000, 0xFFFFFFFF and 0x80000000
// - all four Multi waits with 0xFFFF, which would take about 18 minutes if the count is taken
// The block stays allocated until the process ends, since the display still shows the framebuffer
// in it.
//
// On a PS Vita TV on firmware 3.65 every count outside 1 to 0xFFFF gives 0x80290001 at once, for
// the vblank start and the set framebuffer waits, with and without callbacks. A count of 1 or 2
// waits that many vblanks, and 0xFFFF keeps waiting. A set framebuffer wait returns in the vblank
// it was called in after an immediate set and 3 vblanks after a set, and in the next one after a
// set for the next frame.
#include <psp2/display.h>
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define WIDTH 960
#define HEIGHT 544
#define BUF_SIZE 0x200000
#define RETURN_US 1000000

enum Wait { VBLANK, VBLANK_CB, MULTI, MULTI_CB, SETBUF, SETBUF_MULTI, SETBUF_MULTI_CB };
enum Set { NO_SET, SET_NEXT, SET_IMMEDIATE, SET_OLD };

static const char *const wait_names[] = {
    "vblank start", "vblank start CB", "vblank start multi", "vblank start multi CB",
    "set framebuf", "set framebuf multi", "set framebuf multi CB",
};

struct wait_case {
    const char *set_name;
    enum Wait wait;
    unsigned count;
    enum Set set;
    // Whether to print if at least count vblanks passed, and whether it returned in the same vblank
    int print_passed;
    int print_same;
};

static const struct wait_case cases[] = {
    { "", VBLANK, 1, NO_SET, 1, 0 },
    { "", VBLANK_CB, 1, NO_SET, 1, 0 },
    { "", MULTI, 1, NO_SET, 1, 0 },
    { "", MULTI, 2, NO_SET, 1, 0 },
    { "", MULTI_CB, 1, NO_SET, 1, 0 },
    { "", MULTI_CB, 2, NO_SET, 1, 0 },
    { "after a next frame set", SETBUF_MULTI, 1, SET_NEXT, 1, 0 },
    { "after a next frame set", SETBUF_MULTI, 2, SET_NEXT, 1, 0 },
    { "after a next frame set", SETBUF_MULTI_CB, 1, SET_NEXT, 1, 0 },
    { "after a next frame set", SETBUF_MULTI_CB, 2, SET_NEXT, 1, 0 },
    { "after a next frame set", SETBUF, 1, SET_NEXT, 0, 1 },
    { "after an immediate set", SETBUF, 1, SET_IMMEDIATE, 0, 1 },
    { "3 vblanks after a next frame set", SETBUF, 1, SET_OLD, 0, 1 },
    { "", MULTI, 0, NO_SET, 0, 0 },
    { "", MULTI_CB, 0, NO_SET, 0, 0 },
    { "after a next frame set", SETBUF_MULTI, 0, SET_NEXT, 0, 0 },
    { "after a next frame set", SETBUF_MULTI_CB, 0, SET_NEXT, 0, 0 },
    { "", MULTI, 0x10000, NO_SET, 0, 0 },
    { "", MULTI_CB, 0x10000, NO_SET, 0, 0 },
    { "after a next frame set", SETBUF_MULTI, 0x10000, SET_NEXT, 0, 0 },
    { "after a next frame set", SETBUF_MULTI_CB, 0x10000, SET_NEXT, 0, 0 },
    { "", MULTI, 0xFFFFFFFF, NO_SET, 0, 0 },
    { "", MULTI_CB, 0xFFFFFFFF, NO_SET, 0, 0 },
    { "after a next frame set", SETBUF_MULTI, 0xFFFFFFFF, SET_NEXT, 0, 0 },
    { "after a next frame set", SETBUF_MULTI_CB, 0xFFFFFFFF, SET_NEXT, 0, 0 },
    { "", MULTI, 0x80000000, NO_SET, 0, 0 },
    { "", MULTI_CB, 0x80000000, NO_SET, 0, 0 },
    { "after a next frame set", SETBUF_MULTI, 0x80000000, SET_NEXT, 0, 0 },
    { "after a next frame set", SETBUF_MULTI_CB, 0x80000000, SET_NEXT, 0, 0 },
    { "", MULTI, 0xFFFF, NO_SET, 0, 0 },
    { "", MULTI_CB, 0xFFFF, NO_SET, 0, 0 },
    { "after a next frame set", SETBUF_MULTI, 0xFFFF, SET_NEXT, 0, 0 },
    { "after a next frame set", SETBUF_MULTI_CB, 0xFFFF, SET_NEXT, 0, 0 },
};

#define CASES (int)(sizeof(cases) / sizeof(cases[0]))

// What W saw in each case. A W left blocked only ever writes its own slot.
struct seen {
    int result;
    int vblanks;
};

static struct seen seen[CASES];
static void *buf;

static int do_wait(enum Wait wait, unsigned count) {
    switch (wait) {
    case VBLANK:
        return sceDisplayWaitVblankStart();
    case VBLANK_CB:
        return sceDisplayWaitVblankStartCB();
    case MULTI:
        return sceDisplayWaitVblankStartMulti(count);
    case MULTI_CB:
        return sceDisplayWaitVblankStartMultiCB(count);
    case SETBUF:
        return sceDisplayWaitSetFrameBuf();
    case SETBUF_MULTI:
        return sceDisplayWaitSetFrameBufMulti(count);
    default:
        return sceDisplayWaitSetFrameBufMultiCB(count);
    }
}

static int w_entry(SceSize args, void *argp) {
    (void)args;
    const int index = *(int *)argp;
    const struct wait_case *c = &cases[index];
    SceDisplayFrameBuf fb = { sizeof(SceDisplayFrameBuf), buf, WIDTH, SCE_DISPLAY_PIXELFORMAT_A8B8G8R8, WIDTH, HEIGHT };
    if (c->set == SET_OLD) {
        sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
        sceDisplayWaitVblankStartMulti(3);
    } else {
        sceDisplayWaitVblankStart();
    }
    const int v0 = sceDisplayGetVcount();
    if (c->set == SET_NEXT)
        sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
    else if (c->set == SET_IMMEDIATE)
        sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_IMMEDIATE);
    const int result = do_wait(c->wait, c->count);
    seen[index].vblanks = (sceDisplayGetVcount() - v0) & 0xFFFF;
    seen[index].result = result;
    return 0;
}

static int setup_result;

static int setup_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    setup_result = sceDisplayWaitSetFrameBuf();
    return 0;
}

static void run_case(int index) {
    const struct wait_case *c = &cases[index];
    char name[96];
    sceClibSnprintf(name, sizeof(name), "%s %s%s0x%X", wait_names[c->wait], c->set_name, c->set_name[0] ? ", count " : "count ", c->count);
    const SceUID thread = test_start_thread_arg(w_entry, index);
    SceUInt timeout = RETURN_US;
    const int returned = sceKernelWaitThreadEnd(thread, NULL, &timeout) == 0;
    PRINTF(returned, "%s: returned within a second", name);
    if (!returned)
        return;
    sceKernelDeleteThread(thread);
    PRINTF(seen[index].result, "%s: the result", name);
    if (c->print_passed)
        PRINTF(seen[index].vblanks >= (int)c->count, "%s: at least %u vblanks passed", name, c->count);
    if (c->print_same) {
        PRINTF(seen[index].vblanks == 0, "%s: returned in the same vblank", name);
        PRINTF(seen[index].vblanks == 1, "%s: returned in the next vblank", name);
    }
}

int main(void) {
    const SceUID block = sceKernelAllocMemBlock("fb", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, BUF_SIZE, NULL);
    PRINT("allocate the framebuffer block", test_created(block));
    sceKernelGetMemBlockBase(block, &buf);
    sceClibMemset(buf, 0, BUF_SIZE);
    SceDisplayFrameBuf fb = { sizeof(SceDisplayFrameBuf), buf, WIDTH, SCE_DISPLAY_PIXELFORMAT_A8B8G8R8, WIDTH, HEIGHT };
    PRINT("set a framebuffer", sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME));
    const SceUID setup = test_start_thread(setup_entry);
    SceUInt timeout = RETURN_US;
    const int returned = sceKernelWaitThreadEnd(setup, NULL, &timeout) == 0;
    PRINTF(returned, "wait for it to take effect: returned within a second");
    if (!returned) {
        test_exit();
        return 0;
    }
    sceKernelDeleteThread(setup);
    PRINT("wait for it to take effect", setup_result);

    for (int i = 0; i < CASES; i++)
        run_case(i);
    test_exit();
    return 0;
}
