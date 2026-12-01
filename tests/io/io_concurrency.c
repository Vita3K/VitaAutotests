// A descriptor closed while a writer thread and a reader thread use it, and the calls on it after the
// close. The writer appends 16 bytes at a time with sceIoWrite and the reader reads 16 bytes at
// offset 0 with sceIoPread, each until a call fails. Each thread signals once after its first call
// that worked, the main thread waits for both and then closes the descriptor while they go on.
//
// On a PS Vita TV on firmware 3.65 the close gives 0 while the two threads are still calling, both
// threads had done at least one call, and a read, a write and a seek on the closed descriptor give
// 0x80010009.
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"

#define DIR_PATH "ux0:data/vita-autotests/io_concurrency"
#define FILE_PATH DIR_PATH "/file"

static SceUID shared_fd = -1;
static SceUID started;
static volatile int write_count = 0;
static volatile int read_count = 0;

static int writer_thread(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    static const char buf[16] = "0123456789abcde";
    while (sceIoWrite(shared_fd, buf, sizeof(buf)) > 0) {
        if (write_count++ == 0)
            sceKernelSignalSema(started, 1);
    }
    return 0;
}

static int reader_thread(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    char buf[16];
    while (sceIoPread(shared_fd, buf, sizeof(buf), 0) > 0) {
        if (read_count++ == 0)
            sceKernelSignalSema(started, 1);
    }
    return 0;
}

static void clean(void) {
    sceIoRemove(FILE_PATH);
    sceIoRmdir(DIR_PATH);
}

int main(void) {
    clean();
    sceIoMkdir("ux0:data/vita-autotests", 0777);
    sceIoMkdir(DIR_PATH, 0777);
    started = sceKernelCreateSema("started", 0, 0, 2, NULL);

    shared_fd = sceIoOpen(FILE_PATH, SCE_O_RDWR | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    PRINT("open the shared descriptor", test_created(shared_fd));
    char init_buf[64];
    sceClibMemset(init_buf, 'A', sizeof(init_buf));
    sceIoWrite(shared_fd, init_buf, sizeof(init_buf));

    const SceUID writer = sceKernelCreateThread("writer", writer_thread, 0x10000100, 0x4000, 0, 0, NULL);
    const SceUID reader = sceKernelCreateThread("reader", reader_thread, 0x10000100, 0x4000, 0, 0, NULL);
    sceKernelStartThread(writer, 0, NULL);
    sceKernelStartThread(reader, 0, NULL);

    SceUInt timeout = TEST_WAIT_US;
    const int both_started = sceKernelWaitSema(started, 2, &timeout);
    const int close_ret = sceIoClose(shared_fd);
    timeout = TEST_WAIT_US;
    const int writer_end = sceKernelWaitThreadEnd(writer, NULL, &timeout);
    timeout = TEST_WAIT_US;
    const int reader_end = sceKernelWaitThreadEnd(reader, NULL, &timeout);

    PRINT("both threads made a call", both_started);
    PRINT("close while they call", close_ret);
    PRINT("the writer ends", writer_end);
    PRINT("the reader ends", reader_end);
    // A counter is read only after its thread ended, so a thread still running is never raced
    PRINT("the writer made calls", writer_end == 0 && write_count > 0);
    PRINT("the reader made calls", reader_end == 0 && read_count > 0);

    char dummy[16];
    PRINT("read after the close", sceIoRead(shared_fd, dummy, sizeof(dummy)));
    PRINT("write after the close", sceIoWrite(shared_fd, dummy, sizeof(dummy)));
    PRINT("seek after the close", (int)sceIoLseek(shared_fd, 0, SCE_SEEK_SET));

    sceKernelDeleteThread(writer);
    sceKernelDeleteThread(reader);
    sceKernelDeleteSema(started);
    clean();
    test_exit();
    return 0;
}
