// The text forms the two parsers take. The cases:
// - sceRtcParseRFC3339 with a lower case t and z, a fraction of one digit and of seven digits, a zone
//   of +99:99, zones with a missing digit or a dash, an invalid month and hour, a leap second, text
//   after the zone, a dot with no digit and leading blanks
// - sceRtcParseDateTime with the zones EST, -0500, +0530, GMT, UT and IST, the single letter zones
//   A, B, K, N, Z and J, a date with no weekday, the asctime order, years of two digits, no seconds,
//   full names and lower case
//
// On a PS Vita TV on firmware 3.65 sceRtcParseRFC3339 takes a lower case t and z, reads digits of
// the fraction up to the sixth as microseconds and ignores the later ones, so 1234567 gives
// 123456. It takes a zone of +99:99 as 99 hours and 99 minutes, so it subtracts 6039 minutes. A
// zone with a missing digit or a dash for the colon, a dot with no digit and leading blanks give
// 0x80251080. An invalid month gives 0x80251082 and hour 24 gives 0x80251084, the errors of the
// date check. Second 60 is taken, and text after the zone is ignored. sceRtcParseDateTime skips
// leading blanks and takes the date forms of RFC 2822 with a weekday, the asctime order, full or
// short names in any case, and a year of two digits as 2000 to 2049 and 1950 to 1999. A date with
// no weekday gives 0x80251080. A named zone is added as minutes to the time, so EST adds 5 hours,
// -0500 adds 5 hours, +0530 takes away 5 hours 30 minutes and IST takes away 2 hours. A time with
// no seconds is taken as second 0. Of the single letter zones A and N and Z leave the time, B
// takes away an hour, K takes away 10 hours and J gives 0x80251080.
#include <psp2/rtc.h>

#include "test.h"

static void print_date(const char *what, const SceDateTime *d) {
    PRINTF(0, "%s: %04u-%02u-%02u %02u:%02u:%02u.%06u", what, d->year, d->month, d->day, d->hour, d->minute, d->second, d->microsecond);
}

// Prints a tick as the date it is
static void print_tick(const char *what, const SceRtcTick *tick) {
    SceDateTime d = { 0 };
    const int ret = sceRtcSetTick(&d, tick);
    if (ret < 0) {
        PRINTF(ret, "%s: set the date from the tick", what);
        return;
    }
    print_date(what, &d);
}

static void rfc3339_case(const char *text) {
    SceRtcTick tick = { 0 };
    const int ret = sceRtcParseRFC3339(&tick, text);
    if (ret == 0)
        print_tick(text, &tick);
    else
        PRINTF(ret, "%s", text);
}

static void date_time_case(const char *text) {
    SceRtcTick tick = { 0 };
    const int ret = sceRtcParseDateTime(&tick, text);
    if (ret == 0)
        print_tick(text, &tick);
    else
        PRINTF(ret, "%s", text);
}

int main(void) {
    static const char *const rfc3339[] = {
        "2026-10-11t12:34:56.5z",
        "2026-10-11T12:34:56.1234567Z",
        "2026-10-11T12:34:56+99:99",
        "2026-10-11T12:34:56+1:00",
        "2026-10-11T12:34:56+01-00",
        "2026-13-11T12:34:56Z",
        "2026-10-11T24:00:00Z",
        "2026-10-11T12:34:56Zjunk",
        "2026-10-11T12:34:56.",
    };
    for (unsigned int i = 0; i < sizeof(rfc3339) / sizeof(rfc3339[0]); i++)
        rfc3339_case(rfc3339[i]);
    SceRtcTick leap = { 0 };
    PRINT("a leap second", sceRtcParseRFC3339(&leap, "2026-12-31T23:59:60Z"));

    // Leading blanks are skipped by the date and time parser only
    SceRtcTick blanks = { 0 };
    PRINT("RFC 3339 with leading blanks", sceRtcParseRFC3339(&blanks, " \t2026-10-11T12:34:56Z"));
    const int blanks_ret = sceRtcParseDateTime(&blanks, " \t2026-10-11T12:34:56Z");
    PRINT("date and time with leading blanks", blanks_ret);
    if (blanks_ret == 0)
        print_tick("date and time with leading blanks gives", &blanks);

    static const char *const date_time[] = {
        "Sun, 11 Oct 2026 12:34:56 EST",
        "Sun, 11 Oct 2026 12:34:56 -0500",
        "Sun, 11 Oct 2026 12:34:56 +0530",
        "Sun, 11 Oct 2026 12:34:56 GMT",
        "Sun, 11 Oct 2026 12:34:56 UT",
        "Sun, 11 Oct 2026 12:34:56 IST",
        "Sun, 11 Oct 2026 12:34:56 A",
        "Sun, 11 Oct 2026 12:34:56 B",
        "Sun, 11 Oct 2026 12:34:56 K",
        "Sun, 11 Oct 2026 12:34:56 N",
        "Sun, 11 Oct 2026 12:34:56 Z",
        "Sun, 11 Oct 2026 12:34:56 J",
        "11 Oct 2026 12:34:56 GMT",
        "Sun Oct 11 12:34:56 2026",
        "Sun, 11 Oct 26 12:34:56 GMT",
        "Mon, 11 Oct 99 12:34:56 GMT",
        "Wed, 11 Oct 50 12:34:56 GMT",
        "Sun, 11 Oct 2026 12:34 GMT",
        "Sunday, 11 October 2026 12:34:56 GMT",
        "sun, 11 oct 2026 12:34:56 gmt",
    };
    for (unsigned int i = 0; i < sizeof(date_time) / sizeof(date_time[0]); i++)
        date_time_case(date_time[i]);

    test_exit();
    return 0;
}
