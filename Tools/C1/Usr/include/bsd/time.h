#ifndef COMPAT_BSD_TIME_H
#define COMPAT_BSD_TIME_H
// This is part of a compatibility library for helping with compiling BSD C programs.
// Implemented here are struct timespec and clock_gettime().
// 16-Dec-2026 claude - comments cleaned for the release.

#pragma library(bsd)

#include_next <time.h>

struct timespec {
    long tv_sec;    /* seconds */
    long tv_nsec;   /* and nanoseconds */
};

typedef int clockid_t;

#define CLOCK_REALTIME 0
#define CLOCK_MONOTONIC 3

// CLOCK_REALTIME's seconds are time()'s, its nanoseconds clock()'s
// milliseconds within the second, as gettimeofday() gives them
// (<sys/time.h>).
// CLOCK_MONOTONIC is clock()'s milliseconds since the program started, so
// it never goes back while clock() lasts.
// Returns 0, or -1 with errno EINVAL for another clock or a clock that
// has run out.
int clock_gettime(clockid_t clock_id, struct timespec *tp);

#endif
