// The async directory calls: open, read entry by entry, read at the end of the listing, read and close
// of a closed descriptor, and close twice. The directory is made by the test under its own directory
// and holds two files. The entry buffer is 0x160 bytes filled with 0x5A before each read.
//
// On a PS Vita TV on firmware 3.65 the async open gives a result above 0, a descriptor. Each read gives
// 1 and changes the buffer, two entries are listed, and then the read gives 0 with the buffer written
// again. A read of a closed descriptor gives 0x80010009 and still changes the buffer. A close of a
// closed descriptor gives 0x80010009 with the result's high word 0xFFFFFFFF. The close of the open
// descriptor gives 0, and a second close gives 0x80010009 again.
#include <psp2/io/dirent.h>

#include "async_io.h"

#define DIR_PATH "ux0:data/vat_async_dir_calls"

SceUID sceIoDopenAsync(const char *dir, void *param);
SceUID sceIoDreadAsync(SceUID fd, SceIoDirent *dir, void *param);
SceUID sceIoDcloseAsync(SceUID fd, void *param);

static unsigned char entry[sizeof(SceIoDirent)] __attribute__((aligned(8)));

static void clean(void) {
    sceIoRemove(DIR_PATH "/a");
    sceIoRemove(DIR_PATH "/b");
    sceIoRmdir(DIR_PATH);
}

static int changed(void) {
    int count = 0;
    for (int i = 0; i < (int)sizeof(entry); i++)
        if (entry[i] != 0x5A)
            count++;
    return count != 0;
}

// Reads one entry and prints the result and whether the buffer changed. Returns the result.
static int read_entry(const char *label, SceUID fd) {
    sceClibMemset(entry, 0x5A, sizeof(entry));
    const SceUID uid = sceIoDreadAsync(fd, (SceIoDirent *)entry, NULL);
    PRINTF(uid > 0, "%s: submit", label);
    const AsyncResult result = async_wait(uid);
    sceIoComplete(uid);
    async_print(label, result);
    PRINTF(changed(), "%s: the buffer changed", label);
    return (int)result.user_data;
}

int main(void) {
    clean();
    sceIoMkdir(DIR_PATH, 0777);
    async_make_file(DIR_PATH "/a", "a", 1);
    async_make_file(DIR_PATH "/b", "b", 1);

    SceUID uid = sceIoDopenAsync(DIR_PATH, NULL);
    PRINT("open async submit", uid > 0);
    AsyncResult result = async_wait(uid);
    sceIoComplete(uid);
    PRINT("open async wait", result.wait);
    PRINT("open async pattern", result.pattern);
    PRINT("open async result is a descriptor", (int)result.user_data > 0);
    PRINT("open async result high word", (unsigned)(result.user_data >> 32));
    const SceUID fd = (SceUID)result.user_data;

    int entries = 0;
    int ret;
    do {
        ret = read_entry(entries < 2 ? "read an entry" : "read at the end", fd);
        entries++;
    } while (ret > 0 && entries < 8);
    PRINT("reads until the end", entries);

    uid = sceIoDcloseAsync(fd, NULL);
    async_print("close the directory", async_wait(uid));
    sceIoComplete(uid);
    read_entry("read a closed descriptor", fd);

    uid = sceIoDcloseAsync(fd, NULL);
    async_print("close it again", async_wait(uid));
    sceIoComplete(uid);

    clean();
    test_exit();
    return 0;
}
