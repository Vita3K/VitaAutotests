// What counts as a component in the limit of 10 components after the colon, which devices and
// lengths the limit applies to, and the length limit of a name on app0:. The paths all start with
// "ux0:missing" or another missing name, so a call that passes the limit gives 0x80010002. The cases:
// - "." components between the others, ".." components that take back what came before, doubled
//   slashes, and ".." with nothing before it
// - 30 pairs of "a/.." before a missing name, so a path with many components counts only 1
// - 10 and 11 components on an unknown device, on app0: and on ux0:/
// - app0:/ followed by 199 and by 200 characters
//
// On a PS Vita TV on firmware 3.65 a "." component is not counted, a ".." component takes back the
// component before it and does nothing when there is none, and the count is read after the whole
// path is split. So ten components with a "." between each of them give 0x80010002 and eleven give
// 0x80010016. Eleven components and then a ".." end with a count of 10 and so do twelve components
// and then two "..", and both give 0x80010002, while eleven components alone give 0x80010016. Ten
// pairs of "a" and ".." after the first component count 1 and give 0x80010002. Doubled slashes
// count as one, so ten components give 0x80010002 and eleven give 0x80010016. A path of 30 "a/.."
// pairs and a missing name counts 1 and gives 0x80010002, and so does a ".." in front of the
// missing name. An unknown device gives 0x80010013 with 10 and with 11 components, so the device
// lookup comes before the component count. app0: has the same limit, so 11 components give
// 0x80010016 and 10 give 0x80010002. app0:/ followed by 199 characters gives 0x80010002 and
// followed by 200 gives 0x8001005B, while ux0:/ followed by 200 characters, a path of 205
// characters, gives 0x80010002.
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>

#include "test.h"

static char path[0x400];
static int len;

static void start(const char *head) {
    len = sceClibSnprintf(path, sizeof(path), "%s", head);
}

static void add(const char *text, int times) {
    for (int i = 0; i < times; i++) {
        const int part = sceClibSnprintf(path + len, sizeof(path) - len, "%s", text);
        len += part;
    }
}

static void print_stat(const char *name) {
    SceIoStat stat;
    PRINTF(sceIoGetstat(path, &stat), "getstat of %s", name);
}

int main(void) {
    // Ten components with a dot between each of them, then eleven
    start("ux0:missing");
    add("/./a", 9);
    print_stat("10 components with a dot between them");
    start("ux0:missing");
    add("/./a", 10);
    print_stat("11 components with a dot between them");
    start("ux0:missing");
    add("/a/.", 10);
    print_stat("11 components with a dot after each");

    // Names taken back by ".."
    start("ux0:missing");
    add("/a", 10);
    add("/..", 1);
    print_stat("11 components and then a '..'");
    start("ux0:missing");
    add("/a", 11);
    add("/..", 2);
    print_stat("12 components and then two '..'");
    start("ux0:missing");
    add("/a", 10);
    print_stat("11 components");
    start("ux0:missing");
    add("/a/..", 10);
    print_stat("10 pairs of a name and '..' after the first component");
    start("ux0:");
    add("a/../", 30);
    add("missing", 1);
    print_stat("30 pairs of a name and '..' and a missing name");
    start("ux0:../missing");
    print_stat("a '..' with nothing before it and a missing name");

    // Doubled slashes
    start("ux0:missing");
    add("//a", 9);
    print_stat("10 components with doubled slashes");
    start("ux0:missing");
    add("//a", 10);
    print_stat("11 components with doubled slashes");

    // Other devices
    start("zzz0:a");
    add("/a", 9);
    print_stat("10 components on an unknown device");
    start("zzz0:a");
    add("/a", 10);
    print_stat("11 components on an unknown device");
    start("app0:missing");
    add("/a", 9);
    print_stat("10 components on app0:");
    start("app0:missing");
    add("/a", 10);
    print_stat("11 components on app0:");

    // The length limit of app0: is 200 characters after the colon
    start("app0:/");
    add("a", 199);
    print_stat("app0:/ and 199 characters");
    start("app0:/");
    add("a", 200);
    print_stat("app0:/ and 200 characters");
    start("ux0:/");
    add("a", 200);
    print_stat("ux0:/ and 200 characters");

    test_exit();
    return 0;
}
