// sceIoRead and sceIoWrite of 0 bytes with a buffer that is null, in the first page of the address
// space or in the range 0x40000000 to 0x5FFFFFFF that no process maps, and for comparison of 1 byte
// with a null buffer. After each call the file position is printed, to show that nothing moved.
//
// On a PS Vita TV on firmware 3.65 a size of 0 copies nothing and gives 0 with any buffer, and the
// position stays at 0. A size of 1 with a null buffer gives 0x8001000E for the read and for the write,
// and the position stays at 0.
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>

#include "test.h"

#define DIR_PATH "ux0:data/vat_io_user_size_zero"
#define FILE_PATH DIR_PATH "/file.bin"

static void cleanup(void) {
    sceIoRemove(FILE_PATH);
    sceIoRmdir(DIR_PATH);
}

static void try_buffer(SceUID fd, const char *name, void *buffer) {
    PRINTF(sceIoRead(fd, buffer, 0), "read of 0 bytes into %s", name);
    PRINTF(sceIoLseek(fd, 0, SCE_SEEK_CUR), "position after the read into %s", name);
    PRINTF(sceIoWrite(fd, buffer, 0), "write of 0 bytes from %s", name);
    PRINTF(sceIoLseek(fd, 0, SCE_SEEK_CUR), "position after the write from %s", name);
}

int main(void) {
    cleanup();
    sceIoMkdir("ux0:data", 0777);
    PRINT("make the directory", sceIoMkdir(DIR_PATH, 0777));
    const SceUID fd = sceIoOpen(FILE_PATH, SCE_O_RDWR | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    PRINT("open a file", test_created(fd));
    PRINT("write 8 bytes", sceIoWrite(fd, "01234567", 8));
    PRINT("seek to the start", sceIoLseek(fd, 0, SCE_SEEK_SET));

    try_buffer(fd, "a null buffer", NULL);
    try_buffer(fd, "the first page", (void *)0x10);
    try_buffer(fd, "0x40000000", (void *)0x40000000);
    try_buffer(fd, "0x5FFFFFFC", (void *)0x5FFFFFFC);

    PRINT("read of 1 byte into a null buffer", sceIoRead(fd, NULL, 1));
    PRINT("position after it", sceIoLseek(fd, 0, SCE_SEEK_CUR));
    PRINT("write of 1 byte from a null buffer", sceIoWrite(fd, NULL, 1));
    PRINT("position after it", sceIoLseek(fd, 0, SCE_SEEK_CUR));
    PRINT("the size", sceIoLseek(fd, 0, SCE_SEEK_END));

    PRINT("close it", sceIoClose(fd));
    cleanup();
    test_exit();
    return 0;
}
