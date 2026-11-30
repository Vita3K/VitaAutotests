// A file is opened for writing through a path with "sub/.." in it and through its plain path, then
// sceIoChstat makes it read only by the plain path, and both descriptors write a byte. The same is
// done with the chstat by the path with "sub/.." and by sceIoChstatByFd on the other descriptor.
//
// On a PS Vita TV on firmware 3.65 the descriptors name one file whatever path opened them, so after
// the change both writes give 0x8001000D.
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>

#include "test.h"

#define DIR_PATH "ux0:data/vita-autotests/io_read_only_spelling"
#define SUB_PATH DIR_PATH "/sub"
#define FILE_PATH DIR_PATH "/file"
#define OTHER_PATH DIR_PATH "/sub/../file"

static void make_writable(void) {
    SceIoStat stat;
    sceClibMemset(&stat, 0, sizeof(stat));
    stat.st_mode = SCE_S_IWUSR | SCE_S_IRUSR;
    sceIoChstat(FILE_PATH, &stat, SCE_CST_MODE);
}

static void clean(void) {
    make_writable();
    sceIoRemove(FILE_PATH);
    sceIoRmdir(SUB_PATH);
    sceIoRmdir(DIR_PATH);
}

static void run_case(const char *name, int how) {
    make_writable();
    const SceUID plain = sceIoOpen(FILE_PATH, SCE_O_WRONLY | SCE_O_CREAT, 0777);
    const SceUID other = sceIoOpen(OTHER_PATH, SCE_O_WRONLY, 0);
    PRINTF(plain >= 0, "%s: open by the plain path", name);
    PRINTF(other >= 0, "%s: open by the path with sub/..", name);
    SceIoStat stat;
    sceClibMemset(&stat, 0, sizeof(stat));
    stat.st_mode = SCE_S_IRUSR;
    int changed;
    if (how == 0)
        changed = sceIoChstat(FILE_PATH, &stat, SCE_CST_MODE);
    else if (how == 1)
        changed = sceIoChstat(OTHER_PATH, &stat, SCE_CST_MODE);
    else
        changed = sceIoChstatByFd(plain, &stat, SCE_CST_MODE);
    PRINTF(changed, "%s: make it read only", name);
    PRINTF(sceIoWrite(plain, "a", 1), "%s: write by the plain path", name);
    PRINTF(sceIoWrite(other, "a", 1), "%s: write by the path with sub/..", name);
    sceIoClose(plain);
    sceIoClose(other);
}

int main(void) {
    clean();
    sceIoMkdir("ux0:data/vita-autotests", 0777);
    sceIoMkdir(DIR_PATH, 0777);
    sceIoMkdir(SUB_PATH, 0777);

    run_case("chstat by the plain path", 0);
    run_case("chstat by the path with sub/..", 1);
    run_case("chstat by the plain descriptor", 2);

    clean();
    test_exit();
    return 0;
}
