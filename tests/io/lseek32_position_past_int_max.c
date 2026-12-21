// sceIoLseek32 with positions past 0x7FFFFFFF on a 4 byte file. The cases: seek to 0x7FFFFFFF from
// the start, step 1 more from there, read the full position with the 64 bit call, and seek
// 0x7FFFFFFF from the end.
//
// On a PS Vita TV on firmware 3.65 the seek to 0x7FFFFFFF returns 0x7FFFFFFF, and the step of 1
// more returns 0x80000000. The 64 bit call then reads the position as 0x80000000 with a high word
// of 0, so the position is kept past 0x7FFFFFFF. The seek of 0x7FFFFFFF from the end returns
// 0x80000003.
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>

#include "test.h"

#define DIR_PATH "ux0:data/vita-autotests/lseek32_position_past_int_max"
#define FILE_PATH DIR_PATH "/file.bin"

static void cleanup(void) {
    sceIoRemove(FILE_PATH);
    sceIoRmdir(DIR_PATH);
}

int main(void) {
    cleanup();
    sceIoMkdir("ux0:data/vita-autotests", 0777);
    PRINT("make the directory", sceIoMkdir(DIR_PATH, 0777));
    const SceUID fd = sceIoOpen(FILE_PATH, SCE_O_RDWR | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    PRINT("open a file", test_created(fd));
    PRINT("write 4 bytes", sceIoWrite(fd, "0123", 4));

    PRINT("seek to 0x7FFFFFFF from the start", sceIoLseek32(fd, 0x7FFFFFFF, SCE_SEEK_SET));
    PRINT("seek 1 more from there", sceIoLseek32(fd, 1, SCE_SEEK_CUR));

    // The full position, read with the 64 bit call
    const SceOff pos = sceIoLseek(fd, 0, SCE_SEEK_CUR);
    PRINT("the position in the high word", (int)(pos >> 32));
    PRINT("the position in the low word", (int)pos);

    PRINT("seek 0x7FFFFFFF from the end", sceIoLseek32(fd, 0x7FFFFFFF, SCE_SEEK_END));

    sceIoClose(fd);
    PRINT("remove the file", sceIoRemove(FILE_PATH));
    PRINT("remove the directory", sceIoRmdir(DIR_PATH));
    test_exit();
    return 0;
}
