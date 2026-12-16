#ifndef COMPAT_BSD_TERMIOS_H
#define COMPAT_BSD_TERMIOS_H
// This is part of a compatibility library for helping with compiling BSD C programs.
// c1's <termios.h>, with BSD's name for its output tab expansion, which c1
// keeps in c_oflag and does not act on.
// 16-Dec-2026 claude - comments cleaned for the release.

#include_next <termios.h>

#ifndef OXTABS
#define OXTABS XTABS
#endif

#endif
