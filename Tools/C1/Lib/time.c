// time.c - <time.h>'s calendar, time from the Chrono-Log time-of-day
// clock, IOT 70, and the conversions between time_t, a long of seconds
// since 1 Jan 1970, and struct tm, in the proleptic Gregorian calendar.
// The clock's one IOT gives the time of day in AC and the date in IO.
// The clock has no time zone, so localtime is gmtime.
// The day counts are Howard Hinnant's days_from_civil and civil_from_days
// (howardhinnant.github.io/date_algorithms.html).
// A day count is a long, since the days of the clock's years 2000 to 2511
// pass an int's 131071.
// Within a 400-year era the day, 0 to 146096, is an unsigned, whose
// division by a constant is one div.
// The year of the era and the day of the year are ints, so a long
// division, a call, is made only where the value needs one.
//
// clock, and <pdp1/clock.h>'s counter and countdown, are on the BBN
// timesharing clock, IOT 32.
// Its counter wraps each minute, so clock takes the wraps from the
// Chrono-Log's fields since the start.
// clock and time read the Chrono-Log by chronoRead, with single-word
// divides only.
// mktime and gmtime use the day counts.
//
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.
// 16-Dec-2026 claude - comments cleaned for the release.
// 19-Dec-2026 claude - comments cleaned for the release.

#include <time.h>
#include <stddef.h>
#include <pdp1/clock.h>

// The least and the most days whose seconds, with a day's 86399 more,
// a time_t holds.
// LONG_MAX is 34359738367, 397682 days and 14767 s.
#define DAYS_MIN (-397682L)
#define DAYS_MAX 397681L

// gmtime's and localtime's one result, and asctime's and ctime's.
static struct tm gTm;
static char gAsc[32];

// The BBN counter at the start.
// The start-up code takes it by __c1_clockstart before main when clock is
// reached, with the Chrono-Log's fields in gClockStart.
static int gClockMs;

// strftime's output, in file statics as printf's sink is, so its helpers
// reach it with no pointer passed down.
// The chars written so far are counted even past the room, so the caller
// learns that the result did not fit.
static char *gOutP;
static size_t gOutRoom;
static size_t gOutCount;

static char *gDayNames[7] =
{
    "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"
};

static char *gMonthNames[12] =
{
    "January", "February", "March", "April", "May", "June", "July",
    "August", "September", "October", "November", "December"
};

// Returns a / b rounded toward minus infinity, for b above 0.
// It makes one division, since a / and a % would each be a call.
// A negative a's -a - 1 is 0 or more.
static long
floorDiv(long a, long b)
{
    if( a < 0L )
    {
        return (-((-a - 1L) / b) - 1L);
    }
    return (a / b);
}

// Returns a modulo b, from 0 to b - 1, for b above 0.
static long
floorMod(long a, long b)
{
    return (a - (floorDiv(a, b) * b));
}

// Returns the days from 1 Jan 1970 to day d of month m, 1 to 12, of year y.
static long
daysFrom(long y, int m, int d)
{
long era;
unsigned yoe;
unsigned doe;

    // The year taken to start on 1 March, so the leap day ends it.
    if( m <= 2 )
    {
        y = (y - 1);
        m = (m + 9);
    }
    else
    {
        m = (m - 3);
    }
    // The year of the era, 0 to 399, and the days of its years before
    // this one, up to 145731, fit an unsigned.
    // The day of the year is added as an int, since a clock's day 0 of
    // March makes it -1.
    era = (floorDiv(y, 400L));
    yoe = (unsigned)(y - (era * 400L));
    doe = ((365 * yoe) + (yoe / 4) - (yoe / 100));
    return ((era * 146097L) + doe + ((((153 * m) + 2) / 5) + d - 1) - 719468L);
}

#ifdef __C1_OPT_SPEED
// Sets *tmP's fields, tm_isdst 0, from day days since 1 Jan 1970 and secs,
// 0 to 86399, into that day.
// Notes:
// - At -O mktime has both and calls this, so its time_t is not divided
//   again, and breakDown, below, splits a time_t and calls it.
// - At the default and -Os the same body is breakDown itself, which splits
//   its t first.
static void
breakDays(long days, int secs, struct tm *tmP)
#else
// Breaks t down into *tmP's fields, tm_isdst 0.
static void
breakDown(time_t t, struct tm *tmP)
#endif
{
#ifndef __C1_OPT_SPEED
long days;
int secs;
#endif
long z;
int rest;
int era;
unsigned doe;
unsigned n;
unsigned yoe;
int doy;
int mp;
int month;
int leap;

#ifndef __C1_OPT_SPEED
    // The truncated quotient, so the product never passes t, which
    // LONG_MIN's day would by a floored one.
    // The seconds of the day then fit an int.
    days = (t / 86400L);
    secs = (int)(t - (days * 86400L));
    if( secs < 0 )
    {
        secs = (secs + 86400);
        days = (days - 1L);
    }
#endif
    // Each / and % pair below is one div.
    tmP->tm_hour = (secs / 3600);
    rest = (secs % 3600);
    tmP->tm_min = (rest / 60);
    tmP->tm_sec = (rest % 60);

    // The day of a 400-year era starting 1 March 0000, then its year and
    // the day of that year, March first.
    // z is at least 321785 for every time_t, so era is z / 146097
    // truncated, taken as two divisions whose divisors fit 17 bits, the
    // cheap form of a long's.
    z = (days + 719468L);
    era = (int)((z / 3L) / 48699L);
    doe = (unsigned)(z - (era * 146097L));
    // An era is a whole number of weeks, and its day 0 a Wednesday.
    tmP->tm_wday = (int)((doe + 3) % 7);
    // The era's last day, 146096, is the one whose / 146096 is 1.
    n = ((doe - (doe / 1460)) + (doe / 36524));
    if( doe == 146096u )
    {
        n = (n - 1);
    }
    yoe = (n / 365);
    doy = (int)(doe - ((365 * yoe) + (yoe / 4) - (yoe / 100)));
    mp = (((5 * doy) + 2) / 153);
    tmP->tm_mday = ((doy - (((153 * mp) + 2) / 5)) + 1);
    // The leap test is on the year of the era, which is the year modulo
    // 400, since a long year's % would be a call.
    leap = (((yoe % 4) == 0) && (((yoe % 100) != 0) || (yoe == 0)));
    if( mp < 10 )
    {
        // March to December, whose civil year is the era's year.
        month = (mp + 3);
        tmP->tm_yday = ((doy + 59) + leap);
        tmP->tm_year = (((int)yoe + (era * 400)) - 1900);
    }
    else
    {
        // January and February end the era's year, in the next civil one.
        month = (mp - 9);
        tmP->tm_yday = (doy - 306);
        tmP->tm_year = (((int)yoe + (era * 400)) - 1899);
    }
    tmP->tm_mon = (month - 1);
    tmP->tm_isdst = 0;
}

#ifdef __C1_OPT_SPEED
// Breaks t down into *tmP's fields, tm_isdst 0, by breakDays.
static void
breakDown(time_t t, struct tm *tmP)
{
long days;
int secs;

    // The truncated quotient, so the product never passes t, which
    // LONG_MIN's day would by a floored one.
    // The seconds of the day then fit an int.
    days = (t / 86400L);
    secs = (int)(t - (days * 86400L));
    if( secs < 0 )
    {
        secs = (secs + 86400);
        days = (days - 1L);
    }
    breakDays(days, secs, tmP);
}
#endif

// Reads the Chrono-Log into tP[0] to tP[3], the year, the day, the minute
// of the day and the second, every field an int.
// Notes:
// - The year starts on 1 March and counts from 1999's, 0 to 512.
// - The day is the leap days before the year, the Februaries of 2000 to
//   1999 + the year, plus the day of the year, 1 March being day 1.
// - Two reads' days apart are their years apart times 365 plus the
//   difference of their days.
static void
chronoRead(int *tP)
{
unsigned clockAc;
unsigned clockIo;
int y;
int m;

    // AC holds the hour in bits 0-4, the minute in 6-11 and the second in
    // 12-17.
    // IO holds the month in bits 0-3, the day in 4-8 and the year less
    // 2000 in 9-17.
    __asm("iot 70\n"
          "dac %clockAc\n"
          "dio %clockIo");
    y = ((int)(clockIo & 0777) + 1);
    m = (int)((clockIo >> 14) & 017);
    if( m <= 2 )
    {
        y = (y - 1);
        m = (m + 9);
    }
    else
    {
        m = (m - 3);
    }
    tP[0] = y;
    tP[1] = ((((y + 3) / 4) - ((y + 99) / 100) + ((y + 399) / 400))
             + (((153 * m) + 2) / 5) + (int)((clockIo >> 9) & 037));
    tP[2] = (((int)((clockAc >> 13) & 037) * 60) + (int)((clockAc >> 6) & 077));
    tP[3] = (int)(clockAc & 077);
}

// Returns the seconds since 1 Jan 1970 by the Chrono-Log, also stored in
// *timerP when timerP is not NULL.
// Notes:
// - 1 Jan 1970 is 10650 days before chronoRead's day 0, so the days since
//   then are its year times 365 plus its day plus 10650.
// - The seconds of the day fit an int, since the fields' greatest, 31
//   hours, 63 minutes and 63 seconds, is 115443.
time_t
time(time_t *timerP)
{
int t[4];
time_t now;
#ifdef __C1_OPT
long days;
#endif

    chronoRead(t);
#ifdef __C1_OPT
    // Above -O0 the days, below 2^18, give their seconds as two int
    // products widened by mul and a shift.
    // The first is the days above the low 9 bits, the second those 9 bits.
    // At -O0, which widens no product, one long product is fewer words.
    days = ((((long)t[0] * 365) + t[1]) + 10650);
    now = (((((long)(int)(days >> 9) * 86400) << 9) + ((long)((int)days & 0777) * 86400))
           + ((t[2] * 60) + t[3]));
#else
    now = ((((long)t[0] * 31536000L) + ((t[1] + 10650) * 86400L)) + ((t[2] * 60) + t[3]));
#endif
    if( timerP )
    {
        *timerP = now;
    }
    return now;
}

// Returns time1 less time0, in seconds.
double
difftime(time_t time1, time_t time0)
{
    // A double's 35-bit mantissa holds any time_t exactly, so the
    // difference is not lost to a long's overflow.
    return ((double)time1 - (double)time0);
}

// Returns the BBN counter, 0 to 59999 ms, or 0 until the clock is enabled.
int
clk_ms(void)
{
int ms;

    // rck leaves the counter in IO.
    // IOTs 30 to 37 clear IO first.
    __asm("cla\n"
          "iot 32\n"
          "dio %ms");
    return ms;
}

// The Chrono-Log at the start, for clock, as chronoRead gives it.
static int gClockStart[4];

// The most wraps for which clock's result fits a clock_t.
// The counter's part is up to 59999 ms, and 572661 * 60000 + 59999 is
// under LONG_MAX.
#define CLOCK_WRAPS_MAX 572661L

// Takes the BBN counter and the Chrono-Log at the start, for clock.
// The start-up code calls it before main, the clock already enabled, only
// when callgraph.c finds clock reached.
void
__c1_clockstart(void)
{
    // The counter first, then the Chrono-Log, as clock reads them, so
    // the two reads' gap counts the same at both ends.
    gClockMs = clk_ms();
    chronoRead(gClockStart);
}

// Returns the milliseconds since the start, or (clock_t)-1 past a clock_t.
clock_t
clock(void)
{
int now[4];
int ms;
int years;
int v;
long wraps;

    ms = (clk_ms() - gClockMs);
    if( ms < 0 )
    {
        ms = (ms + 60000);
    }
    chronoRead(now);
    // Years three apart, each starting on 1 March, are at least 731 days
    // apart, past a clock_t's 397.
    years = (now[0] - gClockStart[0]);
    if( years > 2 )
    {
        return (clock_t)-1;
    }
    // The counter's milliseconds past its last wrap, plus the whole
    // minutes that bring them nearest the Chrono-Log's seconds since the
    // start.
    // The minutes are the Chrono-Log's whole minutes since the start, and
    // -2 to 1 more from its seconds against the counter, v / 60000 floored.
    // Those are within a second or two of the truth, so the minute is
    // chosen with half a minute's margin.
    // v is -92999 to 93000 for any of the Chrono-Log's fields, so it fits
    // an int.
    v = ((((now[3] - gClockStart[3]) * 1000) - ms) + 30000);
    wraps = ((((years * 365) + (now[1] - gClockStart[1])) * 1440L)
             + (now[2] - gClockStart[2]));
    if( v < -60000 )
    {
        wraps = (wraps - 2);
    }
    else if( v < 0 )
    {
        wraps = (wraps - 1);
    }
    else if( v >= 60000 )
    {
        wraps = (wraps + 1);
    }
    // A Chrono-Log set back before the start gives the counter alone.
    if( wraps < 0 )
    {
        wraps = 0;
    }
    if( wraps > CLOCK_WRAPS_MAX )
    {
        return (clock_t)-1;
    }
#ifdef __C1_OPT
    // Above -O0 wraps, below 2^20, gives its milliseconds as two int
    // products widened by mul and a shift.
    // The first is the wraps above the low 9 bits, the second those 9 bits.
    return (((((long)(int)(wraps >> 9) * 60000) << 9) + ((long)((int)wraps & 0777) * 60000)) + ms);
#else
    return ((wraps * 60000L) + ms);
#endif
}

#ifdef __C1_ALARM
// In Runtime/signal.am1, the alarm's time left, at most 8191 ms, and its
// test, which raises SIGALRM when it is due.
int __c1_alleft(void);
void __c1_alwait(void);
#endif

// Waits ms milliseconds on the countdown, 8191 at a time, none for 0 or less.
// Under __C1_ALARM no piece outlasts the alarm, and each ends with its
// test, so SIGALRM comes on time and the rest is waited after.
void
clk_delay(long ms)
{
int part;
#ifdef __C1_ALARM
int left;
#endif

    while( ms > 0L )
    {
        if( ms > 8191L )
        {
            part = 8191;
        }
        else
        {
            part = (int)ms;
        }
#ifdef __C1_ALARM
        left = __c1_alleft();
        if( left < part )
        {
            part = left;
        }
        if( part > 0 )
        {
            __asm("lac %part\n"
                  "732132");
        }
        __c1_alwait();
#else
        // cct with the IOT's i bit, the wait, and the count in AC bits 5-17.
        // AC bit 0, the break, and the channel are 0.
        // The c bit is never set with the i bit, since that call never
        // returns.
        __asm("lac %part\n"
              "732132");
#endif
        ms = (ms - part);
    }
}

// Starts the countdown, 1 to 8191 ms, a larger count taken as 8191.
// 0 or less stops the countdown.
// Starting and stopping both clear its flag.
void
clk_start(int ms)
{
    if( ms < 0 )
    {
        ms = 0;
    }
    if( ms > 8191 )
    {
        ms = 8191;
    }
    // cct with no wait.
    __asm("lac %ms\n"
          "iot 2132");
}

// Returns nonzero once the countdown has run out, cks's bit 020.
int
clk_done(void)
{
unsigned status;

    __asm("cla\n"
          "iot 33\n"
          "dio %status");
    return ((status & 020) != 0);
}

#ifdef __C1_OPT_SPEED
// Returns the time_t of *tmP's fields, which may lie outside their ranges,
// and sets the fields to that time's, tm_wday and tm_yday included.
// Returns (time_t)-1, with *tmP unchanged, when a time_t cannot hold it.
// Notes:
// - At -O the fields in their ranges, as nearly always, are worked in ints,
//   and the days and seconds go to breakDays as they are.
time_t
mktime(struct tm *tmP)
{
long year;
long secs;
long days;
long carry;
time_t t;
int month;
int years;
int hms;

    // A month outside 0 to 11 carries into the year.
    // The field is an int, so its floored quotient and remainder are one
    // int div, not a long division, and the remainder never overflows as a
    // product would.
    years = (tmP->tm_mon / 12);
    month = (tmP->tm_mon % 12);
    if( month < 0 )
    {
        month = (month + 12);
        years = (years - 1);
    }
    year = ((tmP->tm_year + 1900L) + years);
    // The hour, minute and second fields' seconds carry into the days.
    // With each in its range they fit an int, 86401 at most, and carry a
    // day at most, with no long multiply or division.
    // A negative field fails its unsigned test.
    if( ((unsigned)tmP->tm_hour <= 23u) && ((unsigned)tmP->tm_min <= 59u) && ((unsigned)tmP->tm_sec <= 61u) )
    {
        hms = (((tmP->tm_hour * 3600) + (tmP->tm_min * 60)) + tmP->tm_sec);
        carry = 0;
        if( hms >= 86400 )
        {
            hms = (hms - 86400);
            carry = 1;
        }
        secs = hms;
    }
    else
    {
        // The quotient's remainder from it by a multiply, not a second
        // division.
        secs = ((tmP->tm_hour * 3600L) + (tmP->tm_min * 60L) + tmP->tm_sec);
        carry = floorDiv(secs, 86400L);
        secs = (secs - (carry * 86400L));
    }
    days = (daysFrom(year, month + 1, 1) + (tmP->tm_mday - 1L) + carry);
    if( (days < DAYS_MIN) || (days > DAYS_MAX) )
    {
        return (time_t)-1;
    }
    t = ((days * 86400L) + secs);
    breakDays(days, (int)secs, tmP);
    return t;
}
#else
// Returns the time_t of *tmP's fields, which may lie outside their ranges,
// and sets the fields to that time's, tm_wday and tm_yday included.
// Returns (time_t)-1, with *tmP unchanged, when a time_t cannot hold it.
time_t
mktime(struct tm *tmP)
{
long year;
long secs;
long days;
long carry;
time_t t;
int month;

    // A month outside 0 to 11 carries into the year, and the seconds of
    // the hour, minute and second fields into the days, each quotient's
    // remainder from it by a multiply, not a second division.
    carry = floorDiv(tmP->tm_mon, 12L);
    year = (tmP->tm_year + 1900L + carry);
    month = (int)(tmP->tm_mon - (carry * 12L));
    secs = ((tmP->tm_hour * 3600L) + (tmP->tm_min * 60L) + tmP->tm_sec);
    carry = floorDiv(secs, 86400L);
    days = (daysFrom(year, month + 1, 1) + (tmP->tm_mday - 1L) + carry);
    secs = (secs - (carry * 86400L));
    if( (days < DAYS_MIN) || (days > DAYS_MAX) )
    {
        return (time_t)-1;
    }
    t = ((days * 86400L) + secs);
    breakDown(t, tmP);
    return t;
}
#endif

// Returns *timerP broken down, in a result shared with localtime.
struct tm *
gmtime(const time_t *timerP)
{
    breakDown(*timerP, &gTm);
    return &gTm;
}

// Returns gmtime's result, since the clock's time is the only zone there is.
struct tm *
localtime(const time_t *timerP)
{
    return gmtime(timerP);
}

// Puts one char of strftime's output.
static void
putChar(int c)
{
    if( (gOutCount + 1) < gOutRoom )
    {
        gOutP[gOutCount] = (char)c;
    }
    gOutCount = (gOutCount + 1);
}

// Puts the first n chars of textP, or all when it is shorter.
static void
putText(const char *textP, int n)
{
int c;

    c = *textP;
    while( (n > 0) && (c != '\0') )
    {
        putChar(c);
        textP++;
        c = *textP;
        n = (n - 1);
    }
}

// Puts v in decimal, padded with pad to width digits, a minus first when
// negative.
// An int has at most 6 digits, each pair of / and % one div.
static void
putNum(int v, int width, int pad)
{
char digits[6];
int n;
int q;

    if( v < 0 )
    {
        putChar('-');
        v = -v;
    }
    n = 0;
    do
    {
        q = (v / 10);
        digits[n] = (char)('0' + (v % 10));
        n = (n + 1);
        v = q;
    }
    while( v > 0 );
    while( width > n )
    {
        putChar(pad);
        width = (width - 1);
    }
    while( n > 0 )
    {
        n = (n - 1);
        putChar(digits[n]);
    }
}

// Returns year's floored hundreds by one long division, the rest in *restP.
// A year is a long, since tm_year + 1900 may pass an int, but its hundreds
// never do.
static int
centuryOf(long year, int *restP)
{
long hundreds;

    hundreds = floorDiv(year, 100L);
    *restP = (int)(year - (hundreds * 100L));
    return (int)hundreds;
}

// Puts the year in decimal, a minus first when negative, its hundreds and
// its last two digits each an int.
static void
putYear(long year)
{
int hundreds;
int rest;
int width;

    if( year < 0L )
    {
        putChar('-');
        year = -year;
    }
    hundreds = centuryOf(year, &rest);
    width = 1;
    if( hundreds > 0 )
    {
        putNum(hundreds, 1, '0');
        width = 2;
    }
    putNum(rest, width, '0');
}

// Returns the name of entry i of a table of n, or "?" outside it.
static char *
nameOf(char **tableP, int i, int n)
{
    if( (i < 0) || (i >= n) )
    {
        return "?";
    }
    return tableP[i];
}

// Returns the ISO 8601 weeks of a year, 53 when it starts on a Thursday or
// is a leap year starting on a Wednesday, else 52.
// The weekdays of its 31 Dec, p, and of the year before's, q, tell which.
static int
isoWeeks(long year)
{
long p;
long q;

    p = floorMod(year + floorDiv(year, 4L) - floorDiv(year, 100L) + floorDiv(year, 400L), 7L);
    year = (year - 1);
    q = floorMod(year + floorDiv(year, 4L) - floorDiv(year, 100L) + floorDiv(year, 400L), 7L);
    if( (p == 4) || (q == 3) )
    {
        return 53;
    }
    return 52;
}

// Returns the ISO 8601 week of *tmP, weeks starting on Monday and week 1
// the one holding the year's first Thursday.
// Puts its week-based year in *yearP.
static int
isoWeek(const struct tm *tmP, long *yearP)
{
long year;
int week;

    year = (tmP->tm_year + 1900L);
    week = ((tmP->tm_yday - ((tmP->tm_wday + 6) % 7) + 10) / 7);
    if( week < 1 )
    {
        year = (year - 1);
        week = isoWeeks(year);
    }
    else if( week > isoWeeks(year) )
    {
        year = (year + 1);
        week = 1;
    }
    *yearP = year;
    return week;
}

// Writes one conversion of strftime, c the char after the % and any E or
// O, in the "C" locale.
// An unknown one is written as it stands.
static void
convert(int c, const struct tm *tmP)
{
long year;
int hour;
int rest;
int hundreds;

    switch( c )
    {
    case 'a':
        putText(nameOf(gDayNames, tmP->tm_wday, 7), 3);
        break;
    case 'A':
        putText(nameOf(gDayNames, tmP->tm_wday, 7), 9);
        break;
    case 'b':
    case 'h':
        putText(nameOf(gMonthNames, tmP->tm_mon, 12), 3);
        break;
    case 'B':
        putText(nameOf(gMonthNames, tmP->tm_mon, 12), 9);
        break;
    case 'C':
    case 'g':
    case 'G':
    case 'y':
    case 'Y':
        // The year, a long add, is worked only for the conversions that
        // print it.
        // It is the ISO year for g and G, else tm_year's.
        if( (c == 'g') || (c == 'G') )
        {
            isoWeek(tmP, &year);
        }
        else
        {
            year = (tmP->tm_year + 1900L);
        }
        if( (c == 'G') || (c == 'Y') )
        {
            putYear(year);
            break;
        }
        hundreds = centuryOf(year, &rest);
        if( c == 'C' )
        {
            rest = hundreds;
        }
        putNum(rest, 2, '0');
        break;
    case 'd':
        putNum(tmP->tm_mday, 2, '0');
        break;
    case 'e':
        putNum(tmP->tm_mday, 2, ' ');
        break;
    case 'H':
        putNum(tmP->tm_hour, 2, '0');
        break;
    case 'I':
        hour = (tmP->tm_hour % 12);
        if( hour == 0 )
        {
            hour = 12;
        }
        putNum(hour, 2, '0');
        break;
    case 'j':
        putNum(tmP->tm_yday + 1, 3, '0');
        break;
    case 'm':
        putNum(tmP->tm_mon + 1, 2, '0');
        break;
    case 'M':
        putNum(tmP->tm_min, 2, '0');
        break;
    case 'n':
        putChar('\n');
        break;
    case 'p':
        if( tmP->tm_hour < 12 )
        {
            putText("AM", 2);
        }
        else
        {
            putText("PM", 2);
        }
        break;
    case 'S':
        putNum(tmP->tm_sec, 2, '0');
        break;
    case 't':
        putChar('\t');
        break;
    case 'u':
        if( tmP->tm_wday == 0 )
        {
            putChar('7');
        }
        else
        {
            putNum(tmP->tm_wday, 1, '0');
        }
        break;
    case 'U':
        putNum((tmP->tm_yday + 7 - tmP->tm_wday) / 7, 2, '0');
        break;
    case 'V':
        putNum(isoWeek(tmP, &year), 2, '0');
        break;
    case 'w':
        putNum(tmP->tm_wday, 1, '0');
        break;
    case 'W':
        putNum((tmP->tm_yday + 7 - ((tmP->tm_wday + 6) % 7)) / 7, 2, '0');
        break;
    case 'z':
    case 'Z':
        // No time zone is known, for which C99 gives no characters.
        break;
    case '%':
        putChar('%');
        break;
    default:
        putChar('%');
        putChar(c);
        break;
    }
}

// Returns the format a conversion stands for in the "C" locale, or NULL for
// a conversion that stands for no others.
static char *
compositeOf(int c)
{
    switch( c )
    {
    case 'c':
        return "%a %b %e %H:%M:%S %Y";
    case 'D':
    case 'x':
        return "%m/%d/%y";
    case 'F':
        return "%Y-%m-%d";
    case 'r':
        return "%I:%M:%S %p";
    case 'R':
        return "%H:%M";
    case 'T':
    case 'X':
        return "%H:%M:%S";
    }
    return NULL;
}

// Formats *tmP by formatP into sP, at most maxsize chars with the NUL.
// Returns the chars written without the NUL, or 0 when they and the NUL
// do not fit, sP's contents then unspecified.
size_t
strftime(char *sP, size_t maxsize, const char *formatP, const struct tm *tmP)
{
char *subP;

    gOutP = sP;
    gOutRoom = maxsize;
    gOutCount = 0;
    while( *formatP != '\0' )
    {
        if( *formatP != '%' )
        {
            putChar(*formatP);
        }
        else
        {
            formatP++;
            // E and O choose a locale's other forms.
            // The "C" locale has none.
            if( (*formatP == 'E') || (*formatP == 'O') )
            {
                formatP++;
            }
            if( *formatP == '\0' )
            {
                putChar('%');
                break;
            }
            subP = compositeOf(*formatP);
            if( subP )
            {
                // A composite's conversions are simple ones.
                while( *subP != '\0' )
                {
                    if( *subP == '%' )
                    {
                        subP++;
                        convert(*subP, tmP);
                    }
                    else
                    {
                        putChar(*subP);
                    }
                    subP++;
                }
            }
            else
            {
                convert(*formatP, tmP);
            }
        }
        formatP++;
    }
    if( gOutCount < maxsize )
    {
        sP[gOutCount] = '\0';
        return gOutCount;
    }
    return 0;
}

// Returns *tmP as C's fixed form, "Sun Sep 16 01:03:52 1973\n", in text
// shared with ctime.
char *
asctime(const struct tm *tmP)
{
    strftime(gAsc, sizeof(gAsc), "%a %b %e %H:%M:%S %Y\n", tmP);
    return gAsc;
}

// Returns *timerP as asctime gives its local time.
char *
ctime(const time_t *timerP)
{
    return asctime(localtime(timerP));
}
