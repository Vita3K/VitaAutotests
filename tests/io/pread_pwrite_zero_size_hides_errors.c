// sceIoPread and sceIoPwrite of 0 bytes on a bad target, next to the same call with 4 or 2 bytes.
// The bad targets are a negative offset, a write only descriptor, a read only descriptor, a
// directory and a closed descriptor. The file size is printed after the writes.
//
// Cases:
// - sceIoPread of 0 and 4 bytes at a negative offset on a read write descriptor
// - sceIoPwrite of 0 and 2 bytes at a negative offset on a read write descriptor, and the file size
// - sceIoPread of 0 and 4 bytes on a write only descriptor
// - sceIoPwrite of 0 and 2 bytes on a read only descriptor
// - sceIoPread of 0 and 4 bytes on a directory
// - sceIoPread of 0 bytes from a null buffer on a closed descriptor
//
// On a PS Vita TV on firmware 3.65 every call of 0 bytes on an open descriptor returns 0, while the
// same call with bytes gives the error: 0x80010016 (EINVAL) at a negative offset, 0x8001000D
// (EACCES) on a descriptor without the access, and 0x80010015 (EISDIR) on the directory. The file
// stays 8 bytes. On a closed descriptor the call of 0 bytes gives 0x80010009 (EBADF).
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>

#include "test.h"

#define BASE_DIR "ux0:data/vita-autotests"
#define DIR_PATH BASE_DIR "/pread_pwrite_zero_size_hides_errors"
#define FILE_PATH DIR_PATH "/file"

static void clean(void) {
    sceIoRemove(FILE_PATH);
    sceIoRmdir(DIR_PATH);
}

int main(void) {
    char buf[8] = { 0 };
    clean();
    sceIoMkdir(BASE_DIR, 0777);
    PRINT("make the directory", sceIoMkdir(DIR_PATH, 0777));

    // The file has 8 bytes
    SceUID fd = sceIoOpen(FILE_PATH, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    PRINT("create the file", test_created(fd));
    PRINT("write 8 bytes", sceIoWrite(fd, "01234567", 8));
    PRINT("close the file", sceIoClose(fd));

    fd = sceIoOpen(FILE_PATH, SCE_O_RDWR, 0);
    PRINT("open the file read write", test_created(fd));
    PRINT("pread of 0 bytes at a negative offset", sceIoPread(fd, buf, 0, -1));
    PRINT("pread of 4 bytes at a negative offset", sceIoPread(fd, buf, 4, -1));
    PRINT("pwrite of 0 bytes at a negative offset", sceIoPwrite(fd, "ab", 0, -1));
    PRINT("pwrite of 2 bytes at a negative offset", sceIoPwrite(fd, "ab", 2, -1));
    PRINT("the size after the writes", sceIoLseek(fd, 0, SCE_SEEK_END));
    PRINT("close the read write descriptor", sceIoClose(fd));

    fd = sceIoOpen(FILE_PATH, SCE_O_WRONLY, 0);
    PRINT("open the file write only", test_created(fd));
    PRINT("pread of 0 bytes on a write only descriptor", sceIoPread(fd, buf, 0, 0));
    PRINT("pread of 4 bytes on a write only descriptor", sceIoPread(fd, buf, 4, 0));
    PRINT("close the write only descriptor", sceIoClose(fd));

    fd = sceIoOpen(FILE_PATH, SCE_O_RDONLY, 0);
    PRINT("open the file read only", test_created(fd));
    PRINT("pwrite of 0 bytes on a read only descriptor", sceIoPwrite(fd, "ab", 0, 0));
    PRINT("pwrite of 2 bytes on a read only descriptor", sceIoPwrite(fd, "ab", 2, 0));
    PRINT("close the read only descriptor", sceIoClose(fd));

    const SceUID dir = sceIoDopen(DIR_PATH);
    PRINT("open the directory", test_created(dir));
    PRINT("pread of 0 bytes from a directory", sceIoPread(dir, buf, 0, 0));
    PRINT("pread of 4 bytes from a directory", sceIoPread(dir, buf, 4, 0));
    PRINT("close the directory", sceIoDclose(dir));

    // The null buffer case goes last, so a wrong implementation that crashes on it loses nothing
    fd = sceIoOpen(FILE_PATH, SCE_O_RDONLY, 0);
    PRINT("open the file for the closed case", test_created(fd));
    PRINT("close it", sceIoClose(fd));
    PRINT("pread of 0 bytes from a null buffer on a closed descriptor", sceIoPread(fd, NULL, 0, 0));

    clean();
    test_exit();
    return 0;
}
