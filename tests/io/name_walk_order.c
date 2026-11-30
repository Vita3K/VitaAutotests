// Names with dots and spaces in them, and the order of the name check and the walk through the
// directories of a path. Everything happens under one directory below ux0:data/vita-autotests. The
// cases:
// - file names that begin with a dot or spaces, or have a dot or a space inside: create, getstat of
//   the same name, getstat of the name without the dot or space, and remove
// - file names that end in a space, in two spaces, in a dot and a space, or in a space and a dot
// - mkdir of a name with a space at the end and of one with a dot at the end, and of a directory
//   named with one space, and getstat of a path that has a directory named with one space in the middle
// - a path with a missing directory before a name with ':' and a path with a name with ':' before a
//   missing name
//
// On a PS Vita TV on firmware 3.65 a name that begins with a dot, or has a dot or a space after its
// first character, is made and found under the name as given, and the name without the dot or the
// space doesn't exist. The same holds for three spaces in front of a name and for a space in front.
// A name that ends in a space after an extension is made too, and keeps the space. A name that ends
// in a space gives 0x80010016, whether it has one space after the base or two, or a dot before the
// space, and a space and then a dot gives 0x80010016 as well, since the dot is cut and the space is
// left. Mkdir of a name with a space at the end gives 0x80010016 and a dot at the end is cut, so the
// directory is made under the name without it. A directory named with one space gives 0x80010016.
// Getstat of a path with a directory named with one space in the middle gives 0x8001000C. A missing
// directory before a name with ':' gives 0x80010016 and so does a name with ':' before a missing
// name, so the name check comes before the walk through the directories.
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>

#include "test.h"

#define D "ux0:data/vita-autotests/io_name_walk_order"
#define COUNT(a) (int)(sizeof(a) / sizeof((a)[0]))

typedef struct Kept {
    const char *label;
    const char *path;
    // The path without the dot or space, or NULL when the test doesn't look it up
    const char *trimmed;
} Kept;

static const Kept kept[] = {
    { "a name that begins with a dot", D "/.hidden", D "/hidden" },
    { "a name with a space inside", D "/a b", D "/a" },
    { "a name with a space after an extension", D "/a.b ", D "/a.b" },
    { "a name with a dot and a space inside", D "/a. b", NULL },
    { "a name with two dots inside", D "/a..b", NULL },
    { "a name with three spaces in front", D "/   x", NULL },
    { "a name with one space in front", D "/ g", NULL },
    { "a name that begins with a dot and has one letter", D "/.g", NULL },
    { "a name that begins with two dots", D "/..g", NULL },
    { "a name with a space inside and a letter after it", D "/g h", NULL },
};

static const Kept refused[] = {
    { "a name with a dot and a space at the end", D "/a. ", NULL },
    { "a name with two spaces at the end", D "/g  ", NULL },
    { "a name with a space and a dot at the end", D "/g .", NULL },
};

static const char *const dirs[] = { D "/d", D "/d ", D "/ " };

static int create(const char *path) {
    const SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT, 0777);
    if (fd < 0)
        return fd;
    sceIoClose(fd);
    return 0;
}

static void clean(void) {
    for (int i = 0; i < COUNT(kept); i++) {
        sceIoRemove(kept[i].path);
        if (kept[i].trimmed)
            sceIoRemove(kept[i].trimmed);
    }
    for (int i = 0; i < COUNT(refused); i++)
        sceIoRemove(refused[i].path);
    for (int i = 0; i < COUNT(dirs); i++)
        sceIoRmdir(dirs[i]);
    sceIoRmdir(D);
}

int main(void) {
    clean();
    sceIoMkdir("ux0:data/vita-autotests", 0777);
    PRINT("make the test directory", sceIoMkdir(D, 0777));

    SceIoStat stat;
    for (int i = 0; i < COUNT(kept); i++) {
        PRINTF(create(kept[i].path), "create %s", kept[i].label);
        PRINTF(sceIoGetstat(kept[i].path, &stat), "getstat of %s", kept[i].label);
        if (kept[i].trimmed)
            PRINTF(sceIoGetstat(kept[i].trimmed, &stat), "getstat of %s without it", kept[i].label);
        PRINTF(sceIoRemove(kept[i].path), "remove %s", kept[i].label);
    }

    for (int i = 0; i < COUNT(refused); i++)
        PRINTF(create(refused[i].path), "create %s", refused[i].label);

    PRINT("mkdir of a name with a space at the end", sceIoMkdir(D "/d ", 0777));
    PRINT("mkdir of a name with a dot at the end", sceIoMkdir(D "/d.", 0777));
    PRINT("getstat of the name without the dot", sceIoGetstat(D "/d", &stat));
    PRINT("rmdir of the name with the dot", sceIoRmdir(D "/d."));
    PRINT("getstat of the name without the dot after", sceIoGetstat(D "/d", &stat));
    PRINT("mkdir of a name with one space", sceIoMkdir(D "/ ", 0777));
    PRINT("getstat of a directory with one space in the middle", sceIoGetstat(D "/ /f", &stat));

    PRINT("getstat of a missing directory and then a name with ':'", sceIoGetstat(D "/missing/a:b", &stat));
    PRINT("getstat of a name with ':' and then a missing name", sceIoGetstat(D "/a:b/missing", &stat));

    clean();
    test_exit();
    return 0;
}
