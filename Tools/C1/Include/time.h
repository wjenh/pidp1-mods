/* time.h - c1's dates and times, on the Chrono-Log time-of-day clock
   (IOT 70).
   time_t is a 36-bit long counting seconds since 1 Jan 1970 00:00:00
   of the proleptic Gregorian calendar.
   The Chrono-Log gives the host's local time and no time zone, so
   localtime and gmtime give the same result, the clock's time, and %z and
   %Z format as nothing.
   Daylight saving time is never in effect.
   Every struct tm the library fills has tm_isdst 0.
   gmtime, localtime, asctime and ctime return pointers to static results
   that the next call of any of them overwrites.
   clock gives the milliseconds since the program started, by the BBN
   timesharing clock (IOT 32), whose counter wraps each minute.
   The Chrono-Log's seconds since the start choose the wraps, so a change
   of the host's clock while the program runs moves clock by whole
   minutes.
   It is the machine's time, not the processor's, since the program has
   the machine to itself, and a halt at the console counts.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_TIME_H
#define _C1_TIME_H

#include <stddef.h>

typedef long time_t;
typedef long clock_t;

#define CLOCKS_PER_SEC 1000L

struct tm
{
    int tm_sec;
    int tm_min;
    int tm_hour;
    int tm_mday;
    int tm_mon;
    int tm_year;
    int tm_wday;
    int tm_yday;
    int tm_isdst;
};

clock_t clock(void);
time_t time(time_t *timer);
double difftime(time_t time1, time_t time0);
time_t mktime(struct tm *timeptr);
struct tm *gmtime(const time_t *timer);
struct tm *localtime(const time_t *timer);
char *asctime(const struct tm *timeptr);
char *ctime(const time_t *timer);
size_t strftime(char *s, size_t maxsize, const char *format, const struct tm *timeptr);

#endif
