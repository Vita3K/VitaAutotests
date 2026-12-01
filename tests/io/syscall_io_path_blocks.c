// The file manager calls behind the path functions of libkernel with a NULL or unmapped option
// block, with an unmapped path as well, and sceIoGetstat with an unmapped stat. Unmapped means the
// first page of the address space. The rename call is also given its block 8 bytes before the end of
// a mapped page, and sceIoSync is called on a missing device and on two that exist.
//
// Cases:
//  1. Sync on a missing device, on ux0: and on ux0:data.
//  2. Open, Dopen, Getstat, Chstat, Mkdir, Remove, Rmdir, Rename and Sync with a NULL and an
//     unmapped block, and with an unmapped path and a NULL block. The file and directories are
//     checked afterwards.
//  3. Rename with the block at the end of a page, 8 bytes and 0x10 bytes before it.
//  4. Lseek with a NULL and an unmapped block, and on a closed descriptor with each.
//  5. Getstat with an unmapped and a NULL stat, on a path that exists and on one that doesn't.
//
// On a PS Vita TV on firmware 3.65 every call with a NULL or an unmapped option block gives
// 0x80022005 and changes nothing. The files and directories are as before afterwards, and the
// block is refused before the path is looked at, so an unmapped path with either block gives
// 0x80022005 too. Lseek does the same with a NULL or an unmapped block, also on a closed
// descriptor, while a good block on a closed descriptor gives 0x80010009. Rename with the block 8
// bytes before the end of a page gives 0x80022005 and leaves a.bin where it was. With the block
// 0x10 before the end it gives 0 and renames the file. Sync gives 0x80010013 on the missing device
// and 0 on ux0: and ux0:data. Getstat with an unmapped stat gives 0x80022005 on a path that exists
// and on one that doesn't. With a NULL stat it gives 0x80010016 on the path that exists and
// 0x80010002 on the missing one.
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/sysmem.h>

#include "syscalls.h"
#include "test.h"

#define DIR_PATH "ux0:data/vita-autotests/io_path_blocks"
#define FILE_A DIR_PATH "/a.bin"
#define FILE_B DIR_PATH "/b.bin"
#define FILE_MISSING DIR_PATH "/missing.bin"
#define SUB_DIR DIR_PATH "/sub"
#define NEW_DIR DIR_PATH "/new"

static const IoOptBlock opt = { { 0 } };
static const void *const unmapped = (const void *)0x10;

static int exists(const char *path) {
    SceIoStat stat;
    return sceIoGetstat(path, &stat) == 0;
}

// A descriptor or directory descriptor is closed and counts as 0, since its value is a UID
static int open_result(SceInt32 res) {
    if (res >= 0) {
        sceIoClose(res);
        return 0;
    }
    return res;
}

static int dopen_result(SceInt32 res) {
    if (res >= 0) {
        sceIoDclose(res);
        return 0;
    }
    return res;
}

// Tells if any memory block or other mapping holds addr, by both lookups
static int is_mapped(void *addr) {
    SceKernelMemBlockInfo info;
    info.size = sizeof(info);
    return sceKernelFindMemBlockByAddr(addr, 0) >= 0 || sceKernelGetMemBlockInfoByAddr(addr, &info) >= 0;
}

static void bad_blocks(const char *kind, const void *block) {
    SceIoStat stat;
    sceClibMemset(&stat, 0, sizeof(stat));
    const IoOptBlock *const b = block;
    PRINTF(open_result(syscall_io_open(FILE_A, SCE_O_RDONLY, 0, b)), "open with %s", kind);
    PRINTF(dopen_result(syscall_io_dopen(DIR_PATH, b)), "dopen with %s", kind);
    PRINTF(syscall_io_getstat(FILE_A, &stat, b), "getstat with %s", kind);
    PRINTF(syscall_io_chstat(FILE_A, &stat, 0, b), "chstat with %s", kind);
    PRINTF(syscall_io_mkdir(NEW_DIR, 0777, b), "mkdir with %s", kind);
    PRINTF(exists(NEW_DIR), "the directory exists after mkdir with %s", kind);
    PRINTF(syscall_io_rmdir(SUB_DIR, b), "rmdir with %s", kind);
    PRINTF(exists(SUB_DIR), "the subdirectory exists after rmdir with %s", kind);
    PRINTF(syscall_io_rename(FILE_A, FILE_B, b), "rename with %s", kind);
    PRINTF(exists(FILE_A), "a.bin exists after rename with %s", kind);
    PRINTF(exists(FILE_B), "b.bin exists after rename with %s", kind);
    PRINTF(syscall_io_remove(FILE_A, b), "remove with %s", kind);
    PRINTF(exists(FILE_A), "a.bin exists after remove with %s", kind);
    PRINTF(syscall_io_sync("ux0:", 0, b), "sync with %s", kind);
}

static void bad_path_and_block(void) {
    const char *const path = unmapped;
    SceIoStat stat;
    sceClibMemset(&stat, 0, sizeof(stat));
    PRINT("open of an unmapped path with no block", open_result(syscall_io_open(path, SCE_O_RDONLY, 0, NULL)));
    PRINT("dopen of an unmapped path with no block", dopen_result(syscall_io_dopen(path, NULL)));
    PRINT("getstat of an unmapped path with no block", syscall_io_getstat(path, &stat, NULL));
    PRINT("chstat of an unmapped path with no block", syscall_io_chstat(path, &stat, 0, NULL));
    PRINT("mkdir of an unmapped path with no block", syscall_io_mkdir(path, 0777, NULL));
    PRINT("remove of an unmapped path with no block", syscall_io_remove(path, NULL));
    PRINT("rmdir of an unmapped path with no block", syscall_io_rmdir(path, NULL));
    PRINT("rename of an unmapped path with no block", syscall_io_rename(path, FILE_B, NULL));
    PRINT("rename to an unmapped path with no block", syscall_io_rename(FILE_A, path, NULL));
    PRINT("sync of an unmapped path with no block", syscall_io_sync(path, 0, NULL));
    PRINT("open of an unmapped path with an unmapped block", open_result(syscall_io_open(path, SCE_O_RDONLY, 0, unmapped)));
    PRINT("rename of an unmapped path with an unmapped block", syscall_io_rename(path, FILE_B, unmapped));
    PRINT("sync of an unmapped path with an unmapped block", syscall_io_sync(path, 0, unmapped));
    PRINT("a.bin still exists", exists(FILE_A));
}

int main(void) {
    // Leftovers of an earlier run
    sceIoRemove(FILE_A);
    sceIoRemove(FILE_B);
    sceIoRmdir(SUB_DIR);
    sceIoRmdir(NEW_DIR);
    sceIoRmdir(DIR_PATH);
    sceIoMkdir("ux0:data/vita-autotests", 0777);

    PRINT("make the test directory", sceIoMkdir(DIR_PATH, 0777));
    PRINT("make the subdirectory", sceIoMkdir(SUB_DIR, 0777));
    const SceUID fd = sceIoOpen(FILE_A, SCE_O_RDWR | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    PRINT("open a file", test_created(fd));
    PRINT("write 10 bytes", sceIoWrite(fd, "0123456789", 10));

    // Sync with a good block
    PRINT("sync a missing device", syscall_io_sync("xx0:", 0, &opt));
    PRINT("sync ux0:", syscall_io_sync("ux0:", 0, &opt));
    PRINT("sync ux0:data", syscall_io_sync("ux0:data", 0, &opt));

    // Good blocks, for what the calls give without a bad pointer
    PRINT("lseek to 4 with a block", (int)syscall_io_lseek(fd, &(IoSeekBlock){ 4, 0, SCE_SEEK_SET, 0 }, 4, 0));
    PRINT("open with a block", open_result(syscall_io_open(FILE_A, SCE_O_RDONLY, 0, &opt)));
    PRINT("dopen with a block", dopen_result(syscall_io_dopen(DIR_PATH, &opt)));

    // A page with nothing mapped after it, for the block at a page end
    SceUID blocks[16];
    SceUID block = -1;
    char *page = NULL;
    int count = 0;
    while (count < 16 && block < 0) {
        blocks[count] = sceKernelAllocMemBlock("page", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 0x1000, NULL);
        if (blocks[count] < 0) {
            PRINT("allocate a page", blocks[count]);
            break;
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
        if (blocks[i] != block && blocks[i] >= 0)
            sceKernelFreeMemBlock(blocks[i]);
    if (block < 0)
        test_skip_late("no page with nothing mapped after it");

    // Everything below passes a bad pointer
    bad_blocks("no block", NULL);
    bad_blocks("an unmapped block", unmapped);
    bad_path_and_block();

    if (block >= 0) {
        sceClibMemset(page, 0, 0x1000);
        PRINT("rename with the block 8 bytes from the end", syscall_io_rename(FILE_A, FILE_B, (const IoOptBlock *)(page + 0x1000 - 8)));
        PRINT("a.bin exists after it", exists(FILE_A));
        PRINT("b.bin exists after it", exists(FILE_B));
        PRINT("rename with the block 0x10 from the end", syscall_io_rename(FILE_A, FILE_B, (const IoOptBlock *)(page + 0x1000 - 0x10)));
        PRINT("a.bin exists after that", exists(FILE_A));
        PRINT("b.bin exists after that", exists(FILE_B));
        sceIoRename(FILE_B, FILE_A);
    }

    PRINT("lseek with no block", (int)syscall_io_lseek(fd, NULL, 4, 0));
    PRINT("lseek with an unmapped block", (int)syscall_io_lseek(fd, unmapped, 4, 0));
    sceIoClose(fd);
    PRINT("lseek on a closed descriptor with a block", (int)syscall_io_lseek(fd, &(IoSeekBlock){ 4, 0, SCE_SEEK_SET, 0 }, 4, 0));
    PRINT("lseek on a closed descriptor with no block", (int)syscall_io_lseek(fd, NULL, 4, 0));
    PRINT("lseek on a closed descriptor with an unmapped block", (int)syscall_io_lseek(fd, unmapped, 4, 0));

    PRINT("getstat of a file with an unmapped stat", syscall_io_getstat(FILE_A, (void *)unmapped, &opt));
    PRINT("getstat of a missing file with an unmapped stat", syscall_io_getstat(FILE_MISSING, (void *)unmapped, &opt));
    PRINT("getstat of a file with no stat", syscall_io_getstat(FILE_A, NULL, &opt));
    PRINT("getstat of a missing file with no stat", syscall_io_getstat(FILE_MISSING, NULL, &opt));

    if (block >= 0)
        sceKernelFreeMemBlock(block);
    sceIoRemove(FILE_A);
    sceIoRemove(FILE_B);
    sceIoRmdir(SUB_DIR);
    sceIoRmdir(NEW_DIR);
    sceIoRmdir(DIR_PATH);
    test_exit();
    return 0;
}
