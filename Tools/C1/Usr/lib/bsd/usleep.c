// usleep() and sleep() for the BSD compatibility package.
// The PDP-1 has no other process to give the time to, so each waits by
// reading clock(), the BBN timesharing clock's milliseconds since the
// start.
// A program calling either has c1's start-up code enable that clock.
// A delay is rounded up to whole milliseconds.
//
// 16-Dec-2026 claude - comments cleaned for the release.

#include <time.h>
#include <unistd.h>

#ifdef __C1_ALARM
// In c1's run-time, the alarm's test, which raises SIGALRM when it is due.
void __c1_alwait(void);
#endif

// Waits until clock() has passed ms milliseconds from now.
// Under __C1_ALARM each pass tests the alarm, whose handler runs inside
// the wait, which then goes on.
static void
waitMs(clock_t ms)
{
clock_t now;
clock_t end;

    now = clock();
    // clock() gives (clock_t)-1 once past its range, and then there is no
    // wait.
    if( now == (clock_t)-1 )
    {
        return;
    }
    end = (now + ms);
    while( 1 )
    {
#ifdef __C1_ALARM
        __c1_alwait();
#endif
        now = clock();
        if( (now >= end) || (now == (clock_t)-1) )
        {
            return;
        }
    }
}

// Waits usec microseconds, rounded up to the millisecond.
// Returns 0.
int
usleep(useconds_t usec)
{
    waitMs((clock_t)((usec + 999) / 1000));
    return 0;
}

// Waits seconds seconds.
// Returns 0, the seconds left unslept.
unsigned int
sleep(unsigned int seconds)
{
    waitMs((clock_t)seconds * 1000L);
    return 0;
}
