#ifndef COMPAT_BSD_TERM_H
#define COMPAT_BSD_TERM_H
// This is part of a compatibility library for helping with compiling BSD C programs.
// The BSD programs that include <term.h> use its termcap calls alone,
// which <termcap.h> has.
// Terminfo's calls are not implemented.
// It brings <termios.h>, as BSD's does, which some of them rely on.
// 16-Dec-2026 claude - comments cleaned for the release.

#include <termios.h>
#include <termcap.h>

#endif
