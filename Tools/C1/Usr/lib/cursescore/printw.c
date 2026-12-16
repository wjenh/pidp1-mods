// printw.c - the curses printw family.
//
// Each call formats into one buffer of a row's width using vsnprintf, then
// adds the text by waddnstr, so a call writes at most COLS chars, the
// rest are dropped.
// This is a separate file so a program that never prints through curses
// doesn't link it unnecessarily.
//
// 07-Dec-2026 wje - edited for release.
// 16-Dec-2026 claude - comments cleaned for the release.

#include "cursescore.h"
#include <stdio.h>
#include <stdarg.h>

static char gText[COLS + 1];

// Format by ap into gText and add it at win's cursor.
// Returns waddnstr's OK or ERR.
int
vwprintw(WINDOW *win, const char *fmtP, va_list ap)
{
    vsnprintf(gText, sizeof(gText), fmtP, ap);
    return waddnstr(win, gText, -1);
}

// vwprintw by a variable argument list.
int
wprintw(WINDOW *win, const char *fmtP, ...)
{
va_list ap;
int status;

    va_start(ap, fmtP);
    status = vwprintw(win, fmtP, ap);
    va_end(ap);
    return status;
}

// wprintw on stdscr.
int
printw(const char *fmtP, ...)
{
va_list ap;
int status;

    va_start(ap, fmtP);
    status = vwprintw(stdscr, fmtP, ap);
    va_end(ap);
    return status;
}

// printw at (y, x).
// Returns ERR when the move fails, else as printw.
int
mvprintw(int y, int x, const char *fmtP, ...)
{
va_list ap;
int status;

    if( wmove(stdscr, y, x) == ERR )
    {
        return ERR;
    }
    va_start(ap, fmtP);
    status = vwprintw(stdscr, fmtP, ap);
    va_end(ap);
    return status;
}

// wprintw at win's (y, x).
// Returns ERR when the move fails, else as wprintw.
int
mvwprintw(WINDOW *win, int y, int x, const char *fmtP, ...)
{
va_list ap;
int status;

    if( wmove(win, y, x) == ERR )
    {
        return ERR;
    }
    va_start(ap, fmtP);
    status = vwprintw(win, fmtP, ap);
    va_end(ap);
    return status;
}
