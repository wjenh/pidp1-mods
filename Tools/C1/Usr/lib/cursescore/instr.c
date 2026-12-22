// instr.c - a row's chars read back, and a char added and shown immediately.
//
// 21-Dec-2026 claude - written.
// 22-Dec-2026 claude - comments cleaned for the release.

#include "cursescore.h"

// Copies up to n chars from the cursor to the right edge into sP, or all of
// them when n is negative, without their attributes, and ends them with a NUL.
// Returns the count copied.
int
winnstr(WINDOW *win, char *sP, int n)
{
unsigned char *cellP;
int count;
int i;

    count = (win->_cols - win->_curx);
    if( (n >= 0) && (n < count) )
    {
        count = n;
    }
    cellP = &win->_rows[win->_cury][win->_curx];
    for( i = count; i > 0; i-- )
    {
        *sP = (*cellP & A_CHARTEXT);
        sP++;
        cellP++;
    }
    *sP = '\0';
    return count;
}

// Adds ch by waddch and refreshes win.
// Returns waddch's value.
int
wechochar(WINDOW *win, chtype ch)
{
int status;

    status = waddch(win, ch);
    wrefresh(win);
    return status;
}
