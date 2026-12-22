// winmove.c - windows moved, copied and overlaid, and the marks of what
// changed.
//
// A window's changes are marked in its root's ranges (core.c), which its
// subwindows share.
// A subwindow's changes are already its ancestors', so the sync calls have
// nothing to do.
// Mvwin moves only a window made by newwin.
// A subwindow shows its parent's cells, so it cannot move apart from them.
// Mvderwin moves a subwindow's view of its parent and its place on the screen
// together.
//
// 21-Dec-2026 claude - written.
// 22-Dec-2026 claude - comments cleaned for the release.

#include "cursescore.h"
#include <stdlib.h>

// Moves win to (y, x) on the screen and marks it changed, so its next refresh
// draws it there.
// Returns ERR for stdscr, a subwindow, or a place it does not fit, else OK.
// Notes:
// - What win covered stays on the screen until it is drawn over.
int
mvwin(WINDOW *win, int y, int x)
{
    if( (win == stdscr) || (win->_root != win) || (y < 0) || (x < 0)
        || ((y + win->_lines) > LINES) || ((x + win->_cols) > COLS) )
    {
        return ERR;
    }
    win->_begy = y;
    win->_begx = x;
    return touchwin(win);
}

// Moves subwindow win to (pary, parx) within its parent, so it shows the
// parent's cells there, and marks it changed.
// Returns ERR when win is not a subwindow or does not fit there, else OK.
int
mvderwin(WINDOW *win, int pary, int parx)
{
WINDOW *parP;
int i;

    parP = win->_parent;
    if( (parP == NULL) || (pary < 0) || (parx < 0)
        || ((pary + win->_lines) > parP->_lines) || ((parx + win->_cols) > parP->_cols) )
    {
        return ERR;
    }
    for( i = 0; i < win->_lines; i++ )
    {
        win->_rows[i] = (parP->_rows[pary + i] + parx);
    }
    win->_pary = pary;
    win->_parx = parx;
    win->_begy = (parP->_begy + pary);
    win->_begx = (parP->_begx + parx);
    win->_offy = (parP->_offy + pary);
    win->_offx = (parP->_offx + parx);
    return touchwin(win);
}

// Returns a copy of win of the same size and in the same place, or NULL when
// the heap or the slots have no room.
// Notes:
// - The copy has win's cells, cursor, attributes, settings, scrolling region
//   and delay.
// - Its cells are separate even when win shares another window's.
// - A row of win changed since its refresh is also changed in the copy.
WINDOW *
dupwin(WINDOW *win)
{
WINDOW *newP;
WinSlot *fromP;
WinSlot *toP;
unsigned char *srcP;
unsigned char *dstP;
int y;
int x;

    newP = newwin(win->_lines, win->_cols, win->_begy, win->_begx);
    if( newP == NULL )
    {
        return NULL;
    }
    for( y = 0; y < win->_lines; y++ )
    {
        srcP = win->_rows[y];
        dstP = newP->_rows[y];
        for( x = win->_cols; x > 0; x-- )
        {
            *dstP = *srcP;
            dstP++;
            srcP++;
        }
        // A change that win has not yet copied to the screen is also a
        // change in the copy.
        if( is_linetouched(win, y) )
        {
            __curs_touch(newP, y, 0, (win->_cols - 1));
        }
    }
    newP->_cury = win->_cury;
    newP->_curx = win->_curx;
    newP->_attrs = win->_attrs;
    newP->_flags = (win->_flags & (_CURS_SLOT - 1));
    fromP = __curs_slot(win, 0);
    if( fromP != NULL )
    {
        toP = __curs_slot(newP, 1);
        if( toP == NULL )
        {
            free(newP);
            return NULL;
        }
        *toP = *fromP;
    }
    return newP;
}

// Copies the rectangle of srcP from (sminrow, smincol) to dstP's rows dminrow
// to dmaxrow, columns dmincol to dmaxcol.
// Returns ERR when the rectangle is not entirely inside both windows, else OK.
// Notes:
// - A cell is stored only where it differs.
// - Under overlayOnly a blank of srcP is not copied.
int
copywin(const WINDOW *srcP, WINDOW *dstP, int sminrow, int smincol, int dminrow,
        int dmincol, int dmaxrow, int dmaxcol, int overlayOnly)
{
unsigned char *fromP;
unsigned char *toP;
int sy;
int dy;
int dx;
int lo;
int hi;

    if( (sminrow < 0) || (smincol < 0) || (dminrow < 0) || (dmincol < 0)
        || (dmaxrow < dminrow) || (dmaxcol < dmincol)
        || (dmaxrow >= dstP->_lines) || (dmaxcol >= dstP->_cols)
        || ((sminrow + dmaxrow - dminrow) >= srcP->_lines)
        || ((smincol + dmaxcol - dmincol) >= srcP->_cols) )
    {
        return ERR;
    }
    sy = sminrow;
    for( dy = dminrow; dy <= dmaxrow; dy++ )
    {
        fromP = &srcP->_rows[sy][smincol];
        toP = &dstP->_rows[dy][dmincol];
        lo = NO_RANGE;
        hi = -1;
        for( dx = dmincol; dx <= dmaxcol; dx++ )
        {
            if( (*toP != *fromP) && (!overlayOnly || ((*fromP & A_CHARTEXT) != BLANK)) )
            {
                *toP = *fromP;
                if( hi < 0 )
                {
                    lo = dx;
                }
                hi = dx;
            }
            fromP++;
            toP++;
        }
        if( hi >= 0 )
        {
            __curs_touch(dstP, dy, lo, hi);
        }
        sy++;
    }
    return OK;
}

// Copies the part of srcP that overlaps dstP on the screen, by copywin.
// Returns ERR when they do not overlap, else copywin's value.
static int
overlap(const WINDOW *srcP, WINDOW *dstP, int overlayOnly)
{
int top;
int left;
int bottom;
int right;

    top = ( (srcP->_begy > dstP->_begy)?srcP->_begy:dstP->_begy );
    left = ( (srcP->_begx > dstP->_begx)?srcP->_begx:dstP->_begx );
    bottom = ( ((srcP->_begy + srcP->_lines) < (dstP->_begy + dstP->_lines))
               ?(srcP->_begy + srcP->_lines):(dstP->_begy + dstP->_lines) );
    right = ( ((srcP->_begx + srcP->_cols) < (dstP->_begx + dstP->_cols))
              ?(srcP->_begx + srcP->_cols):(dstP->_begx + dstP->_cols) );
    if( (top >= bottom) || (left >= right) )
    {
        return ERR;
    }
    return copywin(srcP, dstP, (top - srcP->_begy), (left - srcP->_begx),
                   (top - dstP->_begy), (left - dstP->_begx),
                   (bottom - 1 - dstP->_begy), (right - 1 - dstP->_begx), overlayOnly);
}

// Copies srcP's chars, except its blanks, over dstP where they overlap on the
// screen.
// Returns ERR when they do not overlap, else OK.
int
overlay(const WINDOW *srcP, WINDOW *dstP)
{
    return overlap(srcP, dstP, 1);
}

// Copies srcP's cells over dstP where they overlap on the screen.
// Returns ERR when they do not overlap, else OK.
int
overwrite(const WINDOW *srcP, WINDOW *dstP)
{
    return overlap(srcP, dstP, 0);
}

// Marks win's columns of row y unchanged, as far as the root's one range for
// the row allows.
// Notes:
// - The range is emptied, or loses the end that win's columns cover.
// - A range that extends past both sides of win's columns is kept entirely.
static void
untouchRow(WINDOW *win, int y)
{
WINDOW *rootP;
int *fP;
int *lP;
int lo;
int hi;

    rootP = win->_root;
    y += win->_offy;
    lo = win->_offx;
    hi = (lo + win->_cols - 1);
    fP = &rootP->_first[y];
    lP = &rootP->_last[y];
    if( (*fP > hi) || (*lP < lo) )
    {
        return;
    }
    if( lo <= *fP )
    {
        if( hi >= *lP )
        {
            *fP = NO_RANGE;
            *lP = -1;
        }
        else
        {
            *fP = (hi + 1);
        }
    }
    else if( hi >= *lP )
    {
        *lP = (lo - 1);
    }
}

// Marks n of win's rows from y entirely changed when changed is nonzero, else
// unchanged as far as untouchRow can.
// Returns ERR when y is outside the window, else OK.
int
wtouchln(WINDOW *win, int y, int n, int changed)
{
int end;

    if( (y < 0) || (y >= win->_lines) )
    {
        return ERR;
    }
    end = (y + n);
    if( end > win->_lines )
    {
        end = win->_lines;
    }
    for( ; y < end; y++ )
    {
        if( changed )
        {
            __curs_touch(win, y, 0, (win->_cols - 1));
        }
        else
        {
            untouchRow(win, y);
        }
    }
    return OK;
}

// Marks count of win's rows from start changed.
// Returns ERR when start is outside the window, else OK.
int
touchline(WINDOW *win, int start, int count)
{
    return wtouchln(win, start, count, 1);
}

// Marks every row of win unchanged.
// Returns OK.
int
untouchwin(WINDOW *win)
{
    return wtouchln(win, 0, win->_lines, 0);
}

// Returns TRUE when win's row line has a change not yet copied to the screen.
// Returns FALSE when it has none, or line is outside the window.
bool
is_linetouched(WINDOW *win, int line)
{
WINDOW *rootP;
int y;
int lo;

    if( (line < 0) || (line >= win->_lines) )
    {
        return FALSE;
    }
    rootP = win->_root;
    y = (line + win->_offy);
    lo = win->_offx;
    return ( (rootP->_first[y] <= (lo + win->_cols - 1)) && (rootP->_last[y] >= lo) );
}

// Returns TRUE when a row of win has a change not yet copied to the
// screen.
bool
is_wintouched(WINDOW *win)
{
int y;

    for( y = 0; y < win->_lines; y++ )
    {
        if( is_linetouched(win, y) )
        {
            return TRUE;
        }
    }
    return FALSE;
}

// Marks num of win's rows from beg changed in the window and on the screen,
// so its refresh sends them entirely.
// Returns ERR when beg is past the window, else OK.
int
wredrawln(WINDOW *win, int beg, int num)
{
int end;
int right;
int y;

    if( beg < 0 )
    {
        beg = 0;
    }
    if( beg >= win->_lines )
    {
        return ERR;
    }
    end = (beg + num);
    if( end > win->_lines )
    {
        end = win->_lines;
    }
    right = (win->_begx + win->_cols - 1);
    for( y = beg; y < end; y++ )
    {
        __curs_touch(win, y, 0, (win->_cols - 1));
        __curs_touch(stdscr, (win->_begy + y), win->_begx, right);
    }
    return OK;
}

// Marks every row of win changed in the window and on the screen.
// Returns OK.
int
redrawwin(WINDOW *win)
{
    return wredrawln(win, 0, win->_lines);
}

// Does nothing, since a subwindow's changes are already marked in its
// ancestors' cells.
void
wsyncup(WINDOW *win)
{
}

// Does nothing, since an ancestor's changes are already marked in its
// subwindows' cells.
void
wsyncdown(WINDOW *win)
{
}

// Moves the cursor of each of win's ancestors to win's cursor.
void
wcursyncup(WINDOW *win)
{
WINDOW *wP;

    for( wP = win; wP->_parent != NULL; wP = wP->_parent )
    {
        wmove(wP->_parent, (wP->_pary + wP->_cury), (wP->_parx + wP->_curx));
    }
}

// Records the setting for is_syncok.
// Returns OK.
// Notes:
// - The shared marks sync every change with the ancestors whatever the
//   setting.
int
syncok(WINDOW *win, bool bf)
{
    win->_flags = ( bf?(win->_flags | _CURS_SYNCOK):(win->_flags & ~(unsigned)_CURS_SYNCOK) );
    return OK;
}

// Returns win's parent, or NULL for a window made by newwin.
WINDOW *
wgetparent(const WINDOW *win)
{
    return win->_parent;
}
