// time.c - <time.h>'s calendar, time from the Chrono-Log time-of-day
// clock (IOT 70, whose one IOT gives the time of day in AC and the date
// in IO), and the conversions between time_t, a long of seconds since 1
// Jan 1970, and struct tm, in the proleptic Gregorian calendar.
// The clock has no time zone, so localtime is gmtime.
// The day counts are Howard Hinnant's days_from_civil and civil_from_days
// (howardhinnant.github.io/date_algorithms.html).
// A day count is a long, since the days of the clock's years 2000 to 2511
// pass an int's 131071.
// Within a 400-year era the day (0 to 146096) is an unsigned, whose
// division by a constant is one div, and the year of the era and the day
// of the year are ints, so a long division, a call, is made only where
// the value needs one.
//
// clock, and <pdp1/clock.h>'s counter and countdown, are on the BBN
// timesharing clock (IOT 32).
// Its counter wraps each minute, so clock takes the wraps from the
// Chrono-Log's seconds since the start.
//

#include <time.h>
#include <stddef.h>
#include <pdp1/clock.h>

// The least and the most days whose seconds, with a day's 86399 more,
// a time_t holds; LONG_MAX is 34359738367, 397682 days and 14767 s.
#define DAYS_MIN (-397682L)
#define DAYS_MAX 397681L

// The most seconds since the start for which clock's result fits a
// clock_t, LONG_MAX / 1000, less 100, since the wraps chosen may put it
// up to 91 s past the Chrono-Log's seconds.
#define CLOCK_SECS_MAX 34359638L

// gmtime's and localtime's one result, and asctime's and ctime's.
static struct tm gTm;
static char gAsc[32];

// The BBN counter and the Chrono-Log at the start, which the start-up
// code takes by __c1_clockstart before main when clock is reached.
static int gClockMs;
static time_t gClockSecs;

// The Chrono-Log's date word that time last read, and its days since 1
// Jan 1970, so a call on the same day skips daysFrom.
// 0777777 is no date the clock gives, since its month would be 15.
static unsigned gDateWord = 0777777;
static long gDateDays;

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

// a / b rounded toward minus infinity, for b above 0, by one division
// (a / and a % would each be a call); a negative a's -a - 1 is 0 or more.
static long floorDiv(long a, long b)
{
    if( a < 0L )
    {
        return (-((-a - 1L) / b) - 1L);
    }
    return (a / b);
}

// a modulo b, from 0 to b - 1, for b above 0.
static long floorMod(long a, long b)
{
    return (a - (floorDiv(a, b) * b));
}

// The days from 1 Jan 1970 to day d of month m (1 to 12) of year y.
static long daysFrom(long y, int m, int d)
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
    // this one, up to 145731, fit an unsigned; the day of the year is
    // added as an int, since a clock's day 0 of March makes it -1.
    era = (floorDiv(y, 400L));
    yoe = (unsigned)(y - (era * 400L));
    doe = ((365 * yoe) + (yoe / 4) - (yoe / 100));
    return ((era * 146097L) + doe + ((((153 * m) + 2) / 5) + d - 1) - 719468L);
}

// t broken down into *tmP's fields, tm_isdst 0.
static void breakDown(time_t t, struct tm *tmP)
{
    long days;
    long z;
    int secs;
    int rest;
    int era;
    unsigned doe;
    unsigned n;
    unsigned yoe;
    int doy;
    int mp;
    int month;
    int leap;

    // The truncated quotient, so the product never passes t, which
    // LONG_MIN's day would by a floored one; the seconds of the day then
    // fit an int, and each / and % pair below is one div.
    days = (t / 86400L);
    secs = (int)(t - (days * 86400L));
    if( secs < 0 )
    {
        secs = (secs + 86400);
        days = (days - 1L);
    }
    tmP->tm_hour = (secs / 3600);
    rest = (secs % 3600);
    tmP->tm_min = (rest / 60);
    tmP->tm_sec = (rest % 60);

    // The day of a 400-year era starting 1 March 0000, then its year and
    // the day of that year, March first. z is at least 321785 for every
    // time_t, so era is z / 146097 truncated, taken as two divisions
    // whose divisors fit 17 bits, the cheap form of a long's.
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

// The seconds since 1 Jan 1970 by the Chrono-Log, also stored in
// *timerP when timerP is not NULL.
time_t time(time_t *timerP)
{
    unsigned clockAc;
    unsigned clockIo;
    time_t now;

    // One IOT gives both halves from the same instant.
    // AC holds the hour in bits 0-4, the minute in 6-11 and the second in
    // 12-17; IO the month in bits 0-3, the day in 4-8 and the year less
    // 2000 in 9-17.
    __asm("iot 70\n"
          "dac %clockAc\n"
          "dio %clockIo");
    if( clockIo != gDateWord )
    {
        gDateDays = daysFrom(2000L + (clockIo & 0777), (int)((clockIo >> 14) & 017),
                             (int)((clockIo >> 9) & 037));
        gDateWord = clockIo;
    }
    // The seconds of the day fit an int, since the fields' greatest, 31
    // hours, 63 minutes and 63 seconds, is 115443.
    now = ((gDateDays * 86400L)
           + (((int)((clockAc >> 13) & 037) * 3600) + ((int)((clockAc >> 6) & 077) * 60)
              + (int)(clockAc & 077)));
    if( timerP )
    {
        *timerP = now;
    }
    return now;
}

// time1 less time0, in seconds.
double difftime(time_t time1, time_t time0)
{
    // A double's 35-bit mantissa holds any time_t exactly, so the
    // difference is not lost to a long's overflow.
    return ((double)time1 - (double)time0);
}

// The BBN counter, 0 to 59999 ms; 0 until the clock is enabled.
int clk_ms(void)
{
    int ms;

    // rck leaves the counter in IO; IOTs 30 to 37 clear IO first.
    __asm("cla\n"
          "iot 32\n"
          "dio %ms");
    return ms;
}

// Take the BBN counter and the Chrono-Log at the start, for clock.
// The start-up code calls it before main, the clock already enabled, only
// when clock is reached (callgraph.c).
void __c1_clockstart(void)
{
    // The counter first, then the Chrono-Log, as clock reads them, so
    // the two reads' gap counts the same at both ends.
    gClockMs = clk_ms();
    gClockSecs = time(NULL);
}

// The milliseconds since the start, (clock_t)-1 past a clock_t.
clock_t clock(void)
{
    int ms;
    time_t secs;
    long wraps;

    ms = (clk_ms() - gClockMs);
    if( ms < 0 )
    {
        ms = (ms + 60000);
    }
    secs = (time(NULL) - gClockSecs);
    if( secs > CLOCK_SECS_MAX )
    {
        return (clock_t)-1;
    }
    // The counter's milliseconds past its last wrap, plus the whole
    // minutes that bring them nearest the Chrono-Log's seconds.
    // Those are within a second or two of the truth, so the minute is
    // chosen with half a minute's margin.
    wraps = floorDiv((secs * 1000L) - ms + 30000L, 60000L);
    if( wraps < 0 )
    {
        wraps = 0;
    }
    return ((wraps * 60000L) + ms);
}

// Wait ms milliseconds on the countdown, 8191 at a time; nothing for 0 or
// less.
void clk_delay(long ms)
{
    int part;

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
        // cct with the IOT's i bit, the wait, the count in AC bits 5-17,
        // bit 0 (the break) and the channel 0.
        // The c bit is never set with it, that call never returning.
        __asm("lac %part\n"
              "732132");
        ms = (ms - part);
    }
}

// Start the countdown, 1 to 8191 ms, a larger count taken as 8191; 0 or
// less stops it.
// Either clears its flag.
void clk_start(int ms)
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

// Nonzero once the countdown has run out, cks's bit 020.
int clk_done(void)
{
    unsigned status;

    __asm("cla\n"
          "iot 33\n"
          "dio %status");
    return ((status & 020) != 0);
}

// The time_t of *tmP's fields, which may lie outside their ranges.
// The fields are then set to that time's, tm_wday and tm_yday included.
// Returns (time_t)-1, with *tmP unchanged, when a time_t cannot hold it.
time_t mktime(struct tm *tmP)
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

// *timerP broken down; the result is shared with localtime.
struct tm *gmtime(const time_t *timerP)
{
    breakDown(*timerP, &gTm);
    return &gTm;
}

// The same as gmtime, since the clock's time is the only zone there is.
struct tm *localtime(const time_t *timerP)
{
    return gmtime(timerP);
}

// One char of strftime's output.
static void putChar(int c)
{
    if( (gOutCount + 1) < gOutRoom )
    {
        gOutP[gOutCount] = (char)c;
    }
    gOutCount = (gOutCount + 1);
}

// The first n chars of textP, or all when it is shorter.
static void putText(const char *textP, int n)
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

// v in decimal, padded with pad to width digits, a minus first when
// negative.
// An int has at most 6 digits, each pair of / and % one div.
static void putNum(int v, int width, int pad)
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

// The year's hundreds rounded toward minus infinity, by one long
// division; the rest, 0 to 99, in *restP.
// A year is a long, since tm_year + 1900 may pass an int, but its hundreds
// never do.
static int centuryOf(long year, int *restP)
{
    long hundreds;

    hundreds = floorDiv(year, 100L);
    *restP = (int)(year - (hundreds * 100L));
    return (int)hundreds;
}

// The year in decimal, a minus first when negative, its hundreds and its
// last two digits each an int.
static void putYear(long year)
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

// The name of entry i of a table of n, or "?" outside it.
static char *nameOf(char **tableP, int i, int n)
{
    if( (i < 0) || (i >= n) )
    {
        return "?";
    }
    return tableP[i];
}

// The ISO 8601 weeks of a year, 53 when it starts on a Thursday or is a
// leap year starting on a Wednesday, which the weekday of its 31 Dec
// (p) and of the year before's (q) tell, else 52.
static int isoWeeks(long year)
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

// The ISO 8601 week of *tmP, weeks starting on Monday and week 1 the one
// holding the year's first Thursday; its week-based year in *yearP.
static int isoWeek(const struct tm *tmP, long *yearP)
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

// One conversion of strftime, c the char after the % and any E or O,
// in the "C" locale.
// An unknown one is written as it stands.
static void convert(int c, const struct tm *tmP)
{
    long year;
    int hour;
    int rest;

    year = (tmP->tm_year + 1900L);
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
        putNum(centuryOf(year, &rest), 2, '0');
        break;
    case 'd':
        putNum(tmP->tm_mday, 2, '0');
        break;
    case 'e':
        putNum(tmP->tm_mday, 2, ' ');
        break;
    case 'g':
        isoWeek(tmP, &year);
        centuryOf(year, &rest);
        putNum(rest, 2, '0');
        break;
    case 'G':
        isoWeek(tmP, &year);
        putYear(year);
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
    case 'y':
        centuryOf(year, &rest);
        putNum(rest, 2, '0');
        break;
    case 'Y':
        putYear(year);
        break;
    case 'z':
    case 'Z':
        // no time zone is known, for which C99 gives no characters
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

// The conversions that stand for others in the "C" locale.
// Returns their format, or NULL for any other.
static char *compositeOf(int c)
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

// *tmP formatted by formatP into sP, at most maxsize chars with the NUL.
// Returns the chars written without the NUL, or 0 when they and the NUL
// do not fit, sP's contents then unspecified.
size_t strftime(char *sP, size_t maxsize, const char *formatP, const struct tm *tmP)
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
            // E and O choose a locale's other forms; the "C" locale has none.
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

// *tmP as C's fixed form, "Sun Sep 16 01:03:52 1973\n".
// Returns the text, shared with ctime.
char *asctime(const struct tm *tmP)
{
    strftime(gAsc, sizeof(gAsc), "%a %b %e %H:%M:%S %Y\n", tmP);
    return gAsc;
}

// *timerP as asctime gives its local time.
char *ctime(const time_t *timerP)
{
    return asctime(localtime(timerP));
}
