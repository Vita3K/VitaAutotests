// The limits of the two RFC formatters. The cases:
// - the zone argument at 1439, -1439, 1440, -1440, 0x7FFFFFFF and 0x80000000 minutes
// - tick 0 with zone 0, 1 and -1, so a sum that goes below 0001-01-01
// - the order of the checks, a NULL buffer against a zone that is out of range
// - a NULL tick, which formats the current time, checked by its length and its year
// - the fraction of the RFC 3339 text for microseconds 0 to 9, 9999, 10000, 19999 and 999999
// - a buffer written past the text
//
// On a PS Vita TV on firmware 3.65 a zone of 1439 or -1439 minutes works and is written as +23:59
// and -23:59 in RFC 3339 and +2359 and -2359 in RFC 2822, and the time moves by the zone. A zone of
// 1440 or more or of -1440 or less gives 0x80251000. A sum below tick 0 gives 0x80251000 too. Tick 0
// formats as 0001-01-01T00:00:00.00Z and as Mon, 01 Jan 0001 00:00:00 +0000. A NULL buffer gives
// 0x80251001 before the zone is looked at, and a bad zone gives 0x80251000 even with a NULL tick. A
// NULL tick formats the current time, as 23 characters of RFC 3339 and 31 of RFC 2822. The fraction is
// the microseconds divided by 10000 and cut, so 9999 gives .00, 10000 gives .01 and 999999 gives .99.
// The formatters write the text and its NUL and no more.
#include <psp2/rtc.h>

#include "test.h"

static char text[64];

static int format_3339(const SceRtcTick *tick, int zone) {
    sceClibMemset(text, 0x55, sizeof(text));
    return sceRtcFormatRFC3339(text, tick, zone);
}

static int format_2822(const SceRtcTick *tick, int zone) {
    sceClibMemset(text, 0x55, sizeof(text));
    return sceRtcFormatRFC2822(text, tick, zone);
}

// The year of the clock in UTC
static int current_year(void) {
    SceDateTime now;
    sceClibMemset(&now, 0, sizeof(now));
    sceRtcGetCurrentClock(&now, 0);
    return now.year;
}

// Prints the result and the text, which is only there when the call worked
static void print_text(int ret, const char *what) {
    if (ret == 0)
        PRINTF(ret, "%s: %.*s", what, (int)sizeof(text), text);
    else
        PRINTF(ret, "%s", what);
}

static void zone_case(const char *name, const SceRtcTick *tick, int zone) {
    char label[96];
    sceClibSnprintf(label, sizeof(label), "RFC 3339 of %s at zone %d", name, zone);
    print_text(format_3339(tick, zone), label);
    sceClibSnprintf(label, sizeof(label), "RFC 2822 of %s at zone %d", name, zone);
    print_text(format_2822(tick, zone), label);
}

static int digits(const char *s, int count) {
    int value = 0;
    for (int i = 0; i < count; i++) {
        if (s[i] < '0' || s[i] > '9')
            return -1;
        value = value * 10 + (s[i] - '0');
    }
    return value;
}

int main(void) {
    const SceDateTime base = { 2026, 10, 11, 12, 34, 56, 789012 };
    SceRtcTick tick = { 0 };
    PRINT("get the tick of the date", sceRtcGetTick(&base, &tick));
    static const int zones[] = { 1439, -1439, 1440, -1440, 0x7FFFFFFF, (int)0x80000000 };
    for (unsigned int i = 0; i < sizeof(zones) / sizeof(zones[0]); i++)
        zone_case("the date", &tick, zones[i]);

    // Tick 0
    SceRtcTick zero = { 0 };
    zone_case("tick 0", &zero, 0);
    zone_case("tick 0", &zero, 1);
    zone_case("tick 0", &zero, -1);

    // The order of the checks
    PRINT("RFC 3339 into a NULL buffer with a bad zone", sceRtcFormatRFC3339(NULL, &tick, 5000));
    PRINT("RFC 2822 into a NULL buffer with a bad zone", sceRtcFormatRFC2822(NULL, &tick, 5000));
    PRINT("RFC 2822 into a NULL buffer", sceRtcFormatRFC2822(NULL, &tick, 0));
    PRINT("RFC 3339 of tick 0 with a bad zone", format_3339(&zero, 5000));
    PRINT("RFC 2822 of tick 0 with a bad zone", format_2822(&zero, 5000));
    PRINT("RFC 3339 of a NULL tick with a bad zone", format_3339(NULL, 5000));
    PRINT("RFC 2822 of a NULL tick with a bad zone", format_2822(NULL, 5000));

    // A NULL tick is the current time, so its year is the year of the clock read before or after it
    int before = current_year();
    int ret = format_3339(NULL, 0);
    int length = sceClibStrnlen(text, sizeof(text));
    int year = digits(text, 4);
    int after = current_year();
    PRINT("RFC 3339 of a NULL tick", ret);
    PRINT("its length", length);
    PRINT("its year is the year of the clock", year == before || year == after);
    before = current_year();
    ret = format_2822(NULL, 0);
    length = sceClibStrnlen(text, sizeof(text));
    year = digits(text + 12, 4);
    after = current_year();
    PRINT("RFC 2822 of a NULL tick", ret);
    PRINT("its length", length);
    PRINT("its year is the year of the clock", year == before || year == after);

    // The fraction
    static const unsigned int micros[] = { 0, 1, 9, 9999, 10000, 19999, 999999 };
    for (unsigned int i = 0; i < sizeof(micros) / sizeof(micros[0]); i++) {
        SceDateTime date = { 2026, 10, 11, 12, 34, 56, micros[i] };
        SceRtcTick fraction = { 0 };
        PRINTF(sceRtcGetTick(&date, &fraction), "get the tick with microsecond %u", micros[i]);
        char label[64];
        sceClibSnprintf(label, sizeof(label), "RFC 3339 with microsecond %u", micros[i]);
        print_text(format_3339(&fraction, 0), label);
    }

    // Nothing is written past the NUL
    ret = format_3339(&tick, 0);
    length = sceClibStrnlen(text, sizeof(text));
    PRINT("RFC 3339 for the overrun check", ret);
    PRINT("the byte after the NUL is untouched", ret == 0 && length + 1 < (int)sizeof(text) && (unsigned char)text[length + 1] == 0x55);
    ret = format_2822(&tick, 0);
    length = sceClibStrnlen(text, sizeof(text));
    PRINT("RFC 2822 for the overrun check", ret);
    PRINT("the byte after the NUL is untouched", ret == 0 && length + 1 < (int)sizeof(text) && (unsigned char)text[length + 1] == 0x55);

    test_exit();
    return 0;
}
