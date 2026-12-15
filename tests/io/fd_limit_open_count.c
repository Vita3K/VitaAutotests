// How many descriptors one process can hold open at once, and what opens and directory opens return
// at that limit. The cases:
// - open one 16 byte file with read access until an open fails, and print how many opens worked,
//   whether the limit was reached, and the error of the first failing open
// - open the directory at the limit with sceIoDopen
// - close the first descriptor and open the file again to take the freed slot, then open once more
//   at the limit
// - open a missing file at the limit
// - close every descriptor the test holds, and open the file once more after them
//
// Only counts and error codes are printed, never descriptor numbers. The test holds at most 260
// descriptors at once, closes them all, and removes the file and its directory at the end.
//
// On a PS Vita TV on firmware 3.65 60 opens work and the 61st gives 0x80010018 (EMFILE). At the
// limit the directory open and the open of a missing file give EMFILE too. A close frees one slot,
// which the next open takes, and the open after it gives EMFILE again. All 60 closes work, and an
// open after them works.
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>

#include "test.h"

#define FD_DIR "ux0:data/vita-autotests/fd_limit_open_count"
#define FD_FILE FD_DIR "/f.bin"
#define FD_MISSING FD_DIR "/missing"
#define MAX_OPENS 260

static const char contents[] = "0123456789abcdef";
static SceUID fds[MAX_OPENS];

// Closes the first count descriptors in fds and returns how many of the closes returned 0
static int close_fds(int count) {
    int closed = 0;
    for (int i = 0; i < count; i++) {
        if (sceIoClose(fds[i]) == 0)
            closed++;
    }
    return closed;
}

// Removes the test's file and its directory, and the directory is empty by then
static void remove_all(void) {
    PRINT("remove the file", sceIoRemove(FD_FILE));
    PRINT("remove the directory", sceIoRmdir(FD_DIR));
}

int main(void) {
    sceIoMkdir(FD_DIR, 0777);
    sceIoRemove(FD_FILE);

    const SceUID created = sceIoOpen(FD_FILE, SCE_O_WRONLY | SCE_O_CREAT, 0666);
    PRINT("create the file", test_created(created));
    if (created >= 0) {
        PRINT("write 16 bytes", sceIoWrite(created, contents, sizeof(contents) - 1));
        PRINT("close the created file", sceIoClose(created));
    }

    // Opens the file with read access until one open fails or the array is full
    int count = 0;
    int error = 0;
    while (count < MAX_OPENS) {
        const SceUID opened = sceIoOpen(FD_FILE, SCE_O_RDONLY, 0);
        if (opened < 0) {
            error = opened;
            break;
        }
        fds[count++] = opened;
    }
    PRINT("descriptors opened before the first failure", count);
    const int limit_reached = error < 0;
    PRINT("the limit was reached", limit_reached);
    PRINT("the first failing open", error);
    // Without a limit, or without any open descriptor, the cases below have nothing to measure
    if (!limit_reached || count == 0) {
        PRINT("closes that returned 0", close_fds(count));
        remove_all();
        test_exit();
    }

    // Directory opens at the limit
    const SceUID dir = sceIoDopen(FD_DIR);
    PRINT("open the directory at the limit", test_created(dir));
    if (dir >= 0)
        sceIoDclose(dir);

    // Closing one descriptor frees a slot, and the next open takes it, so the open after that fails
    PRINT("close the first descriptor", sceIoClose(fds[0]));
    fds[0] = sceIoOpen(FD_FILE, SCE_O_RDONLY, 0);
    PRINT("reopen after one close", test_created(fds[0]));
    const SceUID over = sceIoOpen(FD_FILE, SCE_O_RDONLY, 0);
    PRINT("open at the limit after the reopen", test_created(over));
    if (over >= 0)
        sceIoClose(over);

    // A missing file at the limit
    const SceUID missing = sceIoOpen(FD_MISSING, SCE_O_RDONLY, 0);
    PRINT("open a missing file at the limit", test_created(missing));
    if (missing >= 0)
        sceIoClose(missing);

    // Every descriptor the test holds is closed, then the file opens again
    PRINT("closes of every descriptor that returned 0", close_fds(count));
    const SceUID again = sceIoOpen(FD_FILE, SCE_O_RDONLY, 0);
    PRINT("open after the closes", test_created(again));
    if (again >= 0)
        sceIoClose(again);

    remove_all();
    test_exit();
    return 0;
}
