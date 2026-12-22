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
   and waddch at that position returns ERR and never scrolls.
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

   Every name of ncurses 6.6's curses.h with plain chars is here, and every call has a body
   or is a macro over one.
   A call either works as ncurses does within the 80 by 24 screen and the cell's 9 bits,
   returns OK and does nothing because nothing is needed here,
   or returns ERR, NULL or FALSE and does nothing, so a program that checks can tell.
   UsingC1.md lists each call's group.
   Colors, pads, the mouse, soft labels, resizing and screen dumps are refused.
   COLORS and COLOR_PAIRS are 0, and so is COLOR_PAIR(n).
   A_UNDERLINE, A_BLINK, A_DIM, A_INVIS, A_PROTECT, A_ALTCHARSET and A_ITALIC each have a bit
   above the cell's 9 bits, and a cell drops them.
   The ACS_ line drawing names are plain chars, + for a corner or a tee, - and | for the lines.
   Wscrl, scroll and scrl move the window's rows within its scrolling region, which wsetscrreg sets,
   though scrollok still refuses TRUE and waddch never scrolls.
   The insert and delete calls work on the image, and a refresh sends the rows they changed.
   Timeout, wtimeout and halfdelay wait for a key up to their delay.
   Flash reverses the VT100's screen for a moment, and beeps on the Type 340.
   Curs_set returns ERR on the VT100 and turns the Type 340's cursor on or off.
   The terminfo calls tigetstr, tparm and the like answer for the VT100,
   and term.h in the BSD layer has the rest of terminfo.
   NCURSES_VERSION is "6.6", and __C1_CURSES is defined for a program that must tell this curses apart.

   07-Dec-2026 wje - edited for release.
   16-Dec-2026 claude - comments cleaned for the release.
   18-Dec-2026 claude - the missing word in CURSES_340's sentence.
   21-Dec-2026 claude - every ncurses 6.6 name.
   22-Dec-2026 claude - comments cleaned for the release.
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
typedef unsigned long mmask_t;

// The type of a screen, a name only, since there is one console.
typedef struct _curs_screen SCREEN;

typedef struct
{
    short id;
    int x;
    int y;
    int z;
    mmask_t bstate;
} MEVENT;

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

typedef int (*NCURSES_OUTC)(int);
typedef int (*NCURSES_WINDOW_CB)(WINDOW *, void *);
typedef int (*NCURSES_SCREEN_CB)(SCREEN *, void *);

#define _CURS_KEYPAD 1
#define _CURS_NODELAY 2
#define _CURS_CLEAR 4           // the screen cleared at the window's refresh
#define _CURS_LEAVEOK 010       // the settings the is_ calls report
#define _CURS_IDLOK 020
#define _CURS_NOIDCOK 040       // idcok turned off, since ncurses has it on in a new window
#define _CURS_IMMEDOK 0100
#define _CURS_SYNCOK 0200
#define _CURS_NOTIMEOUT 0400
#define _CURS_TIMED 01000       // under nodelay, wgetch waits up to the window's delay
#define _CURS_SLOT 010000       // times the number of the slot that holds the window's region and delay

#define CURSES 1
#define CURSES_H 1
#define _XOPEN_CURSES 1
#define NCURSES_VERSION "6.6"
#define NCURSES_VERSION_MAJOR 6
#define NCURSES_VERSION_MINOR 6
#define NCURSES_VERSION_PATCH 20251231
#define NCURSES_EXT_FUNCS 20251231
#define NCURSES_MOUSE_VERSION 2
#define __C1_CURSES 1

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

// A cell keeps A_BOLD and A_REVERSE alone.
// Each of these has a bit, so a program can tell them apart, and a cell drops them.
#define A_UNDERLINE 01000u
#define A_BLINK 02000u
#define A_DIM 04000u
#define A_INVIS 010000u
#define A_PROTECT 020000u
#define A_ALTCHARSET 040000u
#define A_ITALIC 0100000u
#define A_ATTRIBUTES 0777600u
#define A_COLOR 0u
#define A_HORIZONTAL 0u
#define A_LEFT 0u
#define A_LOW 0u
#define A_RIGHT 0u
#define A_TOP 0u
#define A_VERTICAL 0u

#define WA_NORMAL A_NORMAL
#define WA_STANDOUT A_STANDOUT
#define WA_UNDERLINE A_UNDERLINE
#define WA_REVERSE A_REVERSE
#define WA_BLINK A_BLINK
#define WA_DIM A_DIM
#define WA_BOLD A_BOLD
#define WA_ALTCHARSET A_ALTCHARSET
#define WA_INVIS A_INVIS
#define WA_PROTECT A_PROTECT
#define WA_HORIZONTAL A_HORIZONTAL
#define WA_LEFT A_LEFT
#define WA_LOW A_LOW
#define WA_RIGHT A_RIGHT
#define WA_TOP A_TOP
#define WA_VERTICAL A_VERTICAL
#define WA_ITALIC A_ITALIC
#define WA_ATTRIBUTES A_ATTRIBUTES

// No color, so every pair is pair 0.
#define COLOR_BLACK 0
#define COLOR_RED 1
#define COLOR_GREEN 2
#define COLOR_YELLOW 3
#define COLOR_BLUE 4
#define COLOR_MAGENTA 5
#define COLOR_CYAN 6
#define COLOR_WHITE 7
#define COLOR_PAIR(n) 0
#define PAIR_NUMBER(a) 0

// The keys, with ncurses' values.
// The VT100 curses returns the arrows and KEY_BACKSPACE alone.
#define KEY_CODE_YES 0400
#define KEY_MIN 0401
#define KEY_BREAK 0401
#define KEY_DOWN 0402
#define KEY_UP 0403
#define KEY_LEFT 0404
#define KEY_RIGHT 0405
#define KEY_HOME 0406
#define KEY_BACKSPACE 0407
#define KEY_F0 0410
#define KEY_F(n) (KEY_F0 + (n))
#define KEY_DL 0510
#define KEY_IL 0511
#define KEY_DC 0512
#define KEY_IC 0513
#define KEY_EIC 0514
#define KEY_CLEAR 0515
#define KEY_EOS 0516
#define KEY_EOL 0517
#define KEY_SF 0520
#define KEY_SR 0521
#define KEY_NPAGE 0522
#define KEY_PPAGE 0523
#define KEY_STAB 0524
#define KEY_CTAB 0525
#define KEY_CATAB 0526
#define KEY_ENTER 0527
#define KEY_SRESET 0530
#define KEY_RESET 0531
#define KEY_PRINT 0532
#define KEY_LL 0533
#define KEY_A1 0534
#define KEY_A3 0535
#define KEY_B2 0536
#define KEY_C1 0537
#define KEY_C3 0540
#define KEY_BTAB 0541
#define KEY_BEG 0542
#define KEY_CANCEL 0543
#define KEY_CLOSE 0544
#define KEY_COMMAND 0545
#define KEY_COPY 0546
#define KEY_CREATE 0547
#define KEY_END 0550
#define KEY_EXIT 0551
#define KEY_FIND 0552
#define KEY_HELP 0553
#define KEY_MARK 0554
#define KEY_MESSAGE 0555
#define KEY_MOVE 0556
#define KEY_NEXT 0557
#define KEY_OPEN 0560
#define KEY_OPTIONS 0561
#define KEY_PREVIOUS 0562
#define KEY_REDO 0563
#define KEY_REFERENCE 0564
#define KEY_REFRESH 0565
#define KEY_REPLACE 0566
#define KEY_RESTART 0567
#define KEY_RESUME 0570
#define KEY_SAVE 0571
#define KEY_SBEG 0572
#define KEY_SCANCEL 0573
#define KEY_SCOMMAND 0574
#define KEY_SCOPY 0575
#define KEY_SCREATE 0576
#define KEY_SDC 0577
#define KEY_SDL 0600
#define KEY_SELECT 0601
#define KEY_SEND 0602
#define KEY_SEOL 0603
#define KEY_SEXIT 0604
#define KEY_SFIND 0605
#define KEY_SHELP 0606
#define KEY_SHOME 0607
#define KEY_SIC 0610
#define KEY_SLEFT 0611
#define KEY_SMESSAGE 0612
#define KEY_SMOVE 0613
#define KEY_SNEXT 0614
#define KEY_SOPTIONS 0615
#define KEY_SPREVIOUS 0616
#define KEY_SPRINT 0617
#define KEY_SREDO 0620
#define KEY_SREPLACE 0621
#define KEY_SRIGHT 0622
#define KEY_SRSUME 0623
#define KEY_SSAVE 0624
#define KEY_SSUSPEND 0625
#define KEY_SUNDO 0626
#define KEY_SUSPEND 0627
#define KEY_UNDO 0630
#define KEY_MOUSE 0631
#define KEY_RESIZE 0632
#define KEY_MAX 0777

// The line drawing chars as plain chars, since a cell has no room for A_ALTCHARSET.
#define ACS_ULCORNER ((chtype)'+')
#define ACS_LLCORNER ((chtype)'+')
#define ACS_URCORNER ((chtype)'+')
#define ACS_LRCORNER ((chtype)'+')
#define ACS_LTEE ((chtype)'+')
#define ACS_RTEE ((chtype)'+')
#define ACS_BTEE ((chtype)'+')
#define ACS_TTEE ((chtype)'+')
#define ACS_HLINE ((chtype)'-')
#define ACS_VLINE ((chtype)'|')
#define ACS_PLUS ((chtype)'+')
#define ACS_S1 ((chtype)'-')
#define ACS_S9 ((chtype)'_')
#define ACS_DIAMOND ((chtype)'+')
#define ACS_CKBOARD ((chtype)':')
#define ACS_DEGREE ((chtype)'\'')
#define ACS_PLMINUS ((chtype)'#')
#define ACS_BULLET ((chtype)'o')
#define ACS_LARROW ((chtype)'<')
#define ACS_RARROW ((chtype)'>')
#define ACS_DARROW ((chtype)'v')
#define ACS_UARROW ((chtype)'^')
#define ACS_BOARD ((chtype)'#')
#define ACS_LANTERN ((chtype)'#')
#define ACS_BLOCK ((chtype)'#')
#define ACS_S3 ((chtype)'-')
#define ACS_S7 ((chtype)'-')
#define ACS_LEQUAL ((chtype)'<')
#define ACS_GEQUAL ((chtype)'>')
#define ACS_PI ((chtype)'*')
#define ACS_NEQUAL ((chtype)'!')
#define ACS_STERLING ((chtype)'f')
#define ACS_BSSB ACS_ULCORNER
#define ACS_SSBB ACS_LLCORNER
#define ACS_BBSS ACS_URCORNER
#define ACS_SBBS ACS_LRCORNER
#define ACS_SBSS ACS_RTEE
#define ACS_SSSB ACS_LTEE
#define ACS_SSBS ACS_BTEE
#define ACS_BSSS ACS_TTEE
#define ACS_BSBS ACS_HLINE
#define ACS_SBSB ACS_VLINE
#define ACS_SSSS ACS_PLUS

// The mouse's event bits, five a button, as ncurses' mouse version 2 has them.
// There is no mouse, so a program only names them.
#define _CURS_MOUSE(b, m) ((mmask_t)(m) << (((b) - 1) * 5))
#define BUTTON1_RELEASED _CURS_MOUSE(1, 001)
#define BUTTON1_PRESSED _CURS_MOUSE(1, 002)
#define BUTTON1_CLICKED _CURS_MOUSE(1, 004)
#define BUTTON1_DOUBLE_CLICKED _CURS_MOUSE(1, 010)
#define BUTTON1_TRIPLE_CLICKED _CURS_MOUSE(1, 020)
#define BUTTON2_RELEASED _CURS_MOUSE(2, 001)
#define BUTTON2_PRESSED _CURS_MOUSE(2, 002)
#define BUTTON2_CLICKED _CURS_MOUSE(2, 004)
#define BUTTON2_DOUBLE_CLICKED _CURS_MOUSE(2, 010)
#define BUTTON2_TRIPLE_CLICKED _CURS_MOUSE(2, 020)
#define BUTTON3_RELEASED _CURS_MOUSE(3, 001)
#define BUTTON3_PRESSED _CURS_MOUSE(3, 002)
#define BUTTON3_CLICKED _CURS_MOUSE(3, 004)
#define BUTTON3_DOUBLE_CLICKED _CURS_MOUSE(3, 010)
#define BUTTON3_TRIPLE_CLICKED _CURS_MOUSE(3, 020)
#define BUTTON4_RELEASED _CURS_MOUSE(4, 001)
#define BUTTON4_PRESSED _CURS_MOUSE(4, 002)
#define BUTTON4_CLICKED _CURS_MOUSE(4, 004)
#define BUTTON4_DOUBLE_CLICKED _CURS_MOUSE(4, 010)
#define BUTTON4_TRIPLE_CLICKED _CURS_MOUSE(4, 020)
#define BUTTON5_RELEASED _CURS_MOUSE(5, 001)
#define BUTTON5_PRESSED _CURS_MOUSE(5, 002)
#define BUTTON5_CLICKED _CURS_MOUSE(5, 004)
#define BUTTON5_DOUBLE_CLICKED _CURS_MOUSE(5, 010)
#define BUTTON5_TRIPLE_CLICKED _CURS_MOUSE(5, 020)
#define BUTTON_CTRL _CURS_MOUSE(6, 001)
#define BUTTON_SHIFT _CURS_MOUSE(6, 002)
#define BUTTON_ALT _CURS_MOUSE(6, 004)
#define REPORT_MOUSE_POSITION _CURS_MOUSE(6, 010)
#define ALL_MOUSE_EVENTS (REPORT_MOUSE_POSITION - 1)
#define BUTTON_RELEASE(e, x) ((e) & _CURS_MOUSE(x, 001))
#define BUTTON_PRESS(e, x) ((e) & _CURS_MOUSE(x, 002))
#define BUTTON_CLICK(e, x) ((e) & _CURS_MOUSE(x, 004))
#define BUTTON_DOUBLE_CLICK(e, x) ((e) & _CURS_MOUSE(x, 010))
#define BUTTON_TRIPLE_CLICK(e, x) ((e) & _CURS_MOUSE(x, 020))
#define BUTTON_RESERVED_EVENT(e, x) ((e) & _CURS_MOUSE(x, 040))

// Curses_trace's masks, accepted and ignored.
#define TRACE_DISABLE 0x0000
#define TRACE_TIMES 0x0001
#define TRACE_TPUTS 0x0002
#define TRACE_UPDATE 0x0004
#define TRACE_MOVE 0x0008
#define TRACE_CHARPUT 0x0010
#define TRACE_ORDINARY 0x001F
#define TRACE_CALLS 0x0020
#define TRACE_VIRTPUT 0x0040
#define TRACE_IEVENT 0x0080
#define TRACE_BITS 0x0100
#define TRACE_ICALLS 0x0200
#define TRACE_CCALLS 0x0400
#define TRACE_DATABASE 0x0800
#define TRACE_ATTRS 0x1000
#define TRACE_SHIFT 13
#define TRACE_MAXIMUM ((1 << TRACE_SHIFT) - 1)

extern WINDOW *stdscr;
extern WINDOW *curscr;
extern int ESCDELAY;
extern int COLORS;
extern int COLOR_PAIRS;
extern int TABSIZE;
extern char ttytype[];
extern chtype acs_map[];

// Newscr is curscr, the screen's image.
#define newscr curscr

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

// Inserting and deleting, on the image.
int winsch(WINDOW *win, chtype ch);
int winsnstr(WINDOW *win, const char *sP, int n);
int wdelch(WINDOW *win);
int winsdelln(WINDOW *win, int n);
int wscrl(WINDOW *win, int n);
int wsetscrreg(WINDOW *win, int top, int bot);
int wgetscrreg(const WINDOW *win, int *topP, int *botP);

// Lines and attributes in place.
int whline(WINDOW *win, chtype ch, int n);
int wvline(WINDOW *win, chtype ch, int n);
int wchgat(WINDOW *win, int n, attr_t attr, short pair, const void *optsP);

// Input.
int wgetnstr(WINDOW *win, char *sP, int n);
int ungetch(int ch);
int flushinp(void);
void wtimeout(WINDOW *win, int delay);
int halfdelay(int tenths);
int wgetdelay(const WINDOW *win);
int wscanw(WINDOW *win, const char *fmtP, ...);
int scanw(const char *fmtP, ...);
int mvscanw(int y, int x, const char *fmtP, ...);
int mvwscanw(WINDOW *win, int y, int x, const char *fmtP, ...);
int vw_scanw(WINDOW *win, const char *fmtP, va_list ap);
int winnstr(WINDOW *win, char *sP, int n);
int wechochar(WINDOW *win, chtype ch);
const char *keyname(int c);
const char *unctrl(chtype c);
int has_key(int c);
char erasechar(void);
char killchar(void);
int set_escdelay(int ms);
int get_escdelay(void);
int delay_output(int ms);

// Windows.
int mvwin(WINDOW *win, int y, int x);
int mvderwin(WINDOW *win, int pary, int parx);
WINDOW *dupwin(WINDOW *win);
int overlay(const WINDOW *srcP, WINDOW *dstP);
int overwrite(const WINDOW *srcP, WINDOW *dstP);
int copywin(const WINDOW *srcP, WINDOW *dstP, int sminrow, int smincol, int dminrow,
            int dmincol, int dmaxrow, int dmaxcol, int overlayOnly);
int wtouchln(WINDOW *win, int y, int n, int changed);
int touchline(WINDOW *win, int start, int count);
int untouchwin(WINDOW *win);
bool is_linetouched(WINDOW *win, int line);
bool is_wintouched(WINDOW *win);
int redrawwin(WINDOW *win);
int wredrawln(WINDOW *win, int beg, int num);
void wsyncup(WINDOW *win);
void wsyncdown(WINDOW *win);
void wcursyncup(WINDOW *win);
int syncok(WINDOW *win, bool bf);
WINDOW *wgetparent(const WINDOW *win);

// The modes, the settings and the queries.
int def_prog_mode(void);
int reset_prog_mode(void);
int def_shell_mode(void);
int reset_shell_mode(void);
int savetty(void);
int resetty(void);
bool isendwin(void);
void exit_curses(int status);
int is_cbreak(void);
int is_echo(void);
int is_nl(void);
int is_raw(void);
bool is_cleared(const WINDOW *win);
bool is_idcok(const WINDOW *win);
bool is_idlok(const WINDOW *win);
bool is_immedok(const WINDOW *win);
bool is_keypad(const WINDOW *win);
bool is_leaveok(const WINDOW *win);
bool is_nodelay(const WINDOW *win);
bool is_notimeout(const WINDOW *win);
bool is_pad(const WINDOW *win);
bool is_scrollok(const WINDOW *win);
bool is_subwin(const WINDOW *win);
bool is_syncok(const WINDOW *win);
char *termname(void);
char *longname(void);
chtype termattrs(void);
const char *curses_version(void);
int wattr_get(WINDOW *win, attr_t *attrsP, short *pairP, void *optsP);
int wattr_set(WINDOW *win, attr_t attrs, short pair, void *optsP);
int flash(void);
int curs_set(int visibility);
int use_window(WINDOW *win, NCURSES_WINDOW_CB func, void *dataP);
int use_screen(SCREEN *scrP, NCURSES_SCREEN_CB func, void *dataP);
SCREEN *newterm(const char *typeP, FILE *outP, FILE *inP);
SCREEN *new_prescr(void);
SCREEN *set_term(SCREEN *scrP);
void delscreen(SCREEN *scrP);
bool has_ic(void);
bool has_il(void);

// Accepted calls, which do nothing since nothing is needed here.
int idlok(WINDOW *win, bool bf);
void idcok(WINDOW *win, bool bf);
void immedok(WINDOW *win, bool bf);
int leaveok(WINDOW *win, bool bf);
int meta(WINDOW *win, bool bf);
int notimeout(WINDOW *win, bool bf);
int intrflush(WINDOW *win, bool bf);
int typeahead(int fd);
void qiflush(void);
void noqiflush(void);
void use_env(bool bf);
void use_tioctl(bool bf);
int use_extended_names(bool bf);
void filter(void);
void nofilter(void);
unsigned curses_trace(const unsigned mask);
void trace(const unsigned mask);
int wcolor_set(WINDOW *win, short pair, void *optsP);
int mouseinterval(int ms);

// Refused calls, which return a failure so a program that checks can tell.
bool has_colors(void);
bool can_change_color(void);
int start_color(void);
int use_default_colors(void);
int assume_default_colors(int fg, int bg);
int init_pair(short pair, short fg, short bg);
int init_color(short color, short r, short g, short b);
int color_content(short color, short *rP, short *gP, short *bP);
int pair_content(short pair, short *fgP, short *bgP);
int alloc_pair(int fg, int bg);
int find_pair(int fg, int bg);
int free_pair(int pair);
void reset_color_pairs(void);
int init_extended_color(int color, int r, int g, int b);
int init_extended_pair(int pair, int fg, int bg);
int extended_color_content(int color, int *rP, int *gP, int *bP);
int extended_pair_content(int pair, int *fgP, int *bgP);
int extended_slk_color(int pair);
WINDOW *newpad(int lines, int cols);
WINDOW *subpad(WINDOW *orig, int lines, int cols, int y, int x);
int prefresh(WINDOW *pad, int pminrow, int pmincol, int sminrow, int smincol, int smaxrow, int smaxcol);
int pnoutrefresh(WINDOW *pad, int pminrow, int pmincol, int sminrow, int smincol, int smaxrow, int smaxcol);
int pechochar(WINDOW *pad, chtype ch);
bool has_mouse(void);
mmask_t mousemask(mmask_t newmask, mmask_t *oldmaskP);
int getmouse(MEVENT *eventP);
int ungetmouse(MEVENT *eventP);
bool wenclose(const WINDOW *win, int y, int x);
bool mouse_trafo(int *yP, int *xP, bool toScreen);
bool wmouse_trafo(const WINDOW *win, int *yP, int *xP, bool toScreen);
int resizeterm(int lines, int cols);
int resize_term(int lines, int cols);
int wresize(WINDOW *win, int lines, int cols);
bool is_term_resized(int lines, int cols);
int slk_init(int fmt);
int slk_set(int labnum, const char *labelP, int fmt);
char *slk_label(int labnum);
int slk_refresh(void);
int slk_noutrefresh(void);
int slk_clear(void);
int slk_restore(void);
int slk_touch(void);
int slk_attron(const chtype attrs);
int slk_attroff(const chtype attrs);
int slk_attrset(const chtype attrs);
int slk_attr_on(attr_t attrs, void *optsP);
int slk_attr_off(const attr_t attrs, void *optsP);
int slk_attr_set(const attr_t attrs, short pair, void *optsP);
attr_t slk_attr(void);
int slk_color(short pair);
int ripoffline(int line, int (*initP)(WINDOW *, int));
WINDOW *getwin(FILE *fileP);
int putwin(WINDOW *win, FILE *fileP);
int scr_dump(const char *fileP);
int scr_restore(const char *fileP);
int scr_init(const char *fileP);
int scr_set(const char *fileP);
int define_key(const char *definitionP, int keycode);
int keyok(int keycode, bool enable);
int key_defined(const char *definitionP);
char *keybound(int keycode, int count);
int wbkgd(WINDOW *win, chtype ch);
void wbkgdset(WINDOW *win, chtype ch);
chtype getbkgd(WINDOW *win);
int vidattr(chtype attrs);
int vidputs(chtype attrs, NCURSES_OUTC outc);
int mcprint(char *dataP, int len);
int use_legacy_coding(int level);
int set_tabsize(int cols);

// The terminfo calls ncurses' curses.h declares, for the VT100.
// Their package is terminfo, which term.h in the BSD layer also names.
#pragma library(terminfo)
int setupterm(const char *termP, int fd, int *errretP);
int tigetflag(const char *capnameP);
int tigetnum(const char *capnameP);
char *tigetstr(const char *capnameP);
char *tparm(const char *strP, ...);
char *tiparm(const char *strP, ...);
char *tiparm_s(int expected, int mask, const char *strP, ...);
int tiscan_s(int *expectedP, int *maskP, const char *strP);
int putp(const char *strP);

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

// The rest of ncurses' calls that are forms of a window call, each a macro over that call.
#define getbegx(win) ((win)->_begx)
#define getbegy(win) ((win)->_begy)
#define getcurx(win) ((win)->_curx)
#define getcury(win) ((win)->_cury)
#define getmaxx(win) ((win)->_cols)
#define getmaxy(win) ((win)->_lines)
#define getparx(win) ((win)->_parx)
#define getpary(win) ((win)->_pary)
#define getattrs(win) ((int)(win)->_attrs)

#define winsstr(win, sP) winsnstr((win), (sP), -1)
#define winsertln(win) winsdelln((win), 1)
#define wdeleteln(win) winsdelln((win), -1)
#define scroll(win) wscrl((win), 1)
#define wgetstr(win, sP) wgetnstr((win), (sP), -1)
#define winstr(win, sP) winnstr((win), (sP), -1)
#define vw_printw(win, fmtP, ap) vwprintw((win), (fmtP), (ap))
#define vwscanw(win, fmtP, ap) vw_scanw((win), (fmtP), (ap))

#define insch(ch) winsch(stdscr, (ch))
#define insstr(sP) winsnstr(stdscr, (sP), -1)
#define insnstr(sP, n) winsnstr(stdscr, (sP), (n))
#define delch() wdelch(stdscr)
#define insertln() winsdelln(stdscr, 1)
#define deleteln() winsdelln(stdscr, -1)
#define insdelln(n) winsdelln(stdscr, (n))
#define scrl(n) wscrl(stdscr, (n))
#define setscrreg(top, bot) wsetscrreg(stdscr, (top), (bot))
#define hline(ch, n) whline(stdscr, (ch), (n))
#define vline(ch, n) wvline(stdscr, (ch), (n))
#define border(ls, rs, ts, bs, tl, tr, bl, br) wborder(stdscr, (ls), (rs), (ts), (bs), (tl), (tr), (bl), (br))
#define chgat(n, attr, pair, optsP) wchgat(stdscr, (n), (attr), (pair), (optsP))
#define getstr(sP) wgetnstr(stdscr, (sP), -1)
#define getnstr(sP, n) wgetnstr(stdscr, (sP), (n))
#define instr(sP) winnstr(stdscr, (sP), -1)
#define innstr(sP, n) winnstr(stdscr, (sP), (n))
#define echochar(ch) wechochar(stdscr, (ch))
#define timeout(delay) wtimeout(stdscr, (delay))
#define attr_get(attrsP, pairP, optsP) wattr_get(stdscr, (attrsP), (pairP), (optsP))
#define attr_set(attrs, pair, optsP) wattr_set(stdscr, (attrs), (pair), (optsP))
#define attr_on(attrs, optsP) wattr_on(stdscr, (attrs), (optsP))
#define attr_off(attrs, optsP) wattr_off(stdscr, (attrs), (optsP))
#define color_set(pair, optsP) wcolor_set(stdscr, (pair), (optsP))
#define bkgd(ch) wbkgd(stdscr, (ch))
#define bkgdset(ch) wbkgdset(stdscr, (ch))

#define mvdelch(y, x) ((wmove(stdscr, (y), (x)) == ERR) ? ERR : wdelch(stdscr))
#define mvinsch(y, x, ch) ((wmove(stdscr, (y), (x)) == ERR) ? ERR : winsch(stdscr, (ch)))
#define mvinsstr(y, x, sP) ((wmove(stdscr, (y), (x)) == ERR) ? ERR : winsnstr(stdscr, (sP), -1))
#define mvinsnstr(y, x, sP, n) ((wmove(stdscr, (y), (x)) == ERR) ? ERR : winsnstr(stdscr, (sP), (n)))
#define mvhline(y, x, ch, n) ((wmove(stdscr, (y), (x)) == ERR) ? ERR : whline(stdscr, (ch), (n)))
#define mvvline(y, x, ch, n) ((wmove(stdscr, (y), (x)) == ERR) ? ERR : wvline(stdscr, (ch), (n)))
#define mvchgat(y, x, n, attr, pair, optsP) \
    ((wmove(stdscr, (y), (x)) == ERR) ? ERR : wchgat(stdscr, (n), (attr), (pair), (optsP)))
#define mvgetstr(y, x, sP) ((wmove(stdscr, (y), (x)) == ERR) ? ERR : wgetnstr(stdscr, (sP), -1))
#define mvgetnstr(y, x, sP, n) ((wmove(stdscr, (y), (x)) == ERR) ? ERR : wgetnstr(stdscr, (sP), (n)))
#define mvinstr(y, x, sP) ((wmove(stdscr, (y), (x)) == ERR) ? ERR : winnstr(stdscr, (sP), -1))
#define mvinnstr(y, x, sP, n) ((wmove(stdscr, (y), (x)) == ERR) ? ERR : winnstr(stdscr, (sP), (n)))

#define mvwdelch(win, y, x) ((wmove((win), (y), (x)) == ERR) ? ERR : wdelch(win))
#define mvwinsch(win, y, x, ch) ((wmove((win), (y), (x)) == ERR) ? ERR : winsch((win), (ch)))
#define mvwinsstr(win, y, x, sP) ((wmove((win), (y), (x)) == ERR) ? ERR : winsnstr((win), (sP), -1))
#define mvwinsnstr(win, y, x, sP, n) ((wmove((win), (y), (x)) == ERR) ? ERR : winsnstr((win), (sP), (n)))
#define mvwhline(win, y, x, ch, n) ((wmove((win), (y), (x)) == ERR) ? ERR : whline((win), (ch), (n)))
#define mvwvline(win, y, x, ch, n) ((wmove((win), (y), (x)) == ERR) ? ERR : wvline((win), (ch), (n)))
#define mvwchgat(win, y, x, n, attr, pair, optsP) \
    ((wmove((win), (y), (x)) == ERR) ? ERR : wchgat((win), (n), (attr), (pair), (optsP)))
#define mvwgetstr(win, y, x, sP) ((wmove((win), (y), (x)) == ERR) ? ERR : wgetnstr((win), (sP), -1))
#define mvwgetnstr(win, y, x, sP, n) ((wmove((win), (y), (x)) == ERR) ? ERR : wgetnstr((win), (sP), (n)))
#define mvwinstr(win, y, x, sP) ((wmove((win), (y), (x)) == ERR) ? ERR : winnstr((win), (sP), -1))
#define mvwinnstr(win, y, x, sP, n) ((wmove((win), (y), (x)) == ERR) ? ERR : winnstr((win), (sP), (n)))

// The screen's cursor for getsyx and setsyx is stdscr's, as newscr's is.
// Under leaveok it is -1, -1.
#define getsyx(y, x) \
    do \
    { \
        if( is_leaveok(stdscr) ) \
        { \
            (y) = -1; \
            (x) = -1; \
        } \
        else \
        { \
            getyx(stdscr, (y), (x)); \
        } \
    } while( 0 )
#define setsyx(y, x) \
    do \
    { \
        if( ((y) == -1) && ((x) == -1) ) \
        { \
            leaveok(stdscr, TRUE); \
        } \
        else \
        { \
            leaveok(stdscr, FALSE); \
            wmove(stdscr, (y), (x)); \
        } \
    } while( 0 )

// The old names ncurses keeps.
#define crmode() cbreak()
#define nocrmode() nocbreak()
#define saveterm() def_prog_mode()
#define fixterm() reset_prog_mode()
#define resetterm() reset_shell_mode()
#define gettmode()
#define setterm(termP) setupterm((termP), 1, (int *)0)
#define vid_attr(attrs, pair, optsP) vidattr(attrs)

#endif
