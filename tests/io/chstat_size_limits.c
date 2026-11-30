// sceIoChstat and sceIoChstatByFd with SCE_CST_SIZE and a size the file can't take: -1, the
// lowest 64 bit value, and a size past the free space of the card, plus a grow of 1 MiB. Each
// change prints its result and the size the file has after it. The file starts with 4 bytes.
//
// On a PS Vita TV on firmware 3.65 a size of -1, the lowest size and a size past the free space
// all give 0x8001001C through both calls and leave the file at 4 bytes, so the size counts as
// unsigned and is checked against the free space. The grow to 1 MiB gives 0 with the new size.
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>

#include "test.h"

#define DIR_PATH "ux0:data/vita-autotests/chstat_size_limits"
#define FILE_PATH DIR_PATH "/file"

// Prints both words of the file size, or the stat error twice
static void print_size(const char *label) {
    SceIoStat stat;
    const int ret = sceIoGetstat(FILE_PATH, &stat);
    PRINTF(ret < 0 ? ret : (int)(SceUInt32)stat.st_size, "%s: the size after, low word", label);
    PRINTF(ret < 0 ? ret : (int)(SceUInt32)((SceUInt64)stat.st_size >> 32), "%s: the size after, high word", label);
}

static void make_file(void) {
    const SceUID fd = sceIoOpen(FILE_PATH, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    sceIoWrite(fd, "abcd", 4);
    sceIoClose(fd);
}

static void by_path(const char *label, SceOff size) {
    make_file();
    SceIoStat stat;
    sceClibMemset(&stat, 0, sizeof(stat));
    stat.st_size = size;
    const int ret = sceIoChstat(FILE_PATH, &stat, SCE_CST_SIZE);
    PRINTF(ret, "by path, %s", label);
    char name[64];
    sceClibSnprintf(name, sizeof(name), "by path, %s", label);
    print_size(name);
}

static void by_fd(const char *label, SceOff size) {
    make_file();
    const SceUID fd = sceIoOpen(FILE_PATH, SCE_O_WRONLY, 0);
    SceIoStat stat;
    sceClibMemset(&stat, 0, sizeof(stat));
    stat.st_size = size;
    const int ret = sceIoChstatByFd(fd, &stat, SCE_CST_SIZE);
    sceIoClose(fd);
    PRINTF(ret, "by descriptor, %s", label);
    char name[64];
    sceClibSnprintf(name, sizeof(name), "by descriptor, %s", label);
    print_size(name);
}

int main(void) {
    sceIoRemove(FILE_PATH);
    sceIoRmdir(DIR_PATH);
    sceIoMkdir("ux0:data/vita-autotests", 0777);
    sceIoMkdir(DIR_PATH, 0777);

    by_path("a size of -1", -1);
    by_path("the lowest size", (SceOff)0x8000000000000000ULL);
    by_path("a size past the free space", 0x7FFFFFFFFFFFFFFFLL);
    by_path("a grow to 1 MiB", 0x100000);
    by_fd("a size of -1", -1);
    by_fd("the lowest size", (SceOff)0x8000000000000000ULL);
    by_fd("a size past the free space", 0x7FFFFFFFFFFFFFFFLL);
    by_fd("a grow to 1 MiB", 0x100000);

    sceIoRemove(FILE_PATH);
    sceIoRmdir(DIR_PATH);
    SceIoStat gone;
    PRINT("stat the test directory after the cleanup", sceIoGetstat(DIR_PATH, &gone));
    test_exit();
    return 0;
}
