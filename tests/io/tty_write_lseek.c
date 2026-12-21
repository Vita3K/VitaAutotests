// What writes and seeks on a tty descriptor report. The descriptor is opened on tty0:, and the test
// prints the return value of each call. It doesn't read, since a read may wait for input.
//
// Cases:
// - open tty0: read and write
// - write of zero bytes
// - write of 16 bytes of newline
// - lseek to 0x100 from SET
// - lseek by 0 from END
// - close the descriptor
//
// On a PS Vita TV on firmware 3.65 the open works, the write of zero bytes returns 0, the write of
// 16 bytes returns 16, both seeks return 0, and the close works.
#include <psp2/io/fcntl.h>

#include "test.h"

int main(void) {
    char wbuf[16];

    for (int i = 0; i < 16; i++) {
        wbuf[i] = '\n';
    }

    const SceUID fd = sceIoOpen("tty0:", SCE_O_RDWR, 0);
    PRINT("open tty0", test_created(fd));

    PRINT("write of zero bytes", sceIoWrite(fd, wbuf, 0));
    PRINT("write of 16 bytes", sceIoWrite(fd, wbuf, 16));

    PRINT("lseek to 0x100 from SET", (int)sceIoLseek(fd, 0x100, SCE_SEEK_SET));
    PRINT("lseek by 0 from END", (int)sceIoLseek(fd, 0, SCE_SEEK_END));

    PRINT("close the tty", sceIoClose(fd));

    test_exit();
    return 0;
}
