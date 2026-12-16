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

#ifndef _CURSESCORE_H
#define _CURSESCORE_H

#define _CURSES_PACKAGE
#include <curses.h>

#pragma library(cursescore)

#define BLANK ' '
#define BLANK2 ((BLANK << 9) | BLANK)   // a word of two plain blanks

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

#endif
