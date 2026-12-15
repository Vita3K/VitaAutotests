// sceIoRename with a new name that has no device part, in a directory the test makes and removes.
// Cases: a plain bare name, then a stat of the new name and of the old one. A new name with a slash
// in it, then a stat of the source. A bare name equal to the source's own name.
//
// On a PS Vita TV on firmware 3.65 the rename to a bare name works and keeps the file in its
// directory: the new name stats and the old one gives 0x80010002 (ENOENT). A new name with a slash
// gives 0x80010016 (EINVAL), and the source is still there. A bare name equal to the source's own
// name gives 0x80010011 (EEXIST).
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>

#include "test.h"

#define REN_DIR "ux0:data/vita-autotests/rename_bare_new_name"
#define FILE_A REN_DIR "/a"
#define FILE_B REN_DIR "/b"

int main(void) {
    SceIoStat st;

    // Setup, with leftovers from an earlier run removed first
    sceIoRemove(FILE_A);
    sceIoRemove(FILE_B);
    sceIoRmdir(REN_DIR);
    sceIoMkdir(REN_DIR, 0777);
    SceUID fd = sceIoOpen(FILE_A, SCE_O_WRONLY | SCE_O_CREAT, 0666);
    sceIoClose(fd);

    // Rename to a bare name in the same directory
    PRINT("rename a to a bare name", sceIoRename(FILE_A, "b"));
    PRINT("stat the bare new name", sceIoGetstat(FILE_B, &st));
    PRINT("stat the old name", sceIoGetstat(FILE_A, &st));

    // Rename to a name with a slash in it
    PRINT("rename b to a name with a slash", sceIoRename(FILE_B, "x/y"));
    PRINT("stat the source after the refused rename", sceIoGetstat(FILE_B, &st));

    // Rename to the source's own bare name
    PRINT("rename b to its own bare name", sceIoRename(FILE_B, "b"));

    // Cleanup
    sceIoRemove(FILE_A);
    sceIoRemove(FILE_B);
    sceIoRmdir(REN_DIR);

    test_exit();
    return 0;
}
