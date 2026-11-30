// The path calls with a name that is 0x3FB bytes long, a path of 0x3FF bytes, and a path with no
// terminator in its first 0x400 bytes. Each path is used with sceIoOpen to read, sceIoOpen to
// create, sceIoMkdir, sceIoRmdir, sceIoRemove, sceIoRename with the long path as the source and
// as the target of an existing small file, sceIoDopen, sceIoGetstat and sceIoChstat. A result
// that is a descriptor or a handle prints as 0. Everything happens under ux0:data/vat_long_name_calls.
//
// On a PS Vita TV on firmware 3.65 a path that has no terminator in its first 0x400 bytes, which holds
// for the name of 0x3FB bytes after the directory too, gives 0x8002710B from every call and changes
// nothing. A path of 0x3FF bytes gives 0x80010002 from every call, including the creating ones (create
// open, Mkdir, Rename to it), and the small file is still there after the renames.
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>

#include "test.h"

#define DIR_PATH "ux0:data/vat_long_name_calls"
#define SMALL_PATH DIR_PATH "/small"
#define MOVED_PATH DIR_PATH "/moved"

// The directory path and its slash
#define PREFIX_LEN (sizeof(DIR_PATH "/") - 1)

static char path[0x800];

// Fills the path buffer with a's after the directory, ending it at the given length or not at all
static void make_path(int length) {
    sceClibMemset(path, 'a', sizeof(path));
    sceClibMemcpy(path, DIR_PATH "/", PREFIX_LEN);
    if (length >= 0)
        path[length] = '\0';
    else
        path[sizeof(path) - 1] = '\0';
}

// Results that are handles differ between runs, so they print as 0
static int result(int ret) {
    return ret < 0 ? ret : 0;
}

static void clean(void) {
    make_path(0x3FF);
    sceIoRemove(path);
    sceIoRmdir(path);
    sceIoRemove(SMALL_PATH);
    sceIoRemove(MOVED_PATH);
    sceIoRmdir(DIR_PATH);
}

static void make_small(void) {
    sceIoRemove(SMALL_PATH);
    const SceUID fd = sceIoOpen(SMALL_PATH, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    sceIoWrite(fd, "abcd", 4);
    sceIoClose(fd);
}

static void cases(const char *name, int length) {
    SceIoStat stat;

    make_path(length);
    SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    PRINTF(result(fd), "open of %s to read", name);
    if (fd >= 0)
        sceIoClose(fd);

    fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT, 0666);
    PRINTF(result(fd), "open of %s to create", name);
    if (fd >= 0) {
        sceIoClose(fd);
        sceIoRemove(path);
    }

    const int mkdir = sceIoMkdir(path, 0777);
    PRINTF(mkdir, "mkdir of %s", name);
    if (mkdir == 0)
        sceIoRmdir(path);

    PRINTF(sceIoRmdir(path), "rmdir of %s", name);
    PRINTF(sceIoRemove(path), "remove of %s", name);

    make_small();
    PRINTF(sceIoRename(path, MOVED_PATH), "rename of %s to a small name", name);
    const int rename = sceIoRename(SMALL_PATH, path);
    PRINTF(rename, "rename of a small file to %s", name);
    if (rename == 0)
        sceIoRemove(path);
    PRINTF(sceIoGetstat(SMALL_PATH, &stat) == 0, "the small file is still there after the renames of %s", name);

    SceUID dir = sceIoDopen(path);
    PRINTF(result(dir), "dopen of %s", name);
    if (dir >= 0)
        sceIoDclose(dir);

    PRINTF(result(sceIoGetstat(path, &stat)), "getstat of %s", name);
    sceClibMemset(&stat, 0, sizeof(stat));
    stat.st_mode = 0777;
    PRINTF(sceIoChstat(path, &stat, SCE_CST_MODE), "chstat of %s", name);
}

int main(void) {
    clean();
    sceIoMkdir(DIR_PATH, 0777);

    cases("a name of 0x3FB bytes", PREFIX_LEN + 0x3FB);
    cases("a path of 0x3FF bytes", 0x3FF);
    cases("a path with no terminator in 0x400 bytes", -1);

    clean();
    test_exit();
    return 0;
}
