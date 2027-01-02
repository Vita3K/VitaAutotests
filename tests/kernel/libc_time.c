// sceKernelLibcGmtime_r, sceKernelLibcLocaltime_r and sceKernelLibcMktime. Every tm is filled with
// 0x7777 first, and the test prints its nine fields and the two words after them.
//
// On a PS Vita TV on firmware 3.65 these keep the full year in tm_year, 1970 and not 70, and count
// on the proleptic Gregorian calendar, so 100-01-01 is a Friday. Gmtime_r and Localtime_r return 0,
// and do nothing with a NULL time or tm. Mktime takes the date as UTC whatever tm_isdst holds,
// carries fields out of their range into the others, and writes the date back normalized with the
// weekday, the day of the year and tm_isdst 0. It returns 0, gives the low 32 bits of the time, so
// 2106-02-07 06:28:16 gives 0, and fills the 8 bytes its third argument points to with zeros. A
// NULL tm fails with 0x80020005, and a date tens of thousands of years ahead fails too, so none is
// here. Only the fields of Localtime_r that no time zone changes print.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>

#include "test.h"

// vitasdk has stubs for these but no prototypes
int sceKernelLibcGmtime_r(const SceKernelTime *t, int *tm);
int sceKernelLibcLocaltime_r(const SceKernelTime *t, int *tm);
int sceKernelLibcMktime(int *tm, SceKernelTime *t, unsigned int *t64);

static char text[96];

static void fill(int *tm) {
    for (int i = 0; i < 12; i++)
        tm[i] = 0x7777;
}

static void show_tm(const char *what, const int *tm) {
    sceClibSnprintf(text, sizeof(text), "%d %d %d %d %d %d %d %d %d | %x %x", tm[0], tm[1], tm[2], tm[3], tm[4], tm[5], tm[6], tm[7], tm[8], tm[9], tm[10]);
    PRINTF(0, "%s: [%s]", what, text);
}

static void gmtime_case(SceKernelTime t) {
    int tm[12];
    fill(tm);
    PRINTF(sceKernelLibcGmtime_r(&t, tm), "gmtime %u", t);
    sceClibSnprintf(text, sizeof(text), "gmtime %u", t);
    show_tm(text, tm);
}

static void mktime_case(const char *what, int sec, int min, int hour, int mday, int mon, int year, int isdst) {
    int tm[12];
    fill(tm);
    tm[0] = sec, tm[1] = min, tm[2] = hour, tm[3] = mday, tm[4] = mon, tm[5] = year, tm[8] = isdst;
    SceKernelTime t = 0x7777;
    unsigned int t64[3] = { 0x7777, 0x7777, 0x7777 };
    PRINTF(sceKernelLibcMktime(tm, &t, t64), "mktime %s", what);
    PRINTF(t, "mktime %s: time", what);
    PRINTF(t64[0], "mktime %s: third argument word 0", what);
    PRINTF(t64[1], "mktime %s: third argument word 1", what);
    PRINTF(t64[2], "mktime %s: third argument word 2", what);
    show_tm(what, tm);
}

int main(void) {
    gmtime_case(0);
    gmtime_case(86399);
    gmtime_case(951782400);
    gmtime_case(1718454896);
    gmtime_case(2147483647U);
    gmtime_case(2147483648U);
    gmtime_case(4102444800U);
    gmtime_case(0xFFFFFFFFU);

    int tm[12];
    SceKernelTime t = 1718454896U; // 2024-06-15 12:34:56 UTC
    fill(tm);
    PRINT("localtime 2024-06-15 12:34:56", sceKernelLibcLocaltime_r(&t, tm));
    PRINTF(tm[5], "localtime 2024-06-15 12:34:56: tm_year");
    PRINTF(tm[4], "localtime 2024-06-15 12:34:56: tm_mon");
    PRINTF(tm[0] == 56, "localtime 2024-06-15 12:34:56: tm_sec is 56");
    PRINTF(tm[9], "localtime 2024-06-15 12:34:56: word 9");

    mktime_case("2024-06-15 12:34:56", 56, 34, 12, 15, 5, 2024, 0);
    mktime_case("2024-06-15 12:34:56 isdst 1", 56, 34, 12, 15, 5, 2024, 1);
    mktime_case("2024-06-15 12:34:56 isdst -1", 56, 34, 12, 15, 5, 2024, -1);
    mktime_case("1970-01-01", 0, 0, 0, 1, 0, 1970, 0);
    mktime_case("1969-12-31 23:59:59", 59, 59, 23, 31, 11, 1969, 0);
    mktime_case("2106-02-07 06:28:16", 16, 28, 6, 7, 1, 2106, 0);
    mktime_case("2200-01-01", 0, 0, 0, 1, 0, 2200, 0);
    mktime_case("0100-01-01", 0, 0, 0, 1, 0, 100, 0);
    mktime_case("1999-14-00 00:00:61", 61, 0, 0, 0, 13, 99, 0);
    mktime_case("2024-00-00 -1:-1:-1", -1, -1, -1, 0, 0, 2024, 0);
    mktime_case("2024-02-30", 0, 0, 0, 30, 1, 2024, 0);
    mktime_case("2023-25-01", 0, 0, 0, 1, 25, 2023, 0);
    mktime_case("2024-01-400", 0, 0, 0, 400, 0, 2024, 0);

    fill(tm);
    PRINT("mktime with a NULL tm", sceKernelLibcMktime(NULL, &t, NULL));
    PRINT("gmtime with a NULL tm", sceKernelLibcGmtime_r(&t, NULL));
    PRINT("gmtime with a NULL time", sceKernelLibcGmtime_r(NULL, tm));
    PRINT("localtime with a NULL tm", sceKernelLibcLocaltime_r(&t, NULL));
    PRINT("localtime with a NULL time", sceKernelLibcLocaltime_r(NULL, tm));

    test_exit();
    return 0;
}
