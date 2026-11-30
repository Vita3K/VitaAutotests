// sceIoGetstat and sceIoChstat with a path that is null, that has no terminator in its first 0x400
// bytes, that is 0x3FF bytes long, and that runs past the end of a memory block into memory that isn't
// mapped. Each path is tried with a valid buffer, a null buffer and a buffer past the block end, to
// show if the path or the buffer is checked first. A Getstat buffer is filled with a marker first, to
// show how many of its bytes the call wrote.
//
// On a PS Vita TV on firmware 3.65 the path is read before anything else. A path past the block end
// gives 0x80022005 and a path with no terminator in its first 0x400 bytes gives 0x8002710B with any
// buffer, and a Getstat buffer is left as it was. A null path isn't read and the call goes on: Chstat
// reads its buffer, so a buffer past the block end gives 0x80022005, and else the lookup gives
// 0x8001000E. Getstat gives 0x8001000E, writes a zeroed stat to a valid buffer, and a buffer past the
// block end gives 0x80022005 with its mapped head zeroed. A path of 0x3FF bytes is read and looked up,
// which gives 0x80010002, with the same buffer rules.
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "test.h"

// How many bytes of a bad buffer are in the block
#define MAPPED 0x20

// Tells if any memory block or other mapping holds addr, by both lookups
static int is_mapped(void *addr) {
    SceKernelMemBlockInfo info;
    info.size = sizeof(info);
    return sceKernelFindMemBlockByAddr(addr, 0) >= 0 || sceKernelGetMemBlockInfoByAddr(addr, &info) >= 0;
}

static void fill(void *buf, int size) {
    sceClibMemset(buf, 0xAB, size);
}

static int changed(const void *buf, int size) {
    int count = 0;
    for (int i = 0; i < size; i++)
        if (((const unsigned char *)buf)[i] != 0xAB)
            count++;
    return count;
}

static char long_path[0x800];

static void path_cases(const char *name, const char *path, char *bad) {
    SceIoStat stat;
    fill(&stat, sizeof(stat));
    PRINTF(sceIoGetstat(path, &stat), "getstat of %s with a valid buffer", name);
    PRINTF(changed(&stat, sizeof(stat)), "getstat of %s, bytes changed", name);
    PRINTF(sceIoGetstat(path, NULL), "getstat of %s with a null buffer", name);
    fill(bad, MAPPED);
    PRINTF(sceIoGetstat(path, (SceIoStat *)bad), "getstat of %s with a buffer past the block end", name);
    PRINTF(changed(bad, MAPPED), "getstat of %s, mapped bytes changed", name);

    sceClibMemset(&stat, 0, sizeof(stat));
    stat.st_size = 4;
    PRINTF(sceIoChstat(path, &stat, SCE_CST_SIZE), "chstat of %s with a valid buffer", name);
    PRINTF(sceIoChstat(path, NULL, SCE_CST_SIZE), "chstat of %s with a null buffer", name);
    PRINTF(sceIoChstat(path, (SceIoStat *)bad, SCE_CST_SIZE), "chstat of %s with a buffer past the block end", name);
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
    char *const bad = page + 0x1000 - MAPPED;

    path_cases("a null path", NULL, bad);

    sceClibMemset(long_path, 'a', sizeof(long_path));
    sceClibMemcpy(long_path, "ux0:", 4);
    long_path[0x400] = '\0';
    path_cases("a path with no terminator in 0x400 bytes", long_path, bad);
    long_path[0x3FF] = '\0';
    path_cases("a path of 0x3FF bytes", long_path, bad);

    // The path fills the last bytes of the page with no terminator
    char *const edge = page + 0x1000 - 8;
    sceClibMemcpy(edge, "ux0:aaaa", 8);
    path_cases("a path past the block end", edge, bad);

    sceKernelFreeMemBlock(block);
    test_exit();
    return 0;
}
