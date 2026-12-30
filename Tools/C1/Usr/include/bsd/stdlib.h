#ifndef COMPAT_BSD_STDLIB_H
#define COMPAT_BSD_STDLIB_H
// This is part of a compatibility library for helping with compiling BSD C programs.
// Implemented here:
// random(), srandom() and srandomdev(), arc4random(), and getopt(),
// which older BSD declared here and later BSD in <unistd.h>.
// All are functions, so a program can take their address or name a
// variable random.
// 16-Dec-2026 claude - comments cleaned for the release.

#pragma library(bsd)

#include_next <stdlib.h>

// random() is rand(), so random() and rand() share one sequence, and a
// value is 0 to RAND_MAX (0377777), never BSD's 0 to 2**31-1.
long random(void);
void srandom(unsigned long seed);
void srandomdev(void);

// arc4random's values are 34 bits, two rand() draws joined, not BSD's 32.
// arc4random_uniform's are uniform below its bound.
unsigned long arc4random(void);
unsigned long arc4random_uniform(unsigned long bound);

// The getopt() function and its globals
extern char *optarg;
extern int optind;
extern int opterr;
extern int optopt;
extern int optreset;

int getopt(int argc, char * const argv[], const char *optstring);

// The layer's getenv() replaces c1's, as a package's definition does.
// A name given a value by the command line's settings, c1's -env or a
// #pragma env has that value.
// Any other name has the layer's fixed values, TERM vt100, HOME ".", and
// USER and LOGNAME "user", as <pwd.h>'s, else NULL.
// The getenv() of c1 has the values given alone.

// The bounds and value of strtonum are long, not BSD's long long, which c1
// does not have.
// A 36-bit long holds -34359738367 to 34359738367.
// Returns the number of s within minval to maxval, *errstr NULL, else 0
// with *errstr "invalid", "too small" or "too large" and errno EINVAL or
// ERANGE.
long strtonum(const char *s, long minval, long maxval, const char **errstr);

// Returns the program's name, c1's __C1_PROG_NAME, or "prog" without one.
const char *getprogname(void);

#endif
