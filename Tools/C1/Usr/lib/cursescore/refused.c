// refused.c - the curses calls that are refused.
//
// Each returns ERR, NULL or FALSE and does nothing, so a program that checks
// can tell.
// A cell holds no color, and the terminal has no mouse, soft labels or
// line-drawing set.
// The screen's size is fixed at 80 by 24, and there are no pads or screen
// dumps.
// A query that ncurses answers returns FALSE or 0.
//
// 21-Dec-2026 claude - written.
// 22-Dec-2026 claude - comments cleaned for the release.

#include "cursescore.h"

// Returns FALSE, since there is no color.
bool
has_colors(void)
{
    return FALSE;
}

// Returns FALSE, since there is no color.
bool
can_change_color(void)
{
    return FALSE;
}

// Returns ERR, since there is no color.
int
start_color(void)
{
    return ERR;
}

// Returns ERR, since there is no color.
int
use_default_colors(void)
{
    return ERR;
}

// Returns ERR, since there is no color.
int
assume_default_colors(int fg, int bg)
{
    return ERR;
}

// Returns ERR, since there is no color.
int
init_pair(short pair, short fg, short bg)
{
    return ERR;
}

// Returns ERR, since there is no color.
int
init_color(short color, short r, short g, short b)
{
    return ERR;
}

// Returns ERR, since there is no color.
int
color_content(short color, short *rP, short *gP, short *bP)
{
    return ERR;
}

// Returns ERR, since there is no color.
int
pair_content(short pair, short *fgP, short *bgP)
{
    return ERR;
}

// Returns ERR, since there is no color.
int
alloc_pair(int fg, int bg)
{
    return ERR;
}

// Returns ERR, since there is no color.
int
find_pair(int fg, int bg)
{
    return ERR;
}

// Returns ERR, since there is no color.
int
free_pair(int pair)
{
    return ERR;
}

// Does nothing, since there is no color.
void
reset_color_pairs(void)
{
}

// Returns ERR, since there is no color.
int
init_extended_color(int color, int r, int g, int b)
{
    return ERR;
}

// Returns ERR, since there is no color.
int
init_extended_pair(int pair, int fg, int bg)
{
    return ERR;
}

// Returns ERR, since there is no color.
int
extended_color_content(int color, int *rP, int *gP, int *bP)
{
    return ERR;
}

// Returns ERR, since there is no color.
int
extended_pair_content(int pair, int *fgP, int *bgP)
{
    return ERR;
}

// Returns ERR, since there is no color.
int
extended_slk_color(int pair)
{
    return ERR;
}

// Returns NULL, since there are no pads.
WINDOW *
newpad(int lines, int cols)
{
    return NULL;
}

// Returns NULL, since there are no pads.
WINDOW *
subpad(WINDOW *orig, int lines, int cols, int y, int x)
{
    return NULL;
}

// Returns ERR, since there are no pads.
int
prefresh(WINDOW *pad, int pminrow, int pmincol, int sminrow, int smincol, int smaxrow,
         int smaxcol)
{
    return ERR;
}

// Returns ERR, since there are no pads.
int
pnoutrefresh(WINDOW *pad, int pminrow, int pmincol, int sminrow, int smincol, int smaxrow,
             int smaxcol)
{
    return ERR;
}

// Returns ERR, since there are no pads.
int
pechochar(WINDOW *pad, chtype ch)
{
    return ERR;
}

// Returns FALSE, since there is no mouse.
bool
has_mouse(void)
{
    return FALSE;
}

// Returns 0, since no event is reported, and stores 0 as the previous mask.
// Notes:
// - Its mmask_t is a long, and a long anywhere in a package's files compiles
//   the library's long conversions.
//   It is compiled only under __C1_CURS_MOUSE, which c1 defines for a program
//   that names it.
#ifdef __C1_CURS_MOUSE
mmask_t
mousemask(mmask_t newmask, mmask_t *oldmaskP)
{
    if( oldmaskP != NULL )
    {
        *oldmaskP = 0;
    }
    return 0;
}
#endif

// Returns ERR, since there is no mouse.
int
getmouse(MEVENT *eventP)
{
    return ERR;
}

// Returns ERR, since there is no mouse.
int
ungetmouse(MEVENT *eventP)
{
    return ERR;
}

// Returns FALSE, since there is no mouse.
bool
wenclose(const WINDOW *win, int y, int x)
{
    return FALSE;
}

// Returns FALSE, since there is no mouse.
bool
mouse_trafo(int *yP, int *xP, bool toScreen)
{
    return FALSE;
}

// Returns FALSE, since there is no mouse.
bool
wmouse_trafo(const WINDOW *win, int *yP, int *xP, bool toScreen)
{
    return FALSE;
}

// Returns ERR, since the screen's size is fixed.
int
resizeterm(int lines, int cols)
{
    return ERR;
}

// Returns ERR, since the screen's size is fixed.
int
resize_term(int lines, int cols)
{
    return ERR;
}

// Returns ERR, since a window's size is fixed.
int
wresize(WINDOW *win, int lines, int cols)
{
    return ERR;
}

// Returns FALSE, since the screen's size is fixed.
bool
is_term_resized(int lines, int cols)
{
    return FALSE;
}

// Returns ERR, since there are no soft labels.
int
slk_init(int fmt)
{
    return ERR;
}

// Returns ERR, since there are no soft labels.
int
slk_set(int labnum, const char *labelP, int fmt)
{
    return ERR;
}

// Returns NULL, since there are no soft labels.
char *
slk_label(int labnum)
{
    return NULL;
}

// Returns ERR, since there are no soft labels.
int
slk_refresh(void)
{
    return ERR;
}

// Returns ERR, since there are no soft labels.
int
slk_noutrefresh(void)
{
    return ERR;
}

// Returns ERR, since there are no soft labels.
int
slk_clear(void)
{
    return ERR;
}

// Returns ERR, since there are no soft labels.
int
slk_restore(void)
{
    return ERR;
}

// Returns ERR, since there are no soft labels.
int
slk_touch(void)
{
    return ERR;
}

// Returns ERR, since there are no soft labels.
int
slk_attron(const chtype attrs)
{
    return ERR;
}

// Returns ERR, since there are no soft labels.
int
slk_attroff(const chtype attrs)
{
    return ERR;
}

// Returns ERR, since there are no soft labels.
int
slk_attrset(const chtype attrs)
{
    return ERR;
}

// Returns ERR, since there are no soft labels.
int
slk_attr_on(attr_t attrs, void *optsP)
{
    return ERR;
}

// Returns ERR, since there are no soft labels.
int
slk_attr_off(const attr_t attrs, void *optsP)
{
    return ERR;
}

// Returns ERR, since there are no soft labels.
int
slk_attr_set(const attr_t attrs, short pair, void *optsP)
{
    return ERR;
}

// Returns 0, since there are no soft labels.
attr_t
slk_attr(void)
{
    return 0;
}

// Returns ERR, since there are no soft labels.
int
slk_color(short pair)
{
    return ERR;
}

// Returns ERR, since the program has all 24 lines of the screen.
int
ripoffline(int line, int (*initP)(WINDOW *, int))
{
    return ERR;
}

// Returns NULL, since no window is kept in a file.
WINDOW *
getwin(FILE *fileP)
{
    return NULL;
}

// Returns ERR, since no window is kept in a file.
int
putwin(WINDOW *win, FILE *fileP)
{
    return ERR;
}

// Returns ERR, since no screen is kept in a file.
int
scr_dump(const char *fileP)
{
    return ERR;
}

// Returns ERR, since no screen is kept in a file.
int
scr_restore(const char *fileP)
{
    return ERR;
}

// Returns ERR, since no screen is kept in a file.
int
scr_init(const char *fileP)
{
    return ERR;
}

// Returns ERR, since no screen is kept in a file.
int
scr_set(const char *fileP)
{
    return ERR;
}

// Returns ERR, since the keys are fixed.
int
define_key(const char *definitionP, int keycode)
{
    return ERR;
}

// Returns ERR, since the keys are fixed.
int
keyok(int keycode, bool enable)
{
    return ERR;
}

// Returns 0, since no key is bound to the definition.
int
key_defined(const char *definitionP)
{
    return 0;
}

// Returns NULL, since the keys are fixed.
char *
keybound(int keycode, int count)
{
    return NULL;
}

// Returns OK for a plain blank, the only background, else ERR.
// A 0 is taken as a plain blank, as in ncurses.
int
wbkgd(WINDOW *win, chtype ch)
{
    return ( ((ch == BLANK) || (ch == 0))?OK:ERR );
}

// Does nothing, since the background is always a plain blank.
void
wbkgdset(WINDOW *win, chtype ch)
{
}

// Returns the background, a plain blank.
chtype
getbkgd(WINDOW *win)
{
    return BLANK;
}

// Returns ERR, since only the curses sends attributes to the terminal.
int
vidattr(chtype attrs)
{
    return ERR;
}

// Returns ERR, since only the curses sends attributes to the terminal.
int
vidputs(chtype attrs, NCURSES_OUTC outc)
{
    return ERR;
}

// Returns ERR, since the terminal has no printer.
int
mcprint(char *dataP, int len)
{
    return ERR;
}

// Returns ERR, since a cell holds no char above 0177.
int
use_legacy_coding(int level)
{
    return ERR;
}

// Returns OK for 8, the only tab width waddch uses, else ERR.
int
set_tabsize(int cols)
{
    return ( (cols == 8)?OK:ERR );
}
