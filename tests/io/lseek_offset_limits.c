// Seek offsets at the edges of 64 bits, on a 16 byte file. A refused seek is followed by a read of
// the position, to see where it is left.
//
// Cases:
// - SET to the maximum
// - SET to the maximum minus one, then CUR by 0
// - SET to 5, then CUR by the maximum, and the position after it
// - END by the minimum and END by the maximum
// - SET to 4 GiB
//
// On a PS Vita TV on firmware 3.65 SET to the maximum gives 0x80010016 (EINVAL). SET to the maximum
// minus one works and returns 0x7FFFFFFFFFFFFFFE, and CUR by 0 returns the same. CUR by the maximum
// from 5 gives EINVAL and leaves the position at 5. END by the minimum and END by the maximum both
// give EINVAL. SET to 4 GiB returns 0x100000000.
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>

#include "test.h"

#define DIR_PATH "ux0:data/vita-autotests/lseek_offset_limits"
#define FILE_PATH DIR_PATH "/f.bin"

// Removes the file and its directory, so a run starts and ends with neither
static void cleanup(void) {
    sceIoRemove(FILE_PATH);
    sceIoRmdir(DIR_PATH);
}

int main(void) {
    SceOff pos;

    cleanup();
    sceIoMkdir(DIR_PATH, 0777);
    const SceUID fd = sceIoOpen(FILE_PATH, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    PRINT("create the file", test_created(fd));
    PRINT("write 16 bytes", sceIoWrite(fd, "0123456789abcdef", 16));
    PRINT("close it", sceIoClose(fd));
    const SceUID rw = sceIoOpen(FILE_PATH, SCE_O_RDWR, 0);
    PRINT("reopen it for reading and writing", test_created(rw));

    // Offsets at the top of the range
    PRINT("seek from the start to the maximum", (int)sceIoLseek(rw, 0x7FFFFFFFFFFFFFFF, SCE_SEEK_SET));
    pos = sceIoLseek(rw, 0x7FFFFFFFFFFFFFFE, SCE_SEEK_SET);
    PRINTF((int)(pos >> 32), "high word of seek from the start to the maximum minus one");
    PRINTF((int)pos, "low word of seek from the start to the maximum minus one");
    pos = sceIoLseek(rw, 0, SCE_SEEK_CUR);
    PRINTF((int)(pos >> 32), "high word of seek by 0 from there");
    PRINTF((int)pos, "low word of seek by 0 from there");

    // A sum that wraps past the maximum is refused, and the position stays where it was
    sceIoLseek(rw, 5, SCE_SEEK_SET);
    PRINT("seek by the maximum from 5", (int)sceIoLseek(rw, 0x7FFFFFFFFFFFFFFF, SCE_SEEK_CUR));
    PRINT("position after the refused seek", (int)sceIoLseek(rw, 0, SCE_SEEK_CUR));

    // Sums from the end of the 16 byte file that wrap past either end of 64 bits
    PRINT("seek from the end by the minimum", (int)sceIoLseek(rw, (SceOff)0x8000000000000000ULL, SCE_SEEK_END));
    PRINT("seek from the end by the maximum", (int)sceIoLseek(rw, 0x7FFFFFFFFFFFFFFF, SCE_SEEK_END));

    // A position above 4 GiB is kept whole
    pos = sceIoLseek(rw, 0x100000000, SCE_SEEK_SET);
    PRINTF((int)(pos >> 32), "high word of seek from the start to 4 GiB");
    PRINTF((int)pos, "low word of seek from the start to 4 GiB");

    PRINT("reset to the start", (int)sceIoLseek(rw, 0, SCE_SEEK_SET));
    PRINT("close it", sceIoClose(rw));
    cleanup();
    test_exit();
    return 0;
}
