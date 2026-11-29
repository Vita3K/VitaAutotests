// What a read only file or directory on ux0: refuses and what it still allows: remove, rmdir,
// rename, create and mkdir inside it, chstat, writes on a descriptor opened before, and dread.
// Entries are made read only with SCE_CST_MODE 0444 and changed back before they are removed.
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>

#include "test.h"

#define D "ux0:data/vita-autotests/read_only_entries"
#define R D "/ro"
#define ROOT_DIR "ux0:vita-autotests-ro-dir"
#define ROOT_FILE "ux0:vita-autotests-ro-file"

static const char *const FILES[] = {D "/f", D "/g", D "/h", D "/a", D "/b", D "/c", D "/f2",
                                    R "/f", R "/c", R "/new", ROOT_FILE, D "/.dot"};
static const char *const DIRS[] = {R "/sub", R "/nd", D "/r2", D "/r3", D "/r4", D "/p/r5", D "/r5", D "/p", R, D, ROOT_DIR};
#define COUNT(a) (int)(sizeof(a) / sizeof(a[0]))

static int set_mode(const char *path, int mode) {
    SceIoStat stat;
    sceClibMemset(&stat, 0, sizeof(stat));
    stat.st_mode = mode;
    return sceIoChstat(path, &stat, SCE_CST_MODE);
}

static int mode_of(const char *path) {
    SceIoStat stat;
    const int ret = sceIoGetstat(path, &stat);
    return ret < 0 ? ret : (int)stat.st_mode;
}

static int size_of(const char *path) {
    SceIoStat stat;
    const int ret = sceIoGetstat(path, &stat);
    return ret < 0 ? ret : (int)stat.st_size;
}

static void make_file(const char *path) {
    const SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    sceIoWrite(fd, "abcd", 4);
    sceIoClose(fd);
}

// Opens path, prints the result and closes the descriptor
static void open_and_close(const char *label, const char *path, int flags, int mode) {
    const SceUID fd = sceIoOpen(path, flags, mode);
    PRINT(label, test_created(fd));
    if (fd >= 0)
        sceIoClose(fd);
}

// Makes every entry writable again and removes it, so a failed run leaves nothing behind
static void clean(void) {
    set_mode(R, 0777);
    for (int i = 0; i < COUNT(FILES); i++) {
        set_mode(FILES[i], 0666);
        sceIoRemove(FILES[i]);
    }
    for (int i = 0; i < COUNT(DIRS); i++) {
        set_mode(DIRS[i], 0777);
        sceIoRmdir(DIRS[i]);
    }
}

static void files(void) {
    // 1
    make_file(D "/f");
    PRINT("make f read only", set_mode(D "/f", 0444));
    PRINT("remove the read only f", sceIoRemove(D "/f"));
    PRINT("stat f after the remove", mode_of(D "/f"));

    // 2
    make_file(D "/g");
    PRINT("make g read only", set_mode(D "/g", 0444));
    SceIoStat stat;
    sceClibMemset(&stat, 0, sizeof(stat));
    PRINT("change the size of the read only g to 0", sceIoChstat(D "/g", &stat, SCE_CST_SIZE));
    PRINT("the size of g after", size_of(D "/g"));

    // 3
    stat.st_mtime.year = 2020;
    stat.st_mtime.month = 2;
    stat.st_mtime.day = 3;
    stat.st_ctime = stat.st_mtime;
    stat.st_ctime.year = 2019;
    stat.st_atime = stat.st_mtime;
    stat.st_atime.year = 2018;
    PRINT("change the modification time of g", sceIoChstat(D "/g", &stat, SCE_CST_MT));
    SceIoStat now;
    int got = sceIoGetstat(D "/g", &now);
    PRINT("the modification date of g is the new one",
          got == 0 && now.st_mtime.year == 2020 && now.st_mtime.month == 2 && now.st_mtime.day == 3);
    PRINT("change the creation time of g", sceIoChstat(D "/g", &stat, SCE_CST_CT));
    got = sceIoGetstat(D "/g", &now);
    PRINT("the creation date of g is the new one",
          got == 0 && now.st_ctime.year == 2019 && now.st_ctime.month == 2 && now.st_ctime.day == 3);
    PRINT("change the access time of g", sceIoChstat(D "/g", &stat, SCE_CST_AT));
    got = sceIoGetstat(D "/g", &now);
    PRINT("the access date of g is the new one",
          got == 0 && now.st_atime.year == 2018 && now.st_atime.month == 2 && now.st_atime.day == 3);
    PRINT("the mode of g after the time changes", mode_of(D "/g"));

    // 6 and 7
    const SceUID reader = sceIoOpen(D "/g", SCE_O_RDONLY, 0);
    PRINT("open the read only g to read", test_created(reader));
    char buf[4];
    PRINT("read g", sceIoRead(reader, buf, 4));
    sceClibMemset(&stat, 0, sizeof(stat));
    PRINT("change the size by a read descriptor of g", sceIoChstatByFd(reader, &stat, SCE_CST_SIZE));
    sceIoClose(reader);
    PRINT("the size of g after", size_of(D "/g"));

    // 4
    PRINT("make g writable", set_mode(D "/g", 0666));
    PRINT("the mode of g after", mode_of(D "/g"));

    // 5
    const SceUID writer = sceIoOpen(D "/h", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    PRINT("open h to write", test_created(writer));
    PRINT("write h", sceIoWrite(writer, "abcd", 4));
    PRINT("make h read only while it is open", set_mode(D "/h", 0444));
    PRINT("write h on the open descriptor", sceIoWrite(writer, "WXYZ", 4));
    PRINT("pwrite h on the open descriptor", sceIoPwrite(writer, "WXYZ", 4, 0));
    PRINT("the size of h after the refused writes", size_of(D "/h"));
    char content[5] = {0};
    const SceUID check = sceIoOpen(D "/h", SCE_O_RDONLY, 0);
    sceIoRead(check, content, 4);
    sceIoClose(check);
    PRINT("h still holds abcd", sceClibStrcmp(content, "abcd") == 0);
    PRINT("make h writable again", set_mode(D "/h", 0666));
    PRINT("write h after that", sceIoWrite(writer, "abcd", 4));
    sceIoClose(writer);
    PRINT("the size of h", size_of(D "/h"));
}

static void directories(void) {
    // 8
    sceIoMkdir(D "/r2", 0777);
    PRINT("make r2 read only", set_mode(D "/r2", 0444));
    PRINT("remove the empty read only r2", sceIoRmdir(D "/r2"));
    PRINT("stat r2 after", mode_of(D "/r2"));

    sceIoMkdir(R, 0777);
    sceIoMkdir(R "/sub", 0777);
    make_file(R "/f");
    PRINT("make ro read only", set_mode(R, 0444));
    PRINT("the mode of ro", mode_of(R));

    // 9
    PRINT("remove ro/sub", sceIoRmdir(R "/sub"));
    PRINT("the mode of ro/sub after", mode_of(R "/sub"));
    PRINT("remove the missing directory ro/missing", sceIoRmdir(R "/missing"));

    // 10 and 11
    open_and_close("create ro/new", R "/new", SCE_O_WRONLY | SCE_O_CREAT, 0666);
    PRINT("stat ro/new after", mode_of(R "/new"));
    open_and_close("create ro/new with mode 0", R "/new", SCE_O_WRONLY | SCE_O_CREAT, 0);

    // 12
    PRINT("make the directory ro/nd", sceIoMkdir(R "/nd", 0777));
    PRINT("stat ro/nd after", mode_of(R "/nd"));
    PRINT("make the existing directory ro/sub", sceIoMkdir(R "/sub", 0777));

    // 13
    PRINT("remove ro/f", sceIoRemove(R "/f"));
    PRINT("the size of ro/f after", size_of(R "/f"));
    PRINT("remove the missing file ro/missing", sceIoRemove(R "/missing"));

    // 14
    open_and_close("open ro/f with CREAT", R "/f", SCE_O_WRONLY | SCE_O_CREAT, 0666);
    open_and_close("open ro/f with CREAT and TRUNC", R "/f", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    PRINT("the size of ro/f after", size_of(R "/f"));
    open_and_close("open ro/f with TRUNC", R "/f", SCE_O_WRONLY | SCE_O_TRUNC, 0);
    PRINT("the size of ro/f after the TRUNC", size_of(R "/f"));

    // 15
    make_file(D "/a");
    set_mode(D "/a", 0444);
    PRINT("rename the read only a to b", sceIoRename(D "/a", D "/b"));
    PRINT("the mode of b", mode_of(D "/b"));
    PRINT("stat a after", mode_of(D "/a"));
    make_file(D "/c");
    PRINT("rename c into ro", sceIoRename(D "/c", R "/c"));
    PRINT("the mode of c after", mode_of(D "/c"));
    PRINT("stat ro/c after", mode_of(R "/c"));
    PRINT("rename ro/f out of ro", sceIoRename(R "/f", D "/f2"));
    PRINT("the mode of ro/f after", mode_of(R "/f"));
    PRINT("stat f2 after", mode_of(D "/f2"));
    sceIoMkdir(D "/r3", 0777);
    set_mode(D "/r3", 0444);
    PRINT("rename the read only directory r3 to r4", sceIoRename(D "/r3", D "/r4"));
    PRINT("the mode of r4", mode_of(D "/r4"));
    PRINT("stat r3 after", mode_of(D "/r3"));

    // 16
    const SceUID dir = sceIoDopen(R);
    PRINT("open the read only ro to list", test_created(dir));
    int count = 0, seen_sub = 0, seen_f = 0, ret;
    SceIoDirent entry;
    while ((ret = sceIoDread(dir, &entry)) > 0) {
        count++;
        seen_sub += sceClibStrcmp(entry.d_name, "sub") == 0;
        seen_f += sceClibStrcmp(entry.d_name, "f") == 0;
    }
    PRINT("the entries in ro", count);
    PRINT("the last dread result", ret);
    PRINT("ro lists sub", seen_sub);
    PRINT("ro lists f", seen_f);
    if (dir >= 0)
        sceIoDclose(dir);

    // 17
    PRINT("make ro writable", set_mode(R, 0777));
    PRINT("the mode of ro after", mode_of(R));
    open_and_close("create ro/new now", R "/new", SCE_O_WRONLY | SCE_O_CREAT, 0666);
    PRINT("the mode of ro/new", mode_of(R "/new"));
    PRINT("make the directory ro/nd now", sceIoMkdir(R "/nd", 0777));
    PRINT("the mode of ro/nd", mode_of(R "/nd"));
    PRINT("make the existing directory ro/sub now", sceIoMkdir(R "/sub", 0777));
}

static void root(void) {
    // 18
    PRINT("make a directory in ux0:", sceIoMkdir(ROOT_DIR, 0777));
    PRINT("stat it after", mode_of(ROOT_DIR));
    open_and_close("create a file in ux0:", ROOT_FILE, SCE_O_WRONLY | SCE_O_CREAT, 0666);
    PRINT("stat it after", mode_of(ROOT_FILE));
}

static void others(void) {
    // A create under a missing directory with a mode the create refuses
    open_and_close("create under a missing directory with mode 0", D "/missing/x", SCE_O_WRONLY | SCE_O_CREAT, 0);

    // A read only directory moved to another parent
    sceIoMkdir(D "/p", 0777);
    sceIoMkdir(D "/r5", 0777);
    PRINT("make r5 read only", set_mode(D "/r5", 0444));
    PRINT("move the read only r5 into p", sceIoRename(D "/r5", D "/p/r5"));
    PRINT("the mode of p/r5", mode_of(D "/p/r5"));

    // A name that starts with a dot
    make_file(D "/.dot");
    PRINT("stat .dot", mode_of(D "/.dot"));
    const SceUID dir = sceIoDopen(D);
    int seen_dot = 0;
    SceIoDirent entry;
    while (sceIoDread(dir, &entry) > 0)
        seen_dot += sceClibStrcmp(entry.d_name, ".dot") == 0;
    if (dir >= 0)
        sceIoDclose(dir);
    PRINT("the test directory lists .dot", seen_dot);

    // Changes of the ux0: root that change nothing
    SceIoStat root;
    sceClibMemset(&root, 0, sizeof(root));
    PRINT("change the size of ux0:", sceIoChstat("ux0:", &root, SCE_CST_SIZE));
    root.st_mtime.year = 2020;
    root.st_mtime.month = 13;
    root.st_mtime.day = 1;
    PRINT("change the modification time of ux0: to month 13", sceIoChstat("ux0:", &root, SCE_CST_MT));
    PRINT("the mode of ux0:", mode_of("ux0:"));

    // The app's own read only mount
    SceIoStat stat;
    sceClibMemset(&stat, 0, sizeof(stat));
    sceIoGetstat("app0:sce_sys/param.sfo", &stat);
    PRINT("change the modification time of app0:sce_sys/param.sfo", sceIoChstat("app0:sce_sys/param.sfo", &stat, SCE_CST_MT));
    open_and_close("open app0:eboot.bin to write", "app0:eboot.bin", SCE_O_WRONLY, 0);
    open_and_close("create app0:new", "app0:new", SCE_O_WRONLY | SCE_O_CREAT, 0666);
    sceIoRemove("app0:new");
}

int main(void) {
    sceIoRemove("app0:new");
    clean();
    sceIoMkdir("ux0:data/vita-autotests", 0777);
    sceIoMkdir(D, 0777);

    files();
    directories();
    root();
    others();

    clean();
    PRINT("the test directory is gone", mode_of(D));
    test_exit();
    return 0;
}
