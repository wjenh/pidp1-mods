#ifndef COMPAT_BSD_SYS_PARAM_H
#define COMPAT_BSD_SYS_PARAM_H
// This is part of a compatibility library for helping with compiling BSD C programs.
// The system's sizes the BSD programs size their buffers by, and the
// small macros that came with them.
// PATH_MAX is c1's FILENAME_MAX, the longest name a device or host file
// can have, not BSD's 1024.
// A 1024-char buffer is 512 PDP-1 words.
// 16-Dec-2026 claude - comments cleaned for the release.

#include <sys/types.h>
#include <limits.h>
#include <stdio.h>

#define MAXLOGNAME 32           /* a login name and its NUL */
#define MAXHOSTNAMELEN 256
#ifndef PATH_MAX
#define PATH_MAX FILENAME_MAX
#endif
#define MAXPATHLEN PATH_MAX

#define NBBY 9                  /* bits in a char */

#ifndef MIN
#define MIN(a, b) (((a) < (b))?(a):(b))
#endif
#ifndef MAX
#define MAX(a, b) (((a) > (b))?(a):(b))
#endif
#define nitems(x) (sizeof((x)) / sizeof((x)[0]))
#define howmany(x, y) (((x) + ((y) - 1)) / (y))
#define roundup(x, y) ((((x) + ((y) - 1)) / (y)) * (y))
#define powerof2(x) ((((x) - 1) & (x)) == 0)

#endif
