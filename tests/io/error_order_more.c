// Which error wins when a call has two things wrong with it. Everything happens under one directory
// below ux0:data/vita-autotests that holds a regular file F. The cases:
// - sceIoWrite of 1 byte to a descriptor that was opened and closed, and to -1
// - sceIoOpen to read and sceIoGetstat of "F/a:b", "F/a" and "F/a*", so a name that can't be a name
//   inside a path that goes through a file, and of the path to F with a second device name in front
//   of it, "ux0:ux0:data/..."
// - sceIoMkdir of "F/a:b" and of "F/sub"
// - sceIoWrite of 1 byte from a null buffer to the closed descriptor and to -1, and sceIoRead of 1
//   byte into a null buffer from the closed descriptor
//
// On a PS Vita TV on firmware 3.65 a read or a write on a closed descriptor or on -1 gives
// 0x80010009 also with a NULL buffer, so the descriptor is looked up before the buffer. A name
// with ':' or '*' gives 0x80010016 before the path through F is seen, also for the second device
// name. A path through the file F gives 0x80010014 for the open, the getstat and the mkdir.
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>

#include "test.h"

#define DIR_NAME "io_error_order_more"
#define DIR_PATH "ux0:data/vita-autotests/" DIR_NAME
#define FILE_PATH DIR_PATH "/F"

static void clean(void) {
    sceIoRmdir(FILE_PATH "/sub");
    sceIoRemove(FILE_PATH);
    sceIoRmdir(DIR_PATH);
}

static void path_case(const char *name, const char *path) {
    const SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    PRINTF(test_created(fd), "open of %s", name);
    if (fd >= 0)
        sceIoClose(fd);
    SceIoStat stat;
    PRINTF(sceIoGetstat(path, &stat), "getstat of %s", name);
}

static void mkdir_case(const char *name, const char *path) {
    const int ret = sceIoMkdir(path, 0777);
    PRINTF(ret, "mkdir of %s", name);
    if (ret == 0)
        sceIoRmdir(path);
}

int main(void) {
    clean();
    sceIoMkdir("ux0:data/vita-autotests", 0777);
    PRINT("make the directory", sceIoMkdir(DIR_PATH, 0777));
    SceUID fd = sceIoOpen(FILE_PATH, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    PRINT("make F", test_created(fd));
    PRINT("write to F", sceIoWrite(fd, "abcd", 4));
    PRINT("close F", sceIoClose(fd));

    const SceUID closed = sceIoOpen(FILE_PATH, SCE_O_RDWR, 0);
    PRINT("open F again", test_created(closed));
    PRINT("close it", sceIoClose(closed));

    char buf[4] = { 'x', 'x', 'x', 'x' };
    PRINT("write of 1 byte to the closed descriptor", sceIoWrite(closed, buf, 1));
    PRINT("write of 1 byte to -1", sceIoWrite(-1, buf, 1));

    path_case("F/a:b", FILE_PATH "/a:b");
    path_case("F/a", FILE_PATH "/a");
    path_case("F/a*", FILE_PATH "/a*");
    path_case("F with a second device name", "ux0:ux0:data/vita-autotests/" DIR_NAME "/F");

    mkdir_case("F/a:b", FILE_PATH "/a:b");
    mkdir_case("F/sub", FILE_PATH "/sub");

    PRINT("write of 1 byte from a null buffer to the closed descriptor", sceIoWrite(closed, NULL, 1));
    PRINT("write of 1 byte from a null buffer to -1", sceIoWrite(-1, NULL, 1));
    PRINT("read of 1 byte into a null buffer from the closed descriptor", sceIoRead(closed, NULL, 1));

    SceIoStat stat;
    PRINT("getstat of F at the end", sceIoGetstat(FILE_PATH, &stat));
    PRINT("the size of F at the end", stat.st_size);

    clean();
    test_exit();
    return 0;
}
