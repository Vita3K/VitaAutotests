// sceIoIoctlAsync and sceIoDevctlAsync with good arguments, on a closed descriptor and with a name
// that isn't mapped. sceIoDevctlAsync is declared here, the header lacks it.
//
// On a PS Vita TV on firmware 3.65 the two calls never start a request. With good arguments both
// give 0x80020004, and no event is made. The descriptor is checked first for sceIoIoctlAsync, so a
// closed descriptor gives 0x80010009 for any command. A name pointer of 1 for sceIoDevctlAsync gives
// 0x80022005.
#include <psp2/io/devctl.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>

#include "test.h"

int sceIoDevctlAsync(const char *dev, unsigned int cmd, void *indata, int inlen, void *outdata, int outlen);

#define DIR_PATH "ux0:data/vat_async_ioctl_devctl"
#define FILE_PATH DIR_PATH "/file"

static void clean(void) {
    sceIoRemove(FILE_PATH);
    sceIoRmdir(DIR_PATH);
}

int main(void) {
    clean();
    sceIoMkdir(DIR_PATH, 0777);
    SceUID fd = sceIoOpen(FILE_PATH, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    sceIoWrite(fd, "abcd", 4);
    sceIoClose(fd);

    fd = sceIoOpen(FILE_PATH, SCE_O_RDONLY, 0);
    unsigned char out[0x40];
    sceClibMemset(out, 0xAB, sizeof(out));
    PRINT("ioctl async 0x1001 with no buffers", sceIoIoctlAsync(fd, 0x1001, NULL, 0, NULL, 0));
    PRINT("ioctl async 0x1002 with an output", sceIoIoctlAsync(fd, 0x1002, NULL, 0, out, 0x20));
    PRINT("ioctl async with a command that is unknown", sceIoIoctlAsync(fd, 0x8000, NULL, 0, NULL, 0));
    PRINT("devctl async 0x3001 on ux0:", sceIoDevctlAsync("ux0:", 0x3001, NULL, 0, out, 0x18));
    PRINT("devctl async 0x3001 with no output", sceIoDevctlAsync("ux0:", 0x3001, NULL, 0, NULL, 0));
    PRINT("devctl async with a command that is unknown", sceIoDevctlAsync("ux0:", 0x80000001, NULL, 0, out, 8));
    PRINT("devctl async on a missing device", sceIoDevctlAsync("zzz9:", 0x3001, NULL, 0, out, 0x18));
    PRINT("the output is untouched", out[0] == 0xAB && out[0x17] == 0xAB);

    PRINT("ioctl async on a bad descriptor", sceIoIoctlAsync(-1, 0x1001, NULL, 0, NULL, 0));
    PRINT("devctl async with a name of 1", sceIoDevctlAsync((const char *)1, 0x3001, NULL, 0, out, 0x18));

    sceIoClose(fd);
    PRINT("ioctl async on a closed descriptor", sceIoIoctlAsync(fd, 0x1001, NULL, 0, NULL, 0));
    PRINT("ioctl async 0x8000 on a closed descriptor", sceIoIoctlAsync(fd, 0x8000, NULL, 0, NULL, 0));

    clean();
    test_exit();
    return 0;
}
