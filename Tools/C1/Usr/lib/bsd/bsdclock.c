// clock_gettime() for the BSD compatibility package.
// clock() gives the BBN timesharing clock's milliseconds since the program
// started, and time() the Chrono-Log's seconds.
// A program calling clock_gettime() has c1's start-up code enable the first.
//
// 16-Dec-2026 claude - comments cleaned for the release.

#include <time.h>
#include <errno.h>

// Puts the time on clock id in *tpP, as the layer's <time.h> describes.
// Returns 0, or -1 with errno EINVAL for another clock, or for
// CLOCK_MONOTONIC once clock() has run out.
int
clock_gettime(clockid_t id, struct timespec *tpP)
{
clock_t c;
time_t now;

    c = clock();
    if( id == CLOCK_MONOTONIC )
    {
        if( c == (clock_t)-1 )
        {
            errno = EINVAL;
            return -1;
        }
        tpP->tv_sec = (c / CLOCKS_PER_SEC);
        tpP->tv_nsec = ((c % CLOCKS_PER_SEC) * 1000000L);
        return 0;
    }
    if( id == CLOCK_REALTIME )
    {
        now = time(NULL);
        tpP->tv_sec = ( (now != (time_t)-1)?now:0L );
        tpP->tv_nsec = ( (c != (clock_t)-1)?((c % CLOCKS_PER_SEC) * 1000000L):0L );
        return 0;
    }
    errno = EINVAL;
    return -1;
}
