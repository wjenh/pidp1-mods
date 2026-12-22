// core.c - the curses screen, calls, and keys.
//
// The screen is one image of LINES by COLS cells, a 9-bit char each: 7
// bits of ASCII, A_BOLD and A_REVERSE, 960 words.
// Stdscr is the image.
// A window reaches its cells by its table of row pointers, so every call
// here works on stdscr and on window.c's windows alike, in the window's size.
// A window's changes are marked in its root, the window owning the cells.
// Winchnstr and waddchnstr copy a row's cells by a pointer into its row,
// a cell a load and a store.
// Waddnstr's plain chars walk a row the same way.
// BlankRow's clearing walks a row two cells a word.
// Each row of a root keeps the first and last column changed since the
// last refresh, so between refreshes the device shows the image outside
// stdscr's ranges.
// A refresh copies a window's changes into the image by window.c's copy,
// then hands each of stdscr's ranges to the output package and clears it.
// The first and last rows changed are kept too so a refresh walks only
// those between.
// The output package's functions do the rest: clear the device, send a row,
// show the cursor, and ending.
//
// Keys are read one at a time from <pdp1/console.h>'s console_getc, using
// console_ready to check for one.
// A ^C goes to console_intr which acts on it the same way getchar does.
// A keypad key is an ESC followed by its remaining characters but only if
// they arrive in ESCDELAY ms, 100 by default.
// This distinguishes a typed ESC from an arrow's sequence.
//
// The console's termios settings follow the curses' modes, so getchar and
// read agree with them.
// Initscr keeps the settings it found and clears ECHO, as curses echoes in
// wgetch itself.
// Cbreak clears ICANON, and raw clears ICANON, ISIG and ICRNL.
// Each of the four mode calls sets all those bits, so leaving raw gives
// ISIG and ICRNL back, and noraw gives ICANON back as cbreak or nocbreak
// last left it.
// Endwin and the end's restore put the settings found back, and a refresh
// after endwin sets the curses settings again.
//
// The define _CURSES_CONTROL_BLANKSHORT breaks a rule on purpose, for
// testing only.
// It makes blankRow skip the row's last word.
//
// 07-Dec-2026 wje - edited for release
// 16-Dec-2026 claude - comments cleaned for the release.
// 19-Dec-2026 claude - comments cleaned for the release.
// 21-Dec-2026 claude - the cell mask, the timed wait, nl kept, the accessors.
// 22-Dec-2026 claude - comments cleaned for the release.

#include "cursescore.h"
#include <stdio.h>
#include <stdlib.h>
#include <pdp1/clock.h>
#include <pdp1/console.h>
#include <termios.h>

#define CTRL_C 003
#define ESC 033

// The screen's modes and the keys read ahead.
typedef struct Screen
{
    int clearNext;              // the next refresh sends the whole screen
    int echoKeys;               // echo, the default
    int rawKeys;                // raw: a ^C is data
    int cbreakKeys;             // cbreak, not nocbreak, was the last called
    int backCount;              // keys read ahead under keypad, to return
    int back[2];                // the next is back[backCount - 1]
    int tioSaved;               // tioShell holds the settings before initscr
    int tioOut;                 // endwin put tioShell back, and no refresh since
    int curY;                   // the screen's cursor, the last refreshed window's
    int curX;
    tcflag_t tioL;              // c_lflag's bits the curses clear
    tcflag_t tioI;              // c_iflag's
    struct termios tioShell;    // the console's settings before initscr
} Screen;

unsigned char __curs_image[LINES][COLS];
static unsigned char *gRows[LINES];     // the image's rows, stdscr's
static int gFirst[LINES];       // NO_RANGE when the row has no change
static int gLast[LINES];
static Screen gScreen;
#ifdef __C1_CURS_NL
static int gNonl;               // nonl was called after nl, for is_nl
#endif

// Stdscr and curscr, both on the screen's rows.
// Initscr sets their fields that a run changes.
// Stdscr's _top and _bottom are the screen's rows changed.
static WINDOW gStd = { 0, 0, A_NORMAL, 0, LINES, COLS, 0, 0, -1, -1, 0, 0,
                       gRows, &gStd, NULL, 0, gFirst, gLast, LINES, -1 };
static WINDOW gCur = { 0, 0, A_NORMAL, 0, LINES, COLS, 0, 0, -1, -1, 0, 0,
                       gRows, &gStd, NULL, 0, gFirst, gLast, LINES, -1 };

WINDOW *stdscr;
WINDOW *curscr;
int ESCDELAY = 100;
void (*__curs_copy)(WINDOW *win);

// Marks columns first to last of win's row y changed, in its root's ranges,
// which hold the root's columns and rows.
// At -O alone stdscr's ranges are reached directly, with no root or offsets.
void
__curs_touch(WINDOW *win, int y, int first, int last)
{
WINDOW *rootP;
int *fP;
int *lP;

#ifdef __C1_OPT_SPEED
    if( win == &gStd )
    {
        if( first < gFirst[y] )
        {
            gFirst[y] = first;
        }
        if( last > gLast[y] )
        {
            gLast[y] = last;
        }
        if( y < gStd._top )
        {
            gStd._top = y;
        }
        if( y > gStd._bottom )
        {
            gStd._bottom = y;
        }
        return;
    }
#endif
    rootP = win->_root;
    y += win->_offy;
    first += win->_offx;
    last += win->_offx;
    fP = (rootP->_first + y);
    lP = (rootP->_last + y);
    if( first < *fP )
    {
        *fP = first;
    }
    if( last > *lP )
    {
        *lP = last;
    }
    if( y < rootP->_top )
    {
        rootP->_top = y;
    }
    if( y > rootP->_bottom )
    {
        rootP->_bottom = y;
    }
}

// Stores cell (y, x) of win, marking it changed only when it changes.
// At -O alone a cell of stdscr is stored in the image and marked there with
// no call, since a curses program stores most of its cells this way.
static void
setCell(WINDOW *win, int y, int x, unsigned cell)
{
unsigned char *cellP;

#ifdef __C1_OPT_SPEED
    if( win == &gStd )
    {
        if( __curs_image[y][x] != cell )
        {
            __curs_image[y][x] = cell;
            if( x < gFirst[y] )
            {
                gFirst[y] = x;
            }
            if( x > gLast[y] )
            {
                gLast[y] = x;
            }
            if( y < gStd._top )
            {
                gStd._top = y;
            }
            if( y > gStd._bottom )
            {
                gStd._bottom = y;
            }
        }
        return;
    }
#endif
    cellP = &win->_rows[y][x];
    if( *cellP != cell )
    {
        *cellP = cell;
        __curs_touch(win, y, x, x);
    }
}

// Blanks win's row y from column x to the window's right edge, plain.
// A cell is stored only where it differs, and the row's changed range is
// widened once for the call: a cell by setCell cost a call, and clearing
// a screen is 1,920 of them.
// Notes:
// - A root's row starts on a word, so a cell is the low half of its word
//   when its column in the root is odd.
//   Past such a first cell the row is compared a word at a time against two
//   blanks, since a byte load is a call and a word load one instruction.
//   A last cell in a high half, the window's edge inside a word, is taken
//   alone.
// - A word that differs is stored whole, and the range takes only the
//   columns that changed in it, so a refresh sends the same bytes as a cell
//   at a time would.
static void
blankRow(WINDOW *win, int y, int x)
{
unsigned char *cellP;
unsigned *wP;
unsigned *endP;
unsigned w;
int end;
int first;
int last;

    first = NO_RANGE;
    last = -1;
    end = win->_cols;
    cellP = &win->_rows[y][x];
    if( (((win->_offx + x) & 1) != 0) && (x < end) )
    {
        if( *cellP != BLANK )
        {
            *cellP = BLANK;
            first = x;
            last = x;
        }
        cellP++;
        x++;
    }
    wP = (unsigned *)cellP;
    endP = (wP + ((end - x) / 2));
#ifdef _CURSES_CONTROL_BLANKSHORT
    if( wP != endP )
    {
        endP--;
    }
#endif
    while( wP != endP )
    {
        w = *wP;
        if( w != BLANK2 )
        {
            *wP = BLANK2;
            if( last < 0 )
            {
                first = ( ((w >> 9) == BLANK)?(x + 1):x );
            }
            last = ( ((w & 0777u) == BLANK)?x:(x + 1) );
        }
        wP++;
        x += 2;
    }
    if( (end - x) == 1 )
    {
        cellP = (unsigned char *)wP;
        if( *cellP != BLANK )
        {
            *cellP = BLANK;
            if( last < 0 )
            {
                first = x;
            }
            last = x;
        }
    }
    if( last >= 0 )
    {
        __curs_touch(win, y, first, last);
    }
}

// Store a cell at the window's cursor and move the cursor on, wrapping at
// the window's right margin.
// Returns ERR at its bottom-right corner, where the cell is stored and the
// cursor stays, since waddch never scrolls.
static int
putCell(WINDOW *win, unsigned cell)
{
    // At -O alone stdscr's margins are the constants, with no loads through
    // the window.
#ifdef __C1_OPT_SPEED
    if( win == &gStd )
    {
        setCell(&gStd, gStd._cury, gStd._curx, cell);
        if( gStd._curx < (COLS - 1) )
        {
            gStd._curx++;
            return OK;
        }
        if( gStd._cury < (LINES - 1) )
        {
            gStd._cury++;
            gStd._curx = 0;
            return OK;
        }
        return ERR;
    }
#endif
    setCell(win, win->_cury, win->_curx, cell);
    if( win->_curx < (win->_cols - 1) )
    {
        win->_curx++;
        return OK;
    }
    if( win->_cury < (win->_lines - 1) )
    {
        win->_cury++;
        win->_curx = 0;
        return OK;
    }
    return ERR;
}

// Sets the console's settings to those initscr found less the bits the
// curses clear, so getchar and read follow the curses' modes.
static void
tioCurses(void)
{
struct termios t;

    t = gScreen.tioShell;
    t.c_lflag = (t.c_lflag & ~gScreen.tioL);
    t.c_iflag = (t.c_iflag & ~gScreen.tioI);
    tcsetattr(0, TCSANOW, &t);
    gScreen.tioOut = 0;
}

// Puts back the console's settings initscr found, for endwin and the
// VT100's restore at the end.
void
__curs_tioback(void)
{
    if( gScreen.tioSaved )
    {
        tcsetattr(0, TCSANOW, &gScreen.tioShell);
        gScreen.tioOut = 1;
    }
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
    gStd._cury = 0;
    gStd._curx = 0;
    gStd._attrs = A_NORMAL;
    gStd._flags = 0;
    gStd._top = LINES;
    gStd._bottom = -1;
    for( y = 0; y < LINES; y++ )
    {
        gRows[y] = &__curs_image[y][0];
        gFirst[y] = NO_RANGE;
        gLast[y] = -1;
        blankRow(&gStd, y, 0);
    }
    gScreen.curY = 0;
    gScreen.curX = 0;
    gScreen.clearNext = 1;
    gScreen.echoKeys = 1;
    gScreen.rawKeys = 0;
    gScreen.cbreakKeys = 0;
    gScreen.backCount = 0;
    // The settings found are kept at the first initscr alone, so a second
    // initscr does not take the curses settings as the program's.
    if( !gScreen.tioSaved )
    {
        tcgetattr(0, &gScreen.tioShell);
        gScreen.tioSaved = 1;
    }
    gScreen.tioL = ECHO;
    gScreen.tioI = 0;
    tioCurses();
    __curs_start();
    return stdscr;
}

// Leaves the curses for now, the device and the console's settings put
// back.
// A refresh resumes them.
int
endwin(void)
{
    __curs_end();
    __curs_tioback();
    return OK;
}

// Leaves raw, so a ^C is acted on again.
// Getchar and read take a char at a time.
int
cbreak(void)
{
    gScreen.rawKeys = 0;
    gScreen.cbreakKeys = 1;
    gScreen.tioL = (ECHO | ICANON);
    gScreen.tioI = 0;
    tioCurses();
    return OK;
}

// Leaves raw, as cbreak does.
// Wgetch still reads a char at a time, getchar and read a line.
int
nocbreak(void)
{
    gScreen.rawKeys = 0;
    gScreen.cbreakKeys = 0;
    gScreen.tioL = ECHO;
    gScreen.tioI = 0;
    tioCurses();
    return OK;
}

// Makes a ^C data, read as any other key, and a Return a CR.
// Getchar and read take a char at a time.
int
raw(void)
{
    gScreen.rawKeys = 1;
    gScreen.tioL = (ECHO | ICANON | ISIG);
    gScreen.tioI = ICRNL;
    tioCurses();
    return OK;
}

// Leaves raw, as cbreak does.
// Getchar and read stay as cbreak or nocbreak left them.
int
noraw(void)
{
    gScreen.rawKeys = 0;
    gScreen.tioL = ECHO;
    if( gScreen.cbreakKeys )
    {
        gScreen.tioL = (ECHO | ICANON);
    }
    gScreen.tioI = 0;
    tioCurses();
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
// Under __C1_CURS_NL, which c1 defines for a program that names is_nl, they
// record which was called last.
int
nl(void)
{
#ifdef __C1_CURS_NL
    gNonl = 0;
#endif
    return OK;
}

int
nonl(void)
{
#ifdef __C1_CURS_NL
    gNonl = 1;
#endif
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
// Under __C1_CURS_TIMEOUT, which c1 defines for a program that names wtimeout
// or halfdelay, it also ends a delay that wtimeout set.
int
nodelay(WINDOW *win, bool bf)
{
    win->_flags = ( bf?(win->_flags | _CURS_NODELAY):(win->_flags & ~(unsigned)_CURS_NODELAY) );
#ifdef __C1_CURS_TIMEOUT
    win->_flags = (win->_flags & ~(unsigned)_CURS_TIMED);
#endif
    return OK;
}

// Sets whether the device is made blank and the whole screen sent.
// For a window on the screen's cells that is at the next refresh, and for
// any other window at that window's refresh, as ncurses does.
static void
setClear(WINDOW *win, int bf)
{
    if( win->_root == &gStd )
    {
        gScreen.clearNext = bf;
    }
    else
    {
        win->_flags = ( bf?(win->_flags | _CURS_CLEAR):(win->_flags & ~(unsigned)_CURS_CLEAR) );
    }
}

// Sets whether a refresh makes the device blank and sends the whole screen,
// as setClear says.
int
clearok(WINDOW *win, bool bf)
{
    setClear(win, bf);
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
    attrs = ((ch & CELL_ATTRS) | win->_attrs);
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
        blankRow(win, win->_cury, win->_curx);
        if( win->_cury == (win->_lines - 1) )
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
int end;
int first;
int last;

    end = (win->_cols - 1);
    while( (n != 0) && (*sP != '\0') )
    {
        first = NO_RANGE;
        last = -1;
        x = win->_curx;
        cellP = &win->_rows[win->_cury][x];
        while( (n != 0) && (x < end) )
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
            __curs_touch(win, win->_cury, first, last);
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
int end;
int first;
int last;

    first = NO_RANGE;
    last = -1;
    x = win->_curx;
    end = win->_cols;
    cellP = &win->_rows[win->_cury][x];
    while( (n != 0) && (x < end) && (*chstr != 0) )
    {
        cell = (*chstr & (A_CHARTEXT | CELL_ATTRS));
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
        __curs_touch(win, win->_cury, first, last);
    }
    return OK;
}

// Move the window's cursor to (y, x).
// Returns ERR when (y, x) is outside the window, the cursor left where it
// was.
int
wmove(WINDOW *win, int y, int x)
{
    // At -O alone stdscr's bounds are the constants, since every mvaddch
    // passes here.
#ifdef __C1_OPT_SPEED
    if( win == &gStd )
    {
        if( (y < 0) || (y >= LINES) || (x < 0) || (x >= COLS) )
        {
            return ERR;
        }
        gStd._cury = y;
        gStd._curx = (x + 0);
        return OK;
    }
#endif
    if( (y < 0) || (y >= win->_lines) || (x < 0) || (x >= win->_cols) )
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
    return win->_rows[win->_cury][win->_curx];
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

    count = (win->_cols - win->_curx);
    if( (n >= 0) && (n < count) )
    {
        count = n;
    }
    cellP = &win->_rows[win->_cury][win->_curx];
    for( i = count; i > 0; i-- )
    {
        *chstr = *cellP;
        chstr++;
        cellP++;
    }
    *chstr = 0;
    return count;
}

// Blanks the window, plain, the cursor at its top left.
int
werase(WINDOW *win)
{
int y;

    for( y = 0; y < win->_lines; y++ )
    {
        blankRow(win, y, 0);
    }
    win->_cury = 0;
    win->_curx = 0;
    return OK;
}

// werase, and the device made blank at a refresh, as setClear says.
int
wclear(WINDOW *win)
{
    werase(win);
    setClear(win, 1);
    return OK;
}

// Blank the rest of the cursor's row.
int
wclrtoeol(WINDOW *win)
{
    blankRow(win, win->_cury, win->_curx);
    return OK;
}

// Blanks the rest of the cursor's row and every row of the window below it.
int
wclrtobot(WINDOW *win)
{
int y;

    blankRow(win, win->_cury, win->_curx);
    for( y = (win->_cury + 1); y < win->_lines; y++ )
    {
        blankRow(win, y, 0);
    }
    return OK;
}

// Does the window's part of a refresh, the screen's cursor made the window's.
// A window whose root is not stdscr has its changes copied into the image
// by window.c's copy and its clear taken.
// Notes:
// - Curscr makes the device blank and keeps stdscr's cursor.
void
__curs_prepare(WINDOW *win)
{
    if( win == curscr )
    {
        gScreen.clearNext = 1;
        win = stdscr;
    }
    else if( win->_root != &gStd )
    {
        (*__curs_copy)(win);
        if( win->_flags & _CURS_CLEAR )
        {
            gScreen.clearNext = 1;
            win->_flags = (win->_flags & ~(unsigned)_CURS_CLEAR);
        }
    }
    gScreen.curY = (win->_begy + win->_cury);
    gScreen.curX = (win->_begx + win->_curx);
}

// Brings the device up to the image, each changed row's range and then the
// screen's cursor.
// After a clear (wclear, clearok, the first refresh, or curscr named) the
// device is made blank and every row is sent whole; otherwise only the rows
// from stdscr's _top to _bottom are looked at, since every writer of the
// image marks its row there by __curs_touch.
void
__curs_send(void)
{
int y;
int bottom;

    if( gScreen.tioOut )
    {
        tioCurses();
    }
    if( gScreen.clearNext )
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
        bottom = gStd._bottom;
        for( y = gStd._top; y <= bottom; y++ )
        {
            if( gFirst[y] <= gLast[y] )
            {
                __curs_row(y, gFirst[y], gLast[y], 0);
                gFirst[y] = NO_RANGE;
                gLast[y] = -1;
            }
        }
    }
    gStd._top = LINES;
    gStd._bottom = -1;
    __curs_done(gScreen.curY, gScreen.curX);
}

// Brings the device up to the window, by its part and then the sending.
// At -O alone stdscr's part, its cursor alone, is taken here, so its
// refresh is one call.
int
wrefresh(WINDOW *win)
{
#ifdef __C1_OPT_SPEED
    if( win == &gStd )
    {
        gScreen.curY = gStd._cury;
        gScreen.curX = gStd._curx;
        __curs_send();
        return OK;
    }
#endif
    __curs_prepare(win);
    __curs_send();
    return OK;
}

// Returns nonzero when the screen or win differs from the device, by a clear
// to come, a changed row of the screen or of win's root, or the cursor
// elsewhere than win's, else 0.
static int
changed(WINDOW *win)
{
WINDOW *rootP;

    // At -O alone stdscr, being its own root, skips the root's tests.
#ifdef __C1_OPT_SPEED
    if( win == &gStd )
    {
        return ( gScreen.clearNext || (gStd._top <= gStd._bottom) || __curs_moved(gStd._cury, gStd._curx) );
    }
#endif
    rootP = win->_root;
    if( gScreen.clearNext || (gStd._top <= gStd._bottom) )
    {
        return 1;
    }
    if( (rootP != &gStd) && ((rootP->_top <= rootP->_bottom) || (win->_flags & _CURS_CLEAR)) )
    {
        return 1;
    }
    return __curs_moved((win->_begy + win->_cury), (win->_begx + win->_curx));
}

#ifdef __C1_ALARM
// The alarm's time left, at most 8191 ms, and its test, which raises SIGALRM
// when it is due, both in c1's run-time.
int __c1_alleft(void);
void __c1_alwait(void);
#endif

// The next char from the caller within ESCDELAY ms, or -1.
// Under __C1_ALARM each pass tests the alarm.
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
#ifdef __C1_ALARM
        __c1_alwait();
#endif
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
    // A key can still arrive within wtimeout's or halfdelay's delay.
#ifdef __C1_CURS_TIMEOUT
    if( !console_ready() && (__curs_keywait(win) == ERR) )
    {
        return ERR;
    }
#else
    if( (win->_flags & _CURS_NODELAY) && !console_ready() )
    {
        return ERR;
    }
#endif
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

    if( changed(win) )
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
    // The int is masked as an int, so its result is known not to be
    // negative and its conversion to attr_t costs nothing.
    win->_attrs = (attr_t)(attrs & (int)CELL_ATTRS);
    return OK;
}

// Turn on one or more of the attributes waddch adds.
int
wattr_on(WINDOW *win, attr_t attrs, void *optsP)
{
    win->_attrs |= (attrs & CELL_ATTRS);
    return OK;
}

// Turn off one or more of the attributes waddch adds.
int
wattr_off(WINDOW *win, attr_t attrs, void *optsP)
{
    win->_attrs &= ~(attrs & CELL_ATTRS);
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
#ifdef __C1_ALARM
int left;
#endif

    while( ms > 0 )
    {
        n = ( (ms > COUNTDOWN_MOST)?COUNTDOWN_MOST:ms );
        // Under __C1_ALARM no piece outlasts the alarm, and each ends with
        // its test, as clk_delay's pieces do.
#ifdef __C1_ALARM
        left = __c1_alleft();
        if( left < n )
        {
            n = left;
        }
        if( n > 0 )
        {
            clk_start(n);
            while( !clk_done() )
            {
            }
        }
        __c1_alwait();
#else
        clk_start(n);
        while( !clk_done() )
        {
        }
#endif
        ms -= n;
    }
    return OK;
}

// Returns the modes as MODE_ bits, for the calls beyond the core.
int
__curs_modes(void)
{
int modes;

    modes = 0;
    if( gScreen.echoKeys )
    {
        modes |= MODE_ECHO;
    }
    if( gScreen.rawKeys )
    {
        modes |= MODE_RAW;
    }
    if( gScreen.cbreakKeys )
    {
        modes |= (MODE_CBREAK | MODE_CBKEYS);
    }
    if( gScreen.rawKeys )
    {
        modes |= MODE_CBREAK;
    }
    if( gScreen.tioOut )
    {
        modes |= MODE_ENDWIN;
    }
    if( gScreen.clearNext )
    {
        modes |= MODE_CLEAR;
    }
    if( stdscr != NULL )
    {
        modes |= MODE_STARTED;
    }
#ifdef __C1_CURS_NL
    if( !gNonl )
    {
        modes |= MODE_NL;
    }
#endif
    return modes;
}

// Keeps c to be read before any new key and before a key already kept.
// Returns ERR when two are already kept, else OK.
int
__curs_unget(int c)
{
    if( gScreen.backCount >= 2 )
    {
        return ERR;
    }
    // Back is read from its end, so the last key kept is read first.
    gScreen.back[gScreen.backCount] = c;
    gScreen.backCount++;
    return OK;
}

// Discards the keys kept to be read again.
void
__curs_forget(void)
{
    gScreen.backCount = 0;
}

// Returns the console's settings that endwin puts back, and marks them saved.
// The caller can then change them, and initscr leaves them as they are.
struct termios *
__curs_shell(void)
{
    gScreen.tioSaved = 1;
    return &gScreen.tioShell;
}
