// core.c - the curses screen, calls, and keys.
//
// The screen is one image of LINES by COLS cells, a 9-bit char each: 7
// bits of ASCII, A_BOLD and A_REVERSE, 960 words.
// Winchnstr and waddchnstr copy a row's cells by a pointer into the image,
// a cell a load and a store/
// BlankRow's clearing and waddnstr's plain chars walk a row the same way.
// Each row keeps the first and last column changed since the last
// refresh, so between refreshes the device shows the image outside those
// ranges; a refresh hands each range to the output package and clears it.
// The first and last rows changed are kept too so a refresh walks only
// those between.
// The output package's functions do the rest: clear the device, send a row,
// show the cursor, and ending.
//
// Keys are read one at a time from <pdp1/console.h>'s console_getc,using
// console_ready to check for one..
// A ^C goes to console_intr which acts on it the same way getchar does.
// A keypad key is an ESC followed by its remaining characters but only if
// they arrive in ESCDELAY ms, 100 by default.
// This distinguishes a typed ESC from an arrow's sequence.
//
// 07-Dec-2026 wje - editied for release

#include "cursescore.h"
#include <stdio.h>
#include <stdlib.h>
#include <pdp1/clock.h>
#include <pdp1/console.h>

#define CTRL_C 003
#define ESC 033
#define NO_RANGE COLS           // a row's first column when nothing changed

// The screen's modes and the keys read ahead.
typedef struct Screen
{
    int clearNext;              // the next refresh sends the whole screen
    int echoKeys;               // echo, the default
    int rawKeys;                // raw: a ^C is data
    int backCount;              // keys read ahead under keypad, to return
    int back[2];                // the next is back[backCount - 1]
} Screen;

unsigned char __curs_image[LINES][COLS];
static int gFirst[LINES];       // NO_RANGE when the row has no change
static int gLast[LINES];
static int gTop;                // the first row changed, LINES when none
static int gBottom;             // the last row changed, -1 when none
static Screen gScreen;
static WINDOW gStd;
static WINDOW gCur;

WINDOW *stdscr;
WINDOW *curscr;
int ESCDELAY = 100;

// Mark cell (y, x) changed.
static void
touch(int y, int x)
{
    if( x < gFirst[y] )
    {
        gFirst[y] = x;
    }
    if( x > gLast[y] )
    {
        gLast[y] = x;
    }
    if( y < gTop )
    {
        gTop = y;
    }
    if( y > gBottom )
    {
        gBottom = y;
    }
}

// Store cell (y, x), marking it changed only when it changes.
static void
setCell(int y, int x, unsigned cell)
{
    if( __curs_image[y][x] != cell )
    {
        __curs_image[y][x] = cell;
        touch(y, x);
    }
}

// Blank row y from column x to its end, plain.
// A cell is stored only where it differs, and the row's changed range is
// widened once for the call: a cell by setCell cost a call, and clearing
// a screen is 1,920 of them.
static void
blankRow(int y, int x)
{
unsigned char *cellP;
int first;
int last;

    first = NO_RANGE;
    last = -1;
    cellP = &__curs_image[y][x];
    while( x < COLS )
    {
        if( *cellP != BLANK )
        {
            *cellP = BLANK;
            if( last < 0 )
            {
                first = x;
            }
            last = x;
        }
        cellP++;
        x++;
    }
    if( last >= 0 )
    {
        touch(y, first);
        touch(y, last);
    }
}

// Store a cell at the window's cursor and move the cursor on, wrapping at
// the right margin.
// Returns ERR at the bottom-right corner, where the cell is stored and the
// cursor stays, since nothing scrolls.
static int
putCell(WINDOW *win, unsigned cell)
{
    setCell(win->_cury, win->_curx, cell);
    if( win->_curx < (COLS - 1) )
    {
        win->_curx++;
        return OK;
    }
    if( win->_cury < (LINES - 1) )
    {
        win->_cury++;
        win->_curx = 0;
        return OK;
    }
    return ERR;
}

// Start the curses, the screen blank, the whole of it sent at the first
// refresh, echo on and keypad off.
// A console other than DCS2 cannot run it, so a message goes to the
// console and the program ends by exit(1).
// The message has no colon, which FIODEC lacks, so the typewriter prints
// it whole.
// Returns stdscr.
WINDOW *
initscr(void)
{
const char *sP;
int y;

    if( console_which() != CONSOLE_DCS )
    {
        for( sP = "initscr failed, the curses needs a DCS2 console\n"; *sP; sP++ )
        {
            putchar(*sP);
        }
        exit(1);
    }
    stdscr = &gStd;
    curscr = &gCur;
    gTop = LINES;
    gBottom = -1;
    for( y = 0; y < LINES; y++ )
    {
        gFirst[y] = NO_RANGE;
        gLast[y] = -1;
        blankRow(y, 0);
    }
    gStd._cury = 0;
    gStd._curx = 0;
    gStd._attrs = A_NORMAL;
    gStd._flags = 0;
    gScreen.clearNext = 1;
    gScreen.echoKeys = 1;
    gScreen.rawKeys = 0;
    gScreen.backCount = 0;
    __curs_start();
    return stdscr;
}

// Leave the curses for now, the device put back; a refresh resumes them.
int
endwin(void)
{
    __curs_end();
    return OK;
}

// Leave raw, so a ^C is acted on again.
int
cbreak(void)
{
    gScreen.rawKeys = 0;
    return OK;
}

// Leave raw, as cbreak does; keys are still read a char at a time.
int
nocbreak(void)
{
    gScreen.rawKeys = 0;
    return OK;
}

// Make a ^C data, read as any other key.
int
raw(void)
{
    gScreen.rawKeys = 1;
    return OK;
}

// Leave raw, as cbreak does.
int
noraw(void)
{
    gScreen.rawKeys = 0;
    return OK;
}

// Draw each key read, the default.
int
echo(void)
{
    gScreen.echoKeys = 1;
    return OK;
}

// Draw no key read.
int
noecho(void)
{
    gScreen.echoKeys = 0;
    return OK;
}

// nl and nonl are accepted and change nothing, since telnet's Return
// arrives as LF.
int
nl(void)
{
    return OK;
}

int
nonl(void)
{
    return OK;
}

// Turn on or off the reading of arrows, BS and DEL as KEY_ codes.
int
keypad(WINDOW *win, bool bf)
{
    win->_flags = ( bf?(win->_flags | _CURS_KEYPAD):(win->_flags & ~(unsigned)_CURS_KEYPAD) );
    return OK;
}

// Turn on or off wgetch's returning ERR when no key waits.
int
nodelay(WINDOW *win, bool bf)
{
    win->_flags = ( bf?(win->_flags | _CURS_NODELAY):(win->_flags & ~(unsigned)_CURS_NODELAY) );
    return OK;
}

// The next refresh makes the device blank and sends the whole screen.
int
clearok(WINDOW *win, bool bf)
{
    gScreen.clearNext = bf;
    return OK;
}

// Add ch at the cursor with the window's attributes and its own, as curses
// does: BS left one, CR to the margin, LF the rest of the line cleared and
// the next line's start, TAB blanks to the next eighth column, another
// control char as ^X.
// Returns ERR at the bottom-right corner, and for LF on the last line.
int
waddch(WINDOW *win, chtype ch)
{
unsigned c;
unsigned attrs;
int status;

    c = (ch & A_CHARTEXT);
    attrs = ((ch & A_ATTRIBUTES) | win->_attrs);
    if( c == '\b' )
    {
        if( win->_curx > 0 )
        {
            win->_curx--;
        }
        return OK;
    }
    if( c == '\r' )
    {
        win->_curx = 0;
        return OK;
    }
    if( c == '\n' )
    {
        blankRow(win->_cury, win->_curx);
        if( win->_cury == (LINES - 1) )
        {
            return ERR;
        }
        win->_cury++;
        win->_curx = 0;
        return OK;
    }
    if( c == '\t' )
    {
        do
        {
            status = putCell(win, (BLANK | attrs));
        } while( (status == OK) && ((win->_curx % 8) != 0) );
        return status;
    }
    if( (c < ' ') || (c == 0177) )
    {
        if( putCell(win, ('^' | attrs)) == ERR )
        {
            return ERR;
        }
        return putCell(win, ((c ^ 0100) | attrs));
    }
    return putCell(win, (c | attrs));
}

// Add up to n chars of sP, all of it when n is negative, stopping at the
// first ERR, each as waddch adds it.
// A run of plain chars short of the right margin is stored by a pointer,
// each cell the char with the window's attributes as waddch makes it, the
// row's changed range widened once for the run; a control char, and a
// char at the margin, where waddch wraps or meets the corner, go through
// waddch.
int
waddnstr(WINDOW *win, const char *sP, int n)
{
unsigned char *cellP;
unsigned c;
unsigned cell;
int x;
int first;
int last;

    while( (n != 0) && (*sP != '\0') )
    {
        first = NO_RANGE;
        last = -1;
        x = win->_curx;
        cellP = &__curs_image[win->_cury][x];
        while( (n != 0) && (x < (COLS - 1)) )
        {
            c = (unsigned char)*sP;
            if( ((c & A_CHARTEXT) < ' ') || ((c & A_CHARTEXT) == 0177) )
            {
                break;
            }
            cell = (c | win->_attrs);
            if( *cellP != cell )
            {
                *cellP = cell;
                if( last < 0 )
                {
                    first = x;
                }
                last = x;
            }
            cellP++;
            x++;
            sP++;
            n--;
        }
        win->_curx = x;
        if( last >= 0 )
        {
            touch(win->_cury, first);
            touch(win->_cury, last);
        }
        if( (n != 0) && (*sP != '\0') )
        {
            if( waddch(win, (unsigned char)*sP) == ERR )
            {
                return ERR;
            }
            sP++;
            n--;
        }
    }
    return OK;
}

// Store up to n cells of chstr from the cursor, all of them when n is
// negative, stopping at a 0 or the right margin.
// Each cell is stored as it is, with no control char treated, no window
// attribute added and no wrap, as curses does; the cursor stays.
// A cell is stored only where it differs, and the row's changed range is
// widened once for the call.
// Returns OK.
int
waddchnstr(WINDOW *win, const chtype *chstr, int n)
{
unsigned char *cellP;
unsigned cell;
int x;
int first;
int last;

    first = NO_RANGE;
    last = -1;
    x = win->_curx;
    cellP = &__curs_image[win->_cury][x];
    while( (n != 0) && (x < COLS) && (*chstr != 0) )
    {
        cell = (*chstr & (A_CHARTEXT | A_ATTRIBUTES));
        if( *cellP != cell )
        {
            *cellP = cell;
            if( last < 0 )
            {
                first = x;
            }
            last = x;
        }
        chstr++;
        cellP++;
        x++;
        n--;
    }
    if( last >= 0 )
    {
        touch(win->_cury, first);
        touch(win->_cury, last);
    }
    return OK;
}

// Move the window's cursor to (y, x).
// Returns ERR when (y, x) is off the screen, the cursor left where it was.
int
wmove(WINDOW *win, int y, int x)
{
    if( (y < 0) || (y >= LINES) || (x < 0) || (x >= COLS) )
    {
        return ERR;
    }
    win->_cury = y;
    // + 0 makes a -0 column +0 once here, where every reader of _curx
    // would otherwise need an add [0].
    win->_curx = (x + 0);
    return OK;
}

// The cell at the cursor, its char and its attributes.
chtype
winch(WINDOW *win)
{
    return __curs_image[win->_cury][win->_curx];
}

// Copy up to n cells from the cursor to the right margin into chstr, all
// of them when n is negative, each as winch gives it, then a 0; the cursor
// stays.
// Returns the count copied.
int
winchnstr(WINDOW *win, chtype *chstr, int n)
{
unsigned char *cellP;
int count;
int i;

    count = (COLS - win->_curx);
    if( (n >= 0) && (n < count) )
    {
        count = n;
    }
    cellP = &__curs_image[win->_cury][win->_curx];
    for( i = count; i > 0; i-- )
    {
        *chstr = *cellP;
        chstr++;
        cellP++;
    }
    *chstr = 0;
    return count;
}

// Blank the screen, plain, the cursor at the top left.
int
werase(WINDOW *win)
{
int y;

    for( y = 0; y < LINES; y++ )
    {
        blankRow(y, 0);
    }
    win->_cury = 0;
    win->_curx = 0;
    return OK;
}

// werase, and the device made blank at the next refresh.
int
wclear(WINDOW *win)
{
    werase(win);
    gScreen.clearNext = 1;
    return OK;
}

// Blank the rest of the cursor's row.
int
wclrtoeol(WINDOW *win)
{
    blankRow(win->_cury, win->_curx);
    return OK;
}

// Blank the rest of the cursor's row and every row below it.
int
wclrtobot(WINDOW *win)
{
int y;

    blankRow(win->_cury, win->_curx);
    for( y = (win->_cury + 1); y < LINES; y++ )
    {
        blankRow(y, 0);
    }
    return OK;
}

// Bring the device up to the screen, each changed row's range and then the
// cursor where the program left it.
// After a clear (wclear, clearok, the first refresh, or curscr named) the
// device is made blank and every row is sent whole; otherwise only the rows
// from gTop to gBottom are looked at, since every writer of the image marks
// its row there by touch.
int
wrefresh(WINDOW *win)
{
int y;
int bottom;

    if( gScreen.clearNext || (win == curscr) )
    {
        __curs_clear();
        for( y = 0; y < LINES; y++ )
        {
            __curs_row(y, 0, (COLS - 1), 1);
            gFirst[y] = NO_RANGE;
            gLast[y] = -1;
        }
        gScreen.clearNext = 0;
    }
    else
    {
        bottom = gBottom;
        for( y = gTop; y <= bottom; y++ )
        {
            if( gFirst[y] <= gLast[y] )
            {
                __curs_row(y, gFirst[y], gLast[y], 0);
                gFirst[y] = NO_RANGE;
                gLast[y] = -1;
            }
        }
    }
    gTop = LINES;
    gBottom = -1;
    __curs_done(gStd._cury, gStd._curx);
    return OK;
}

// Nonzero when the screen differs from the device: a clear to come, a
// changed row, or the cursor elsewhere.
static int
changed(void)
{
    return ( gScreen.clearNext || (gTop <= gBottom) || __curs_moved(gStd._cury, gStd._curx) );
}

// The next char from the caller within ESCDELAY ms, or -1.
static int
keyWithin(void)
{
int c;

    if( ESCDELAY > 0 )
    {
        clk_start(ESCDELAY);
    }
    for( ;; )
    {
        if( console_ready() )
        {
            c = console_getc();
            return ( (c == EOF)?-1:c );
        }
        if( (ESCDELAY <= 0) || clk_done() )
        {
            return -1;
        }
    }
}

// Keep c to be read again, after any kept before it.
static void
keepKey(int c)
{
    if( c >= 0 )
    {
        gScreen.back[gScreen.backCount] = c;
        gScreen.backCount++;
    }
}

// The next key, one kept or one read; ERR when none waits under nodelay
// or the caller is lost.
// Under keypad an arrow's sequence is its KEY_ code, and BS and DEL
// KEY_BACKSPACE.
static int
readKey(WINDOW *win)
{
int c;
int c2;
int c3;

    if( gScreen.backCount > 0 )
    {
        gScreen.backCount--;
        return gScreen.back[gScreen.backCount];
    }
    if( (win->_flags & _CURS_NODELAY) && !console_ready() )
    {
        return ERR;
    }
    __curs_wait();
    c = console_getc();
    if( c == EOF )
    {
        return ERR;
    }
    if( !(win->_flags & _CURS_KEYPAD) )
    {
        return c;
    }
    if( (c == '\b') || (c == 0177) )
    {
        return KEY_BACKSPACE;
    }
    if( c != ESC )
    {
        return c;
    }
    c2 = keyWithin();
    if( (c2 != '[') && (c2 != 'O') )
    {
        keepKey(c2);
        return ESC;
    }
    c3 = keyWithin();
    if( (c3 >= 'A') && (c3 <= 'D') )
    {
        // A up, B down, C right, D left.
        return ( (c3 == 'A')?KEY_UP:((c3 == 'B')?KEY_DOWN:((c3 == 'C')?KEY_RIGHT:KEY_LEFT)) );
    }
    // Not an arrow, so the ESC is returned first and the rest after it in
    // order.
    keepKey(c3);
    keepKey(c2);
    return ESC;
}

// The next key, the screen refreshed first when it has changed.
// A ^C, unless raw, is acted on as getchar does, and the read goes on.
// Under echo a char read is drawn by waddch and refreshed.
// Returns ERR when no key waits under nodelay, or the caller is lost.
int
wgetch(WINDOW *win)
{
int c;

    if( changed() )
    {
        wrefresh(win);
    }
    for( ;; )
    {
        c = readKey(win);
        if( (c != CTRL_C) || gScreen.rawKeys )
        {
            break;
        }
        console_intr();
    }
    if( gScreen.echoKeys && (c != ERR) && (c < 0400) )
    {
        waddch(win, c);
        wrefresh(win);
    }
    return c;
}

// Set the attributes waddch adds.
int
wattrset(WINDOW *win, int attrs)
{
    win->_attrs = (attrs & A_ATTRIBUTES);
    return OK;
}

// Turn on one or more of the attributes waddch adds.
int
wattr_on(WINDOW *win, attr_t attrs, void *optsP)
{
    win->_attrs |= (attrs & A_ATTRIBUTES);
    return OK;
}

// Turn off one or more of the attributes waddch adds.
int
wattr_off(WINDOW *win, attr_t attrs, void *optsP)
{
    win->_attrs &= ~(attrs & A_ATTRIBUTES);
    return OK;
}

// BEL to the DCS2 caller's terminal, the keyboard's, whatever the output.
int
beep(void)
{
    putchar('\a');
    return OK;
}

#define COUNTDOWN_MOST 8191     // clk_start's longest countdown, in ms

// Wait ms milliseconds by the countdown, a piece at a time; an int, so
// clk_delay's long is not needed.
int
napms(int ms)
{
int n;

    while( ms > 0 )
    {
        n = ( (ms > COUNTDOWN_MOST)?COUNTDOWN_MOST:ms );
        clk_start(n);
        while( !clk_done() )
        {
        }
        ms -= n;
    }
    return OK;
}
