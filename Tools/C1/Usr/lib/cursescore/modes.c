// modes.c - the modes kept and put back, the queries, and the one screen.
//
// The console's termios settings follow the curses' modes (core.c), so the
// program's mode is the modes themselves, put back by the calls that set
// them.
// The shell's mode is the settings initscr found, which endwin puts back.
// There is one terminal, the DCS2 caller's VT100, so newterm is initscr,
// and the one SCREEN stands for it.
//
// 21-Dec-2026 claude - written.
// 22-Dec-2026 claude - comments cleaned for the release.

#include "cursescore.h"
#include <stdlib.h>
#include <termios.h>

// The one screen, which nothing reads.
struct _curs_screen
{
    int unused;
};

static struct _curs_screen gScreen;
static int gProg = MODE_ECHO;   // the modes def_prog_mode kept, initscr's at first
static struct termios gTty;     // the settings savetty kept
static int gTtySaved;
static char gLong[] = "DEC VT100 (w/advanced video)";   // longname's, terminfo's vt100

// Keeps the curses' modes for reset_prog_mode.
// Returns OK.
int
def_prog_mode(void)
{
    gProg = __curs_modes();
    return OK;
}

// Puts back the modes def_prog_mode kept, and with them the console's
// settings.
// Returns OK.
int
reset_prog_mode(void)
{
    if( gProg & MODE_CBKEYS )
    {
        cbreak();
    }
    else
    {
        nocbreak();
    }
    if( gProg & MODE_RAW )
    {
        raw();
    }
    if( gProg & MODE_ECHO )
    {
        echo();
    }
    else
    {
        noecho();
    }
    return OK;
}

// Keeps the console's current settings as the ones endwin puts back.
// Returns ERR before initscr, else OK.
int
def_shell_mode(void)
{
    if( !(__curs_modes() & MODE_STARTED) )
    {
        return ERR;
    }
    tcgetattr(0, __curs_shell());
    return OK;
}

// Gives the console the settings that endwin puts back, until reset_prog_mode
// or the next mode call.
// Returns ERR before initscr, else OK.
int
reset_shell_mode(void)
{
    if( !(__curs_modes() & MODE_STARTED) )
    {
        return ERR;
    }
    tcsetattr(0, TCSANOW, __curs_shell());
    return OK;
}

// Keeps the console's settings for resetty.
// Returns OK.
int
savetty(void)
{
    tcgetattr(0, &gTty);
    gTtySaved = 1;
    return OK;
}

// Puts back the console's settings savetty kept.
// Returns ERR when none were kept, else OK.
int
resetty(void)
{
    if( !gTtySaved )
    {
        return ERR;
    }
    tcsetattr(0, TCSANOW, &gTty);
    return OK;
}

// Returns TRUE after endwin until the next refresh, else FALSE.
bool
isendwin(void)
{
    return ( (__curs_modes() & MODE_ENDWIN) != 0 );
}

// Ends the program by exit(status), which puts the terminal back.
void
exit_curses(int status)
{
    exit(status);
}

// Returns 1 under cbreak or raw, 0 under neither, and -1 before initscr.
int
is_cbreak(void)
{
int modes;

    modes = __curs_modes();
    if( !(modes & MODE_STARTED) )
    {
        return -1;
    }
    return ( ((modes & MODE_CBREAK) != 0)?1:0 );
}

// Returns 1 under echo, 0 under noecho, and -1 before initscr.
int
is_echo(void)
{
int modes;

    modes = __curs_modes();
    if( !(modes & MODE_STARTED) )
    {
        return -1;
    }
    return ( ((modes & MODE_ECHO) != 0)?1:0 );
}

// Returns 1 under nl, the default, 0 after nonl, and -1 before initscr.
int
is_nl(void)
{
int modes;

    modes = __curs_modes();
    if( !(modes & MODE_STARTED) )
    {
        return -1;
    }
    return ( ((modes & MODE_NL) != 0)?1:0 );
}

// Returns 1 under raw, 0 when not, and -1 before initscr.
int
is_raw(void)
{
int modes;

    modes = __curs_modes();
    if( !(modes & MODE_STARTED) )
    {
        return -1;
    }
    return ( ((modes & MODE_RAW) != 0)?1:0 );
}

// Returns TRUE when win's next refresh clears the device, as clearok and
// wclear set it.
// A window on the screen's cells shares the screen's setting.
bool
is_cleared(const WINDOW *win)
{
    if( win->_root == stdscr )
    {
        return ( (__curs_modes() & MODE_CLEAR) != 0 );
    }
    return ( (win->_flags & _CURS_CLEAR) != 0 );
}

// Returns TRUE when idcok is on for win.
bool
is_idcok(const WINDOW *win)
{
    return ( (win->_flags & _CURS_NOIDCOK) == 0 );
}

// Returns TRUE when idlok is on for win.
bool
is_idlok(const WINDOW *win)
{
    return ( (win->_flags & _CURS_IDLOK) != 0 );
}

// Returns TRUE when immedok is on for win.
bool
is_immedok(const WINDOW *win)
{
    return ( (win->_flags & _CURS_IMMEDOK) != 0 );
}

// Returns TRUE when keypad is on for win.
bool
is_keypad(const WINDOW *win)
{
    return ( (win->_flags & _CURS_KEYPAD) != 0 );
}

// Returns TRUE when leaveok is on for win.
bool
is_leaveok(const WINDOW *win)
{
    return ( (win->_flags & _CURS_LEAVEOK) != 0 );
}

// Returns TRUE when notimeout is on for win.
bool
is_notimeout(const WINDOW *win)
{
    return ( (win->_flags & _CURS_NOTIMEOUT) != 0 );
}

// Returns TRUE when syncok is on for win.
bool
is_syncok(const WINDOW *win)
{
    return ( (win->_flags & _CURS_SYNCOK) != 0 );
}

// Returns TRUE when wgetch on win does not wait, which is nodelay with no
// delay from wtimeout.
bool
is_nodelay(const WINDOW *win)
{
    return ( (win->_flags & (_CURS_NODELAY | _CURS_TIMED)) == _CURS_NODELAY );
}

// Returns FALSE, since there are no pads.
bool
is_pad(const WINDOW *win)
{
    return FALSE;
}

// Returns FALSE, since scrollok(TRUE) is refused.
bool
is_scrollok(const WINDOW *win)
{
    return FALSE;
}

// Returns TRUE when win was made by subwin or derwin and shares its parent's
// cells.
bool
is_subwin(const WINDOW *win)
{
    return ( win->_parent != NULL );
}

// Returns the terminal's name, vt100.
char *
termname(void)
{
    return ttytype;
}

// Returns the terminal's long name.
char *
longname(void)
{
    return gLong;
}

// Returns the attributes the cell shows, A_BOLD and A_REVERSE.
chtype
termattrs(void)
{
    return CELL_ATTRS;
}

// Returns the version of ncurses whose names these are.
const char *
curses_version(void)
{
    return "ncurses 6.6.20251231";
}

// Stores win's attributes, and 0 as its color pair, since there is no color.
// Either pointer can be NULL.
// Returns OK.
int
wattr_get(WINDOW *win, attr_t *attrsP, short *pairP, void *optsP)
{
    if( attrsP != NULL )
    {
        *attrsP = win->_attrs;
    }
    if( pairP != NULL )
    {
        *pairP = 0;
    }
    return OK;
}

// Sets the attributes that waddch adds.
// Returns OK.
// Notes:
// - A cell keeps only A_BOLD and A_REVERSE of attrs.
// - pair is not used, since there is no color.
int
wattr_set(WINDOW *win, attr_t attrs, short pair, void *optsP)
{
    win->_attrs = (attrs & CELL_ATTRS);
    return OK;
}

// Flashes the screen.
// The VT100's is reversed for a moment, and the 340 beeps.
// Returns OK.
int
flash(void)
{
    __curs_flash();
    return OK;
}

// Hides the cursor for a visibility of 0, or shows it for 1 or 2.
// Returns the previous visibility, or ERR on the VT100 and for a visibility
// outside 0 to 2.
int
curs_set(int visibility)
{
    if( (visibility < 0) || (visibility > 2) )
    {
        return ERR;
    }
    return __curs_cursor(visibility);
}

// Returns func's value for win and dataP.
int
use_window(WINDOW *win, NCURSES_WINDOW_CB func, void *dataP)
{
    return (*func)(win, dataP);
}

// Returns func's value for scrP and dataP.
int
use_screen(SCREEN *scrP, NCURSES_SCREEN_CB func, void *dataP)
{
    return (*func)(scrP, dataP);
}

// Starts the curses by initscr, whatever the type and files, since there is
// one terminal.
// Returns the one screen.
// Notes:
// - Under CURSES_340 the program calls initscr first, which gives the package
//   its pool.
SCREEN *
newterm(const char *typeP, FILE *outP, FILE *inP)
{
    initscr();
    return &gScreen;
}

// Returns the one screen.
SCREEN *
new_prescr(void)
{
    return &gScreen;
}

// Returns the one screen, which is always the screen in use.
SCREEN *
set_term(SCREEN *scrP)
{
    return &gScreen;
}

// Does nothing, since the one screen is static.
void
delscreen(SCREEN *scrP)
{
}

// Returns FALSE, since the curses never asks the VT100 to insert or delete
// a char.
bool
has_ic(void)
{
    return FALSE;
}

// Returns FALSE, since the curses never asks the VT100 to insert or delete
// a line.
bool
has_il(void)
{
    return FALSE;
}
