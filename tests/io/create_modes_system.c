// Which create modes with system permission bits an app's sceIoOpen accepts, with the read and write
// open that a file layer such as the one of SQLite's Vita port uses (mode 7), and the st_mode the files
// get. Each file is changed back to 0666 and removed at the end.
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>

#include "test.h"

#define MODES_DIR "ux0:data/vita-autotests/create_modes_system"

static const int MODES[] = {07, 05, 03, 01, 02, 04, 06, 0607, 0407, 0707, 0777, 0};
#define MODE_COUNT (int)(sizeof(MODES) / sizeof(MODES[0]))

static const struct {
    int flags;
    const char *name;
} OPENS[] = {
    {SCE_O_RDWR | SCE_O_CREAT, "rdwr"},
    {SCE_O_WRONLY | SCE_O_CREAT, "wronly"},
    {SCE_O_RDONLY | SCE_O_CREAT, "rdonly"},
};
#define OPEN_COUNT (int)(sizeof(OPENS) / sizeof(OPENS[0]))

static void path_for(char *path, const char *kind, int mode) {
    sceClibSnprintf(path, 128, MODES_DIR "/%s%04o", kind, mode);
}

static int restore_and_remove(const char *path) {
    SceIoStat stat;
    sceClibMemset(&stat, 0, sizeof(stat));
    stat.st_mode = 0666;
    sceIoChstat(path, &stat, SCE_CST_MODE);
    return sceIoRemove(path);
}

int main(void) {
    char path[128];
    sceIoMkdir(MODES_DIR, 0777);
    for (int o = 0; o < OPEN_COUNT; o++)
        for (int i = 0; i < MODE_COUNT; i++) {
            path_for(path, OPENS[o].name, MODES[i]);
            restore_and_remove(path);
        }

    for (int o = 0; o < OPEN_COUNT; o++)
        for (int i = 0; i < MODE_COUNT; i++) {
            path_for(path, OPENS[o].name, MODES[i]);
            const SceUID fd = sceIoOpen(path, OPENS[o].flags, MODES[i]);
            PRINTF(test_created(fd), "create a file %s with mode 0%o", OPENS[o].name, MODES[i]);
            if (fd >= 0)
                sceIoClose(fd);
            SceIoStat stat;
            sceClibMemset(&stat, 0xCC, sizeof(stat));
            const int ret = sceIoGetstat(path, &stat);
            PRINTF(ret < 0 ? ret : (int)stat.st_mode, "its mode");
        }

    // A second open of an existing file with mode 7, as SQLite's Vita port opens its database
    path_for(path, "rdwr", 0777);
    SceUID fd = sceIoOpen(path, SCE_O_RDWR | SCE_O_CREAT, 07);
    PRINT("open the existing file rdwr with mode 07", test_created(fd));
    if (fd >= 0)
        sceIoClose(fd);

    for (int o = 0; o < OPEN_COUNT; o++)
        for (int i = 0; i < MODE_COUNT; i++) {
            path_for(path, OPENS[o].name, MODES[i]);
            restore_and_remove(path);
        }
    PRINT("remove the test directory", sceIoRmdir(MODES_DIR));

    test_exit();
    return 0;
}
