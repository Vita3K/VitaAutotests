// sceClibDprintf: the number it returns, and the size of the file it writes.
//
// Cases:
// - a negative descriptor with a short text
// - a file opened read only with create and truncate, with the size of the file after the call
// - files of 1023, 1024, 1025 and 1100 bytes, with the return and the size of each
//
// On a PS Vita TV on firmware 3.65 the call to descriptor -1 returns 3, the length of its text. The
// read only open with create and truncate gives 0x80010016 (EINVAL), the call to that descriptor
// still returns 5, and the file isn't there after it, 0x80010002 (ENOENT). For 1023, 1024, 1025 and
// 1100 bytes the call returns the number of bytes and the file has that size.
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>

#include "test.h"

#define DIR "ux0:data/vita-autotests/clib_dprintf_counts"
#define FILE_RO DIR "/ro.bin"

// The longest text of the last case, with room for its NUL
static char text[1101];

// Returns the size of path, or the error
static int file_size(const char *path) {
    SceIoStat stat;
    const int ret = sceIoGetstat(path, &stat);
    return ret < 0 ? ret : (int)stat.st_size;
}

int main(void) {
    static const int sizes[] = { 1023, 1024, 1025, 1100 };
    sceIoMkdir(DIR, 0777);

    // A negative descriptor still counts the characters
    PRINT("dprintf to descriptor -1", sceClibDprintf(-1, "abc"));

    // A read only descriptor refuses the write, and the count is still the length
    sceIoRemove(FILE_RO);
    SceUID fd = sceIoOpen(FILE_RO, SCE_O_RDONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    PRINT("open a read only descriptor", test_created(fd));
    PRINT("dprintf to read only descriptor", sceClibDprintf(fd, "%s", "hello"));
    sceIoClose(fd);
    PRINT("size after read only dprintf", file_size(FILE_RO));
    sceIoRemove(FILE_RO);

    // Each file gets the text of its size, so the size on disk is the count
    for (int i = 0; i < 4; i++) {
        char path[64];
        sceClibSnprintf(path, sizeof(path), DIR "/n_%d.bin", sizes[i]);
        sceIoRemove(path);
        sceClibMemset(text, 'x', sizes[i]);
        text[sizes[i]] = 0;
        fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
        const int ret = sceClibDprintf(fd, "%s", text);
        sceIoClose(fd);
        PRINTF(ret, "dprintf return for %d", sizes[i]);
        PRINTF(file_size(path), "size for %d", sizes[i]);
        sceIoRemove(path);
    }

    sceIoRmdir(DIR);
    test_exit();
    return 0;
}
