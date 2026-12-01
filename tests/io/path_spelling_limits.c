// How the length limit of a path counts a path that has doubled separators, two byte characters,
// no device, or bytes that are not valid UTF-8. Every path names a missing entry inside one
// directory below ux0:data/vita-autotests, so a path that passes every check gives 0x80010002 from
// sceIoGetstat. Each case prints the length of the path in code points and in bytes, and the result
// of sceIoGetstat. The cases:
// - 259 code points with a '/' after the colon, and the same path with one '/' inside it doubled,
//   so 260 bytes that are 259 once the separators are collapsed
// - 258 code points with one '/' inside doubled, and 260 code points with no doubled separator
// - 259 code points where the missing name is made of the two byte character U+00E9, so the path
//   is well over 259 bytes
// - app0:/ followed by 199 code points in ten names of two byte characters, so over 199 bytes, and
//   the same followed by 200 code points
// - 259 and 260 code points with no colon at all, so a path with no device
// - a name with a stray 0x80 byte, and a name that ends in the lead byte 0xC3 of a two byte
//   character that is cut short, both printed with their length in bytes only
//
// On a PS Vita TV on firmware 3.65 the length limits count code points of the path after its
// separators are collapsed: 259 code points pass also with a doubled '/' and with two byte
// characters, 260 give 0x8001005B, and app0: takes 199 code points after "app0:/" whatever their
// byte length and refuses 200 with 0x8001005B. A path with no colon gives 0x80010016 also at 260
// code points, so the device check comes before the length check. A name with a stray 0x80 byte
// or a truncated 0xC3 at its end gives 0x80010016.
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>

#include "test.h"

#define DIR_NAME "io_path_spelling_limits"
#define DIR_PATH "ux0:data/vita-autotests/" DIR_NAME
#define SLASH_HEAD "ux0:/data/vita-autotests/" DIR_NAME "/"
#define DOUBLED_HEAD "ux0:/data//vita-autotests/" DIR_NAME "/"
#define NO_DEVICE_HEAD "data/vita-autotests/" DIR_NAME "/"

static char path[0x400];
static int len;
static int points;

static void start(const char *head) {
    len = sceClibSnprintf(path, sizeof(path), "%s", head);
    // The heads are ASCII, apart from the doubled '/' they count one code point per byte
    points = len;
}

static void add_ascii(char c, int times) {
    for (int i = 0; i < times; i++)
        path[len++] = c;
    points += times;
    path[len] = '\0';
}

// Adds U+00E9, which is two bytes in UTF-8
static void add_two_byte(int times) {
    for (int i = 0; i < times; i++) {
        path[len++] = (char)0xC3;
        path[len++] = (char)0xA9;
    }
    points += times;
    path[len] = '\0';
}

static void print_lengths(const char *name, int code_points) {
    PRINTF(code_points, "%s: code points", name);
    PRINTF(len, "%s: bytes", name);
}

static void print_stat(const char *name) {
    SceIoStat stat;
    PRINTF(sceIoGetstat(path, &stat), "%s: getstat", name);
}

static void ascii_case(const char *name, const char *head, int head_points, int total) {
    start(head);
    points = head_points;
    add_ascii('a', total - points);
    print_lengths(name, points);
    print_stat(name);
}

// app0:/ and then ten names of U+00E9 split by '/', with code points in all after "app0:/"
static void app0_case(const char *name, int code_points) {
    start("app0:/");
    int left = code_points;
    for (int i = 0; i < 9; i++) {
        add_two_byte(19);
        add_ascii('/', 1);
        left -= 20;
    }
    add_two_byte(left < 19 ? left : 19);
    if (left > 19)
        add_ascii('a', left - 19);
    PRINTF(points - 6, "%s: code points after app0:/", name);
    PRINTF(len - 6, "%s: bytes after app0:/", name);
    print_stat(name);
}

static void bytes_case(const char *name, const char *text) {
    start(SLASH_HEAD);
    len += sceClibSnprintf(path + len, sizeof(path) - len, "%s", text);
    PRINTF(len, "%s: bytes", name);
    print_stat(name);
}

int main(void) {
    sceIoMkdir("ux0:data/vita-autotests", 0777);
    sceIoRmdir(DIR_PATH);
    sceIoMkdir(DIR_PATH, 0777);

    const int slash_head = sizeof(SLASH_HEAD) - 1;
    // The doubled '/' counts once after the collapse, so one code point less than its bytes
    const int doubled_head = sizeof(DOUBLED_HEAD) - 2;
    const int no_device_head = sizeof(NO_DEVICE_HEAD) - 1;

    // Doubled separators against the limit of 259 code points
    ascii_case("259 code points", SLASH_HEAD, slash_head, 259);
    ascii_case("259 code points with a doubled '/'", DOUBLED_HEAD, doubled_head, 259);
    ascii_case("258 code points with a doubled '/'", DOUBLED_HEAD, doubled_head, 258);
    ascii_case("260 code points", SLASH_HEAD, slash_head, 260);

    // Two byte characters on ux0: and on app0:
    start(SLASH_HEAD);
    add_two_byte(259 - points);
    print_lengths("259 code points of two byte characters", points);
    print_stat("259 code points of two byte characters");
    app0_case("app0:/ and 199 code points of two byte characters", 199);
    app0_case("app0:/ and 200 code points of two byte characters", 200);

    // No device
    ascii_case("259 code points with no colon", NO_DEVICE_HEAD, no_device_head, 259);
    ascii_case("260 code points with no colon", NO_DEVICE_HEAD, no_device_head, 260);

    // Bytes that are not valid UTF-8
    bytes_case("a name with a stray 0x80 byte", "a\x80" "b");
    bytes_case("a name that ends in 0xC3", "a\xC3");

    sceIoRmdir(DIR_PATH);
    test_exit();
    return 0;
}
