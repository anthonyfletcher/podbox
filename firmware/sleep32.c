/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * See sleep32.h. The RTC's seconds and the PMU's alarm registers, which
 * the PP502x's frame (sleep32-ipod.c) and the Classic's (sleep32-6g.c)
 * share: their PMUs, the PCF50605 and the PCF50635, keep the alarm alike.
 ****************************************************************************/
#include <time.h>
#include "config.h"
#include "rtc.h"
#include "sleep32.h"

/* the alarm's weekday register at this value isn't compared, as Linux's
   pcf50633 driver has it */
#define ALARM_WEEKDAY_ANY 0x07

bool sleep32_rtc_seconds(time_t *t)
{
    struct tm tm, back;
    if (rtc_read_datetime(&tm) != 0)
        return false;
    *t = mktime(&tm);
    gmtime_r(t, &back);
    return back.tm_sec == tm.tm_sec && back.tm_min == tm.tm_min
           && back.tm_hour == tm.tm_hour && back.tm_mday == tm.tm_mday
           && back.tm_mon == tm.tm_mon && back.tm_year == tm.tm_year;
}

bool sleep32_alarm_regs(time_t t, unsigned char at[SLEEP32_ALARM_REGS])
{
    struct tm tm;
    gmtime_r(&t, &tm);
    /* 2000 to 2098: 2099 is the year that marks it off */
    if (tm.tm_year < 100 || tm.tm_year >= 199)
        return false;
    at[0] = DEC2BCD(tm.tm_sec);
    at[1] = DEC2BCD(tm.tm_min);
    at[2] = DEC2BCD(tm.tm_hour);
    at[3] = ALARM_WEEKDAY_ANY;
    at[4] = DEC2BCD(tm.tm_mday);
    at[5] = DEC2BCD(tm.tm_mon + 1);
    at[6] = DEC2BCD(tm.tm_year - 100);
    return true;
}
