#ifndef COMPAT_BSD_SYS_IOCTL_H
#define COMPAT_BSD_SYS_IOCTL_H
// This is part of a compatibility library for helping with compiling BSD C programs.
// Implemented here is ioctl() for the terminal's size, the one request
// the BSD programs make of it.
// 16-Dec-2026 claude - comments cleaned for the release.

#pragma library(bsd)

#include <sys/types.h>

struct winsize {
    unsigned short ws_row;      /* rows, in characters */
    unsigned short ws_col;      /* columns, in characters */
    unsigned short ws_xpixel;   /* width, in pixels */
    unsigned short ws_ypixel;   /* height, in pixels */
};

#define TIOCGWINSZ 0x40087468

// TIOCGWINSZ on the console (0, 1 or 2) gives the fixed VT100's 24 rows
// and 80 columns, the pixels 0, and returns 0.
// Any other request or descriptor returns -1 with errno ENOTTY.
int ioctl(int fd, unsigned long request, ...);

#endif
