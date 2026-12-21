// Which names sceIoOpen maps to the tty device.
//
// Cases:
// - tty0:, tty7: and tty:, each closed again when it opens
// - tty10: and ttyA:
//
// Nothing is written, created or removed, and at most one descriptor is open at a time.
//
// On a PS Vita TV on firmware 3.65 tty0:, tty7: and tty: open and close. tty10: and ttyA: give
// 0x80010013 (ENODEV).
#include "test.h"

int main(void) {
    // A digit gives the unit
    SceUID fd = sceIoOpen("tty0:", SCE_O_RDONLY, 0);
    PRINT("open tty0:", test_created(fd));
    if (fd >= 0)
        PRINT("close tty0:", sceIoClose(fd));

    fd = sceIoOpen("tty7:", SCE_O_RDONLY, 0);
    PRINT("open tty7:", test_created(fd));
    if (fd >= 0)
        PRINT("close tty7:", sceIoClose(fd));

    // A name with no digit is unit 0
    fd = sceIoOpen("tty:", SCE_O_RDONLY, 0);
    PRINT("open tty:", test_created(fd));
    if (fd >= 0)
        PRINT("close tty:", sceIoClose(fd));

    // Two digits, or a letter, is not a unit
    fd = sceIoOpen("tty10:", SCE_O_RDONLY, 0);
    PRINT("open tty10:", fd);

    fd = sceIoOpen("ttyA:", SCE_O_RDONLY, 0);
    PRINT("open ttyA:", fd);

    test_exit();
    return 0;
}
