// Which error sceIoOpen returns for a tty device name when the flags have O_CREAT and O_EXCL, and
// whether O_EXCL alone opens the device. No file or directory is changed, and each descriptor that
// opens is closed at once. Cases:
// - tty0: with CREAT and EXCL
// - tty10: with CREAT and EXCL
// - tty0: with EXCL alone
//
// On a PS Vita TV on firmware 3.65 tty0: with CREAT and EXCL gives 0x80010016 (EINVAL). The unknown
// tty10: with the same flags gives 0x80010013 (ENODEV), so the device name is checked first. tty0:
// with EXCL alone opens.
#include <psp2/io/fcntl.h>

#include "test.h"

#define TTY_NAME "tty0:"
#define TTY_UNKNOWN "tty10:"

int main(void) {
    // A known tty name with both flags
    SceUID fd = sceIoOpen(TTY_NAME, SCE_O_RDONLY | SCE_O_CREAT | SCE_O_EXCL, 0666);
    PRINT("open tty0: with create and exclusive", test_created(fd));
    if (fd >= 0)
        sceIoClose(fd);

    // An unknown tty name with both flags
    fd = sceIoOpen(TTY_UNKNOWN, SCE_O_RDONLY | SCE_O_CREAT | SCE_O_EXCL, 0666);
    PRINT("open unknown tty10: with create and exclusive", test_created(fd));
    if (fd >= 0)
        sceIoClose(fd);

    // Exclusive alone, without the create flag
    fd = sceIoOpen(TTY_NAME, SCE_O_RDONLY | SCE_O_EXCL, 0);
    PRINT("open tty0: with exclusive only", test_created(fd));
    if (fd >= 0)
        sceIoClose(fd);

    test_exit();
    return 0;
}
