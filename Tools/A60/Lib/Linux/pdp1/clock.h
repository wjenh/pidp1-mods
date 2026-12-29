// clock.h - c1's <pdp1/clock.h> for a program that runs on Linux.

#ifndef _LINUX_CLOCK_H
#define _LINUX_CLOCK_H

#include <errno.h>
#include <stdio.h>
#include <time.h>

static long long a_countdownEnd;    // in milliseconds

// Returns a clock's milliseconds.
static inline long long
a_milliseconds(clockid_t clock)
{
struct timespec now;

    clock_gettime(clock, &now);
    return( (now.tv_sec * 1000LL) + (now.tv_nsec / 1000000) );
}

// Waits for ms milliseconds.
// What the program has written is seen before the wait, as it is on a PDP-1.
static inline void
clk_delay(long ms)
{
struct timespec left;

    fflush(stdout);
    if( ms <= 0 )
    {
        return;
    }
    left.tv_sec = ms / 1000;
    left.tv_nsec = (ms % 1000) * 1000000;
    while( nanosleep(&left, &left) && (errno == EINTR) )
    {
    }
}

// The milliseconds since the minute began.
#define clk_ms() ((int)(a_milliseconds(CLOCK_REALTIME) % 60000))
#define clk_start(ms) (a_countdownEnd = a_milliseconds(CLOCK_MONOTONIC) + (ms))
#define clk_done() (a_milliseconds(CLOCK_MONOTONIC) >= a_countdownEnd)

#endif
