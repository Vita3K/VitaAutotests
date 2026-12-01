// Opening one file through paths with "." and ".." names, doubled and tripled slashes, a slash right
// after the device, backslashes, ".." past the root of ux0: in front of the file's path, and a "/",
// "/." or "/.." after the file name.
//
// On a PS Vita TV on firmware 3.65 every spelling of the path finds the file, a ".." past the root of
// ux0: is dropped so the path still finds the file, a "/" or "/." after the file name still finds
// the file, and a "/.." after it names the directory, which an open to read refuses with
// 0x80010015.
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>

#include "test.h"

#define BASE_DIR "ux0:data/vita-autotests/io_path_normalize"
#define SUB_DIR BASE_DIR "/subdir"
#define FILE_PATH BASE_DIR "/norm.txt"

static void check_open(const char *label, const char *path) {
    const SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    PRINTF(test_created(fd), "%s: %s", label, path);
    if (fd >= 0)
        sceIoClose(fd);
}

static void clean(void) {
    sceIoRemove(FILE_PATH);
    sceIoRmdir(SUB_DIR);
    sceIoRmdir(BASE_DIR);
}

int main(void) {
    clean();
    sceIoMkdir("ux0:data/vita-autotests", 0777);
    sceIoMkdir(BASE_DIR, 0777);
    sceIoMkdir(SUB_DIR, 0777);
    const SceUID fd = sceIoOpen(FILE_PATH, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    sceIoWrite(fd, "test", 4);
    sceIoClose(fd);

    // Dot and dot dot names
    check_open("exact", FILE_PATH);
    check_open("single dot", BASE_DIR "/./norm.txt");
    check_open("double dot", SUB_DIR "/../norm.txt");
    check_open("nested dot dot", SUB_DIR "/./.././norm.txt");

    // Runs of slashes
    check_open("double slash", BASE_DIR "//norm.txt");
    check_open("triple slash", BASE_DIR "///norm.txt");
    check_open("slash after device", "ux0://data/vita-autotests/io_path_normalize/norm.txt");

    // Backslashes
    check_open("backslash separator", BASE_DIR "\\norm.txt");
    check_open("backslash dot dot", SUB_DIR "\\..\\norm.txt");

    // Dot dot past the root of the device
    check_open("escape ux0 root", "ux0:../data/vita-autotests/io_path_normalize/norm.txt");
    check_open("escape ux0 deep", "ux0:../../../../data/vita-autotests/io_path_normalize/norm.txt");

    // A separator and a dot name after the file name
    check_open("file with a trailing slash", FILE_PATH "/");
    check_open("file with a trailing dot", FILE_PATH "/.");
    check_open("file with a trailing dot dot", FILE_PATH "/..");

    clean();
    test_exit();
    return 0;
}
