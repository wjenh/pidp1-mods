// ioctl() for the BSD compatibility package, for the terminal's size
// alone.
// The console is a fixed 80 by 24 VT100.
// In a program with #pragma console(none) there is no terminal.
//
// 16-Dec-2026 claude - comments cleaned for the release.
// 23-Dec-2026 claude - #pragma console(none), under __C1_NO_CONSOLE.

#include <sys/ioctl.h>
#include <stdarg.h>
#include <errno.h>

// Fills the struct winsize its argument points to, for TIOCGWINSZ on the
// console (0, 1 or 2).
// Returns 0 for that, else -1 with errno ENOTTY, or EBADF for one of the
// three in a program with no console.
int
ioctl(int fd, unsigned long request, ...)
{
#ifdef __C1_NO_CONSOLE
    // 0, 1 and 2 are not open, and any other is no terminal.
    errno = ( ((fd >= 0) && (fd <= 2))?EBADF:ENOTTY );
    return -1;
#else
va_list ap;
struct winsize *wsP;

    if( (fd >= 0) && (fd <= 2) && (request == TIOCGWINSZ) )
    {
        va_start(ap, request);
        wsP = va_arg(ap, struct winsize *);
        va_end(ap);
        wsP->ws_row = 24;
        wsP->ws_col = 80;
        wsP->ws_xpixel = 0;
        wsP->ws_ypixel = 0;
        return 0;
    }
    errno = ENOTTY;
    return -1;
#endif
}
