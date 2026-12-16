#ifndef COMPAT_BSD_SYS_TIME_H
#define COMPAT_BSD_SYS_TIME_H
// This is part of a compatibility library for helping with compiling BSD C programs.
// Implemented here are the sys/time.h replacements.
// The guard is the layer's own, not c1's <time.h>'s, so either header can
// be included first and each brings all of itself.
// 16-Dec-2026 claude - comments cleaned for the release.
#pragma library(bsd)

#include <time.h>
#include <sys/types.h>

/* Core 4.3BSD time structures */
struct timeval {
    long tv_sec;   /* seconds */
    long tv_usec;  /* and microseconds */
};

struct timezone {
    int tz_minuteswest; /* minutes west of Greenwich */
    int tz_dsttime;     /* type of dst correction */
};

struct itimerval {
    struct timeval it_interval; /* timer interval */
    struct timeval it_value;    /* current value */
};

/* 4.3BSD DST constants */
#define DST_NONE    0   /* not on dst */
#define DST_USA     1   /* USA style dst */
#define DST_AUST    2   /* Australian style dst */
#define DST_WET     3   /* Western European dst */
#define DST_MET     4   /* Middle European dst */
#define DST_EET     5   /* Eastern European dst */
#define DST_CAN     6   /* Canada */
#define DST_GB      7   /* Great Britain and Eire */
#define DST_RUM     8   /* Romania */
#define DST_TUR     9   /* Turkey */
#define DST_AUSTALT 10  /* Australian style with shift in 1986 */

/* 4.3BSD Interval timer constants */
#define ITIMER_REAL    0
#define ITIMER_VIRTUAL 1
#define ITIMER_PROF    2

/* timeval manipulation macros (with fixed <= and >= comparison) */
#define timerclear(tvp)        ((tvp)->tv_sec = (tvp)->tv_usec = 0)
#define timerisset(tvp)        ((tvp)->tv_sec || (tvp)->tv_usec)
#define timercmp(tvp, uvp, cmp) \
    (((tvp)->tv_sec == (uvp)->tv_sec) ? \
     ((tvp)->tv_usec cmp (uvp)->tv_usec) : \
     ((tvp)->tv_sec cmp (uvp)->tv_sec))

/* timespec manipulation macros, struct timespec being <time.h>'s */
#define timespecclear(tsp)      ((tsp)->tv_sec = (tsp)->tv_nsec = 0)
#define timespecisset(tsp)      ((tsp)->tv_sec || (tsp)->tv_nsec)
#define timespeccmp(tsp, usp, cmp) \
    (((tsp)->tv_sec == (usp)->tv_sec) ? \
     ((tsp)->tv_nsec cmp (usp)->tv_nsec) : \
     ((tsp)->tv_sec cmp (usp)->tv_sec))
#define timespecadd(tsp, usp, vsp) \
    do { \
        (vsp)->tv_sec = (tsp)->tv_sec + (usp)->tv_sec; \
        (vsp)->tv_nsec = (tsp)->tv_nsec + (usp)->tv_nsec; \
        if( (vsp)->tv_nsec >= 1000000000L ) { \
            (vsp)->tv_sec++; \
            (vsp)->tv_nsec -= 1000000000L; \
        } \
    } while( 0 )
#define timespecsub(tsp, usp, vsp) \
    do { \
        (vsp)->tv_sec = (tsp)->tv_sec - (usp)->tv_sec; \
        (vsp)->tv_nsec = (tsp)->tv_nsec - (usp)->tv_nsec; \
        if( (vsp)->tv_nsec < 0 ) { \
            (vsp)->tv_sec--; \
            (vsp)->tv_nsec += 1000000000L; \
        } \
    } while( 0 )

// Package functions, so a program calling one carries one copy of it.
// The seconds of gettimeofday are time()'s, 0 when time() fails.
// Its microseconds are clock()'s milliseconds within the second, for
// seeding and frame timing, not a fraction of time()'s second.
// The zone is UTC with no DST, since the clock knows no zone.
// The call settimeofday changes nothing.
// ITIMER_REAL is c1's alarm, kept in milliseconds, the one alarm that
// <unistd.h>'s alarm() also sets.
// The call setitimer sets it due after it_value and then every
// it_interval, or clears it for an it_value of 0, and SIGALRM comes at a
// wait (<signal.h>).
// The call getitimer reads it.
// ITIMER_VIRTUAL and ITIMER_PROF do not exist, so they set nothing and give
// zeros.
// Each returns 0, and setitimer returns -1 with errno EINVAL for a time out
// of range.
int gettimeofday(struct timeval *tv, struct timezone *tz);
int settimeofday(const struct timeval *tv, const struct timezone *tz);
int getitimer(int which, struct itimerval *curr_value);
int setitimer(int which, const struct itimerval *new_value, struct itimerval *old_value);

#endif
