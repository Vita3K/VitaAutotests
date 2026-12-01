// The order sceKernelCreateMsgPipe checks its arguments in. Each call gets one bad argument, then
// every pair, triple and more of them, so the error shows which check comes first. The bad
// arguments are a name that can't be copied, an attribute outside the user mask, an option with a
// size above its struct, a size of 0 and a memory type that isn't 0 or 0x40.
//
// The name is a string that is too long first, and a pointer to unmapped memory last.
//
// On a PS Vita TV on firmware 3.65 the good arguments create a pipe. A bad attr alone gives
// 0x8002000E, a bad opt size or a size of 0 gives 0x8002000B and a bad type gives 0x8002000C.
// With several of them the first in the order attr, opt size and size, type decides. Any mix with
// the attr gives 0x8002000E, and opt size and size give the same 0x8002000B, so their order is not
// shown. A name of 0x1FF characters is accepted. It creates a pipe alone and gives the same
// result as the mix without the name in every other mix. An unmapped name gives 0x80022005 in
// every mix, so it is read before any other argument is checked.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define BAD_NAME 0x1
#define BAD_ATTR 0x2
#define BAD_OPT 0x4
#define BAD_SIZE 0x8
#define BAD_TYPE 0x10

static char long_name[0x200];

// Creates a pipe with the bad arguments in mask, deletes it if it was created, and prints the
// result, 0 for a created pipe
static void create(const char *label, const char *bad_name, unsigned int mask) {
    char what[96] = "";
    static const char *const parts[] = { "name", "attr", "opt size", "size", "type" };
    int first = 1;
    for (int i = 0; i < 5; i++) {
        if (mask & (1 << i)) {
            sceClibSnprintf(what + sceClibStrnlen(what, sizeof(what)), sizeof(what) - sceClibStrnlen(what, sizeof(what)), first ? "%s" : ", %s", parts[i]);
            first = 0;
        }
    }
    SceUInt32 opt[8] = { 0 };
    opt[0] = (mask & BAD_OPT) ? 0x18 : 0x14;
    const SceUID uid = sceKernelCreateMsgPipe((mask & BAD_NAME) ? bad_name : "pipe",
        (mask & BAD_TYPE) ? 0x20 : MSG_PIPE_TYPE_USER,
        (mask & BAD_ATTR) ? 0x10 : 0,
        (mask & BAD_SIZE) ? 0 : 4096,
        (mask & BAD_OPT) ? opt : NULL);
    PRINTF(uid < 0 ? uid : 0, "%s: bad %s", label, what);
    if (uid >= 0)
        sceKernelDeleteMsgPipe(uid);
}

// Runs every mask of bad arguments, the single ones too. With with_name set only the masks that
// have the bad name run, otherwise only the ones without it.
static void run_masks(const char *label, const char *bad_name, int with_name) {
    for (unsigned int mask = 1; mask < 0x20; mask++) {
        const int has_name = (mask & BAD_NAME) != 0;
        if (has_name != with_name)
            continue;
        create(label, bad_name, mask);
    }
}

int main(void) {
    create("the arguments are good", NULL, 0);

    // Everything but the name
    run_masks("without the name", NULL, 0);

    // The name is too long
    sceClibMemset(long_name, 'a', sizeof(long_name) - 1);
    run_masks("with a long name", long_name, 1);

    // The name is unmapped, which a call that doesn't check pointers could crash on
    // Pages are placed where the allocator likes, so take the first one with no page mapped after it
    SceUID blocks[16];
    SceUID block = -1;
    char *past = NULL;
    int count = 0;
    while (count < 16 && block < 0) {
        blocks[count] = sceKernelAllocMemBlock("page", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 0x1000, NULL);
        if (blocks[count] < 0)
            break;
        void *base = NULL;
        sceKernelGetMemBlockBase(blocks[count], &base);
        SceKernelMemBlockInfo info = { .size = sizeof(info) };
        char *const after = (char *)base + 0x1000;
        if (sceKernelFindMemBlockByAddr(after, 0) < 0 && sceKernelGetMemBlockInfoByAddr(after, &info) < 0) {
            block = blocks[count];
            past = after;
        }
        count++;
    }
    for (int i = 0; i < count; i++)
        if (blocks[i] != block)
            sceKernelFreeMemBlock(blocks[i]);
    if (block < 0)
        test_skip_late("no page with nothing mapped after it");
    run_masks("with an unmapped name", past, 1);

    sceKernelFreeMemBlock(block);
    test_exit();
    return 0;
}
