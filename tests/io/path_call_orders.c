// The length limit of sceIoDopen with a '/' after the colon, and the checks of sceIoOpen and
// sceIoSync in a read only directory. The cases:
// - sceIoDopen of "ux0:/" followed by 254, 258 and 0x3FA characters, so paths of 259, 263 and 0x3FF
//   characters
// - sceIoOpen without CREAT of a missing file in a directory that is read only
// - sceIoSync of a read only directory, of a missing path and of a path with 11 components
//
// On a PS Vita TV on firmware 3.65 sceIoDopen of a path of 259 characters gives 0x80010002 for the
// missing directory, and paths of 263 and 0x3FF characters give 0x8001005B. An open without CREAT
// of a missing file in a read only directory gives 0x80010002, since the refusal to look inside is
// not an error for it. sceIoSync of a read only directory gives 0, of a missing path 0x80010002 and
// of a path with 11 components 0x80010016.
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>

#include "test.h"

#define D "ux0:data/vita-autotests/io_path_call_orders"
#define R D "/ro"

static char path[0x800];

static int set_mode(const char *p, int mode) {
    SceIoStat stat;
    sceClibMemset(&stat, 0, sizeof(stat));
    stat.st_mode = mode;
    return sceIoChstat(p, &stat, SCE_CST_MODE);
}

static void clean(void) {
    set_mode(R, 0777);
    sceIoRmdir(R);
    sceIoRmdir(D);
}

// Calls sceIoDopen on "ux0:/" and count more characters, and closes the directory if it opened
static void dopen_case(const char *name, int count) {
    int len = sceClibSnprintf(path, sizeof(path), "ux0:/");
    for (int i = 0; i < count; i++)
        path[len++] = 'a';
    path[len] = '\0';
    const SceUID dir = sceIoDopen(path);
    PRINTF(test_created(dir), "dopen of %s", name);
    if (dir >= 0)
        sceIoDclose(dir);
}

int main(void) {
    clean();
    sceIoMkdir("ux0:data/vita-autotests", 0777);
    PRINT("make the test directory", sceIoMkdir(D, 0777));

    dopen_case("a path of 259 characters", 254);
    dopen_case("a path of 263 characters", 258);
    dopen_case("a path of 0x3FF characters", 0x3FA);

    PRINT("make the directory ro", sceIoMkdir(R, 0777));
    PRINT("make ro read only", set_mode(R, 0444));
    const SceUID fd = sceIoOpen(R "/missing", SCE_O_RDONLY, 0);
    PRINT("open a missing file in ro", test_created(fd));
    if (fd >= 0)
        sceIoClose(fd);
    PRINT("sync of ro", sceIoSync(R, 0));
    PRINT("sync of a missing path", sceIoSync(D "/missing", 0));
    PRINT("sync of a path with 11 components", sceIoSync("ux0:missing/a/a/a/a/a/a/a/a/a/a", 0));
    PRINT("make ro writable again", set_mode(R, 0777));

    clean();
    test_exit();
    return 0;
}
