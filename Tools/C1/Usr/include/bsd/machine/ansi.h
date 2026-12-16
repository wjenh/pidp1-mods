#ifndef COMPAT_BSD_ANSI_H
#define COMPAT_BSD_ANSI_H
// This is part of a compatibility library for helping with compiling BSD C programs.
// This is the same hack BSD used for handling the same def in different sys includes.
// Standard headers then use:
//     #ifdef _BSD_SIZE_T_
//     typedef _BSD_SIZE_T_ size_t;
//     #undef _BSD_SIZE_T_
//     #endif
// Each BSD port carries its own machine's values here, and these are c1's.
// The layer never gives one of c1's types another value.
// The c1 library is compiled with each program, through the program's -I,
// so a size_t other than c1's would change the library's size arithmetic.
// Also, c1's <stddef.h> and <time.h> refuse a typedef that conflicts with
// theirs.
// A typedef repeated exactly as c1 has it is accepted.
// 16-Dec-2026 claude - comments cleaned for the release.

#define _BSD_CLOCK_T_   long            // c1's <time.h>
#define _BSD_SIZE_T_    unsigned        // c1's <stddef.h>, 18 bits, any byte address
#define _BSD_SSIZE_T_   int             // c1's <unistd.h>
#define _BSD_TIME_T_    long            // c1's <time.h>
#define _BSD_OFF_T_     long            // c1's <unistd.h>
#define _BSD_PTRDIFF_T_ int             // c1's <stddef.h>
#define _BSD_UID_T_     unsigned short
#define _BSD_GID_T_     unsigned short

#endif
