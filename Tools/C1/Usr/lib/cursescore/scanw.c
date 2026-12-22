// scanw.c - the curses scanw family.
//
// Each call reads a line by wgetnstr into one buffer of a row's width,
// then converts it by vsscanf.
// This is a separate file so a program that never scans through curses
// doesn't link it.
//
// 21-Dec-2026 claude - written.
// 22-Dec-2026 claude - comments cleaned for the release.

#include "cursescore.h"
#include <stdio.h>
#include <stdarg.h>

static char gLine[COLS + 1];

// Reads a line at win's cursor by wgetnstr and converts it by ap.
// Returns vsscanf's count, or ERR when the read fails or vsscanf returns
// EOF.
int
vw_scanw(WINDOW *win, const char *fmtP, va_list ap)
{
int count;

    if( wgetnstr(win, gLine, COLS) == ERR )
    {
        return ERR;
    }
    count = vsscanf(gLine, fmtP, ap);
    return ( (count == EOF)?ERR:count );
}

// Scans as vw_scanw does, by a variable argument list.
// Returns as vw_scanw does.
int
wscanw(WINDOW *win, const char *fmtP, ...)
{
va_list ap;
int count;

    va_start(ap, fmtP);
    count = vw_scanw(win, fmtP, ap);
    va_end(ap);
    return count;
}

// Scans as wscanw does, on stdscr.
// Returns as wscanw does.
int
scanw(const char *fmtP, ...)
{
va_list ap;
int count;

    va_start(ap, fmtP);
    count = vw_scanw(stdscr, fmtP, ap);
    va_end(ap);
    return count;
}

// Moves to (y, x) and scans as scanw does.
// Returns ERR when the move fails, else as scanw does.
int
mvscanw(int y, int x, const char *fmtP, ...)
{
va_list ap;
int count;

    if( wmove(stdscr, y, x) == ERR )
    {
        return ERR;
    }
    va_start(ap, fmtP);
    count = vw_scanw(stdscr, fmtP, ap);
    va_end(ap);
    return count;
}

// Moves to win's (y, x) and scans as wscanw does.
// Returns ERR when the move fails, else as wscanw does.
int
mvwscanw(WINDOW *win, int y, int x, const char *fmtP, ...)
{
va_list ap;
int count;

    if( wmove(win, y, x) == ERR )
    {
        return ERR;
    }
    va_start(ap, fmtP);
    count = vw_scanw(win, fmtP, ap);
    va_end(ap);
    return count;
}
