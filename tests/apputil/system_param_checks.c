// The order and the limits of the system parameter calls of sceAppUtil. The cases:
// - sceAppUtilSystemParamGetInt and sceAppUtilSystemParamGetString before sceAppUtilInit, with a valid
//   and an unknown ID
// - sceAppUtilSystemParamGetInt after the init for the IDs 0 to 13, an ID of 0x7FFFFFFF, and with a
//   NULL pointer for a valid and an unknown ID
// - sceAppUtilSystemParamGetString with a buffer size just below and at each limit of the IDs 3, 8, 10
//   and 100, an unknown ID, an ID of the int calls, size 0 and a NULL buffer
//
// On a PS Vita TV on firmware 3.65 both calls give 0x80100601 before the init, even for an
// unknown ID. After it, the IDs 1, 2, 4, 5, 6 and 7 give 0 with a language of at most 19, an
// enter button of 0 or 1, a date format of at most 2 and a time format of at most 1. The IDs 9,
// 11 and 12 also give 0. The IDs 0, 3, 8, 10, 13 and 0x7FFFFFFF give 0x80100600, and so does a
// NULL pointer with any ID. The user name, ID 3, needs a buffer of 17 and gives 0 with a name of
// at most 16 characters, and a buffer of 16 or 0 gives 0x80100600. ID 8 gives 0x80100600 with
// size 2 and 0 with size 3, and ID 10 gives 0x80100600 with size 16 and 0 with size 17, both with
// a name of at most 16 characters. ID 100 gives 0x80100600 for sizes 255 and 256, and so do an
// unknown ID, an ID of the int calls and a NULL buffer. Only relations are printed for the
// values, since they are settings.
#include <psp2/apputil.h>
#include <psp2/kernel/clib.h>
#include <psp2/system_param.h>

#include "test.h"

#define NO_VALUE 0x55555555

static int get_int(unsigned int id) {
    int value = NO_VALUE;
    return sceAppUtilSystemParamGetInt(id, &value);
}

// Prints the result of a valid ID and whether its value is in range
static void value_case(unsigned int id, const char *name, int max) {
    int value = NO_VALUE;
    const int ret = sceAppUtilSystemParamGetInt(id, &value);
    PRINTF(ret, "get the %s", name);
    if (max >= 0)
        PRINTF(value >= 0 && value <= max, "the %s is in range", name);
}

static void string_case(unsigned int id, SceSize size) {
    SceChar8 buf[300];
    sceClibMemset(buf, 0x55, sizeof(buf));
    const int ret = sceAppUtilSystemParamGetString(id, buf, size);
    PRINTF(ret, "get the string of ID %u with size %u", id, (unsigned)size);
    if (ret == 0)
        PRINTF(sceClibStrnlen((const char *)buf, sizeof(buf)) <= 16, "its name is at most 16 characters");
}

int main(void) {
    SceChar8 buf[300];
    PRINT("get an int before init", get_int(SCE_SYSTEM_PARAM_ID_LANG));
    PRINT("get an unknown int before init", get_int(0));
    PRINT("get a string before init", sceAppUtilSystemParamGetString(SCE_SYSTEM_PARAM_ID_USERNAME, buf, sizeof(buf)));
    PRINT("get an unknown string before init", sceAppUtilSystemParamGetString(0, buf, sizeof(buf)));

    SceAppUtilInitParam init;
    SceAppUtilBootParam boot;
    sceClibMemset(&init, 0, sizeof(init));
    sceClibMemset(&boot, 0, sizeof(boot));
    PRINT("init", sceAppUtilInit(&init, &boot));

    value_case(1, "language", 19);
    value_case(2, "enter button", 1);
    value_case(4, "date format", 2);
    value_case(5, "time format", 1);
    value_case(6, "time zone", -1);
    value_case(7, "daylight savings", -1);
    static const unsigned int others[] = { 0, 3, 8, 9, 10, 11, 12, 13, 0x7FFFFFFF };
    for (unsigned int i = 0; i < sizeof(others) / sizeof(others[0]); i++)
        PRINTF(get_int(others[i]), "get ID %u", others[i]);
    PRINT("get the language into a NULL pointer", sceAppUtilSystemParamGetInt(1, NULL));
    PRINT("get an unknown ID into a NULL pointer", sceAppUtilSystemParamGetInt(0, NULL));

    string_case(3, 16);
    string_case(3, 17);
    string_case(3, 0);
    string_case(8, 2);
    string_case(8, 3);
    string_case(10, 16);
    string_case(10, 17);
    string_case(100, 255);
    string_case(100, 256);
    string_case(1, 64);
    string_case(0, 64);
    PRINT("get the user name into a NULL buffer", sceAppUtilSystemParamGetString(3, NULL, 17));

    PRINT("shutdown", sceAppUtilShutdown());
    test_exit();
    return 0;
}
