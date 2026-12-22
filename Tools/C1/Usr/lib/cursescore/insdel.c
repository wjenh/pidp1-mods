// insdel.c - inserting and deleting chars and lines, and scrolling, on a
// window's cells.
//
// Inserting or deleting a char shifts the rest of the cursor's row, and the
// row from the cursor on is marked changed, as in ncurses.
// Inserting or deleting a line, or scrolling, copies entire rows within the
// window.
// A cell is stored only where it differs, so a refresh sends only the cells
// that changed.
// The VT100 is never asked to insert or scroll.
// A refresh sends the image's rows as it sends any other change.
//
// A scroll moves the window's scrolling region.
// That is the entire window unless wsetscrreg set another, which the window's
// slot holds.
// Wscrl scrolls whether or not scrollok was called, since scrollok(TRUE)
// is refused and waddch never scrolls.
//
// 21-Dec-2026 claude - written.
// 22-Dec-2026 claude - comments cleaned for the release.

#include "cursescore.h"

// Copies win's row srcY over row dstY and marks the columns that changed.
// A cell is stored only where it differs.
// Notes:
// - Both rows are win's, so their cells start in the same half of a word.
//   A first cell in a low half is copied alone.
//   The rest is copied a word at a time, as the core's blankRow walks a row,
//   and a last cell in a high half is copied alone.
static void
copyRow(WINDOW *win, int dstY, int srcY)
{
unsigned char *dP;
unsigned char *sP;
unsigned *dwP;
unsigned *swP;
unsigned w;
unsigned old;
int x;
int end;
int first;
int last;

    first = NO_RANGE;
    last = -1;
    x = 0;
    end = win->_cols;
    dP = win->_rows[dstY];
    sP = win->_rows[srcY];
    if( (win->_offx & 1) != 0 )
    {
        if( *dP != *sP )
        {
            *dP = *sP;
            first = 0;
            last = 0;
        }
        dP++;
        sP++;
        x = 1;
    }
    dwP = (unsigned *)dP;
    swP = (unsigned *)sP;
    while( (end - x) >= 2 )
    {
        w = *swP;
        old = *dwP;
        if( old != w )
        {
            *dwP = w;
            if( last < 0 )
            {
                first = ( ((old >> 9) == (w >> 9))?(x + 1):x );
            }
            last = ( ((old & 0777u) == (w & 0777u))?x:(x + 1) );
        }
        dwP++;
        swP++;
        x += 2;
    }
    if( x < end )
    {
        dP = (unsigned char *)dwP;
        sP = (unsigned char *)swP;
        if( *dP != *sP )
        {
            *dP = *sP;
            if( last < 0 )
            {
                first = x;
            }
            last = x;
        }
    }
    if( last >= 0 )
    {
        __curs_touch(win, dstY, first, last);
    }
}

// Fills win's row y with plain blanks, by the core's wclrtoeol.
static void
blankLine(WINDOW *win, int y)
{
int cy;
int cx;

    cy = win->_cury;
    cx = win->_curx;
    win->_cury = y;
    win->_curx = 0;
    wclrtoeol(win);
    win->_cury = cy;
    win->_curx = cx;
}

// Scrolls rows top to bot of win by n, up for a positive n and down for a
// negative n.
// The rows left empty are filled with plain blanks.
static void
scrollRows(WINDOW *win, int n, int top, int bot)
{
int y;

    if( n > 0 )
    {
        for( y = top; y <= bot; y++ )
        {
            if( (y + n) <= bot )
            {
                copyRow(win, y, (y + n));
            }
            else
            {
                blankLine(win, y);
            }
        }
    }
    else if( n < 0 )
    {
        for( y = bot; y >= top; y-- )
        {
            if( (y + n) >= top )
            {
                copyRow(win, y, (y + n));
            }
            else
            {
                blankLine(win, y);
            }
        }
    }
}

// Inserts cell at the cursor and moves the cursor right one.
// The row's cells from there move right one, and its last cell is lost.
// Does nothing when the cursor is past the right edge.
static void
insertCell(WINDOW *win, unsigned cell)
{
unsigned char *rowP;
int x;

    if( win->_curx >= win->_cols )
    {
        return;
    }
    rowP = win->_rows[win->_cury];
    for( x = (win->_cols - 1); x > win->_curx; x-- )
    {
        rowP[x] = rowP[x - 1];
    }
    rowP[win->_curx] = cell;
    __curs_touch(win, win->_cury, win->_curx, (win->_cols - 1));
    win->_curx++;
}

// Inserts ch at the cursor as ncurses does, and moves the cursor past it.
// The cells take ch's attributes and the window's.
// Returns OK, or waddch's value for a BS, CR or LF.
// Notes:
// - A tab inserts blanks to the next eighth column.
// - waddch draws a BS, CR or LF.
// - Any other control char is inserted as ^X.
static int
insertChar(WINDOW *win, chtype ch)
{
unsigned c;
unsigned attrs;
int n;

    c = (ch & A_CHARTEXT);
    attrs = ((ch & CELL_ATTRS) | win->_attrs);
    if( c == '\t' )
    {
        for( n = (8 - (win->_curx % 8)); n > 0; n-- )
        {
            insertCell(win, (BLANK | attrs));
        }
        return OK;
    }
    if( (c == '\b') || (c == '\r') || (c == '\n') )
    {
        return waddch(win, ch);
    }
    if( (c < ' ') || (c == 0177) )
    {
        insertCell(win, ('^' | attrs));
        insertCell(win, ((c ^ 0100) | attrs));
        return OK;
    }
    insertCell(win, (c | attrs));
    return OK;
}

// Inserts ch before the cursor, which stays.
// The rest of the row moves right, and its last cell is lost.
// Returns OK, or waddch's value for a BS, CR or LF.
int
winsch(WINDOW *win, chtype ch)
{
int y;
int x;
int status;

    y = win->_cury;
    x = win->_curx;
    status = insertChar(win, ch);
    win->_cury = y;
    win->_curx = x;
    return status;
}

// Inserts up to n chars of sP in order before the cursor, which stays, or all
// of them when n is negative.
// Returns OK.
int
winsnstr(WINDOW *win, const char *sP, int n)
{
int y;
int x;

    y = win->_cury;
    x = win->_curx;
    while( (*sP != '\0') && (n != 0) )
    {
        insertChar(win, (unsigned char)*sP);
        sP++;
        if( n > 0 )
        {
            n--;
        }
    }
    win->_cury = y;
    win->_curx = x;
    return OK;
}

// Deletes the cell at the cursor, which stays.
// The rest of the row moves left, and a plain blank fills its last cell.
// Returns OK.
int
wdelch(WINDOW *win)
{
unsigned char *rowP;
int x;
int last;

    rowP = win->_rows[win->_cury];
    last = (win->_cols - 1);
    for( x = win->_curx; x < last; x++ )
    {
        rowP[x] = rowP[x + 1];
    }
    rowP[last] = BLANK;
    __curs_touch(win, win->_cury, win->_curx, last);
    return OK;
}

// Inserts n blank lines above the cursor's line, or deletes -n lines from it
// when n is negative.
// Returns OK.
// Notes:
// - The cursor stays.
// - An insertion loses the lines at the bottom, and a deletion fills the
//   bottom with blank lines.
int
winsdelln(WINDOW *win, int n)
{
    scrollRows(win, -n, win->_cury, (win->_lines - 1));
    return OK;
}

// Scrolls the window's scrolling region up n lines, or down -n lines when n is
// negative, bringing in blank lines.
// The cursor stays.
// Returns OK.
int
wscrl(WINDOW *win, int n)
{
WinSlot *sP;

    sP = __curs_slot(win, 0);
    if( sP == NULL )
    {
        scrollRows(win, n, 0, (win->_lines - 1));
    }
    else
    {
        scrollRows(win, n, sP->top, sP->bot);
    }
    return OK;
}

// Sets the window's scrolling region, lines top to bot.
// Returns ERR and leaves the region when a line is outside the window, bot is
// not below top, or no slot is left to hold it, else OK.
int
wsetscrreg(WINDOW *win, int top, int bot)
{
WinSlot *sP;

    if( (top < 0) || (bot >= win->_lines) || (bot <= top) )
    {
        return ERR;
    }
    sP = __curs_slot(win, 1);
    if( sP == NULL )
    {
        return ERR;
    }
    sP->top = top;
    sP->bot = bot;
    return OK;
}

// Stores the first and last lines of the window's scrolling region in *topP
// and *botP.
// Returns OK.
int
wgetscrreg(const WINDOW *win, int *topP, int *botP)
{
WinSlot *sP;

    sP = __curs_slot((WINDOW *)win, 0);
    *topP = ( (sP == NULL)?0:sP->top );
    *botP = ( (sP == NULL)?(win->_lines - 1):sP->bot );
    return OK;
}
