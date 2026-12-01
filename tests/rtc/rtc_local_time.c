// The zone argument of the clock calls and the local time conversions. The cases:
// - sceRtcGetCurrentClock with 0, 60, 1439 and -1439 minutes, and with 100000, -100000 and 0x7FFFFFFF
//   minutes, checked against the current tick read before and after
// - the local time clock, the conversions of the current tick to local time and back, and what the two
//   local time formatters write, all against the zone sum the conversions apply
// - the conversions with a NULL pointer, and of tick 0
//
// On a PS Vita TV on firmware 3.65 the zone argument of sceRtcGetCurrentClock counts minutes, so
// 60 gives a date one hour after the one of 0, and 1439, -1439, 100000, -100000 and 0x7FFFFFFF all
// give 0 since the argument isn't range checked. The conversions add the one zone sum in minutes that
// the local time clock uses, with no clamp and no range check, so the difference is a whole number of
// minutes, the conversion back undoes it, and tick 0 is shifted by the same amount and wraps like a
// 64 bit sum. The two local time formatters write the same text as the plain formatters given that
// sum as the zone. A NULL pointer in either place of a conversion gives 0x80251001. Only relations
// are printed, since the sum is a setting of the console.
#include <psp2/rtc.h>

#include "test.h"

#define MINUTE_US 60000000LL

static SceUInt64 date_tick(const SceDateTime *date) {
    SceRtcTick tick = { 0 };
    if (sceRtcGetTick(date, &tick) < 0)
        return 0;
    return tick.tick;
}

// Reads the clock with the zone, between two reads of the current tick, and prints how the clock
// relates to the zone
static void clock_case(int zone) {
    SceRtcTick before = { 0 }, after = { 0 };
    SceDateTime date = { 0 };
    const int ret_before = sceRtcGetCurrentTick(&before);
    const int ret = sceRtcGetCurrentClock(&date, zone);
    const int ret_after = sceRtcGetCurrentTick(&after);
    const SceUInt64 tick = date_tick(&date);
    const long long shifted = (long long)tick - (long long)zone * MINUTE_US;
    PRINTF(ret_before | ret_after, "ticks around the clock of zone %d", zone);
    PRINTF(ret, "clock of zone %d", zone);
    // 0x7FFFFFFF minutes is only checked for the result
    if (zone != 0x7FFFFFFF)
        PRINTF(shifted >= (long long)before.tick && shifted <= (long long)after.tick, "clock of zone %d is the current time shifted by it", zone);
}

static int same_text(const char *a, const char *b) {
    return sceClibStrcmp(a, b) == 0;
}

int main(void) {
    static const int zones[] = { 0, 60, 1439, -1439, 100000, -100000, 0x7FFFFFFF };
    for (unsigned int i = 0; i < sizeof(zones) / sizeof(zones[0]); i++)
        clock_case(zones[i]);

    // The zone sum, read from the conversion of the current tick
    SceRtcTick before = { 0 }, now = { 0 }, after = { 0 };
    SceRtcTick local = { 0 }, back = { 0 };
    SceDateTime local_clock = { 0 };
    sceRtcGetCurrentTick(&before);
    sceRtcGetCurrentTick(&now);
    const int local_ret = sceRtcConvertUtcToLocalTime(&now, &local);
    const int back_ret = sceRtcConvertLocalTimeToUtc(&local, &back);
    const int clock_ret = sceRtcGetCurrentClockLocalTime(&local_clock);
    sceRtcGetCurrentTick(&after);
    const long long delta = (long long)local.tick - (long long)now.tick;
    const int delta_minutes = (int)(delta / MINUTE_US);
    const long long clock_shifted = (long long)date_tick(&local_clock) - delta;
    PRINT("convert the current tick to local time", local_ret);
    PRINT("convert it back", back_ret);
    PRINT("the local time clock", clock_ret);
    PRINT("the shift is a whole number of minutes", delta % MINUTE_US == 0);
    PRINT("the shift is at most the largest zone plus summer time", delta <= (1439 + 1440) * MINUTE_US && delta >= -(1439 + 1440) * MINUTE_US);
    PRINT("converting back gives the same tick", back.tick == now.tick);
    PRINT("the local time clock is the current time shifted by it", clock_shifted >= (long long)before.tick && clock_shifted <= (long long)after.tick);

    SceRtcTick zone_before = { 0 }, zone_after = { 0 };
    SceDateTime zone_clock = { 0 };
    sceRtcGetCurrentTick(&zone_before);
    const int zone_clock_ret = sceRtcGetCurrentClock(&zone_clock, delta_minutes);
    sceRtcGetCurrentTick(&zone_after);
    const long long zone_shifted = (long long)date_tick(&zone_clock) - delta;
    PRINT("the clock of the shift as the zone", zone_clock_ret);
    PRINT("it is the current time shifted by it", zone_shifted >= (long long)zone_before.tick && zone_shifted <= (long long)zone_after.tick);

    // The local time formatters against the plain ones with the sum as the zone
    char local_text[64], zone_text[64];
    sceClibMemset(local_text, 0, sizeof(local_text));
    sceClibMemset(zone_text, 0, sizeof(zone_text));
    int local_format = sceRtcFormatRFC3339LocalTime(local_text, &now);
    int zone_format = sceRtcFormatRFC3339(zone_text, &now, delta_minutes);
    PRINT("RFC 3339 local time and zone results are equal", local_format == zone_format);
    PRINT("RFC 3339 local time and zone texts are equal", local_format == 0 && zone_format == 0 && same_text(local_text, zone_text));
    sceClibMemset(local_text, 0, sizeof(local_text));
    sceClibMemset(zone_text, 0, sizeof(zone_text));
    local_format = sceRtcFormatRFC2822LocalTime(local_text, &now);
    zone_format = sceRtcFormatRFC2822(zone_text, &now, delta_minutes);
    PRINT("RFC 2822 local time and zone results are equal", local_format == zone_format);
    PRINT("RFC 2822 local time and zone texts are equal", local_format == 0 && zone_format == 0 && same_text(local_text, zone_text));

    // Tick 0 has no clamp
    SceRtcTick zero = { 0 }, zero_local = { 0xDEAD }, zero_back = { 0xDEAD };
    PRINT("convert tick 0 to local time", sceRtcConvertUtcToLocalTime(&zero, &zero_local));
    PRINT("it is shifted by the same amount", zero_local.tick == (SceUInt64)delta);
    PRINT("convert tick 0 from local time", sceRtcConvertLocalTimeToUtc(&zero, &zero_back));
    PRINT("it is shifted by the same amount the other way", zero_back.tick == (SceUInt64)(-delta));

    // NULL pointers last
    SceRtcTick out = { 0xDEAD };
    PRINT("convert a NULL tick to local time", sceRtcConvertUtcToLocalTime(NULL, &out));
    PRINT("convert to a NULL local tick", sceRtcConvertUtcToLocalTime(&now, NULL));
    PRINT("convert two NULL ticks to local time", sceRtcConvertUtcToLocalTime(NULL, NULL));
    PRINT("convert a NULL tick from local time", sceRtcConvertLocalTimeToUtc(NULL, &out));
    PRINT("convert from local time to a NULL tick", sceRtcConvertLocalTimeToUtc(&now, NULL));
    PRINT("convert two NULL ticks from local time", sceRtcConvertLocalTimeToUtc(NULL, NULL));
    PRINT("the clock into a NULL date", sceRtcGetCurrentClock(NULL, 0));
    PRINT("the local time clock into a NULL date", sceRtcGetCurrentClockLocalTime(NULL));

    test_exit();
    return 0;
}
