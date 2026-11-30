// sceIoChstat of a file with the bit for the attribute (0x2), the unnamed bits 0x40 and 0x10000,
// and the size on a directory. The mode, attribute and size are printed after each call to show
// what changed.
//
// On a PS Vita TV on firmware 3.65 the bits 0x2 and 0x40 are accepted and change nothing, a
// call with only 0x10000 gives 0 and changes nothing, since the bit is cleared before the change
// is looked at. Combined with SCE_CST_MODE the mode still changes. Setting the size of a directory
// gives 0x80010015.
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>

#include "test.h"

#define DIR_PATH "ux0:data/vat_chstat_bits"
#define FILE_PATH DIR_PATH "/file"
#define SUB_PATH DIR_PATH "/sub"

static void clean(void) {
    sceIoChstat(FILE_PATH, &(SceIoStat){ .st_mode = 0666 }, SCE_CST_MODE);
    sceIoRemove(FILE_PATH);
    sceIoRmdir(SUB_PATH);
    sceIoRmdir(DIR_PATH);
}

static void show(const char *label) {
    SceIoStat stat;
    const int ret = sceIoGetstat(FILE_PATH, &stat);
    PRINTF(ret, "%s: stat", label);
    PRINTF(ret < 0 ? ret : (int)stat.st_mode, "%s: mode", label);
    PRINTF(ret < 0 ? ret : (int)stat.st_attr, "%s: attributes", label);
    PRINTF(ret < 0 ? ret : (int)stat.st_size, "%s: size", label);
}

int main(void) {
    clean();
    sceIoMkdir(DIR_PATH, 0777);
    sceIoMkdir(SUB_PATH, 0777);
    const SceUID fd = sceIoOpen(FILE_PATH, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    sceIoWrite(fd, "abcd", 4);
    sceIoClose(fd);
    show("the new file");

    SceIoStat stat;
    sceClibMemset(&stat, 0, sizeof(stat));
    stat.st_mode = 0444;
    stat.st_attr = 0x2A;
    stat.st_size = 100;
    PRINT("chstat with the attribute bit", sceIoChstat(FILE_PATH, &stat, 0x2));
    show("after the attribute bit");
    PRINT("chstat with bit 0x40", sceIoChstat(FILE_PATH, &stat, 0x40));
    show("after bit 0x40");
    PRINT("chstat with bit 0x10000", sceIoChstat(FILE_PATH, &stat, 0x10000));
    show("after bit 0x10000");
    PRINT("chstat with no bits", sceIoChstat(FILE_PATH, &stat, 0));
    show("after no bits");
    PRINT("chstat with the mode and bit 0x10000", sceIoChstat(FILE_PATH, &stat, SCE_CST_MODE | 0x10000));
    show("after the mode and bit 0x10000");
    stat.st_mode = 0666;
    PRINT("chstat with the mode and the attribute bit", sceIoChstat(FILE_PATH, &stat, SCE_CST_MODE | 0x2));
    show("after the mode and the attribute bit");

    PRINT("chstat of the size of a directory", sceIoChstat(SUB_PATH, &stat, SCE_CST_SIZE));
    PRINT("chstat of the attribute of a directory", sceIoChstat(SUB_PATH, &stat, 0x2));
    PRINT("chstat of the attribute of a missing file", sceIoChstat(DIR_PATH "/missing", &stat, 0x2));

    clean();
    test_exit();
    return 0;
}
