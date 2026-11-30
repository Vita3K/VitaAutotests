// The order the async io queue serves requests in: a request with a better priority that is submitted
// after a long read, two requests of the same priority, a cancel of a short and of a long
// request, and a write followed by a read of the same file. The long reads are 8 MiB
// of a file that the test makes under its own directory. The cases:
// - an 8 MiB read at priority 2 and then a 16 byte read at priority 1 on another descriptor, waiting
//   for the short one and polling the long one right after
// - a 1 MiB read and then a 16 byte read, both at priority 2
// - a 16 byte read behind an 8 MiB read cancelled, and then the 8 MiB read cancelled
// - a 4 byte write and then a 4 byte read of the same bytes on two descriptors of one file
//
// On a PS Vita TV on firmware 3.65 the queue of the better priority is served first, so the 16 byte
// read ends with result 16 while the 8 MiB read has not ended and polling it gives 0x80028202. It ends
// later with result 0x800000. Two requests of the same priority end in the order they were submitted,
// so the 1 MiB read is done when the short one ends and polling it gives 0 with pattern 1 and result
// 0x100000. Each cancel either removes the request, whose UID is then gone, or leaves it to finish. The
// read after the write sees the written bytes.
#include "async_io.h"

#include <psp2/kernel/sysmem.h>

#define DIR_PATH "ux0:data/vat_async_queue_order"
#define BIG_PATH DIR_PATH "/big"
#define OTHER_PATH DIR_PATH "/other"
#define SMALL_PATH DIR_PATH "/small"
#define BIG_SIZE 0x800000
#define MB 0x100000

int sceIoSetPriority(SceUID fd, int priority);

static void clean(void) {
    sceIoRemove(BIG_PATH);
    sceIoRemove(OTHER_PATH);
    sceIoRemove(SMALL_PATH);
    sceIoRmdir(DIR_PATH);
}

// Takes the result of a request that already ended
static AsyncResult take(SceUID uid) {
    AsyncResult result = async_wait(uid);
    sceIoComplete(uid);
    return result;
}

// Cancels a request and checks that it either went away or still ends with its result
static void cancel_case(const char *name, SceUID uid) {
    const int cancel = sceIoCancel(uid);
    int consistent;
    if (cancel == 0) {
        consistent = sceIoComplete(uid) == (int)0x80028201;
    } else {
        async_wait(uid);
        consistent = (cancel == (int)0x80010010 || cancel == (int)0x80010002) && sceIoComplete(uid) == 0;
    }
    PRINTF(consistent, "a cancel of %s either removes it or leaves it to finish", name);
}

int main(void) {
    clean();
    sceIoMkdir(DIR_PATH, 0777);

    const SceUID block = sceKernelAllocMemBlock("big", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 2 * BIG_SIZE, NULL);
    char *big = NULL;
    sceKernelGetMemBlockBase(block, (void **)&big);
    sceClibMemset(big, 0x41, BIG_SIZE);
    char *other = big + BIG_SIZE;

    SceUID fd = sceIoOpen(BIG_PATH, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    PRINT("write the 8 MiB file", sceIoWrite(fd, big, BIG_SIZE));
    sceIoClose(fd);
    async_make_file(OTHER_PATH, "0123456789abcdef", 16);

    char small[16];

    // A better priority is served first
    const SceUID long_fd = sceIoOpen(BIG_PATH, SCE_O_RDONLY, 0);
    const SceUID short_fd = sceIoOpen(OTHER_PATH, SCE_O_RDONLY, 0);
    PRINT("set priority 2 on the long read's descriptor", sceIoSetPriority(long_fd, 2));
    PRINT("set priority 1 on the short read's descriptor", sceIoSetPriority(short_fd, 1));
    SceUID long_uid = sceIoReadAsync(long_fd, other, BIG_SIZE, NULL);
    SceUID short_uid = sceIoReadAsync(short_fd, small, 16, NULL);
    AsyncResult short_result = async_wait(short_uid);
    SceUInt32 got = 0;
    SceUInt64 user_data = 0;
    // Polled before anything is printed, so the printing can't give the long read time to end
    int poll = sceKernelPollEvent(long_uid, 1, &got, &user_data);
    async_print("the short read", short_result);
    PRINT("poll the long read right after", poll);
    sceIoComplete(short_uid);
    if (poll == 0) {
        PRINT("the polled result of the long read", (unsigned)user_data);
        PRINT("complete the polled long read", sceIoComplete(long_uid));
    } else {
        async_print("the long read", take(long_uid));
    }
    PRINT("the long read got the file", other[0] == 0x41 && other[BIG_SIZE - 1] == 0x41);

    // The same priority is served in order
    PRINT("set priority 2 on the short read's descriptor", sceIoSetPriority(short_fd, 2));
    sceIoLseek(long_fd, 0, SCE_SEEK_SET);
    sceIoLseek(short_fd, 0, SCE_SEEK_SET);
    long_uid = sceIoReadAsync(long_fd, other, MB, NULL);
    short_uid = sceIoReadAsync(short_fd, small, 16, NULL);
    short_result = async_wait(short_uid);
    poll = sceKernelPollEvent(long_uid, 1, &got, &user_data);
    async_print("the short read behind the 1 MiB read", short_result);
    PRINT("poll the 1 MiB read right after", poll);
    PRINT("the polled pattern", got);
    PRINT("the polled result", (unsigned)user_data);
    sceIoComplete(short_uid);
    sceIoComplete(long_uid);

    // A cancel removes a request that is still queued or leaves one that started or ended to finish.
    // Which one it is depends on timing, so the test prints what must hold.
    sceIoLseek(long_fd, 0, SCE_SEEK_SET);
    sceIoLseek(short_fd, 0, SCE_SEEK_SET);
    long_uid = sceIoReadAsync(long_fd, other, BIG_SIZE, NULL);
    short_uid = sceIoReadAsync(short_fd, small, 16, NULL);
    cancel_case("the short read", short_uid);
    cancel_case("the long read", long_uid);

    // A write is served before the read submitted after it
    sceIoClose(long_fd);
    sceIoClose(short_fd);
    async_make_file(SMALL_PATH, "zzzzzzzz", 8);
    const SceUID write_fd = sceIoOpen(SMALL_PATH, SCE_O_WRONLY, 0);
    const SceUID read_fd = sceIoOpen(SMALL_PATH, SCE_O_RDONLY, 0);
    SceUID write_uid = sceIoWriteAsync(write_fd, "abcd", 4, NULL);
    SceUID read_uid = sceIoReadAsync(read_fd, small, 4, NULL);
    async_print("the write", take(write_uid));
    async_print("the read after the write", take(read_uid));
    PRINT("the read got the written bytes", sceClibMemcmp(small, "abcd", 4) == 0);
    sceIoClose(write_fd);
    sceIoClose(read_fd);

    sceKernelFreeMemBlock(block);
    clean();
    test_exit();
    return 0;
}
