// The roots of devices with and without "./" in front, through sceIoGetstat, sceIoOpen to read and
// sceIoDopen, and "./" in front of a device name in the other path calls: sceIoDopen, sceIoMkdir,
// sceIoRmdir, sceIoRename, sceIoRemove, sceIoChstat. path_device_prefix shows "./" skipped by
// sceIoGetstat and sceIoOpen.
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>

#include "test.h"

// The base directory after its device name
#define REL "data/vita-autotests/io_prefix_calls"
#define BASE "ux0:" REL

static void root_case(const char *path) {
    SceIoStat stat;
    PRINTF(sceIoGetstat(path, &stat), "getstat of %s", path);
    const SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    PRINTF(test_created(fd), "open of %s", path);
    if (fd >= 0)
        sceIoClose(fd);
    const SceUID dir = sceIoDopen(path);
    PRINTF(test_created(dir), "dopen of %s", path);
    if (dir >= 0)
        sceIoDclose(dir);
}

static void make_file(const char *path) {
    const SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd >= 0) {
        sceIoWrite(fd, "data", 4);
        sceIoClose(fd);
    }
}

static int exists(const char *path) {
    SceIoStat stat;
    return sceIoGetstat(path, &stat) >= 0;
}

static void clean(void) {
    sceIoRemove(BASE "/f");
    sceIoRemove(BASE "/g");
    sceIoRemove(BASE "/h");
    sceIoRmdir(BASE "/d");
    sceIoRmdir(BASE "/e");
    sceIoRmdir(BASE);
}

int main(void) {
    // Device roots, without and with "./"
    root_case("ux0:");
    root_case("ux0:/");
    root_case("./ux0:");
    root_case("./ux0:/");
    root_case("app0:");
    root_case("app0:/");
    root_case("./app0:");
    root_case("./app0:/");
    root_case("ux0:data");
    root_case("./ux0:/data");
    // No separator after the device name
    root_case("./ux0:data");
    root_case("./app0:sce_sys");
    root_case("./app0:/sce_sys");

    clean();
    sceIoMkdir("ux0:data/vita-autotests", 0777);
    PRINT("make the base directory", sceIoMkdir(BASE, 0777));

    // "./" in front of the device name in each path call
    PRINT("mkdir ./ux0:/.../d", sceIoMkdir("./ux0:/" REL "/d", 0777));
    PRINT("d exists", exists(BASE "/d"));
    PRINT("mkdir ./ux0:... with no separator after the device", sceIoMkdir("./ux0:" REL "/e", 0777));
    PRINT("e exists", exists(BASE "/e"));

    const SceUID dir = sceIoDopen("./ux0:/" REL);
    PRINT("dopen ./ux0:/...", test_created(dir));
    if (dir >= 0)
        sceIoDclose(dir);

    PRINT("rmdir ./ux0:/.../d", sceIoRmdir("./ux0:/" REL "/d"));
    PRINT("d is gone", !exists(BASE "/d"));

    make_file(BASE "/f");
    SceIoStat stat = { 0 };
    stat.st_mode = SCE_S_IFREG | SCE_S_IRUSR;
    PRINT("chstat ./ux0:/.../f", sceIoChstat("./ux0:/" REL "/f", &stat, SCE_CST_MODE));
    stat.st_mode = SCE_S_IFREG | SCE_S_IRUSR | SCE_S_IWUSR;
    sceIoChstat(BASE "/f", &stat, SCE_CST_MODE);

    PRINT("rename from ./ux0:/.../f", sceIoRename("./ux0:/" REL "/f", BASE "/g"));
    PRINT("g exists", exists(BASE "/g"));
    PRINT("rename to ./ux0:/.../h", sceIoRename(BASE "/g", "./ux0:/" REL "/h"));
    PRINT("h exists", exists(BASE "/h"));
    PRINT("remove ./ux0:/.../h", sceIoRemove("./ux0:/" REL "/h"));
    PRINT("h is gone", !exists(BASE "/h"));

    clean();
    test_exit();
    return 0;
}
