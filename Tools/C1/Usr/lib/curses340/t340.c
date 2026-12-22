// t340.c - curses Type 340 output.
//
// Keys still come from DCS2's telnet client.
//
// The screen is the 342's own characters at scale 1, 80 by 24 cells 12
// units wide and 18 apart, column 0 at x 32 and row 0's baseline at y 714.
// Each char is placed by a parameter word, a point x word and its char
// word (its code, the shift where set 2 holds it, the end code), 3 words a
// char; a blank is never sent.
// Plain chars are drawn at intensity 5, A_BOLD at 7, A_REVERSE at 7 with a
// vector under its run; the cursor is a steady vector under its cell,
// drawn dark after curs_set(0).
// @ is the 342's blob, code 00; ^ and ` are a space and the accent over it.
//
// The 340 loops by itself.
// The pool, in bank 1 where a 340 jump can reach it, holds the master list:
// a parameter word, a jump word a row, read in subroutine mode, and a jump
// to the cursor's list, which jumps back to the start.
// A row's list ends in a jump to the master list's next word; a blank
// row's word jumps there itself.
// A row is changed by building its new list in the pool's free words and
// storing its one jump word, so the 340 draws the old row or the new,
// never a mix.
// The old list is left where it is.
// New lists are taken from the free words above every list, and when those
// run out the lists in use are moved down to the room's start, which frees
// the rest at once.
// The loop keeps running while they move.
// Each row is hidden while its list moves, and the copy waits until the 340
// is in none of the words it touches.
// When the screen needs more words than the pool holds, the loop stays
// stopped and wgetch's wait draws the screen itself, row by row, each row
// built from the image into the room with a halt and started by dla, until
// a refresh finds the screen fits again.
// The pool is the program's, CURSES340_POOL words defined by curses.h, and
// its initscr hands it here.
//
// The define _CURSES_CONTROL_INPLACE breaks a rule on purpose, for testing
// only, writing a row's new list over its old one.
//
// 07-Dec-2026 wje - edited for release.
// 16-Dec-2026 claude - comments cleaned for the release.
// 21-Dec-2026 claude - flash, the cursor hidden by curs_set, the cell mask.
// 22-Dec-2026 claude - comments cleaned for the release.

#include "../cursescore/cursescore.h"
#include <stdio.h>
#include <stdlib.h>
#include <pdp1/console.h>
#include <pdp1/type340.h>

#define X0 32                   // column 0's x
#define Y0 714                  // row 0's baseline
#define PITCH 18                // a row's height
#define CELL 12                 // a column's width
#define UNDER 5                 // an underline's distance below the baseline

// The 13 bits a 340 jump takes, the word address in bank 0 or 1.
#define ADDR(p) ((int)(p) & 017777)

// The pool's fixed words: the master list's parameter word, a jump word a
// row, the jump to the cursor's list, and the cursor's two lists (one
// shown, the other the next one built), then the room the rows' lists
// take.
#define MASTER_ROW(y) (1 + (y))
#define CURSOR_JUMP (1 + LINES)
#define CURSOR_A (2 + LINES)
#define CURSOR_WORDS 6
#define FIXED (CURSOR_A + (2 * CURSOR_WORDS))
#define POOL_LEAST 128          // the fixed words and a row of 22 chars

// The parameter word before each char carries the scale and the two sets
// too, so a row drawn alone after a dla needs nothing more.
#define PLAIN (T340_SCALE(1) | T340_CHARSETS(2) | T340_INTENSITY(5) | T340_NEXT(T340_POINT))
#define BRIGHT (T340_SCALE(1) | T340_CHARSETS(2) | T340_INTENSITY(7) | T340_NEXT(T340_POINT))

#define CHAR_MOST 5             // a char's words at most, a Y word included
#define RUN_MOST 7              // an underline's words at most, a whole row's
#define TAIL_MOST 2             // a list's end, a jump or a halt

// A char word holds the codes three to a word, the first in the top bits,
// its 040 bit the sign.
// A char of set 1 is its code and the end code; one of set 2 the shift,
// its code and the end code; ^ and ` (set 2's accents, drawn over the char
// before) a space, the shift and the code, then a word of the end code.
#define SIGN (~0377777)
#define W1(c) ((((c) & 037) << 12) | 03700 | ((((c) & 040) != 0)?SIGN:0))
#define W2(c) (0360000 | ((c) << 6) | 037)
#define WA(c) (SIGN | 03600 | (c))
#define ACCENT_END 0370000
#define QUESTION W1(077)

// The char word of each printing ASCII char, 041 to 0176.
static const int gWord[94] =
{
    W1(041), W1(042), W1(043), W1(044), W1(045), W1(046), W1(047),
    W1(050), W1(051), W1(052), W1(053), W1(054), W1(055), W1(056), W1(057),
    W1(060), W1(061), W1(062), W1(063), W1(064), W1(065), W1(066), W1(067),
    W1(070), W1(071), W1(072), W1(073), W1(074), W1(075), W1(076), W1(077),
    W1(0), W1(001), W1(002), W1(003), W1(004), W1(005), W1(006), W1(007),
    W1(010), W1(011), W1(012), W1(013), W1(014), W1(015), W1(016), W1(017),
    W1(020), W1(021), W1(022), W1(023), W1(024), W1(025), W1(026), W1(027),
    W1(030), W1(031), W1(032), W2(053), W2(052), W2(054), WA(067), W2(060),
    WA(066), W2(001), W2(002), W2(003), W2(004), W2(005), W2(006), W2(007),
    W2(010), W2(011), W2(012), W2(013), W2(014), W2(015), W2(016), W2(017),
    W2(020), W2(021), W2(022), W2(023), W2(024), W2(025), W2(026), W2(027),
    W2(030), W2(031), W2(032), W2(055), W2(062), W2(056), W2(043)
};

// The display's state.
typedef struct Display
{
    int *poolP;                 // the pool, in bank 1
    int poolWords;
    int *roomP;                 // the rows' room, from here
    int *endP;                  // to here
    int *topP;                  // the room's first free word
    int *rowP[LINES];           // each row's list, NULL for a blank row
    int rowWords[LINES];
    int *cursorP;               // the cursor's list shown
    int curY;                   // the cursor shown, -1 before the first
    int curX;
    int running;                // the loop runs
    int ended;                  // endwin, and no refresh since
    int stopped;                // curses340_stop, and no curses340_start since
    int overflow;               // the screen does not fit: the wait draws it
    int stale;                  // a row changed while not built
#ifdef __C1_CURS_CURSOR
    int hidden;                 // curs_set(0), the cursor's vector drawn dark
#endif
} Display;

static Display gD;

// The jump word that passes over blank row y to the master list's next word.
static int
blankJump(int y)
{
    return ( T340_JUMP | T340_NEXT(T340_SUBROUTINE) | ADDR(&gD.poolP[MASTER_ROW(y) + 1]) );
}

// Stop the 340's loop, if it runs.
static void
stopLoop(void)
{
    if( gD.running )
    {
        t340_stop();
        gD.running = 0;
    }
}

// Start the 340's loop at the master list.
static void
startLoop(void)
{
    t340_start(gD.poolP);
    gD.running = 1;
}

// Make every row blank and the room empty, the loop stopped.
static void
emptyRows(void)
{
int y;

    stopLoop();
    for( y = 0; y < LINES; y++ )
    {
        gD.rowP[y] = NULL;
        gD.poolP[MASTER_ROW(y)] = blankJump(y);
    }
    gD.topP = gD.roomP;
}

// Add a vector under each run of reverse cells of row y at p, its words no
// further than limitP, after the row's chars.
// Returns the word after them, NULL when they do not fit.
static int *
underline(int y, int *p, int *limitP)
{
const unsigned char *cellP;
int x;
int from;
int len;
int head;

    cellP = &__curs_image[y][0];
    head = 1;
    x = 0;
    while( x < COLS )
    {
        if( !(cellP[x] & A_REVERSE) )
        {
            x++;
            continue;
        }
        from = x;
        while( (x < COLS) && (cellP[x] & A_REVERSE) )
        {
            x++;
        }
        if( (limitP - p) < (RUN_MOST + TAIL_MOST) )
        {
            return NULL;
        }
        *p = (T340_SCALE(1) | T340_INTENSITY(7) | T340_NEXT(T340_POINT));
        p++;
        if( head )
        {
            *p = (T340_Y(Y0 - (y * PITCH) - UNDER) | T340_NEXT(T340_POINT));
            p++;
            head = 0;
        }
        *p = (T340_X(X0 + (from * CELL)) | T340_NEXT(T340_VECTOR));
        p++;
        // From the run's first dot to its last char's last, 12 units a cell
        // and 8 for the last, in scale 1's steps of 2.
        len = ((6 * (x - from)) - 2);
        while( len > 0177 )
        {
            *p = (T340_DELTAX(0177) | T340_RIGHT | T340_VISIBLE);
            p++;
            len -= 0177;
        }
        *p = (T340_DELTAX(len) | T340_RIGHT | T340_VISIBLE | T340_END);
        p++;
    }
    return p;
}

// Build row y's list at p, its words no further than limitP, each char
// placed, then the underlines, then the end, a jump to the master list's
// next word or, under halt, a halt for a row started alone by dla.
// Returns the word after the list, p itself for a row with nothing to
// draw, NULL when it does not fit.
static int *
buildRow(int y, int *p, int *limitP, int halt)
{
const unsigned char *cellP;
int *startP;
unsigned cell;
unsigned c;
int at;
int reverse;
int x;

    startP = p;
    reverse = 0;
    cellP = &__curs_image[y][0];
    at = X0;
    for( x = 0; x < COLS; x++ )
    {
        cell = *cellP;
        cellP++;
        c = (cell & A_CHARTEXT);
        if( cell & A_REVERSE )
        {
            reverse = 1;
        }
        if( c != BLANK )
        {
            if( (limitP - p) < (CHAR_MOST + TAIL_MOST) )
            {
                return NULL;
            }
            *p = ( (cell & CELL_ATTRS)?BRIGHT:PLAIN );
            p++;
            if( (p - 1) == startP )
            {
                *p = (T340_Y(Y0 - (y * PITCH)) | T340_NEXT(T340_POINT));
                p++;
            }
            *p = (T340_X(at) | T340_NEXT(T340_CHARACTER));
            p++;
            *p = ( ((c > BLANK) && (c < 0177))?gWord[c - 041]:QUESTION );
            p++;
            if( (c == '^') || (c == '`') )
            {
                *p = ACCENT_END;
                p++;
            }
        }
        at += CELL;
    }
    if( reverse )
    {
        p = underline(y, p, limitP);
        if( !p )
        {
            return NULL;
        }
    }
    if( p == startP )
    {
        return p;
    }
    if( halt )
    {
        *p = T340_HALT;
        p++;
        return p;
    }
    *p = T340_NEXT(T340_SUBROUTINE);
    p[1] = (T340_JUMP | T340_NEXT(T340_SUBROUTINE) | ADDR(&gD.poolP[MASTER_ROW(y) + 1]));
    return (p + 2);
}

// Makes row y blank on the screen, so its list is not reached.
// Notes:
// - The 340 may have read the row's old jump word just before and not yet
//   jumped.
//   It is then at the master list's next word, so that word is waited out.
static void
hideRow(int y)
{
int *nextP;

    gD.poolP[MASTER_ROW(y)] = blankJump(y);
    nextP = &gD.poolP[MASTER_ROW(y) + 1];
    while( gD.running && (t340_where() == nextP) )
    {
    }
}

// Waits, while the loop runs, until the 340 is at none of the words from
// lowP up to highP, highP not counted.
static void
waitOutside(int *lowP, int *highP)
{
int *whereP;

    while( gD.running )
    {
        whereP = t340_where();
        if( (whereP < lowP) || (whereP >= highP) )
        {
            break;
        }
    }
}

// Moves the lists in use down to the room's start, in address order, so the
// free words are one run at its top.
// A list holds no address inside itself, so a list moved needs only its
// row's jump word changed.
// Notes:
// - While the loop runs, a list's row is hidden while the list moves.
//   The copy waits until the 340 is in none of the words from the list's
//   new place to its old end.
//   No row's word reaches them then, so the 340 cannot return.
// - The free words are waited out last, so the next list built there is not
//   drawn while it is written.
static void
compact(void)
{
int *toP;
int *fromP;
int *startP;
int low;
int n;
int y;

    toP = gD.roomP;
    for( ;; )
    {
        low = -1;
        for( y = 0; y < LINES; y++ )
        {
            if( gD.rowP[y] && (gD.rowP[y] >= toP) && ((low < 0) || (gD.rowP[y] < gD.rowP[low])) )
            {
                low = y;
            }
        }
        if( low < 0 )
        {
            break;
        }
        fromP = gD.rowP[low];
        n = gD.rowWords[low];
        gD.rowP[low] = toP;
        if( fromP == toP )
        {
            // The list is already in place, so nothing moves and the row
            // stays lit.
            toP += n;
            continue;
        }
        startP = toP;
        hideRow(low);
        waitOutside(toP, (fromP + n));
        for( ; n > 0; n-- )
        {
            *toP = *fromP;
            toP++;
            fromP++;
        }
        gD.poolP[MASTER_ROW(low)] = (T340_JUMP | ADDR(startP));
    }
    gD.topP = toP;
    waitOutside(toP, gD.endP);
}

// Build row y's new list in the room's free words and show it by its jump
// word; when the free words are too few, the lists are moved down first.
// Returns 0 when the screen does not fit the pool, else 1.
static int
placeRow(int y)
{
int *endP;

#ifdef _CURSES_CONTROL_INPLACE
    // For testing only, a row's new list is written over its old one while
    // the 340 may be drawing it.
    if( gD.rowP[y] )
    {
        endP = buildRow(y, gD.rowP[y], gD.endP, 0);
        if( endP && ((endP - gD.rowP[y]) == gD.rowWords[y]) )
        {
            return 1;
        }
    }
#endif
    endP = buildRow(y, gD.topP, gD.endP, 0);
    if( !endP )
    {
        // The lists are moved down with row y's old list still shown.
        // Only when the new list still does not fit is the old one given up
        // and the lists moved again.
        compact();
        endP = buildRow(y, gD.topP, gD.endP, 0);
        if( !endP && gD.rowP[y] )
        {
            hideRow(y);
            gD.rowP[y] = NULL;
            compact();
            endP = buildRow(y, gD.topP, gD.endP, 0);
        }
        if( !endP )
        {
            return 0;
        }
    }
    if( endP == gD.topP )
    {
        gD.rowP[y] = NULL;
        gD.poolP[MASTER_ROW(y)] = blankJump(y);
        return 1;
    }
    gD.poolP[MASTER_ROW(y)] = (T340_JUMP | ADDR(gD.topP));
    gD.rowP[y] = gD.topP;
    gD.rowWords[y] = (endP - gD.topP);
    gD.topP = endP;
    return 1;
}

// Build every row's list again from the image, the loop stopped; when the
// screen does not fit, it is left to the wait (overflow).
static void
rebuildAll(void)
{
int y;

    emptyRows();
    gD.stale = 0;
    gD.overflow = 0;
    for( y = 0; y < LINES; y++ )
    {
        if( !placeRow(y) )
        {
            emptyRows();
            gD.overflow = 1;
            return;
        }
    }
}

// Build the cursor's list in the slot not shown, under cell (y, x), and
// show it by the master list's jump word.
// That slot was shown until the last change, so the 340 may still be in it
// and is waited out first.
// Under overflow the list ends in a halt, as the wait draws it alone.
static void
showCursor(int y, int x)
{
int *cP;
int *whereP;

    cP = ( (gD.cursorP == &gD.poolP[CURSOR_A])?&gD.poolP[CURSOR_A + CURSOR_WORDS]:&gD.poolP[CURSOR_A] );
    while( gD.running )
    {
        whereP = t340_where();
        if( (whereP < cP) || (whereP >= (cP + CURSOR_WORDS)) )
        {
            break;
        }
    }
    cP[0] = (T340_SCALE(1) | T340_INTENSITY(5) | T340_NEXT(T340_POINT));
    cP[1] = (T340_Y(Y0 - (y * PITCH) - UNDER) | T340_NEXT(T340_POINT));
    cP[2] = (T340_X(X0 + (x * CELL)) | T340_NEXT(T340_VECTOR));
#ifdef __C1_CURS_CURSOR
    cP[3] = (T340_DELTAX(4) | T340_RIGHT | ( gD.hidden?0:T340_VISIBLE ) | T340_END);
#else
    cP[3] = (T340_DELTAX(4) | T340_RIGHT | T340_VISIBLE | T340_END);
#endif
    cP[4] = ( gD.overflow?T340_HALT:T340_NEXT(T340_SUBROUTINE) );
    cP[5] = (T340_JUMP | ADDR(gD.poolP));
    gD.poolP[CURSOR_JUMP] = (T340_JUMP | ADDR(cP));
    gD.cursorP = cP;
    gD.curY = y;
    gD.curX = x;
}

// curses.h's initscr under CURSES_340, which takes the program's pool and
// then calls the core's initscr.
WINDOW *
__curs340_init(int *poolP, int words)
{
    gD.poolP = poolP;
    gD.poolWords = words;
    return initscr();
}

// For initscr, lay out the pool, every row blank and the loop stopped until
// the first refresh.
// A pool too small, or none (initscr called past curses.h's macro), sends a
// message to the console and ends the program by exit(1).
void
__curs_start(void)
{
const char *sP;

    if( (gD.poolP == NULL) || (gD.poolWords < POOL_LEAST) )
    {
        for( sP = "initscr failed, the curses340 pool is too small\n"; *sP; sP++ )
        {
            putchar(*sP);
        }
        exit(1);
    }
    gD.roomP = (gD.poolP + FIXED);
    gD.endP = (gD.poolP + gD.poolWords);
    emptyRows();
    gD.poolP[0] = (T340_SCALE(1) | T340_INTENSITY(5) | T340_CHARSETS(2) | T340_NEXT(T340_SUBROUTINE));
    gD.cursorP = NULL;
    gD.ended = 0;
    gD.stopped = 0;
    gD.overflow = 0;
    gD.stale = 0;
    showCursor(0, 0);
    gD.curY = -1;
    gD.curX = -1;
}

// For endwin, stop the loop, so the screen fades; a refresh starts it again.
void
__curs_end(void)
{
    stopLoop();
    gD.ended = 1;
}

// Begin a refresh that sends the whole screen, the loop stopped and every
// row emptied, so the rows built next have the whole room.
void
__curs_clear(void)
{
    emptyRows();
    gD.overflow = 0;
}

// Build row y's list again, whatever part of it changed; while the loop
// cannot run, the change is only noted, for the refresh that starts it.
void
__curs_row(int y, int first, int last, int clearing)
{
    if( gD.ended || gD.stopped || gD.overflow )
    {
        gD.stale = 1;
        return;
    }
    if( !placeRow(y) )
    {
        emptyRows();
        gD.overflow = 1;
    }
}

// End a refresh, building the rows that were left, showing the cursor at
// (y, x), and starting the loop unless the program stopped it or the
// screen does not fit.
void
__curs_done(int y, int x)
{
    gD.ended = 0;
    if( gD.stale && !gD.stopped )
    {
        rebuildAll();
    }
    showCursor(y, x);
    if( !gD.running && !gD.stopped && !gD.overflow )
    {
        startLoop();
    }
}

// Nonzero when the cursor shown is not at (y, x).
int
__curs_moved(int y, int x)
{
    return ( (gD.curY != y) || (gD.curX != x) );
}

// Draw the screen once by the CPU, a row at a time while no key waits,
// each built into the room with a halt and started by dla, then the cursor.
static void
drawRows(void)
{
int *endP;
int y;

    for( y = 0; y < LINES; y++ )
    {
        if( console_ready() )
        {
            return;
        }
        endP = buildRow(y, gD.roomP, gD.endP, 1);
        if( endP && (endP != gD.roomP) )
        {
            t340_start(gD.roomP);
            t340_wait();
        }
    }
    t340_start(gD.cursorP);
    t340_wait();
}

#ifdef __C1_ALARM
// The alarm's test in c1's run-time, which raises SIGALRM when it is due.
void __c1_alwait(void);
#endif

// Under overflow, draw the screen by the CPU until a key waits or the
// caller is lost; otherwise the loop keeps it lit.
// Under __C1_ALARM each screen drawn ends with the alarm's test.
void
__curs_wait(void)
{
    if( !gD.overflow || gD.stopped || gD.ended )
    {
        return;
    }
    while( !console_ready() )
    {
        drawRows();
#ifdef __C1_ALARM
        __c1_alwait();
#endif
    }
}

// Stop the 340's loop; the screen fades.
// The curses goes on keeping the image, and draws nothing until
// curses340_start.
void
curses340_stop(void)
{
    stopLoop();
    gD.stopped = 1;
}

// Start the loop again after curses340_stop, every row drawn from the
// image, at once when the screen has been refreshed, else at the first
// refresh.
void
curses340_start(void)
{
    if( !gD.stopped )
    {
        return;
    }
    gD.stopped = 0;
    gD.stale = 1;
    if( !gD.ended && (gD.curY >= 0) )
    {
        __curs_done(gD.curY, gD.curX);
    }
}

// Sends a BEL to the DCS2 caller's terminal, as beep does, since the 340 has
// no reversed screen.
void
__curs_flash(void)
{
    putchar('\a');
}

// Shows the cursor for a visibility of 1, or hides it for 0.
// Returns the previous visibility.
// Notes:
// - The change shows immediately once the screen has been refreshed, else at
//   the first refresh.
// - Only a program that names curs_set has this code, under
//   __C1_CURS_CURSOR, so no other program's cursor list changes.
int
__curs_cursor(int visibility)
{
#ifdef __C1_CURS_CURSOR
int had;

    had = !gD.hidden;
    gD.hidden = (visibility == 0);
    if( gD.curY >= 0 )
    {
        showCursor(gD.curY, gD.curX);
    }
    return had;
#else
    return ERR;
#endif
}
