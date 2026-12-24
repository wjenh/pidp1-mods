// poll() and ppoll() for the BSD compatibility package.
// The console is ready to read when console_ready() says so, DCS2 only.
// Every other open descriptor is always ready, as a file is.
// In a program with #pragma console(none) descriptors 0, 1 and 2 are not
// open, so they give POLLNVAL.
// The wait reads clock(), so a program calling either has c1's start-up
// code enable that clock.
//
// 16-Dec-2026 claude - comments cleaned for the release.
// 23-Dec-2026 claude - #pragma console(none), under __C1_NO_CONSOLE.

#include <poll.h>
#include <fcntl.h>
#include <pdp1/console.h>

#ifdef __C1_ALARM
// In c1's run-time, the alarm's test, which raises SIGALRM when it is due.
void __c1_alwait(void);
#endif

// Sets each entry's revents.
// Returns how many are not 0.
static int
scanFds(struct pollfd *fdsP, nfds_t nfds)
{
nfds_t i;
int ready;
short got;

    ready = 0;
    for( i = 0; i < nfds; i++ )
    {
        got = 0;
        if( fdsP[i].fd >= 0 )
        {
#ifndef __C1_NO_CONSOLE
            if( fdsP[i].fd <= 2 )
            {
                if( (fdsP[i].events & (POLLIN | POLLRDNORM)) && console_ready() )
                {
                    got = (fdsP[i].events & (POLLIN | POLLRDNORM));
                }
                got = (got | (fdsP[i].events & POLLOUT));
            }
            else
#endif
            if( fcntl(fdsP[i].fd, F_GETFL) < 0 )
            {
                got = POLLNVAL;
            }
            else
            {
                got = (fdsP[i].events & (POLLIN | POLLRDNORM | POLLOUT));
            }
        }
        fdsP[i].revents = got;
        if( got )
        {
            ready++;
        }
    }
    return ready;
}

// Waits until an entry is ready or ms milliseconds have passed, without a
// limit for ms negative.
// Under __C1_ALARM each pass tests the alarm, whose handler runs inside
// the wait, which then goes on.
// Returns how many are ready, 0 when the time ran out first.
static int
pollMs(struct pollfd *fdsP, nfds_t nfds, long ms)
{
clock_t start;
clock_t now;
int ready;

    start = clock();
    for( ;; )
    {
#ifdef __C1_ALARM
        __c1_alwait();
#endif
        ready = scanFds(fdsP, nfds);
        if( ready > 0 )
        {
            return ready;
        }
        if( ms >= 0L )
        {
            // clock() gives (clock_t)-1 once past its range, and then
            // there is no wait.
            now = clock();
            if( (start == (clock_t)-1) || (now == (clock_t)-1) || ((now - start) >= ms) )
            {
                return 0;
            }
        }
    }
}

// Waits on fdsP for timeout milliseconds, INFTIM (any negative) for no
// limit.
// Returns how many are ready, 0 when the time ran out first.
int
poll(struct pollfd *fdsP, nfds_t nfds, int timeout)
{
    return pollMs(fdsP, nfds, (long)timeout);
}

// Waits on fdsP for *timeoutP, rounded up to the millisecond, NULL for no
// limit.
// sigmaskP is ignored, since the layer's masks block nothing.
// Returns how many are ready, 0 when the time ran out first.
int
ppoll(struct pollfd *fdsP, nfds_t nfds, const struct timespec *timeoutP, const sigset_t *sigmaskP)
{
long ms;

    (void)sigmaskP;
    ms = -1L;
    if( timeoutP )
    {
        ms = 0L;
        if( (timeoutP->tv_sec > 0L) || ((timeoutP->tv_sec == 0L) && (timeoutP->tv_nsec > 0L)) )
        {
            ms = ((timeoutP->tv_sec * 1000L) + ((timeoutP->tv_nsec + 999999L) / 1000000L));
        }
    }
    return pollMs(fdsP, nfds, ms);
}
