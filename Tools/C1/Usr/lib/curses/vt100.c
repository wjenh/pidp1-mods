// vt100.c - curses VT100 output.
//
// The terminal's cursor and attributes as last sent are kept so a
// refresh sends a cursor move or an attribute change only when one is needed.
//
// The VT100 is driven by CUP (ESC [ r ; c H), the steps CUU, CUD, CUF and
// CUB (ESC [ n A to D) and BS where they are shorter than the CUP, EL
// (ESC [ K), the clear (ESC [ H ESC [ J), SGR 0, 1 and 7, and for flash
// DECSCNM (ESC [ ? 5 h and l), nothing else.
// The bottom-right cell is never sent since writing it would scroll a VT100.
// A range reaching a row's trailing blanks ends with EL.
// At -O alone a run of plain cells is sent by the console's block write,
// console_write.
// The bytes sent are the same.
//
// The defines _CURSES_CONTROL_CORNER and _CURSES_CONTROL_NOATEXIT break a
// rule on purpose, for testing only.
// The first sends the bottom-right cell; the second sets no atexit function.
//
// 07-Dec-2026 wje - edited for release.
// 16-Dec-2026 claude - comments cleaned for the release.
// 21-Dec-2026 claude - the flash, the cursor refused, the cell mask.
// 22-Dec-2026 claude - comments cleaned for the release.

#include "../cursescore/cursescore.h"
#include <stdio.h>
#include <stdlib.h>
#ifdef __C1_OPT_SPEED
#include <pdp1/console.h>
#endif

#define ESC 033

// The terminal as last sent.
typedef struct Term
{
    int termY;                  // the terminal's cursor, -1 when unknown
    int termX;
    attr_t termAttrs;           // the attributes last sent
    int ended;                  // endwin, and no refresh since
    int started;                // initscr has run
} Term;

static Term gScreen;

// Send a row or column number, 1 to COLS, in decimal.
static void
sendNumber(int n)
{
    if( n >= 10 )
    {
        putchar('0' + (n / 10));
    }
    putchar('0' + (n % 10));
}

// Send ESC [ and the rest of a control sequence's text.
static void
sendCsi(const char *sP)
{
    putchar(ESC);
    putchar('[');
    while( *sP )
    {
        putchar(*sP);
        sP++;
    }
}

// The bytes of a step of n, more than 0: ESC [ A for 1, ESC [ n A for
// 2 to 9, ESC [ n n A for more.
#define STEP_BYTES(n) ( ((n) == 1)?3:(((n) >= 10)?5:4) )

// Moving left, up to this many backspaces take no more bytes than the step.
#define BS_MOST 4

#define CUP_SHORTEST 6          // ESC [ r ; c H

// Send a step of n, more than 0, in the direction final names: A up, B
// down, C right, D left.
static void
sendStep(int n, int final)
{
    putchar(ESC);
    putchar('[');
    if( n > 1 )
    {
        sendNumber(n);
    }
    putchar(final);
}

// Move the terminal's cursor to row y, column x, unless it is there.
// From a known place a move by steps is sent where it takes fewer bytes
// than the CUP, leftward by backspaces where those are no more than the
// step.
// Each byte is about half a millisecond of the cursor seen traveling.
// No CR or LF is sent, since the telnet NVT gives them meanings of its own.
static void
sendMove(int y, int x)
{
int termY;
int termX;
int rows;
int rowFinal;               // the row step's final, A up or B down
int cols;
int colFinal;               // C right, D left, 0 for backspaces
int stepped;                // the steps' bytes

    if( (gScreen.termY == y) && (gScreen.termX == x) )
    {
        return;
    }
    termY = gScreen.termY;
    termX = gScreen.termX;
    if( (termY >= 0) && (termX >= 0) )
    {
        // Each step's direction and byte count are found once, here.
        stepped = 0;
        rowFinal = 'B';
        rows = (y - termY);
        if( rows < 0 )
        {
            rowFinal = 'A';
            rows = -rows;
        }
        if( rows > 0 )
        {
            stepped = STEP_BYTES(rows);
        }
        colFinal = 'C';
        cols = (x - termX);
        if( cols < 0 )
        {
            colFinal = 0;
            cols = -cols;
            if( cols > BS_MOST )
            {
                colFinal = 'D';
            }
        }
        if( colFinal != 0 )
        {
            if( cols > 0 )
            {
                stepped += STEP_BYTES(cols);
            }
        }
        else
        {
            stepped += cols;
        }
        // The CUP is ESC [ ; H and the two numbers, y + 1 and x + 1, so it
        // is never fewer than CUP_SHORTEST bytes.
        // Its exact count is worked out only when the steps reach that many.
        if( (stepped < CUP_SHORTEST) || (stepped < (CUP_SHORTEST + ((y >= 9)?1:0) + ((x >= 9)?1:0))) )
        {
            if( rows > 0 )
            {
                sendStep(rows, rowFinal);
            }
            if( colFinal != 0 )
            {
                if( cols > 0 )
                {
                    sendStep(cols, colFinal);
                }
            }
            else
            {
                for( ; cols > 0; cols-- )
                {
                    putchar('\b');
                }
            }
            gScreen.termY = y;
            gScreen.termX = x;
            return;
        }
    }
    putchar(ESC);
    putchar('[');
    sendNumber(y + 1);
    putchar(';');
    sendNumber(x + 1);
    putchar('H');
    gScreen.termY = y;
    gScreen.termX = x;
}

// Make the terminal's attributes attrs, by SGR 0 when one goes off, then
// SGR 1 and 7 for those to come on.
static void
sendAttrs(attr_t attrs)
{
attr_t on;

    if( attrs == gScreen.termAttrs )
    {
        return;
    }
    on = attrs;
    if( (gScreen.termAttrs & ~attrs) != 0 )
    {
        sendCsi("m");
    }
    else
    {
        on = (attrs & ~gScreen.termAttrs);
    }
    if( on & A_BOLD )
    {
        sendCsi("1m");
    }
    if( on & A_REVERSE )
    {
        sendCsi("7m");
    }
    gScreen.termAttrs = attrs;
}

// Put the terminal back, its attributes off and the cursor at the start of
// the last row, unless endwin already has and no refresh followed.
// Called by atexit, and by endwin.
static void
restore(void)
{
    if( gScreen.ended )
    {
        return;
    }
    sendCsi("m");
    gScreen.termAttrs = A_NORMAL;
    gScreen.termY = -1;
    sendMove(LINES - 1, 0);
    gScreen.ended = 1;
    // The console's settings go back too, as endwin puts them back.
    __curs_tioback();
}

// For initscr, mark the terminal's cursor unknown and its attributes off,
// and set the atexit function once.
void
__curs_start(void)
{
    gScreen.termY = -1;
    gScreen.termX = -1;
    gScreen.termAttrs = A_NORMAL;
    gScreen.ended = 0;
#ifndef _CURSES_CONTROL_NOATEXIT
    if( !gScreen.started )
    {
        atexit(restore);
    }
#endif
    gScreen.started = 1;
}

// For endwin, put the terminal back.
void
__curs_end(void)
{
    restore();
}

// Begin a refresh that sends the whole screen, the terminal cleared and its
// cursor at the top left.
void
__curs_clear(void)
{
    sendAttrs(A_NORMAL);
    sendCsi("H");
    sendCsi("J");
    gScreen.termY = 0;
    gScreen.termX = 0;
}

// Nonzero when the terminal's cursor is at (y, x), plain, and the blanks
// from x to the row's next char are fewer than CUP_SHORTEST, so sending
// them costs less than a CUP past them.
// The row has a char after x (__curs_row's blankFrom).
static int
shortGap(int y, int x)
{
int n;

    if( (gScreen.termY != y) || (gScreen.termX != x) || (gScreen.termAttrs != A_NORMAL) )
    {
        return 0;
    }
    for( n = 0; __curs_image[y][x + n] == BLANK; n++ )
    {
        if( n >= (CUP_SHORTEST - 1) )
        {
            return 0;
        }
    }
    return 1;
}

#ifdef __C1_OPT_SPEED
#define RUN_LEAST 5             // the fewest cells the block write pays for

// Sends n plain cells of the image from cellP, by the block write when
// there are RUN_LEAST or more, else by putchar.
// Notes:
// - The block write is console_write, not the library's __c1_conputs,
//   since a cell may hold a NUL, which putchar sends and __c1_conputs stops at.
// - A run cut short by the DCS2 caller's hang-up goes on from the next cell,
//   as putchar a char at a time would.
//   The rest goes to the next caller when SIGHUP's handler called
//   console_dcs, else the lost line drops it.
static void
sendCells(const unsigned char *cellP, int n)
{
int done;

    if( n < RUN_LEAST )
    {
        for( ; n > 0; n-- )
        {
            putchar(*cellP);
            cellP++;
        }
        return;
    }
    done = 0;
    do
    {
        done = (done + console_write(((const char *)cellP + done), (n - done)));
    } while( done < n );
}
#endif

#define BLANK_PAIR 0040040u     // two plain blanks, a word of the image

// The first column of row y's trailing plain blanks, COLS when it has none.
// Read from the row's end a word at a time, two cells, the even column in
// the high half, since a row starts on a word (cursescore.h).
// A scan a cell at a time takes about 0.22 ms a blank cell, 17 ms for a
// row whose last char is in column 10.
static int
rowEnd(int y)
{
const unsigned *wP;
int n;

    wP = ((const unsigned *)&__curs_image[y][0] + (COLS / 2));
    for( n = COLS; n > 0; n -= 2 )
    {
        wP--;
        if( *wP != BLANK_PAIR )
        {
            return ( ((*wP & 0777u) == BLANK)?(n - 1):n );
        }
    }
    return 0;
}

// Send row y's cells from column first to last, ending with EL where the
// rest of the row is plain blanks; clearing is nonzero when this refresh
// cleared the terminal.
// The cells are walked by a pointer; the cursor is moved only for the
// first cell sent and after a blank passed by, the only places it can be
// elsewhere, and the attributes only when the cell's differ.
void
__curs_row(int y, int first, int last, int clearing)
{
unsigned char *cellP;
#ifdef __C1_OPT_SPEED
unsigned char *runP;        // a run's first cell
int runFrom;                // the last column a run may start in
#endif
unsigned cell;
unsigned place;             // the cursor is placed before the next char
int blankFrom;
int stop;
int x;

    // The row's trailing blanks matter only when the range ends in one;
    // otherwise they start past last, and COLS stands for them below.
    cellP = &__curs_image[y][last];
    blankFrom = ( (*cellP == BLANK)?rowEnd(y):COLS );
    // A VT100 scrolls when its bottom-right cell is written.
#ifndef _CURSES_CONTROL_CORNER
    if( (y == (LINES - 1)) && (last == (COLS - 1)) && (blankFrom == COLS) )
    {
        last--;
    }
#endif
    stop = ( (blankFrom <= last)?(blankFrom - 1):last );
    cellP = &__curs_image[y][first];
    place = 1;
#ifdef __C1_OPT_SPEED
    runFrom = (stop - (RUN_LEAST - 1));
#endif
    for( x = first; x <= stop; x++ )
    {
        cell = *cellP;
        cellP++;
        // A cleared terminal shows a plain blank already, so blanks are
        // passed by a CUP, unless the cursor is at them, plain, and fewer
        // blanks than a CUP's six bytes reach the next char.
        if( clearing && (cell == BLANK) && !((gScreen.termX == x) && shortGap(y, x)) )
        {
            place = 1;
            continue;
        }
        if( place )
        {
            sendMove(y, x);
            place = 0;
        }
        if( (cell & CELL_ATTRS) != gScreen.termAttrs )
        {
            sendAttrs(cell & CELL_ATTRS);
        }
#ifdef __C1_OPT_SPEED
        // A plain char with RUN_LEAST cells left in the range starts a run.
        // The run is that char and the plain cells after it up to stop,
        // sent from the image by the block write.
        // A blank is in the run only where the loop would send that blank too.
        if( (x <= runFrom) && (cell < A_BOLD) )
        {
            runP = (cellP - 1);
            for( ; x < stop; x++ )
            {
                cell = *cellP;
                if( cell >= A_BOLD )
                {
                    break;
                }
                if( clearing && (cell == BLANK) )
                {
                    gScreen.termX = (x + 1);
                    if( !shortGap(y, (x + 1)) )
                    {
                        break;
                    }
                }
                cellP++;
            }
            sendCells(runP, (int)(cellP - runP));
            gScreen.termX = (x + 1);
            continue;
        }
#endif
        putchar(cell & A_CHARTEXT);
        gScreen.termX = (x + 1);
    }
    // At the right margin the VT100 holds the cursor, so its place is
    // taken as unknown.
    if( gScreen.termX >= COLS )
    {
        gScreen.termX = -1;
    }
    if( (blankFrom <= last) && !clearing )
    {
        sendMove(y, ((blankFrom > first)?blankFrom:first));
        sendAttrs(A_NORMAL);
        sendCsi("K");
    }
}

// End a refresh, the terminal's cursor where the program left it.
void
__curs_done(int y, int x)
{
    sendMove(y, x);
    gScreen.ended = 0;
}

// Nonzero when the terminal's cursor is not at (y, x).
int
__curs_moved(int y, int x)
{
    return ( (gScreen.termY != y) || (gScreen.termX != x) );
}

// The VT100 has no use for the wait.
void
__curs_wait(void)
{
}

#define FLASH_MS 100            // how long the screen is reversed, as in the VT100's terminfo flash

// Flashes the screen, reversing it by DECSCNM for FLASH_MS.
void
__curs_flash(void)
{
    sendCsi("?5h");
    napms(FLASH_MS);
    sendCsi("?5l");
}

// Returns ERR, sending nothing, since the cursor is left to the terminal.
int
__curs_cursor(int visibility)
{
    return ERR;
}
