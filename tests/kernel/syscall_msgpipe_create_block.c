// The message pipe create syscall called directly with the argument block libkernel builds for it,
// {size, option pointer, return address, an unused word}. Cases:
// - a block in the last 12 bytes before an unmapped page, and one 0x10 bytes from the end
// - garbage in the unused word, and a return address of 0 or garbage with type 0x40
// - an option with size 4 in the last 8 mapped bytes, and the same option 0x14 bytes from the end
// - option sizes 0, 0x10, 0x14 and 0x18
// - last, a NULL block, an unmapped block and an unmapped option
//
// On a PS Vita TV on firmware 3.65 the pipe is created, shown as 0, in most cases. A block in the
// last 12 bytes before the unmapped page gives 0x80022005, and one 0x10 bytes from the end is
// created. The unused word and the return address, garbage or unmapped, make no difference. An
// option of size 4 in the last 8 bytes gives 0x80022005, and the same option 0x14 bytes from the
// end is created. Option sizes 0, 0x10 and 0x14 are created, and 0x18 gives 0x8002000B. A NULL
// block, an unmapped block and an unmapped option each give 0x80022005.
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "syscalls.h"
#include "test.h"
#include "threadmgr_extra.h"

// Tells if any memory block or other mapping holds addr, by both lookups
static int is_mapped(void *addr) {
    SceKernelMemBlockInfo info;
    info.size = sizeof(info);
    return sceKernelFindMemBlockByAddr(addr, 0) >= 0 || sceKernelGetMemBlockInfoByAddr(addr, &info) >= 0;
}

// Creates a pipe through the syscall, prints the result and deletes the pipe
static void create(const char *label, const MsgPipeCreateBlock *block) {
    const SceUID pipe = syscall_create_msg_pipe("pipe", MSG_PIPE_TYPE_USER, 0, block);
    PRINT(label, test_created(pipe));
    if (pipe >= 0)
        sceKernelDeleteMsgPipe(pipe);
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
    const MsgPipeCreateBlock plain = { 0x1000, NULL, NULL, 0 };

    // The block at the page end, the copy needs 0x10 bytes
    MsgPipeCreateBlock *at_12 = (MsgPipeCreateBlock *)(page + 0x1000 - 12);
    MsgPipeCreateBlock *at_16 = (MsgPipeCreateBlock *)(page + 0x1000 - 0x10);
    sceClibMemset(page, 0, 0x1000);
    sceClibMemcpy(at_12, &plain, 12);
    create("create with the block 12 bytes from the end", at_12);
    *at_16 = plain;
    create("create with the block 0x10 from the end", at_16);

    // The unused word and the return address
    MsgPipeCreateBlock garbage = plain;
    garbage.reserved = 0xDEADBEEF;
    create("create with garbage in the unused word", &garbage);
    garbage = plain;
    garbage.lr = (const void *)0xDEADBEEF;
    create("create with garbage as the return address", &garbage);
    garbage.lr = (const void *)0x10;
    create("create with an unmapped return address", &garbage);

    // The option is copied as 0x14 bytes whatever its size word says
    MsgPipeCreateOpt *opt_at_8 = (MsgPipeCreateOpt *)(page + 0x1000 - 8);
    MsgPipeCreateOpt *opt_at_end = (MsgPipeCreateOpt *)(page + 0x1000 - 0x14);
    MsgPipeCreateBlock with_opt = plain;
    sceClibMemset(page, 0, 0x1000);
    opt_at_8->words[0] = 4;
    with_opt.opt = opt_at_8;
    create("create with an option of size 4 in the last 8 bytes", &with_opt);
    sceClibMemset(opt_at_end, 0, 0x14);
    opt_at_end->words[0] = 4;
    with_opt.opt = opt_at_end;
    create("create with an option of size 4 0x14 from the end", &with_opt);

    // Option sizes
    const SceUInt32 sizes[] = { 0, 0x10, 0x14, 0x18 };
    for (unsigned int i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        MsgPipeCreateOpt opt = { { sizes[i], 0, 0, 0, 0 } };
        with_opt.opt = &opt;
        const SceUID pipe = syscall_create_msg_pipe("pipe", MSG_PIPE_TYPE_USER, 0, &with_opt);
        PRINTF(test_created(pipe), "create with an option of size 0x%X", sizes[i]);
        if (pipe >= 0)
            sceKernelDeleteMsgPipe(pipe);
    }

    // Blocks that may crash an implementation
    create("create with no block", NULL);
    create("create with an unmapped block", (const MsgPipeCreateBlock *)0x10);
    MsgPipeCreateBlock bad_option = plain;
    bad_option.opt = (const void *)0x10;
    create("create with an unmapped option", &bad_option);

    sceKernelFreeMemBlock(block);
    test_exit();
    return 0;
}
