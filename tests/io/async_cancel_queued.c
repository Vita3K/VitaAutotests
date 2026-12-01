// Cancelling an async read that is queued behind a long one, and what the event of the cancelled
// request does after. The long read is 8 MiB of a file the test makes under its own directory. The
// cases:
// - an 8 MiB read and then a 16 byte read on another descriptor, both at the same priority, and a
//   cancel of the short read right after the submit
// - the poll and a wait with a timeout of 100 ms on the cancelled request's UID, and sceIoComplete of it
// - the long read, which still ends with its whole size, and the buffer of the short read
//
// On a PS Vita TV on firmware 3.65 the cancel of the queued short read gives 0. The UID of the
// cancelled request is gone, so a poll gives 0x80028201, the wait gives the same error and not a
// timeout, and sceIoComplete gives 0x80028201. The long read ends with pattern 1 and result
// 0x800000 and the buffer of the short read is still the bytes it had before.
#include "async_io.h"

#include <psp2/kernel/sysmem.h>

#define DIR_PATH "ux0:data/vita-autotests/io_async_cancel_queued"
#define BIG_PATH DIR_PATH "/big"
#define OTHER_PATH DIR_PATH "/other"
#define BIG_SIZE 0x800000

static void clean(void) {
    sceIoRemove(BIG_PATH);
    sceIoRemove(OTHER_PATH);
    sceIoRmdir(DIR_PATH);
}

int main(void) {
    clean();
    sceIoMkdir(DIR_PATH, 0777);

    const SceUID block = sceKernelAllocMemBlock("big", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 2 * BIG_SIZE, NULL);
    char *big = NULL;
    const int based = sceKernelGetMemBlockBase(block, (void **)&big);
    PRINT("the block has a base", based == 0 && big != NULL);
    if (based != 0 || !big) {
        clean();
        test_exit();
        return 0;
    }
    sceClibMemset(big, 0x41, BIG_SIZE);
    char *other = big + BIG_SIZE;

    SceUID fd = sceIoOpen(BIG_PATH, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    PRINT("write the 8 MiB file", sceIoWrite(fd, big, BIG_SIZE));
    sceIoClose(fd);
    async_make_file(OTHER_PATH, "0123456789abcdef", 16);

    const SceUID long_fd = sceIoOpen(BIG_PATH, SCE_O_RDONLY, 0);
    const SceUID short_fd = sceIoOpen(OTHER_PATH, SCE_O_RDONLY, 0);
    PRINT("open the long file", test_created(long_fd));
    PRINT("open the short file", test_created(short_fd));
    char small[16];
    sceClibMemset(small, 0x5A, sizeof(small));

    const SceUID long_uid = sceIoReadAsync(long_fd, other, BIG_SIZE, NULL);
    const SceUID short_uid = sceIoReadAsync(short_fd, small, 16, NULL);
    const int cancel = sceIoCancel(short_uid);
    // Everything that follows is read before it is printed, so the printing can't change it
    SceUInt32 got = 0;
    SceUInt64 user_data = 0;
    const int poll = sceKernelPollEvent(short_uid, 1, &got, &user_data);
    SceUInt32 timeout = 100000;
    const int wait = sceKernelWaitEvent(short_uid, 1, &got, &user_data, &timeout);
    const int complete = sceIoComplete(short_uid);
    const AsyncResult long_result = async_wait(long_uid);
    const int long_complete = sceIoComplete(long_uid);
    const int untouched = sceClibMemcmp(small, "\x5A\x5A\x5A\x5A\x5A\x5A\x5A\x5A\x5A\x5A\x5A\x5A\x5A\x5A\x5A\x5A", 16) == 0;

    PRINT("cancel the queued short read", cancel);
    PRINT("poll the cancelled request", poll);
    PRINT("wait for the cancelled request", wait);
    PRINT("complete the cancelled request", complete);
    async_print("the long read", long_result);
    PRINT("complete the long read", long_complete);
    PRINT("the buffer of the short read is untouched", untouched);
    PRINT("the long read got the file", other[0] == 0x41 && other[BIG_SIZE - 1] == 0x41);

    sceIoClose(long_fd);
    sceIoClose(short_fd);
    sceKernelFreeMemBlock(block);
    clean();
    test_exit();
    return 0;
}
