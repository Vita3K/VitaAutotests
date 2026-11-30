// sceIoDread, sceIoChstat, sceIoChstatByFd, sceIoGetstat and sceIoGetstatByFd with a valid buffer, a
// null buffer, a buffer whose first 0x20 bytes are in a memory block and whose tail runs past the end
// of the block into memory that isn't mapped, and for Dread, Getstat and Chstat a buffer in read only
// memory. Each is tried on a valid target and on a closed descriptor or a missing path to show the
// check order. Dread is also tried at the end of the listing, and a Dread that faults is followed by
// a valid Dread to show if the entry was consumed. The mapped head of a faulting Getstat is compared
// with the bytes of a good Getstat taken just before.
//
// On a PS Vita TV on firmware 3.65 Dread, Chstat and ChstatByFd copy the buffer in before they look at
// the descriptor or the path, so a buffer past the block end gives 0x80022005 also on a closed
// descriptor, a missing path and at the end of the listing, and nothing is written. Getstat and
// GetstatByFd copy nothing in and always copy their result out after the lookup, so a buffer past the
// block end gives 0x80022005 also after a failed lookup, and the mapped head holds the stat words of
// the file, or zeroes after a failed lookup. A null buffer isn't copied and the call goes on to the
// lookup: Dread gives 0x8001000E on a valid directory and at the end, the other four give 0x80010016
// on a valid target, a missing path gives 0x80010002 and a closed descriptor 0x80010009 first. A
// Dread into read only memory gives 0x80022005 but has consumed the entry, so the next valid Dread
// gives 0. A Getstat into read only memory gives 0x80022005 and a Chstat from read only memory works.
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define DIR_PATH "ux0:data/vita-autotests/io_user_buffers"
#define FILE_PATH DIR_PATH "/file"
#define MISSING_PATH DIR_PATH "/missing"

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

static SceUID open_dir(void) {
    return sceIoDopen(DIR_PATH);
}

// Read only memory with nonzero contents, which is in the code segment
static const unsigned char ro_dirent[sizeof(SceIoDirent)] = { 1 };
static const SceIoStat ro_stat = { .st_size = 4 };

static void dread_cases(char *bad) {
    SceIoDirent entry;
    SceUID dir = open_dir();
    sceClibMemset(&entry, 0, sizeof(entry));
    PRINT("dread with a valid buffer", sceIoDread(dir, &entry));
    PRINTF(sceClibStrncmp(entry.d_name, "file", 5) == 0, "the entry is the file");
    PRINT("dread at the end with a valid buffer", sceIoDread(dir, &entry));
    PRINT("dread at the end with a null buffer", sceIoDread(dir, NULL));
    fill(bad, MAPPED);
    PRINT("dread at the end with a buffer past the block end", sceIoDread(dir, (SceIoDirent *)bad));
    PRINT("dread at the end, mapped bytes changed", changed(bad, MAPPED));
    sceIoDclose(dir);

    dir = open_dir();
    PRINT("dread with a null buffer", sceIoDread(dir, NULL));
    PRINT("dread then with a valid buffer", sceIoDread(dir, &entry));
    sceIoDclose(dir);

    dir = open_dir();
    fill(bad, MAPPED);
    PRINT("dread with a buffer past the block end", sceIoDread(dir, (SceIoDirent *)bad));
    PRINT("dread, mapped bytes changed", changed(bad, MAPPED));
    PRINT("dread then with a valid buffer", sceIoDread(dir, &entry));
    sceIoDclose(dir);

    dir = open_dir();
    PRINT("dread into read only memory", sceIoDread(dir, (SceIoDirent *)ro_dirent));
    PRINT("dread then with a valid buffer", sceIoDread(dir, &entry));
    sceIoDclose(dir);

    dir = open_dir();
    sceIoDclose(dir);
    PRINT("dread on a closed directory with a valid buffer", sceIoDread(dir, &entry));
    PRINT("dread on a closed directory with a null buffer", sceIoDread(dir, NULL));
    fill(bad, MAPPED);
    PRINT("dread on a closed directory with a buffer past the block end", sceIoDread(dir, (SceIoDirent *)bad));
    PRINT("dread on a closed directory, mapped bytes changed", changed(bad, MAPPED));
}

static void chstat_cases(char *bad) {
    SceIoStat stat;
    sceClibMemset(&stat, 0, sizeof(stat));
    stat.st_size = 4;
    PRINT("chstat with a valid buffer", sceIoChstat(FILE_PATH, &stat, SCE_CST_SIZE));
    PRINT("chstat with a null buffer", sceIoChstat(FILE_PATH, NULL, SCE_CST_SIZE));
    fill(bad, MAPPED);
    PRINT("chstat with a buffer past the block end", sceIoChstat(FILE_PATH, (SceIoStat *)bad, SCE_CST_SIZE));
    PRINT("chstat, mapped bytes changed", changed(bad, MAPPED));
    PRINT("getstat after the faulting chstat calls", sceIoGetstat(FILE_PATH, &stat));
    PRINT("the size is still 4", stat.st_size == 4);
    PRINT("chstat from read only memory", sceIoChstat(FILE_PATH, (SceIoStat *)&ro_stat, SCE_CST_SIZE));
    PRINT("chstat of a missing path with a valid buffer", sceIoChstat(MISSING_PATH, &stat, SCE_CST_SIZE));
    PRINT("chstat of a missing path with a null buffer", sceIoChstat(MISSING_PATH, NULL, SCE_CST_SIZE));
    fill(bad, MAPPED);
    PRINT("chstat of a missing path with a buffer past the block end", sceIoChstat(MISSING_PATH, (SceIoStat *)bad, SCE_CST_SIZE));
    PRINT("chstat of a missing path, mapped bytes changed", changed(bad, MAPPED));

    SceUID fd = sceIoOpen(FILE_PATH, SCE_O_WRONLY, 0);
    PRINT("chstat by descriptor with a valid buffer", sceIoChstatByFd(fd, &stat, SCE_CST_SIZE));
    PRINT("chstat by descriptor with a null buffer", sceIoChstatByFd(fd, NULL, SCE_CST_SIZE));
    fill(bad, MAPPED);
    PRINT("chstat by descriptor with a buffer past the block end", sceIoChstatByFd(fd, (SceIoStat *)bad, SCE_CST_SIZE));
    PRINT("chstat by descriptor, mapped bytes changed", changed(bad, MAPPED));
    sceIoClose(fd);
    PRINT("chstat by a closed descriptor with a valid buffer", sceIoChstatByFd(fd, &stat, SCE_CST_SIZE));
    PRINT("chstat by a closed descriptor with a null buffer", sceIoChstatByFd(fd, NULL, SCE_CST_SIZE));
    fill(bad, MAPPED);
    PRINT("chstat by a closed descriptor with a buffer past the block end", sceIoChstatByFd(fd, (SceIoStat *)bad, SCE_CST_SIZE));
    PRINT("chstat by a closed descriptor, mapped bytes changed", changed(bad, MAPPED));
}

static void getstat_cases(char *bad, char *page) {
    SceIoStat stat;
    SceIoStat good;
    PRINT("getstat with a valid buffer", sceIoGetstat(FILE_PATH, &good));
    PRINT("the file mode", good.st_mode);
    PRINT("the file size is 4", good.st_size == 4);
    PRINT("getstat with a null buffer", sceIoGetstat(FILE_PATH, NULL));
    fill(bad, MAPPED);
    PRINT("getstat with a buffer past the block end", sceIoGetstat(FILE_PATH, (SceIoStat *)bad));
    PRINTF(sceClibMemcmp(bad, &good, MAPPED) == 0, "the mapped bytes are the good getstat bytes");
    PRINT("getstat into read only memory", sceIoGetstat(FILE_PATH, (SceIoStat *)ro_dirent));
    sceClibMemset(page + 0x1000 - 4, 'a', 4);
    PRINT("getstat with a path past the block end", sceIoGetstat(page + 0x1000 - 4, &stat));
    fill(&stat, sizeof(stat));
    PRINT("getstat of a missing path with a valid buffer", sceIoGetstat(MISSING_PATH, &stat));
    PRINT("getstat of a missing path, bytes changed", changed(&stat, sizeof(stat)));
    PRINT("getstat of a missing path with a null buffer", sceIoGetstat(MISSING_PATH, NULL));
    fill(bad, MAPPED);
    PRINT("getstat of a missing path with a buffer past the block end", sceIoGetstat(MISSING_PATH, (SceIoStat *)bad));
    PRINT("getstat of a missing path, mapped bytes changed", changed(bad, MAPPED));

    SceUID fd = sceIoOpen(FILE_PATH, SCE_O_RDONLY, 0);
    PRINT("getstat by descriptor with a valid buffer", sceIoGetstatByFd(fd, &good));
    PRINT("getstat by descriptor with a null buffer", sceIoGetstatByFd(fd, NULL));
    fill(bad, MAPPED);
    PRINT("getstat by descriptor with a buffer past the block end", sceIoGetstatByFd(fd, (SceIoStat *)bad));
    PRINTF(sceClibMemcmp(bad, &good, MAPPED) == 0, "the mapped bytes are the good getstat bytes");
    sceIoClose(fd);
    fill(&stat, sizeof(stat));
    PRINT("getstat by a closed descriptor with a valid buffer", sceIoGetstatByFd(fd, &stat));
    PRINT("getstat by a closed descriptor, bytes changed", changed(&stat, sizeof(stat)));
    PRINT("getstat by a closed descriptor with a null buffer", sceIoGetstatByFd(fd, NULL));
    fill(bad, MAPPED);
    PRINT("getstat by a closed descriptor with a buffer past the block end", sceIoGetstatByFd(fd, (SceIoStat *)bad));
    PRINT("getstat by a closed descriptor, mapped bytes changed", changed(bad, MAPPED));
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

    sceIoRemove(FILE_PATH);
    sceIoRmdir(DIR_PATH);
    sceIoMkdir("ux0:data/vita-autotests", 0777);
    PRINT("make the directory", sceIoMkdir(DIR_PATH, 0777));
    const SceUID fd = sceIoOpen(FILE_PATH, SCE_O_RDWR | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    PRINT("open a file", test_created(fd));
    PRINT("write 4 bytes", sceIoWrite(fd, "abcd", 4));
    sceIoClose(fd);

    dread_cases(bad);
    chstat_cases(bad);
    getstat_cases(bad, page);

    sceIoRemove(FILE_PATH);
    sceIoRmdir(DIR_PATH);
    sceKernelFreeMemBlock(block);
    test_exit();
    return 0;
}
