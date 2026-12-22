// accepted.c - the curses calls that are accepted and do nothing, since this
// terminal needs nothing done.
//
// A setting that an is_ call reports is kept in the window's _flags and has no
// other effect.
// The cursor is placed even under leaveok.
// The VT100 is never asked to insert or delete, whatever idlok and idcok set.
// A refresh waits for the program's call even under immedok.
// A keypad key's sequence is waited for ESCDELAY ms even under notimeout.
//
// 21-Dec-2026 claude - written.
// 22-Dec-2026 claude - comments cleaned for the release.

#include "cursescore.h"

#define MOUSE_INTERVAL 166      // ncurses' click time in ms, a sixth of a second

static int gInterval = MOUSE_INTERVAL;

// Sets or clears bit in win's _flags.
static void
setFlag(WINDOW *win, unsigned bit, int bf)
{
    win->_flags = ( bf?(win->_flags | bit):(win->_flags & ~bit) );
}

// Records the setting for is_idlok.
// Returns OK.
int
idlok(WINDOW *win, bool bf)
{
    setFlag(win, _CURS_IDLOK, bf);
    return OK;
}

// Records the setting for is_idcok.
// A new window has idcok on, as in ncurses, so the bit is set when it is
// turned off.
void
idcok(WINDOW *win, bool bf)
{
    setFlag(win, _CURS_NOIDCOK, !bf);
}

// Records the setting for is_immedok.
void
immedok(WINDOW *win, bool bf)
{
    setFlag(win, _CURS_IMMEDOK, bf);
}

// Records the setting for is_leaveok.
// Returns OK.
int
leaveok(WINDOW *win, bool bf)
{
    setFlag(win, _CURS_LEAVEOK, bf);
    return OK;
}

// Records the setting for is_notimeout.
// Returns OK.
int
notimeout(WINDOW *win, bool bf)
{
    setFlag(win, _CURS_NOTIMEOUT, bf);
    return OK;
}

// Returns OK, since the console's chars are always 7 bits.
int
meta(WINDOW *win, bool bf)
{
    return OK;
}

// Returns OK, since a ^C flushes nothing.
int
intrflush(WINDOW *win, bool bf)
{
    return OK;
}

// Returns OK, since output never waits for typeahead.
int
typeahead(int fd)
{
    return OK;
}

// Does nothing, since a ^C flushes nothing.
void
qiflush(void)
{
}

// Does nothing, since a ^C flushes nothing.
void
noqiflush(void)
{
}

// Does nothing, since the screen's size is fixed.
void
use_env(bool bf)
{
}

// Does nothing, since the screen's size is fixed.
void
use_tioctl(bool bf)
{
}

// Does nothing, since the screen's size is fixed.
void
filter(void)
{
}

// Does nothing, since the screen's size is fixed.
void
nofilter(void)
{
}

// Returns TRUE, the previous setting, since the extended names have no effect.
int
use_extended_names(bool bf)
{
    return TRUE;
}

// Returns 0, the previous trace mask, since there is no trace.
unsigned
curses_trace(const unsigned mask)
{
    return 0;
}

// Does nothing, since there is no trace.
void
trace(const unsigned mask)
{
}

// Returns OK for color pair 0, the only pair, else ERR.
int
wcolor_set(WINDOW *win, short pair, void *optsP)
{
    return ( (pair == 0)?OK:ERR );
}

// Sets the click interval to ms, or leaves it for a negative ms.
// Nothing reads the interval, since there is no mouse.
// Returns the previous interval.
int
mouseinterval(int ms)
{
int had;

    had = gInterval;
    if( ms >= 0 )
    {
        gInterval = ms;
    }
    return had;
}
