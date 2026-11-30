// A read on a descriptor after the file it reads gets smaller, by sceIoChstat on the path, by
// sceIoChstatByFd on another descriptor and by sceIoChstatByFd on the same descriptor. Each
// descriptor reads one byte of "abcdefgh" first, then the file is cut to 2 bytes, then the
// descriptor reads up to 8 bytes and its position is printed.
//
// On a PS Vita TV on firmware 3.65 the position stays at 1 and the read gives the one byte "b" that
// is left, in all three cases. A file cut to 0 bytes gives a read of 0 bytes.
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>

#include "test.h"

#define DIR_PATH "ux0:data/vita-autotests/io_read_after_resize"
#define FILE_PATH DIR_PATH "/file"

static void clean(void) {
    sceIoRemove(FILE_PATH);
    sceIoRmdir(DIR_PATH);
}

static void make_file(void) {
    const SceUID fd = sceIoOpen(FILE_PATH, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
    sceIoWrite(fd, "abcdefgh", 8);
    sceIoClose(fd);
}

static void read_rest(const char *name, SceUID fd) {
    char buf[8];
    sceClibMemset(buf, 0, sizeof(buf));
    const int got = sceIoRead(fd, buf, sizeof(buf));
    PRINTF(got, "%s, bytes read after the cut", name);
    if (got > 0)
        PRINTF(buf[0], "%s, first byte read after the cut", name);
    PRINTF((int)sceIoLseek(fd, 0, SCE_SEEK_CUR), "%s, position at the end", name);
}

static void read_one(SceUID fd) {
    char c = 0;
    sceIoRead(fd, &c, 1);
}

static void cut(const char *name, int how, SceOff size) {
    make_file();
    const SceUID reader = sceIoOpen(FILE_PATH, SCE_O_RDONLY, 0);
    const SceUID writer = sceIoOpen(FILE_PATH, SCE_O_RDWR, 0);
    read_one(reader);
    read_one(writer);

    SceIoStat stat;
    sceClibMemset(&stat, 0, sizeof(stat));
    stat.st_size = size;
    if (how == 0)
        PRINTF(sceIoChstat(FILE_PATH, &stat, SCE_CST_SIZE), "%s, cut by the path", name);
    else
        PRINTF(sceIoChstatByFd(writer, &stat, SCE_CST_SIZE), "%s, cut by the read write descriptor", name);

    read_rest(name, reader);
    read_rest(name, writer);
    sceIoClose(reader);
    sceIoClose(writer);
}

int main(void) {
    clean();
    sceIoMkdir("ux0:data/vita-autotests", 0777);
    sceIoMkdir(DIR_PATH, 0777);

    cut("path to 2", 0, 2);
    cut("descriptor to 2", 1, 2);
    cut("path to 0", 0, 0);
    cut("descriptor to 0", 1, 0);

    clean();
    test_exit();
    return 0;
}
