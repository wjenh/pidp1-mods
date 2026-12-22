// cursescore.h - what cursescore and the output packages share,
// curses for the VT100, curses340 for the Type 340.
//
// Each of their files includes this.
// _CURSES_PACKAGE keeps curses.h from naming an output package, which in a
// core file would be the VT100's whatever the program chose.
//
// The core keeps the screen's image and which rows changed and calls the
// output package's functions below, it reads the image and keeps its device's state.
//
// 07-Dec-2026 wje - edited for release
// 16-Dec-2026 claude - comments cleaned for the release.
// 21-Dec-2026 claude - the cell mask, the hooks and accessors for the calls beyond the core.
// 22-Dec-2026 claude - comments cleaned for the release.

#ifndef _CURSESCORE_H
#define _CURSESCORE_H

#define _CURSES_PACKAGE
#include <curses.h>

#pragma library(cursescore)

#define BLANK ' '
#define BLANK2 ((BLANK << 9) | BLANK)   // a word of two plain blanks

// The attributes a cell keeps, A_BOLD and A_REVERSE.
// A_ATTRIBUTES is every attribute a program can name.
#define CELL_ATTRS 0600u

// __curs_modes' bits.
#define MODE_ECHO 1
#define MODE_RAW 2
#define MODE_CBREAK 4
#define MODE_ENDWIN 010         // endwin put the settings back, and no refresh since
#define MODE_CLEAR 020          // the next refresh clears the device
#define MODE_STARTED 040        // initscr has run
#define MODE_NL 0100            // nl, not nonl, was called last, under __C1_CURS_NL
#define MODE_CBKEYS 0200        // cbreak, not nocbreak, was called last, raw aside

// The screen, a 9-bit char a cell, 7 bits of ASCII, A_BOLD and A_REVERSE.
// A row starts on a word, since a char array starts in a word's high half
// and COLS is even.
extern unsigned char __curs_image[LINES][COLS];

// In the core, shared with window.c.
// Marks columns first to last of win's row y changed, in its root's ranges.
void __curs_touch(WINDOW *win, int y, int first, int last);

// Copies a window's changes into the image, for a window whose root is not
// stdscr.
// Newwin sets it.
extern void (*__curs_copy)(WINDOW *win);

// Does the window's part of a refresh.
// Its changes are copied, its clear taken, and the screen's cursor made its
// cursor.
void __curs_prepare(WINDOW *win);

// The sending part of a refresh, the image's changes to the device.
void __curs_send(void);

// A row's first column when nothing changed.
#define NO_RANGE COLS

// For initscr, set the device's state as a new screen starts.
void __curs_start(void);

// For endwin, leave the device for now; a refresh resumes it.
void __curs_end(void);

// In the core, puts back the console's termios settings initscr found, for
// endwin and an output package's restore at the program's end.
void __curs_tioback(void);

// Begin a refresh that sends the whole screen, the device made blank.
void __curs_clear(void);

// Bring row y's cells from column first to last to the device; clearing is
// nonzero within a refresh that __curs_clear began.
void __curs_row(int y, int first, int last, int clearing);

// End a refresh, the cursor shown at (y, x).
void __curs_done(int y, int x);

// Nonzero when the device's cursor is not at (y, x).
int __curs_moved(int y, int x);

// Let the device use the wait before a key is read.
// It returns at once, or once a key waits or the caller is lost; the core
// then reads the key, waiting for it if none has come.
void __curs_wait(void);

// Flashes the device.
// The VT100's screen is reversed for a moment, and the 340 beeps.
void __curs_flash(void);

// Shows the device's cursor for a visibility of 1, or hides it for 0.
// Returns the previous visibility, or ERR when the device cannot change it.
int __curs_cursor(int visibility);

// The next four are in the core, and only the calls outside the core use them.
// Returns the modes as MODE_ bits.
int __curs_modes(void);

// Keeps c to be read by wgetch before any other key.
// Returns ERR when two keys are already kept, else OK.
int __curs_unget(int c);

// Discards the keys kept to be read again.
void __curs_forget(void);

// Returns the console's settings that endwin puts back, and marks them saved.
// The caller can then change them, and initscr leaves them as they are.
struct termios *__curs_shell(void);

// Waits for a key up to win's delay, set by wtimeout, or halfdelay's.
// The core calls it when no key waits, and only under __C1_CURS_TIMEOUT, which
// c1 defines for a program that names wtimeout or halfdelay.
// Returns ERR when the read is to return ERR, because no key came in that time
// or win is under nodelay.
// Returns OK when a key waits or the read is to wait for one.
int __curs_keywait(WINDOW *win);

// A slot, which holds one window's scrolling region and delay.
typedef struct WinSlot
{
    int top;
    int bot;
    int delay;
} WinSlot;

// Returns win's slot, or NULL when it has none.
// A nonzero make gives win a free slot when it has none and one is left.
WinSlot *__curs_slot(WINDOW *win, int make);

#endif
