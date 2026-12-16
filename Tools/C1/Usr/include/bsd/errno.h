#ifndef COMPAT_BSD_ERRNO_H
#define COMPAT_BSD_ERRNO_H
// This is part of a compatibility library for helping with compiling BSD C programs.
// Implemented here are the codes c1's <errno.h> lacks that the layer
// gives or the BSD programs name, glibc's numbers as c1's own are.
// 16-Dec-2026 claude - comments cleaned for the release.

#include_next <errno.h>

#ifndef EPERM
#define EPERM 1         /* not allowed, as kill() of another signal or pid */
#endif
#ifndef EINTR
#define EINTR 4         /* never given, since nothing interrupts a call */
#endif
#ifndef ENAMETOOLONG
#define ENAMETOOLONG 36 /* a name too long */
#endif

#endif
