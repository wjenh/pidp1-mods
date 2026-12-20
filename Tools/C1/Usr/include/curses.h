/* curses.h - a small curses for c1, Usr/lib/curses for vt100 output,
   curses340, curses on the Type 340 display, and cursescore, the ncurses-style calls, etc.
   Including this also declares the libs, no need to specifically link them.

   A program that defines CURSES_340 before including this, preferably via the command line
   -DCURSES_340, so every source file will have the proper define, renders on the Type 340
   instead, using curses340.
   Keystrokes still from the DCS2 telnet connection.
   The screen is then the 342's own characters at scale 1, 80 by 24 in a
   960 by 432 area centered on the screen.
   A_BOLD brighter, A_REVERSE brighter and underlined are supported,
   and the cursor is also an underline.
   The 340 redraws the screen by itself from a pool of CURSES340_POOL words,
   1000 unless the program defines it before including this file, in bank 1.
   A screen too large for the pool is drawn by the program while wgetch waits for a key.
   Curses340_stop stops the 340 and curses340_start starts it again.
   A file that sets #pragma bank before including this file will find it changed to
   bank(auto) after the include.

   The screen is a fixed 80 by 24 VT100 on a DCS2 console, its telnet session's terminal.
   Initscr on the typewriter or the punch writes a message and ends the program with status 1.
   Stdscr is the screen itself.
   Newwin makes a window with cells of its own.
   Subwin and derwin make a window that shares its parent's cells.
   A window's refresh copies its changes onto the screen at its place, so the stdscr cells
   beneath it are overwritten, and touchwin(stdscr) cannot bring them back.
   A window whose cells are stdscr's, stdscr or a subwindow of it, sends every change of the screen at its refresh.
   Delwin refuses a window that has subwindows, and stdscr.
   Box and wborder draw a 0 as |, - or +.
   Scrollok accepts FALSE and returns ERR for TRUE.
   Baudrate returns 9600.
   Mvcur moves the cursor immediately.
   Curscr is a name only, wrefresh(curscr) clears the terminal and sends the entire screen again.

   A cell holds a char of 7 bits and two attributes, A_BOLD and A_REVERSE.
   A_STANDOUT is A_REVERSE, just as a VT100 shows standout.
   Winch returns the char with its attributes, mask with A_CHARTEXT for the char alone.

   Waddch draws BS, CR, LF and TAB as curses does, any other control char
   as ^X, two cells, and wraps at the right margin.
   A char stored at the bottom-right corner is kept but never sent, the VT100 would scroll,
   and waddch at that position returns ERR, nothing ever scrolls.
   The same holds at a window's bottom-right corner, and waddch wraps at the window's right margin.

   A row can be copied by one call.
   Winchnstr gets up to n cells from the cursor to the right margin, or all
   of them for a negative n, each as winch returns it, then a 0, and returns the count.
   Waddchnstr stores up to n cells or all for a negative n, stopping at a 0
   or the right margin, each as it is with no control char treatment, no window attribute added and no wrap.
   Neither moves the cursor.

   Keys are read a char at a time, unedited.
   Echo, the default, echoes each one using waddch.
   For the keypad, ESC [ A to D and ESC O A to D arriving within ESCDELAY ms, 100 by default are the arrow keys,
   BS and DEL are KEY_BACKSPACE, and an ESC alone is 033.
   A ^C, octal 003 or sense switch 3 raises SIGINT as getchar does unless raw mode is on.
   Nocbreak changes nothing else in wgetch.
   Wgetch refreshes the screen first if it has changed.
   A lost connection gives ERR.

   Getchar and read follow the modes through the console's termios settings.
   Initscr keeps the settings it finds and turns the console's echo off.
   Cbreak reads a char at a time, nocbreak a line, and raw also makes a ^C data and a Return a CR.
   Endwin puts back the settings initscr found.
   A refresh after endwin sets the curses settings again.

   On the VT100, initscr sets an atexit function that puts the terminal back into its normal mode,
   its attributes off and the cursor on the last row, and the console's settings back,
   so a program that ends by exit, main's return or a ^C leaves it clean, endwin or not.

   07-Dec-2026 wje - edited for release.
   16-Dec-2026 claude - comments cleaned for the release.
   18-Dec-2026 claude - the missing word in CURSES_340's sentence.
*/

#ifndef _CURSES_H
#define _CURSES_H

#include <stdio.h>
#include <stdbool.h>
#include <stdarg.h>

// The output package, which links cursescore and the desired output device.
// The packages' files define _CURSES_PACKAGE.
// Define CURSES_340 before any curses include, safest is to define it on the c1 command line.
#ifndef _CURSES_PACKAGE
#ifdef CURSES_340
#pragma library(curses340)
#else
#pragma library(curses)
#endif
#endif

typedef unsigned chtype;
typedef unsigned attr_t;

// A window's cells are reached by its rows, and its root keeps what changed.
// The root is the window that owns the cells.
// It is stdscr for the screen's image, the window itself for a newwin window,
// and the parent's root for a subwindow.
typedef struct _curs_window
{
    int _cury;
    int _curx;
    attr_t _attrs;              // the attributes waddch adds
    unsigned _flags;            // _CURS_KEYPAD, _CURS_NODELAY, _CURS_CLEAR
    int _lines;                 // the window's size
    int _cols;
    int _begy;                  // its top left on the screen
    int _begx;
    int _pary;                  // its place in its parent, -1 for none
    int _parx;
    int _offy;                  // its place in its root
    int _offx;
    unsigned char **_rows;      // each row's first cell
    struct _curs_window *_root;
    struct _curs_window *_parent;
    int _nsub;                  // the subwindows made of it
    int *_first;                // in the root, each row's changed columns
    int *_last;
    int _top;                   // in the root, the first and last rows changed
    int _bottom;
} WINDOW;

#define _CURS_KEYPAD 1
#define _CURS_NODELAY 2
#define _CURS_CLEAR 4           // the screen cleared at the window's refresh

#define LINES 24
#define COLS 80

#define OK 0
#define ERR (-1)
#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif

// These are unsigned, as chtype and attr_t are, so a ~ on one inverts its bits.
// On this ones' complement machine a signed int's ~ converted to unsigned
// is the inverted bits plus 1, and `a &= ~A_BOLD` would keep A_BOLD.
#define A_NORMAL 0u
#define A_CHARTEXT 0177u
#define A_BOLD 0200u
#define A_REVERSE 0400u
#define A_STANDOUT A_REVERSE
#define A_ATTRIBUTES 0600u

#define KEY_DOWN 0402
#define KEY_UP 0403
#define KEY_LEFT 0404
#define KEY_RIGHT 0405
#define KEY_BACKSPACE 0407

extern WINDOW *stdscr;
extern WINDOW *curscr;
extern int ESCDELAY;

WINDOW *initscr(void);
int endwin(void);
int cbreak(void);
int nocbreak(void);
int raw(void);
int noraw(void);
int echo(void);
int noecho(void);
int nl(void);
int nonl(void);
int keypad(WINDOW *win, bool bf);
int nodelay(WINDOW *win, bool bf);
int clearok(WINDOW *win, bool bf);
int waddch(WINDOW *win, chtype ch);
int waddnstr(WINDOW *win, const char *sP, int n);
int wmove(WINDOW *win, int y, int x);
chtype winch(WINDOW *win);
int winchnstr(WINDOW *win, chtype *chstr, int n);
int waddchnstr(WINDOW *win, const chtype *chstr, int n);
int wclear(WINDOW *win);
int werase(WINDOW *win);
int wclrtoeol(WINDOW *win);
int wclrtobot(WINDOW *win);
int wrefresh(WINDOW *win);
int wgetch(WINDOW *win);
int wattrset(WINDOW *win, int attrs);
int wattr_on(WINDOW *win, attr_t attrs, void *optsP);
int wattr_off(WINDOW *win, attr_t attrs, void *optsP);
int beep(void);
int napms(int ms);
int printw(const char *fmtP, ...);
int wprintw(WINDOW *win, const char *fmtP, ...);
int mvprintw(int y, int x, const char *fmtP, ...);
int mvwprintw(WINDOW *win, int y, int x, const char *fmtP, ...);
int vwprintw(WINDOW *win, const char *fmtP, va_list ap);
WINDOW *newwin(int lines, int cols, int y, int x);
WINDOW *subwin(WINDOW *orig, int lines, int cols, int y, int x);
WINDOW *derwin(WINDOW *orig, int lines, int cols, int y, int x);
int delwin(WINDOW *win);
int touchwin(WINDOW *win);
int wborder(WINDOW *win, chtype ls, chtype rs, chtype ts, chtype bs,
            chtype tl, chtype tr, chtype bl, chtype br);
int box(WINDOW *win, chtype verch, chtype horch);
int wnoutrefresh(WINDOW *win);
int doupdate(void);
int scrollok(WINDOW *win, bool bf);
int baudrate(void);
int mvcur(int oldrow, int oldcol, int newrow, int newcol);

#ifdef CURSES_340
// Stop the Type 340's loop (the screen fades), and start it again, every
// row drawn from the image.
void curses340_stop(void);
void curses340_start(void);

// The initscr macro below hands the package the program's pool.
WINDOW *__curs340_init(int *poolP, int words);

#ifndef _CURSES_PACKAGE
// The rows' pool, CURSES340_POOL words, in bank 1, where a 340 jump reaches it.
// A tentative definition, so every file including this include file names the
// one array; each must see the same CURSES340_POOL.
#ifndef CURSES340_POOL
#define CURSES340_POOL 1000
#endif
#pragma bank(1)
int __curs340_pool[CURSES340_POOL];
#pragma bank(auto)

#define initscr() __curs340_init(__curs340_pool, CURSES340_POOL)
#endif
#endif

#define getyx(win, y, x) ((y) = (win)->_cury, (x) = (win)->_curx)
#define getmaxyx(win, y, x) ((y) = (win)->_lines, (x) = (win)->_cols)
#define getbegyx(win, y, x) ((y) = (win)->_begy, (x) = (win)->_begx)
#define getparyx(win, y, x) ((y) = (win)->_pary, (x) = (win)->_parx)

#define waddstr(win, sP) waddnstr((win), (sP), -1)
#define wattron(win, a) wattr_on((win), (attr_t)(a), (void *)0)
#define wattroff(win, a) wattr_off((win), (attr_t)(a), (void *)0)
#define wstandout(win) wattrset((win), A_STANDOUT)
#define wstandend(win) wattrset((win), A_NORMAL)
#define winchstr(win, chstr) winchnstr((win), (chstr), -1)
#define waddchstr(win, chstr) waddchnstr((win), (chstr), -1)

#define addch(ch) waddch(stdscr, (ch))
#define addstr(sP) waddnstr(stdscr, (sP), -1)
#define addnstr(sP, n) waddnstr(stdscr, (sP), (n))
#define move(y, x) wmove(stdscr, (y), (x))
#define inch() winch(stdscr)
#define inchnstr(chstr, n) winchnstr(stdscr, (chstr), (n))
#define inchstr(chstr) winchnstr(stdscr, (chstr), -1)
#define addchnstr(chstr, n) waddchnstr(stdscr, (chstr), (n))
#define addchstr(chstr) waddchnstr(stdscr, (chstr), -1)
#define clear() wclear(stdscr)
#define erase() werase(stdscr)
#define clrtoeol() wclrtoeol(stdscr)
#define clrtobot() wclrtobot(stdscr)
#define refresh() wrefresh(stdscr)
#define getch() wgetch(stdscr)
#define attrset(a) wattrset(stdscr, (a))
#define attron(a) wattr_on(stdscr, (attr_t)(a), (void *)0)
#define attroff(a) wattr_off(stdscr, (attr_t)(a), (void *)0)
#define standout() wattrset(stdscr, A_STANDOUT)
#define standend() wattrset(stdscr, A_NORMAL)

#define mvaddch(y, x, ch) ((wmove(stdscr, (y), (x)) == ERR) ? ERR : waddch(stdscr, (ch)))
#define mvaddstr(y, x, sP) ((wmove(stdscr, (y), (x)) == ERR) ? ERR : waddnstr(stdscr, (sP), -1))
#define mvaddnstr(y, x, sP, n) ((wmove(stdscr, (y), (x)) == ERR) ? ERR : waddnstr(stdscr, (sP), (n)))
#define mvinch(y, x) ((wmove(stdscr, (y), (x)) == ERR) ? (chtype)ERR : winch(stdscr))
#define mvinchnstr(y, x, chstr, n) ((wmove(stdscr, (y), (x)) == ERR) ? ERR : winchnstr(stdscr, (chstr), (n)))
#define mvinchstr(y, x, chstr) ((wmove(stdscr, (y), (x)) == ERR) ? ERR : winchnstr(stdscr, (chstr), -1))
#define mvaddchnstr(y, x, chstr, n) ((wmove(stdscr, (y), (x)) == ERR) ? ERR : waddchnstr(stdscr, (chstr), (n)))
#define mvaddchstr(y, x, chstr) ((wmove(stdscr, (y), (x)) == ERR) ? ERR : waddchnstr(stdscr, (chstr), -1))
#define mvgetch(y, x)((wmove(stdscr, (y), (x)) == ERR) ? ERR : wgetch(stdscr))

#define mvwaddch(win, y, x, ch) ((wmove((win), (y), (x)) == ERR) ? ERR : waddch((win), (ch)))
#define mvwaddstr(win, y, x, sP) ((wmove((win), (y), (x)) == ERR) ? ERR : waddnstr((win), (sP), -1))
#define mvwaddnstr(win, y, x, sP, n) ((wmove((win), (y), (x)) == ERR) ? ERR : waddnstr((win), (sP), (n)))
#define mvwinch(win, y, x) ((wmove((win), (y), (x)) == ERR) ? (chtype)ERR : winch(win))
#define mvwinchnstr(win, y, x, chstr, n) ((wmove((win), (y), (x)) == ERR) ? ERR : winchnstr((win), (chstr), (n)))
#define mvwinchstr(win, y, x, chstr) ((wmove((win), (y), (x)) == ERR) ? ERR : winchnstr((win), (chstr), -1))
#define mvwaddchnstr(win, y, x, chstr, n) ((wmove((win), (y), (x)) == ERR) ? ERR : waddchnstr((win), (chstr), (n)))
#define mvwaddchstr(win, y, x, chstr) ((wmove((win), (y), (x)) == ERR) ? ERR : waddchnstr((win), (chstr), -1))
#define mvwgetch(win, y, x) ((wmove((win), (y), (x)) == ERR) ? ERR : wgetch(win))

#endif
