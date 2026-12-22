// window.c - the curses' windows besides stdscr, and the calls that come
// with them.
//
// A newwin window is one malloc block holding the WINDOW, its row table,
// its ranges and its cells.
// Each row is padded to an even width so it starts on a word, as the
// core's blankRow needs.
// Its changes are copied into the screen's image at its refresh by
// copyOut, which newwin hands the core by __curs_copy, so a program that
// makes no window links none of this file.
// A subwindow, by subwin or derwin, is a WINDOW and a row table pointing
// into its parent's rows.
// Its root is its parent's root, whose ranges its changes mark.
// Stdscr is the image itself, so a window's refresh overwrites the stdscr
// cells beneath it.
//
// 16-Dec-2026 claude - comments cleaned for the release.
// 21-Dec-2026 claude - the cell mask apart from A_ATTRIBUTES.
// 22-Dec-2026 claude - comments cleaned for the release.

#include "cursescore.h"
#include <stdlib.h>

#define BAUD 9600               // as the console's B9600

// Copies win's changes, held in its root's ranges, into the image at the
// root's place on the screen, a cell stored only where it differs and the
// image's range widened once a row, then clears them.
// Notes:
// - A subwindow copies only the columns it covers, and trims the root's
//   range where those reach an end of it.
//   A range it splits stays whole, to be copied again unchanged by the
//   parent's refresh.
static void
copyOut(WINDOW *win)
{
WINDOW *rootP;
unsigned char *srcP;
unsigned char *dstP;
int y;                      // the root's row
int endY;
int lo;                     // the root's columns the window covers
int hi;
int f;                      // the row's changed range
int l;
int a;                      // the part of it within the window
int b;
int x;
int first;
int last;

    rootP = win->_root;
    lo = win->_offx;
    hi = (lo + win->_cols - 1);
    y = win->_offy;
    endY = (y + win->_lines - 1);
    if( y < rootP->_top )
    {
        y = rootP->_top;
    }
    if( endY > rootP->_bottom )
    {
        endY = rootP->_bottom;
    }
    for( ; y <= endY; y++ )
    {
        f = rootP->_first[y];
        l = rootP->_last[y];
        a = ( (f > lo)?f:lo );
        b = ( (l < hi)?l:hi );
        if( a > b )
        {
            continue;
        }
        x = (rootP->_begx + a);
        srcP = &rootP->_rows[y][a];
        dstP = &__curs_image[rootP->_begy + y][x];
        first = NO_RANGE;
        last = -1;
        for( ; a <= b; a++ )
        {
            if( *dstP != *srcP )
            {
                *dstP = *srcP;
                if( last < 0 )
                {
                    first = x;
                }
                last = x;
            }
            srcP++;
            dstP++;
            x++;
        }
        if( last >= 0 )
        {
            __curs_touch(stdscr, (rootP->_begy + y), first, last);
        }
        if( lo <= f )
        {
            if( hi >= l )
            {
                rootP->_first[y] = NO_RANGE;
                rootP->_last[y] = -1;
            }
            else
            {
                rootP->_first[y] = (hi + 1);
            }
        }
        else if( hi >= l )
        {
            rootP->_last[y] = (lo - 1);
        }
    }
    if( win == rootP )
    {
        rootP->_top = LINES;
        rootP->_bottom = -1;
    }
}

// Returns a new window of lines by cols at (y, x) on the screen, a size of 0
// reaching the screen's edge, or NULL when it does not fit the screen or the
// heap has no room.
// Notes:
// - The window is blank and untouched, as ncurses makes it, so nothing of
//   it is sent until it is drawn on or touched.
WINDOW *
newwin(int lines, int cols, int y, int x)
{
WINDOW *win;
unsigned char **rowsP;
int *firstP;
int *lastP;
unsigned char *cellP;
unsigned *wP;
int stride;
int i;

    if( lines == 0 )
    {
        lines = (LINES - y);
    }
    if( cols == 0 )
    {
        cols = (COLS - x);
    }
    if( (y < 0) || (x < 0) || (lines <= 0) || (cols <= 0)
        || ((y + lines) > LINES) || ((x + cols) > COLS) )
    {
        return NULL;
    }
    // Each part is a whole number of words, so the cells start on a word.
    stride = ((cols + 1) & ~1);
    win = malloc(sizeof(WINDOW) + (lines * sizeof(unsigned char *))
                 + (2 * lines * sizeof(int)) + (lines * stride));
    if( win == NULL )
    {
        return NULL;
    }
    rowsP = (unsigned char **)(win + 1);
    firstP = (int *)(rowsP + lines);
    lastP = (firstP + lines);
    cellP = (unsigned char *)(lastP + lines);
    wP = (unsigned *)cellP;
    for( i = ((lines * stride) / 2); i > 0; i-- )
    {
        *wP = BLANK2;
        wP++;
    }
    for( i = 0; i < lines; i++ )
    {
        rowsP[i] = cellP;
        cellP += stride;
        firstP[i] = NO_RANGE;
        lastP[i] = -1;
    }
    win->_cury = 0;
    win->_curx = 0;
    win->_attrs = A_NORMAL;
    win->_flags = 0;
    win->_lines = lines;
    win->_cols = cols;
    win->_begy = y;
    win->_begx = x;
    win->_pary = -1;
    win->_parx = -1;
    win->_offy = 0;
    win->_offx = 0;
    win->_rows = rowsP;
    win->_root = win;
    win->_parent = NULL;
    win->_nsub = 0;
    win->_first = firstP;
    win->_last = lastP;
    win->_top = LINES;
    win->_bottom = -1;
    __curs_copy = copyOut;
    return win;
}

// Returns a subwindow of orig, lines by cols at (y, x) within it, a size of
// 0 reaching orig's edge, sharing orig's cells and taking orig's attributes.
// Returns NULL when it does not fit inside orig, or the heap has no room.
WINDOW *
derwin(WINDOW *orig, int lines, int cols, int y, int x)
{
WINDOW *win;
unsigned char **rowsP;
int i;

    if( lines == 0 )
    {
        lines = (orig->_lines - y);
    }
    if( cols == 0 )
    {
        cols = (orig->_cols - x);
    }
    if( (y < 0) || (x < 0) || (lines <= 0) || (cols <= 0)
        || ((y + lines) > orig->_lines) || ((x + cols) > orig->_cols) )
    {
        return NULL;
    }
    win = malloc(sizeof(WINDOW) + (lines * sizeof(unsigned char *)));
    if( win == NULL )
    {
        return NULL;
    }
    rowsP = (unsigned char **)(win + 1);
    for( i = 0; i < lines; i++ )
    {
        rowsP[i] = (orig->_rows[y + i] + x);
    }
    win->_cury = 0;
    win->_curx = 0;
    win->_attrs = orig->_attrs;
    win->_flags = 0;
    win->_lines = lines;
    win->_cols = cols;
    win->_begy = (orig->_begy + y);
    win->_begx = (orig->_begx + x);
    win->_pary = y;
    win->_parx = x;
    win->_offy = (orig->_offy + y);
    win->_offx = (orig->_offx + x);
    win->_rows = rowsP;
    win->_root = orig->_root;
    win->_parent = orig;
    win->_nsub = 0;
    win->_first = orig->_first;
    win->_last = orig->_last;
    win->_top = LINES;
    win->_bottom = -1;
    orig->_nsub++;
    return win;
}

// Returns derwin's subwindow, with (y, x) given on the screen.
WINDOW *
subwin(WINDOW *orig, int lines, int cols, int y, int x)
{
    return derwin(orig, lines, cols, (y - orig->_begy), (x - orig->_begx));
}

// Frees win, its cells too unless they are its parent's.
// Returns ERR for stdscr, curscr, and a window with a subwindow left, else OK.
int
delwin(WINDOW *win)
{
    if( (win == stdscr) || (win == curscr) || (win->_nsub > 0) )
    {
        return ERR;
    }
    if( win->_parent != NULL )
    {
        win->_parent->_nsub--;
    }
    free(win);
    return OK;
}

// Marks every cell of win changed, so its next refresh copies and sends it
// whole.
int
touchwin(WINDOW *win)
{
int y;

    for( y = 0; y < win->_lines; y++ )
    {
        __curs_touch(win, y, 0, (win->_cols - 1));
    }
    return OK;
}

// Stores cell (y, x) of win, marking it changed only when it changes.
static void
putBorder(WINDOW *win, int y, int x, chtype ch)
{
unsigned char *cellP;
unsigned cell;

    cell = (ch & (A_CHARTEXT | CELL_ATTRS));
    cellP = &win->_rows[y][x];
    if( *cellP != cell )
    {
        *cellP = cell;
        __curs_touch(win, y, x, x);
    }
}

// Draws a border on win's edge cells and leaves the cursor where it is.
// Each cell takes its argument's attributes and none of the window's.
// A 0 is ncurses' ASCII form, | for a side, - for the top or bottom, + for a corner.
int
wborder(WINDOW *win, chtype ls, chtype rs, chtype ts, chtype bs,
        chtype tl, chtype tr, chtype bl, chtype br)
{
int lastY;
int lastX;
int i;

    ls = ( (ls == 0)?'|':ls );
    rs = ( (rs == 0)?'|':rs );
    ts = ( (ts == 0)?'-':ts );
    bs = ( (bs == 0)?'-':bs );
    tl = ( (tl == 0)?'+':tl );
    tr = ( (tr == 0)?'+':tr );
    bl = ( (bl == 0)?'+':bl );
    br = ( (br == 0)?'+':br );
    lastY = (win->_lines - 1);
    lastX = (win->_cols - 1);
    for( i = 1; i < lastX; i++ )
    {
        putBorder(win, 0, i, ts);
        putBorder(win, lastY, i, bs);
    }
    for( i = 1; i < lastY; i++ )
    {
        putBorder(win, i, 0, ls);
        putBorder(win, i, lastX, rs);
    }
    putBorder(win, 0, 0, tl);
    putBorder(win, 0, lastX, tr);
    putBorder(win, lastY, 0, bl);
    putBorder(win, lastY, lastX, br);
    return OK;
}

// Calls wborder with verch for both sides, horch for the top and bottom,
// and the corners as +.
int
box(WINDOW *win, chtype verch, chtype horch)
{
    return wborder(win, verch, verch, horch, horch, 0, 0, 0, 0);
}

// Does the window's part of a refresh alone, its changes copied into the
// image and the screen's cursor made its cursor.
// Doupdate sends them.
int
wnoutrefresh(WINDOW *win)
{
    __curs_prepare(win);
    return OK;
}

// Sends the image's changes and the cursor, the sending part of a refresh.
int
doupdate(void)
{
    __curs_send();
    return OK;
}

// Returns OK for FALSE and ERR for TRUE, since waddch never scrolls.
int
scrollok(WINDOW *win, bool bf)
{
    return ( bf?ERR:OK );
}

// Returns the line's speed, a fixed 9600.
int
baudrate(void)
{
    return BAUD;
}

// Moves the device's cursor to (newrow, newcol) immediately, as a refresh's
// end moves it, and leaves the windows' cursors where they are.
// Returns ERR when the place is off the screen, else OK.
int
mvcur(int oldrow, int oldcol, int newrow, int newcol)
{
    if( (newrow < 0) || (newrow >= LINES) || (newcol < 0) || (newcol >= COLS) )
    {
        return ERR;
    }
    __curs_done(newrow, newcol);
    return OK;
}
