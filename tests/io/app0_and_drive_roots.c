// What the app's own app0: allows and reports, and the root of each drive. The cases:
// - the calls that change app0: with names that are missing or that must stay as they are: remove,
//   rename and chstat of a missing name, mkdir of a new directory, open of the eboot.bin to read with
//   the create flag, open of a directory as a file
// - the listing of app0: with the mode and attributes of each entry, and the size of a directory
// - names in another case on app0: for stat and open
// - the mode of the root of ur0:, vs0:, os0:, sa0:, pd0: and ux0:, which every device has
// - the mode of the roots of photo0:, music0: and video0: after sceAppMgrAppDataMount
// Nothing is written outside ux0:data/vat_app0_and_drive_roots, and the mkdir of a new directory on
// app0: is undone if it works.
//
// On a PS Vita TV on firmware 3.65 app0: refuses remove, rename and mkdir with 0x8001000D, and chstat
// of a missing name gives 0x80010002. Opening the eboot.bin to read with the create flag works. Opening
// sce_sys as a file gives 0x80010015. Every file of the listing has mode 0x2104 and every directory
// 0x1104, with attributes 0 and a directory size of 0x8000. The names in another case are found with
// the same modes. The roots of ur0:, vs0:, os0:, sa0:, pd0: and ux0: give 0 with mode 0x1106. The roots of
// photo0:, music0: and video0: give 0 with mode 0x1106.
#include <psp2/appmgr.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>

#include "test.h"

#define DIR_PATH "ux0:data/vat_app0_and_drive_roots"

static void stat_root(const char *path) {
    SceIoStat stat;
    sceClibMemset(&stat, 0xCC, sizeof(stat));
    const int ret = sceIoGetstat(path, &stat);
    PRINTF(ret, "stat %s", path);
    if (ret >= 0) {
        PRINTF(stat.st_mode, "%s mode", path);
        PRINTF(stat.st_attr, "%s attributes", path);
    }
}

static void stat_mode(const char *label, const char *path) {
    SceIoStat stat;
    sceClibMemset(&stat, 0xCC, sizeof(stat));
    const int ret = sceIoGetstat(path, &stat);
    PRINTF(ret, "stat %s", label);
    if (ret >= 0)
        PRINTF(stat.st_mode, "%s mode", label);
}

// Mounts an app data id, prints the stat of its root and unmounts it
static void data_root(int id) {
    char name[16];
    sceClibMemset(name, 0, sizeof(name));
    PRINTF(sceAppMgrAppDataMount(id, name), "mount id %d", id);
    stat_root(name);
    PRINTF(sceAppMgrUmount(name), "unmount id %d", id);
}

static void listing(void) {
    int files = 0, dirs = 0, bad = 0, big_dirs = 0;
    const SceUID dir = sceIoDopen("app0:");
    PRINT("open app0:", test_created(dir));
    SceIoDirent entry;
    while (dir >= 0 && sceIoDread(dir, &entry) > 0) {
        const int is_dir = SCE_S_ISDIR(entry.d_stat.st_mode);
        if (is_dir && entry.d_stat.st_mode == 0x1104 && entry.d_stat.st_attr == 0) {
            dirs++;
            if (entry.d_stat.st_size == 0x8000)
                big_dirs++;
        } else if (!is_dir && entry.d_stat.st_mode == 0x2104 && entry.d_stat.st_attr == 0) {
            files++;
        } else {
            bad++;
        }
    }
    sceIoDclose(dir);
    PRINT("the listing has files", files > 0);
    PRINT("the listing has directories", dirs > 0);
    PRINT("entries that are not mode 0x2104 or 0x1104 with attributes 0", bad);
    PRINT("directories of size 0x8000 are all of them", big_dirs == dirs);
}

int main(void) {
    sceIoRemove(DIR_PATH "/probe");
    sceIoRmdir(DIR_PATH);
    sceIoMkdir(DIR_PATH, 0777);

    PRINT("remove a missing name", sceIoRemove("app0:vat_missing"));
    PRINT("rename a missing name", sceIoRename("app0:vat_missing", "app0:vat_moved"));
    SceIoStat stat;
    sceClibMemset(&stat, 0, sizeof(stat));
    stat.st_mode = 0x180;
    PRINT("chstat of a missing name", sceIoChstat("app0:vat_missing", &stat, SCE_CST_MODE));
    const int mkdir = sceIoMkdir("app0:vat_newdir", 0777);
    PRINT("mkdir of a new directory", mkdir);
    if (mkdir >= 0)
        sceIoRmdir("app0:vat_newdir");
    SceUID fd = sceIoOpen("app0:eboot.bin", SCE_O_RDONLY | SCE_O_CREAT, 0666);
    PRINT("open the eboot.bin to read with the create flag", test_created(fd));
    if (fd >= 0)
        sceIoClose(fd);
    fd = sceIoOpen("app0:sce_sys", SCE_O_RDONLY, 0);
    PRINT("open sce_sys as a file", test_created(fd));
    if (fd >= 0)
        sceIoClose(fd);

    listing();

    stat_mode("EBOOT.BIN", "app0:EBOOT.BIN");
    stat_mode("SCE_SYS", "app0:SCE_SYS");
    fd = sceIoOpen("app0:Eboot.bin", SCE_O_RDONLY, 0);
    PRINT("open Eboot.bin to read", test_created(fd));
    if (fd >= 0)
        sceIoClose(fd);

    stat_root("ur0:");
    stat_root("vs0:");
    stat_root("os0:");
    stat_root("sa0:");
    stat_root("pd0:");
    stat_root("ux0:");

    data_root(100);
    data_root(105);
    data_root(109);

    sceIoRmdir(DIR_PATH);
    test_exit();
    return 0;
}
