// lines.c - lines drawn from the cursor, and attributes changed in place.
//
// Each call leaves the cursor where it is, stores a cell only where it
// differs, and widens a row's changed range once for the row.
//
// 21-Dec-2026 claude - written.
// 22-Dec-2026 claude - comments cleaned for the release.

#include "cursescore.h"

// Stores cell in win's row y from column first to last, marking the columns
// that changed.
static void
fillRow(WINDOW *win, int y, int first, int last, unsigned cell)
{
unsigned char *cellP;
int x;
int lo;
int hi;

    lo = NO_RANGE;
    hi = -1;
    cellP = &win->_rows[y][first];
    for( x = first; x <= last; x++ )
    {
        if( *cellP != cell )
        {
            *cellP = cell;
            if( hi < 0 )
            {
                lo = x;
            }
            hi = x;
        }
        cellP++;
    }
    if( hi >= 0 )
    {
        __curs_touch(win, y, lo, hi);
    }
}

// Returns the cell that ch draws, with ch's attributes and the window's.
// A ch with no char draws dflt.
static unsigned
lineCell(WINDOW *win, chtype ch, unsigned dflt)
{
    if( (ch & A_CHARTEXT) == 0 )
    {
        ch = (ch | dflt);
    }
    return ((ch & (A_CHARTEXT | CELL_ATTRS)) | win->_attrs);
}

// Draws n cells of ch from the cursor to the right, stopping at the window's
// edge.
// A ch with no char draws ACS_HLINE.
// Returns OK.
int
whline(WINDOW *win, chtype ch, int n)
{
int last;

    last = (win->_curx + n - 1);
    if( last >= win->_cols )
    {
        last = (win->_cols - 1);
    }
    if( last >= win->_curx )
    {
        fillRow(win, win->_cury, win->_curx, last, lineCell(win, ch, ACS_HLINE));
    }
    return OK;
}

// Draws n cells of ch from the cursor down, stopping at the window's bottom.
// A ch with no char draws ACS_VLINE.
// Returns OK.
int
wvline(WINDOW *win, chtype ch, int n)
{
unsigned cell;
int y;
int last;

    cell = lineCell(win, ch, ACS_VLINE);
    last = (win->_cury + n - 1);
    if( last >= win->_lines )
    {
        last = (win->_lines - 1);
    }
    for( y = win->_cury; y <= last; y++ )
    {
        fillRow(win, y, win->_curx, win->_curx, cell);
    }
    return OK;
}

// Sets the attributes of n cells from the cursor, or to the row's end for an
// n of -1, and keeps their chars.
// Returns OK.
// Notes:
// - A cell keeps only A_BOLD and A_REVERSE of attr.
// - pair is not used, since there is no color.
int
wchgat(WINDOW *win, int n, attr_t attr, short pair, const void *optsP)
{
unsigned char *cellP;
unsigned cell;
int x;
int lo;
int hi;

    lo = NO_RANGE;
    hi = -1;
    attr = (attr & CELL_ATTRS);
    x = win->_curx;
    cellP = &win->_rows[win->_cury][x];
    while( (x < win->_cols) && ((n == -1) || (n > 0)) )
    {
        cell = ((*cellP & A_CHARTEXT) | attr);
        if( *cellP != cell )
        {
            *cellP = cell;
            if( hi < 0 )
            {
                lo = x;
            }
            hi = x;
        }
        cellP++;
        x++;
        if( n > 0 )
        {
            n--;
        }
    }
    if( hi >= 0 )
    {
        __curs_touch(win, win->_cury, lo, hi);
    }
    return OK;
}
