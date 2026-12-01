// The path calls other than sceIoGetstat and sceIoChstat with a null path, a path with no terminator
// in its first 0x400 bytes and a path that runs past the end of a memory block into memory that isn't
// mapped: sceIoOpen to read and to create, sceIoRemove, sceIoMkdir, sceIoRmdir, sceIoDopen, and
// sceIoRename with the bad path as the old name and as the new name. The rename cases with a good old
// name use a file that exists, and show that the old name is read before the new one.
//
// On a PS Vita TV on firmware 3.65 a null path gives 0x8001000E, a path with no terminator in 0x400
// bytes gives 0x8002710B and a path past the end of the block gives 0x80022005, from every call. The
// paths are read before a null one is refused, so a rename with a null old name and a new name past
// the block end gives 0x80022005, while a rename with an old name that can't be read gives its error
// whatever the new one is.
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define DIR_PATH "ux0:data/vita-autotests/io_path_copy_in"
#define FILE_PATH DIR_PATH "/file"

// Tells if any memory block or other mapping holds addr, by both lookups
static int is_mapped(void *addr) {
    SceKernelMemBlockInfo info;
    info.size = sizeof(info);
    return sceKernelFindMemBlockByAddr(addr, 0) >= 0 || sceKernelGetMemBlockInfoByAddr(addr, &info) >= 0;
}

static char long_path[0x800];

static int open_result(const char *path, int flags) {
    const SceUID fd = sceIoOpen(path, flags, 0777);
    if (fd >= 0) {
        sceIoClose(fd);
        return 0;
    }
    return fd;
}

static int dopen_result(const char *path) {
    const SceUID fd = sceIoDopen(path);
    if (fd >= 0) {
        sceIoDclose(fd);
        return 0;
    }
    return fd;
}

static void cases(const char *name, const char *path, const char *other_bad) {
    PRINTF(open_result(path, SCE_O_RDONLY), "open of %s to read", name);
    PRINTF(open_result(path, SCE_O_WRONLY | SCE_O_CREAT), "open of %s to create", name);
    PRINTF(sceIoRemove(path), "remove of %s", name);
    PRINTF(sceIoMkdir(path, 0777), "mkdir of %s", name);
    PRINTF(sceIoRmdir(path), "rmdir of %s", name);
    PRINTF(dopen_result(path), "dopen of %s", name);
    PRINTF(sceIoRename(path, DIR_PATH "/new"), "rename of %s to a good name", name);
    PRINTF(sceIoRename(FILE_PATH, path), "rename of a file to %s", name);
    PRINTF(sceIoRename(path, other_bad), "rename of %s to another bad name", name);
    SceIoStat stat;
    PRINTF(sceIoGetstat(FILE_PATH, &stat), "the file is still there after the cases of %s", name);
}

int main(void) {
    sceIoRemove(FILE_PATH);
    sceIoRmdir(DIR_PATH);
    sceIoMkdir("ux0:data/vita-autotests", 0777);
    sceIoMkdir(DIR_PATH, 0777);
    const int made = open_result(FILE_PATH, SCE_O_WRONLY | SCE_O_CREAT);

    // Pages are placed where the allocator likes, so take the first one with no page mapped after it
    SceUID blocks[16];
    SceUID block = -1;
    char *page = NULL;
    int count = 0;
    int alloc_error = 0;
    while (count < 16 && block < 0) {
        blocks[count] = sceKernelAllocMemBlock("page", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 0x1000, NULL);
        if (blocks[count] < 0) {
            alloc_error = blocks[count];
            break;
        }
        void *base = NULL;
        if (sceKernelGetMemBlockBase(blocks[count], &base) == 0 && base && !is_mapped((char *)base + 0x1000)) {
            block = blocks[count];
            page = base;
        }
        count++;
    }
    for (int i = 0; i < count; i++)
        if (blocks[i] != block)
            sceKernelFreeMemBlock(blocks[i]);
    if (block < 0) {
        sceIoRemove(FILE_PATH);
        sceIoRmdir(DIR_PATH);
        // A failed allocation is a result, only a layout with no free page after the block is a skip
        if (alloc_error < 0) {
            PRINT("allocate a page", alloc_error);
            test_exit();
        } else {
            test_skip("no page with nothing mapped after it");
        }
        return 0;
    }

    PRINT("make the file", made);

    // The path fills the last bytes of the page with no terminator
    char *const edge = page + 0x1000 - 8;
    sceClibMemcpy(edge, "ux0:aaaa", 8);
    sceClibMemset(long_path, 'a', sizeof(long_path));
    sceClibMemcpy(long_path, "ux0:", 4);
    long_path[0x400] = '\0';

    cases("a null path", NULL, edge);
    cases("a path with no terminator in 0x400 bytes", long_path, edge);
    cases("a path past the block end", edge, long_path);

    sceKernelFreeMemBlock(block);
    sceIoRemove(FILE_PATH);
    sceIoRmdir(DIR_PATH);
    test_exit();
    return 0;
}
