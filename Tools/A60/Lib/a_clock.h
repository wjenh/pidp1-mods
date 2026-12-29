// a_clock.h - the clocks as ALGOL implements them for Include/clock.a60.
//
// Each function is static, and c1 drops it if it is not called.
//

#ifndef _A_CLOCK_H
#define _A_CLOCK_H

#include <time.h>

// Returns the seconds since the program began.
static double
a_elapsed(void)
{
#ifdef A_LINUX
    // Linux's clock() does not count the time a program waits.
    return( a_sinceStart() );
#else
    return( (double)clock() / CLOCKS_PER_SEC );
#endif
}

// Sets the parts of the date and time.
static void
a_datetime(int *yearP, int *monthP, int *dayP, int *hourP, int *minuteP, int *secondP)
{
time_t now;
const struct tm *partsP;

    now = time(NULL);
    partsP = localtime(&now);
    *yearP = partsP->tm_year + 1900;
    *monthP = partsP->tm_mon + 1;
    *dayP = partsP->tm_mday;
    *hourP = partsP->tm_hour;
    *minuteP = partsP->tm_min;
    *secondP = partsP->tm_sec;
}

#endif
