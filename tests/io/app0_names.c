// Names on app0: with other letter case, with a dot or a space at the end, and the spelling Dread
// returns. The same dot and space names are tried on a ux0: file for comparison.
//
// On a PS Vita TV on firmware 3.65 app0: finds names whatever their case, so eboot.bin, EBOOT.BIN
// and Eboot.Bin give 0 with the same size and mode, SCE_SYS and sce_sys are the same directory
// and sceIoDopen takes either, and a name that differs in more than the case gives 0x80010002.
// Dread lists the lower case param.sfo of the package and not an upper case one. A dot at the end of
// a path is stripped, so "app0:eboot.bin." and "app0:sce_sys." give 0, and the first is the same as
// the plain name. A space at the end gives 0x80010002 for the file and 0x80010016 for the directory.
// On the ux0: file a dot at the end gives 0 and a space at the end gives 0x80010002.
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>

#include "test.h"

#define DIR_PATH "ux0:data/vat_app0_names"
#define FILE_PATH DIR_PATH "/file.bin"

static int stat_result(const char *label, const char *path, SceIoStat *stat) {
    const int ret = sceIoGetstat(path, stat);
    PRINTF(ret, "getstat of %s", label);
    return ret;
}

static int same_stat(const SceIoStat *a, const SceIoStat *b) {
    return a->st_size == b->st_size && a->st_mode == b->st_mode && a->st_attr == b->st_attr;
}

static void clean(void) {
    sceIoRemove(FILE_PATH);
    sceIoRmdir(DIR_PATH);
}

int main(void) {
    clean();
    sceIoMkdir(DIR_PATH, 0777);
    const SceUID wfd = sceIoOpen(FILE_PATH, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    sceIoWrite(wfd, "abcd", 4);
    sceIoClose(wfd);

    SceIoStat lower, other;
    stat_result("app0:eboot.bin", "app0:eboot.bin", &lower);
    PRINT("the file is not empty", lower.st_size > 0);
    PRINT("the mode of app0:eboot.bin", lower.st_mode);
    PRINT("getstat of app0:EBOOT.BIN", sceIoGetstat("app0:EBOOT.BIN", &other));
    PRINT("it is the same as the lower case one", same_stat(&lower, &other));
    PRINT("getstat of app0:Eboot.Bin", sceIoGetstat("app0:Eboot.Bin", &other));
    PRINT("it is the same as the lower case one", same_stat(&lower, &other));
    PRINT("getstat of app0:ebootx.bin", sceIoGetstat("app0:ebootx.bin", &other));

    SceIoStat dir_lower;
    stat_result("app0:sce_sys", "app0:sce_sys", &dir_lower);
    PRINT("the mode of app0:sce_sys is a directory", SCE_S_ISDIR(dir_lower.st_mode));
    PRINT("getstat of app0:SCE_SYS", sceIoGetstat("app0:SCE_SYS", &other));
    PRINT("it is the same as the lower case one", same_stat(&dir_lower, &other));
    SceUID dir = sceIoDopen("app0:SCE_SYS");
    PRINT("dopen of app0:SCE_SYS", test_created(dir));
    if (dir >= 0)
        sceIoDclose(dir);

    dir = sceIoDopen("app0:sce_sys");
    PRINT("dopen of app0:sce_sys", test_created(dir));
    int lower_entry = 0, upper_entry = 0, entries = 0;
    SceIoDirent entry;
    while (dir >= 0 && sceIoDread(dir, &entry) > 0) {
        entries++;
        lower_entry += sceClibStrcmp(entry.d_name, "param.sfo") == 0;
        upper_entry += sceClibStrcmp(entry.d_name, "PARAM.SFO") == 0;
    }
    if (dir >= 0)
        sceIoDclose(dir);
    PRINT("the directory has entries", entries > 0);
    PRINT("an entry is named param.sfo", lower_entry);
    PRINT("an entry is named PARAM.SFO", upper_entry);

    PRINT("getstat of app0:eboot.bin. with a dot at the end", sceIoGetstat("app0:eboot.bin.", &other));
    PRINT("it is the same as the plain one", same_stat(&lower, &other));
    PRINT("getstat of app0:eboot.bin with a space at the end", sceIoGetstat("app0:eboot.bin ", &other));
    PRINT("getstat of app0:sce_sys. with a dot at the end", sceIoGetstat("app0:sce_sys.", &other));
    PRINT("getstat of app0:sce_sys with a space at the end", sceIoGetstat("app0:sce_sys ", &other));

    PRINT("getstat of the ux0: file with a dot at the end", sceIoGetstat(FILE_PATH ".", &other));
    PRINT("getstat of the ux0: file with a space at the end", sceIoGetstat(FILE_PATH " ", &other));

    clean();
    test_exit();
    return 0;
}
