// Paths with a second device name after the first one, and a device name in capitals, through
// sceIoGetstat and sceIoOpen to read. Each path names app0:sce_sys/param.sfo or ux0:data, which exist:
// - app0:sce_sys/param.sfo, and the same with the device in capitals
// - app0:APP0:, app0:app0:, app0:APP0:/ and app0:/app0:/ in front of sce_sys/param.sfo
// - ux0:/ux0:/data and ux0:ux0:/data
//
// On a PS Vita TV on firmware 3.65 app0:sce_sys/param.sfo is found. APP0: gives 0x80010013, so a
// device name in capitals is no device. Every path with a second device name gives 0x80010016,
// whatever its case and whether a '/' comes after the first colon, so the second name isn't
// resolved as a device.
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>

#include "test.h"

static void path_case(const char *name, const char *path) {
    SceIoStat stat;
    PRINTF(sceIoGetstat(path, &stat), "getstat of %s", name);
    const SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    PRINTF(test_created(fd), "open of %s", name);
    if (fd >= 0)
        sceIoClose(fd);
}

int main(void) {
    path_case("app0:sce_sys/param.sfo", "app0:sce_sys/param.sfo");
    path_case("APP0:sce_sys/param.sfo", "APP0:sce_sys/param.sfo");
    path_case("app0:APP0:sce_sys/param.sfo", "app0:APP0:sce_sys/param.sfo");
    path_case("app0:app0:sce_sys/param.sfo", "app0:app0:sce_sys/param.sfo");
    path_case("app0:APP0:/sce_sys/param.sfo", "app0:APP0:/sce_sys/param.sfo");
    path_case("app0:/app0:/sce_sys/param.sfo", "app0:/app0:/sce_sys/param.sfo");
    path_case("ux0:/ux0:/data", "ux0:/ux0:/data");
    path_case("ux0:ux0:/data", "ux0:ux0:/data");
    test_exit();
    return 0;
}
