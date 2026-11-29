// Paths that name an entry with other letter case, a seek on a directory descriptor, and the
// directory and file calls on paths with spaces in front. Everything happens in IO_DIR.
//
// On a PS Vita TV on firmware 3.65 names are found whatever their case: a differently cased name
// of a directory is a directory, of a file a file, and an exclusive create of it finds the file. A
// seek on a directory descriptor gives 0x80010009 whatever its whence and offset, and the directory
// and file calls skip the spaces in front of a path.
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>

#include "test.h"

#define IO_DIR "ux0:data/vita-autotests/io"
#define CASE_DIR IO_DIR "/CaseDir"
#define CASE_FILE IO_DIR "/CaseFile.bin"
#define SPACED_DIR IO_DIR "/spaced"

static int file_size(const char *path) {
    SceIoStat stat;
    const int ret = sceIoGetstat(path, &stat);
    return ret < 0 ? ret : (int)stat.st_size;
}

int main(void) {
    sceIoMkdir(IO_DIR, 0777);
    sceIoRmdir(CASE_DIR);
    sceIoRemove(CASE_FILE);
    sceIoRmdir(SPACED_DIR);

    PRINT("make CaseDir", sceIoMkdir(CASE_DIR, 0777));
    SceUID fd = sceIoOpen(CASE_FILE, SCE_O_WRONLY | SCE_O_CREAT, 0666);
    PRINT("create CaseFile.bin", test_created(fd));
    PRINT("write 4 bytes", sceIoWrite(fd, "abcd", 4));
    sceIoClose(fd);

    PRINT("open casedir as a file", sceIoOpen(IO_DIR "/casedir", SCE_O_RDONLY, 0));
    PRINT("open casefile.bin as a directory", sceIoDopen(IO_DIR "/casefile.bin"));
    PRINT("create casefile.bin with EXCL", sceIoOpen(IO_DIR "/casefile.bin", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_EXCL, 0666));
    fd = sceIoOpen(IO_DIR "/casefile.bin", SCE_O_RDONLY | SCE_O_CREAT, 0666);
    PRINT("open casefile.bin with CREAT", test_created(fd));
    char buf[8] = { 0 };
    PRINT("read from it", sceIoRead(fd, buf, sizeof(buf)));
    PRINTF(sceClibMemcmp(buf, "abcd", 4) == 0, "it is CaseFile.bin");
    sceIoClose(fd);
    PRINT("the size of CaseFile.bin", file_size(CASE_FILE));

    fd = sceIoDopen(CASE_DIR);
    PRINT("open CaseDir as a directory", test_created(fd));
    PRINT("seek on it with whence 0", (int)sceIoLseek(fd, 0, SCE_SEEK_SET));
    PRINT("seek on it with whence 3", (int)sceIoLseek(fd, 0, 3));
    PRINT("seek on it to -1", (int)sceIoLseek(fd, -1, SCE_SEEK_SET));
    sceIoDclose(fd);

    PRINT("make a directory with spaces in front", sceIoMkdir("  " SPACED_DIR, 0777));
    SceIoStat stat;
    const int stat_result = sceIoGetstat(SPACED_DIR, &stat);
    PRINT("stat it without the spaces", stat_result);
    PRINTF(stat_result == 0 && SCE_S_ISDIR(stat.st_mode), "it is a directory");
    PRINT("remove it with spaces in front", sceIoRmdir("  " SPACED_DIR));
    PRINT("it is gone", file_size(SPACED_DIR));
    PRINT("rename the file with spaces in front", sceIoRename("  " CASE_FILE, "  " IO_DIR "/renamed.bin"));
    PRINT("the old name after it", file_size(CASE_FILE));
    PRINT("the new name's size", file_size(IO_DIR "/renamed.bin"));
    PRINT("remove it with spaces in front", sceIoRemove("  " IO_DIR "/renamed.bin"));
    PRINT("it is gone", file_size(IO_DIR "/renamed.bin"));

    PRINT("remove CaseDir", sceIoRmdir(CASE_DIR));
    test_exit();
    return 0;
}
