// The length, component and name checks of the path calls. The cases:
// - paths of 259 and 260 characters under ux0:data, with and without a '/' after the colon, for
//   sceIoGetstat, sceIoMkdir and sceIoOpen with CREAT, and a path of 0x3FF characters with a '/' after
//   the colon
// - a path of 259 characters made of two byte characters, so it is longer than 259 bytes
// - a name of 255 and 256 characters right under ux0:
// - device names of 30 and 31 characters
// - 2 to 16 components after the colon, the first one missing, with and without a '/' after the colon
// - names with a dot or a space at the end, and names with a character that a name can't hold
//
// On a PS Vita TV on firmware 3.65 a '/' is put after the colon when there is none, and then a path of
// 260 characters or more gives 0x8001005B from every call. So without the '/' a path of 259
// characters gives 0x8001005B too, and with it the path is made and removed, and a missing one gives
// 0x80010002. The length counts characters, not bytes, so 259 two byte characters pass the same way.
// A name of 255 characters right under ux0: is over the limit once the '/' is added. A path of
// 0x3FF characters gives 0x8001005B. A device name of 30 characters gives 0x80010013 and one of 31
// gives 0x8001005B. Ten components pass and give 0x80010002 for the missing one, eleven or more give
// 0x80010016. A dot at the end of a name is dropped, so the file is made under the name without it,
// and so are two dots. A space at the end gives 0x80010016. The characters : * ? " < | and a control
// character give 0x80010016, and a backslash is a separator, so
// an existing file is found through it.
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>

#include "test.h"

#define DIR_PATH "ux0:data/vita-autotests/io_path_limits"

static char path[0x800];

static void make_path(const char *head, int total, char fill) {
    const int len = sceClibStrnlen(head, sizeof(path));
    sceClibMemcpy(path, head, len);
    for (int i = len; i < total; i++)
        path[i] = fill;
    path[total] = '\0';
}

static int open_create(const char *p) {
    const SceUID fd = sceIoOpen(p, SCE_O_WRONLY | SCE_O_CREAT, 0777);
    if (fd < 0)
        return fd;
    sceIoClose(fd);
    return 0;
}

static void length_case(const char *name, const char *head, int total) {
    SceIoStat stat;
    make_path(head, total, 'a');
    PRINTF(sceIoGetstat(path, &stat), "getstat of %s", name);
    const int made = sceIoMkdir(path, 0777);
    PRINTF(made, "mkdir of %s", name);
    if (made == 0)
        PRINTF(sceIoRmdir(path), "rmdir of %s", name);
    const int created = open_create(path);
    PRINTF(created, "create of %s", name);
    if (created == 0)
        PRINTF(sceIoRemove(path), "remove of %s", name);
}

static void stat_case(const char *name, const char *p) {
    SceIoStat stat;
    PRINTF(sceIoGetstat(p, &stat), "getstat of %s", name);
}

// A path of 259 characters whose name is made of two byte characters, so it is longer than 259 bytes
static void two_byte_case(const char *name, const char *head) {
    int len = sceClibStrnlen(head, sizeof(path));
    sceClibMemcpy(path, head, len);
    for (int i = len; i < 259; i++) {
        path[len++] = (char)0xC3;
        path[len++] = (char)0xA9;
    }
    path[len] = '\0';
    stat_case(name, path);
    const int made = sceIoMkdir(path, 0777);
    PRINTF(made, "mkdir of %s", name);
    if (made == 0)
        PRINTF(sceIoRmdir(path), "rmdir of %s", name);
}

static void components(const char *head, int count, int slash_end) {
    sceClibStrncpy(path, head, sizeof(path));
    int len = sceClibStrnlen(path, sizeof(path));
    for (int i = 1; i < count; i++) {
        sceClibMemcpy(path + len, "/a", 2);
        len += 2;
    }
    if (slash_end)
        path[len++] = '/';
    path[len] = '\0';
    SceIoStat stat;
    PRINTF(sceIoGetstat(path, &stat), "getstat of %s and %d components%s", head, count, slash_end ? " and a '/' at the end" : "");
}

static void name_case(const char *name, const char *made, const char *looked_up) {
    const int ret = open_create(made);
    PRINTF(ret, "create of %s", name);
    SceIoStat stat;
    PRINTF(sceIoGetstat(looked_up, &stat), "getstat of %s without it", name);
    sceIoRemove(made);
    sceIoRemove(looked_up);
}

static void clean(void) {
    sceIoRemove(DIR_PATH "/f");
    sceIoRemove(DIR_PATH "/sub/f");
    sceIoRmdir(DIR_PATH "/sub");
    sceIoRmdir(DIR_PATH);
}

int main(void) {
    clean();
    sceIoMkdir("ux0:data/vita-autotests", 0777);
    sceIoMkdir(DIR_PATH, 0777);

    length_case("259 characters", DIR_PATH "/", 259);
    length_case("260 characters", DIR_PATH "/", 260);
    length_case("259 characters with a '/' after the colon", "ux0:/data/vita-autotests/io_path_limits/", 259);
    length_case("260 characters with a '/' after the colon", "ux0:/data/vita-autotests/io_path_limits/", 260);
    make_path("ux0:/data/vita-autotests/io_path_limits/", 0x3FF, 'a');
    stat_case("0x3FF characters with a '/' after the colon", path);

    two_byte_case("259 two byte characters", DIR_PATH "/");
    two_byte_case("259 two byte characters with a '/' after the colon", "ux0:/data/vita-autotests/io_path_limits/");

    length_case("a name of 255 characters under ux0:", "ux0:vita_autotests_", 259);
    length_case("a name of 256 characters under ux0:", "ux0:vita_autotests_", 260);

    make_path("", 30, 'd');
    sceClibStrncpy(path + 30, ":x", 3);
    stat_case("a device name of 30 characters", path);
    make_path("", 31, 'd');
    sceClibStrncpy(path + 31, ":x", 3);
    stat_case("a device name of 31 characters", path);

    components("ux0:missing", 2, 0);
    components("ux0:missing", 10, 0);
    components("ux0:missing", 11, 0);
    components("ux0:missing", 12, 0);
    components("ux0:missing", 15, 0);
    components("ux0:missing", 16, 0);
    components("ux0:missing", 11, 1);
    components("ux0:missing", 16, 1);
    components("ux0:/missing", 2, 0);
    components("ux0:/missing", 10, 0);
    components("ux0:/missing", 11, 0);
    components("ux0:/missing", 12, 0);
    components("ux0:/missing", 15, 0);
    components("ux0:/missing", 16, 0);
    components("ux0:/missing", 11, 1);
    components("ux0:/missing", 16, 1);

    name_case("a dot at the end", DIR_PATH "/f.", DIR_PATH "/f");
    name_case("a space at the end", DIR_PATH "/f ", DIR_PATH "/f");
    name_case("two dots at the end", DIR_PATH "/f..", DIR_PATH "/f");
    stat_case("a name with ':'", DIR_PATH "/a:b");
    stat_case("a name with '*'", DIR_PATH "/a*b");
    stat_case("a name with '?'", DIR_PATH "/a?b");
    stat_case("a name with '\"'", DIR_PATH "/a\"b");
    stat_case("a name with '<'", DIR_PATH "/a<b");
    stat_case("a name with '|'", DIR_PATH "/a|b");
    stat_case("a name with a control character", DIR_PATH "/a\x01" "b");
    sceIoMkdir(DIR_PATH "/sub", 0777);
    open_create(DIR_PATH "/sub/f");
    stat_case("an existing file named with a backslash as the separator", DIR_PATH "/sub\\f");
    sceIoRemove(DIR_PATH "/sub/f");
    sceIoRmdir(DIR_PATH "/sub");

    clean();
    test_exit();
    return 0;
}
