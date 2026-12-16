// gettimeofday() and the interval timer calls for the BSD compatibility
// package.
// The seconds are time()'s, the Chrono-Log's.
// The microseconds come from clock()'s milliseconds, so they vary from
// call to call for seeding and frame timing but are not a fraction of
// time()'s second.
// The clock knows no zone, so the zone is UTC with no DST.
// ITIMER_REAL is c1's alarm, in milliseconds, the one alarm that
// <unistd.h>'s alarm() also sets.
// ITIMER_VIRTUAL and ITIMER_PROF do not exist.
//
// 16-Dec-2026 claude - comments cleaned for the release.

#include <sys/time.h>
#include <errno.h>
#include <limits.h>

// The alarm's calls in c1's run-time, reading its words and setting it.
// The words, which 0 to 3, are the seconds left, the milliseconds, and the
// interval's two.
int __c1_alget(int which);
void __c1_alset(int sec, int ms, int isec, int ims);

// Fills *tvP and *tzP, either of which can be NULL.
// Returns 0.
int
gettimeofday(struct timeval *tvP, struct timezone *tzP)
{
time_t now;
clock_t c;

    if( tvP )
    {
        now = time(NULL);
        tvP->tv_sec = ((now != (time_t)-1)?(long)now:0L);
        c = clock();
        tvP->tv_usec = ((c != (clock_t)-1)?((c % CLOCKS_PER_SEC) * 1000L):0L);
    }
    if( tzP )
    {
        tzP->tz_minuteswest = 0;
        tzP->tz_dsttime = DST_NONE;
    }
    return 0;
}

// Does nothing, since the time of day cannot be set from a program.
// Returns 0.
int
settimeofday(const struct timeval *tvP, const struct timezone *tzP)
{
    (void)tvP;
    (void)tzP;
    return 0;
}

// Puts the alarm's time left and interval in *currP for ITIMER_REAL, and
// zeros for the two timers that do not exist.
// Returns 0.
int
getitimer(int which, struct itimerval *currP)
{
    if( !currP )
    {
        return 0;
    }
    timerclear(&currP->it_interval);
    timerclear(&currP->it_value);
    if( which == ITIMER_REAL )
    {
        currP->it_value.tv_sec = (long)__c1_alget(0);
        currP->it_value.tv_usec = ((long)__c1_alget(1) * 1000L);
        currP->it_interval.tv_sec = (long)__c1_alget(2);
        currP->it_interval.tv_usec = ((long)__c1_alget(3) * 1000L);
    }
    return 0;
}

// Converts *tvP to whole seconds and milliseconds, the microseconds
// rounded up, the seconds at most INT_MAX.
// Returns 0, or -1 for a negative time or microseconds past 999999.
static int
toMs(const struct timeval *tvP, int *secP, int *msP)
{
long sec;
long ms;

    if( (tvP->tv_sec < 0L) || (tvP->tv_usec < 0L) || (tvP->tv_usec > 999999L) )
    {
        return -1;
    }
    sec = tvP->tv_sec;
    ms = ((tvP->tv_usec + 999L) / 1000L);
    if( ms > 999L )
    {
        sec = (sec + 1L);
        ms = 0L;
    }
    if( sec > (long)INT_MAX )
    {
        sec = (long)INT_MAX;
        ms = 999L;
    }
    *secP = (int)sec;
    *msP = (int)ms;
    return 0;
}

// Sets ITIMER_REAL, the alarm, due after *newP's it_value and then every
// it_interval, or clears it for an it_value of 0, its old setting in
// *oldP first.
// SIGALRM comes at a wait (<signal.h>).
// The other two timers set nothing and give zeros.
// Returns 0, or -1 with errno EINVAL for a time out of range.
int
setitimer(int which, const struct itimerval *newP, struct itimerval *oldP)
{
int sec;
int ms;
int isec;
int ims;

    if( which != ITIMER_REAL )
    {
        if( oldP )
        {
            timerclear(&oldP->it_interval);
            timerclear(&oldP->it_value);
        }
        return 0;
    }
    if( newP && ((toMs(&newP->it_value, &sec, &ms) != 0) || (toMs(&newP->it_interval, &isec, &ims) != 0)) )
    {
        errno = EINVAL;
        return -1;
    }
    getitimer(ITIMER_REAL, oldP);
    if( newP )
    {
        __c1_alset(sec, ms, isec, ims);
    }
    return 0;
}
