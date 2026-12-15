// Paths with text in front of their device name, as Lua's require makes from the paths of its
// package.path when the module name is a whole path, like require("app0:/sce_sys/param"), through
// sceIoGetstat and sceIoOpen to read. Each names app0:sce_sys/param.sfo or ux0:data, which exist.
//
// On a PS Vita on firmware 3.65 "./" names in front of a device name are skipped: ./app0:/,
// ././app0:/, .//app0:/ and .\app0:/ find the file, when the device name is followed by a separator
// or ends the path. ./app0:sce_sys, ../app0:, .app0:, x/app0: and x:/app0: give 0x80010013, and
// ./sce_sys/param.sfo with no device gives 0x80010016. A path that starts with '/' or '\' gives
// 0x80010016, the Lua search paths /usr/local/share/lua/5.3/app0:/ among them, and a space in front of
// app0: gives 0x80010013 to these two calls.
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>

#include "test.h"

static void path_case(const char *path) {
    SceIoStat stat;
    PRINTF(sceIoGetstat(path, &stat), "getstat of %s", path);
    const SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    PRINTF(test_created(fd), "open of %s", path);
    if (fd >= 0)
        sceIoClose(fd);
}

int main(void) {
    path_case("app0:/sce_sys/param.sfo");
    path_case("/app0:/sce_sys/param.sfo");
    path_case("//app0:/sce_sys/param.sfo");
    path_case("./app0:/sce_sys/param.sfo");
    path_case("./app0:sce_sys/param.sfo");
    path_case("../app0:/sce_sys/param.sfo");
    path_case("x/app0:/sce_sys/param.sfo");
    path_case("/usr/local/share/lua/5.3/app0:/sce_sys/param.sfo");
    path_case("/usr/local/lib/lua/5.3/app0:/sce_sys/param.sfo");
    path_case("x:/app0:/sce_sys/param.sfo");
    path_case("./ux0:/data");
    path_case("/ux0:data");
    path_case(" app0:/sce_sys/param.sfo");
    path_case("./APP0:/sce_sys/param.sfo");
    path_case("./app0:/sce_sys/missing.sfo");
    path_case("./nodev0:/sce_sys/param.sfo");
    path_case("././app0:/sce_sys/param.sfo");
    path_case(".//app0:/sce_sys/param.sfo");
    path_case("./app0://sce_sys/param.sfo");
    path_case("./app0:/./sce_sys/param.sfo");
    path_case("./ux0:");
    path_case("./ux0:/");
    path_case("./ux0:/data/");
    path_case(".app0:/sce_sys/param.sfo");
    path_case("./ ./app0:/sce_sys/param.sfo");
    path_case("x:y/app0:/sce_sys/param.sfo");
    path_case("/");
    path_case("/sce_sys/param.sfo");
    path_case("sce_sys/param.sfo");
    path_case("./sce_sys/param.sfo");
    path_case("\\app0:/sce_sys/param.sfo");
    path_case(".\\app0:/sce_sys/param.sfo");
    test_exit();
    return 0;
}
