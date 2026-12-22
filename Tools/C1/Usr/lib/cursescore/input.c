// input.c - string input, the keys put back or discarded, the timed waits,
// and the keys' names.
//
// Wgetnstr reads by wgetch with the echo off and draws each char itself, so
// an erase removes the char from the window, as in ncurses.
// A timed wait, by wtimeout or halfdelay, watches the console until the
// countdown that napms also uses runs out.
// The core calls it from wgetch only under __C1_CURS_TIMEOUT, which c1
// defines for a program that names wtimeout or halfdelay.
//
// 21-Dec-2026 claude - written.
// 22-Dec-2026 claude - comments cleaned for the release.

#include "cursescore.h"
#include <stdio.h>
#include <string.h>
#include <pdp1/clock.h>
#include <pdp1/console.h>
#include <termios.h>

#define COUNTDOWN_MOST 8191     // clk_start's longest countdown, in ms
#define HALF_MOST 255           // halfdelay's longest, in tenths

#ifdef __C1_ALARM
// The alarm's test in c1's run-time, which raises SIGALRM when it is due.
void __c1_alwait(void);
#endif

static int gHalf;               // halfdelay's tenths, 0 for none
static char gName[16];          // keyname's and unctrl's text

// Removes the last char of the string from firstP to *endPP, and erases it
// from the window when it was echoed.
// (y, x) is where the string starts on the window.
// Notes:
// - The window's cursor is left at the string's end.
static void
wipeOut(WINDOW *win, int y, int x, char *firstP, char **endPP, int echoed)
{
int endY;
int endX;

    if( *endPP <= firstP )
    {
        return;
    }
    (*endPP)--;
    **endPP = '\0';
    if( echoed )
    {
        endY = win->_cury;
        endX = win->_curx;
        wmove(win, y, x);
        waddnstr(win, firstP, -1);
        y = win->_cury;
        x = win->_curx;
        while( (win->_cury < endY) || ((win->_cury == endY) && (win->_curx < endX)) )
        {
            if( waddch(win, ' ') == ERR )
            {
                break;
            }
        }
        wmove(win, y, x);
    }
}

// Reads a line into sP by wgetch, at most n chars, or any number when n is
// negative, and ends it with a NUL.
// Returns ERR when wgetch returns ERR, with the chars read kept, else OK.
// Notes:
// - LF, CR, KEY_ENTER and KEY_DOWN end the line.
// - The erase char, KEY_LEFT and KEY_BACKSPACE remove a char, and the kill
//   char removes them all.
// - A char past n, or a key code, beeps.
// - Under echo each char is drawn as it is read.
// - At the end the cursor moves to the start of the next line.
// - A ^C is acted on even under raw.
//   The modes are restored at the end.
int
wgetnstr(WINDOW *win, char *sP, int n)
{
char *startP;
int modes;
int erase;
int kill;
int y;
int x;
int c;

    modes = __curs_modes();
    noecho();
    if( modes & MODE_RAW )
    {
        noraw();
    }
    erase = erasechar();
    kill = killchar();
    startP = sP;
    y = win->_cury;
    x = win->_curx;
    while( (c = wgetch(win)) != ERR )
    {
        if( (c == '\n') || (c == '\r') || (c == KEY_ENTER) || (c == KEY_DOWN) )
        {
            break;
        }
        if( (c == erase) || (c == KEY_LEFT) || (c == KEY_BACKSPACE) )
        {
            wipeOut(win, y, x, startP, &sP, (modes & MODE_ECHO));
        }
        else if( c == kill )
        {
            while( sP > startP )
            {
                wipeOut(win, y, x, startP, &sP, (modes & MODE_ECHO));
            }
        }
        else if( (c >= KEY_MIN) || ((n >= 0) && ((sP - startP) >= n)) )
        {
            beep();
        }
        else
        {
            *sP = c;
            sP++;
            if( modes & MODE_ECHO )
            {
                // The bottom-right cell holds no char read, since the cursor
                // cannot pass it to show the next.
                if( waddch(win, c) == ERR )
                {
                    waddch(win, ' ');
                    wipeOut(win, y, x, startP, &sP, 1);
                    continue;
                }
                wrefresh(win);
            }
        }
    }
    *sP = '\0';
    win->_curx = 0;
    if( win->_cury < (win->_lines - 1) )
    {
        win->_cury++;
    }
    wrefresh(win);
    if( modes & MODE_RAW )
    {
        raw();
    }
    if( modes & MODE_ECHO )
    {
        echo();
    }
    return ( (c == ERR)?ERR:OK );
}

// Keeps ch, a char or a KEY_ code, for the next wgetch to read first.
// Returns ERR when two are already kept, else OK.
int
ungetch(int ch)
{
    return __curs_unget(ch);
}

// Discards the typed keys not yet read and the keys ungetch kept.
// Returns OK.
int
flushinp(void)
{
    __curs_forget();
    while( console_ready() )
    {
        if( console_getc() == EOF )
        {
            break;
        }
    }
    return OK;
}

// Sets how wgetch waits on win.
// A negative delay waits for a key, 0 does not wait, and a positive delay
// waits up to that many ms.
// Notes:
// - A positive delay is held in the window's slot.
//   With no slot left the read does not wait.
void
wtimeout(WINDOW *win, int delay)
{
WinSlot *sP;

    nodelay(win, (delay >= 0));
    if( delay > 0 )
    {
        sP = __curs_slot(win, 1);
        if( sP != NULL )
        {
            sP->delay = delay;
            win->_flags |= _CURS_TIMED;
        }
    }
}

// Sets cbreak, and limits wgetch's wait for a key to tenths of a second, 1 to
// 255, on a window with no delay.
// Returns ERR for tenths outside 1 to 255, else OK.
// Notes:
// - nocbreak or raw ends it.
int
halfdelay(int tenths)
{
    if( (tenths < 1) || (tenths > HALF_MOST) )
    {
        return ERR;
    }
    gHalf = tenths;
    return cbreak();
}

// Returns how wgetch waits on win, -1 to wait for a key, 0 not to wait, or
// the delay in ms.
int
wgetdelay(const WINDOW *win)
{
WinSlot *sP;

    if( !(win->_flags & _CURS_NODELAY) )
    {
        return -1;
    }
    sP = __curs_slot((WINDOW *)win, 0);
    if( !(win->_flags & _CURS_TIMED) || (sP == NULL) )
    {
        return 0;
    }
    return sP->delay;
}

// Waits up to ms ms for a key, one countdown at a time.
// Under __C1_ALARM each pass tests the alarm.
// Returns OK when a key waits, else ERR.
static int
keyIn(int ms)
{
int n;

    while( ms > 0 )
    {
        n = ( (ms > COUNTDOWN_MOST)?COUNTDOWN_MOST:ms );
        clk_start(n);
        for( ;; )
        {
            if( console_ready() )
            {
                return OK;
            }
            if( clk_done() )
            {
                break;
            }
#ifdef __C1_ALARM
            __c1_alwait();
#endif
        }
        ms -= n;
    }
    return ( console_ready()?OK:ERR );
}

// Waits for a key up to win's delay or halfdelay's, when no key waits.
// Returns ERR when the read is to return ERR, else OK.
// Notes:
// - Halfdelay's wait applies only under cbreak, so nocbreak or raw ends it.
int
__curs_keywait(WINDOW *win)
{
WinSlot *sP;

    if( win->_flags & _CURS_NODELAY )
    {
        sP = __curs_slot(win, 0);
        if( !(win->_flags & _CURS_TIMED) || (sP == NULL) )
        {
            return ERR;
        }
        return keyIn(sP->delay);
    }
    if( gHalf > 0 )
    {
        if( (__curs_modes() & (MODE_CBKEYS | MODE_RAW)) == MODE_CBKEYS )
        {
            return keyIn(gHalf * 100);
        }
        gHalf = 0;
    }
    return OK;
}

// A KEY_ code and ncurses' name for it, without its KEY_.
typedef struct KeyName
{
    int code;
    const char *nameP;
} KeyName;

static const KeyName gKeys[] =
{
    { KEY_BREAK, "BREAK" }, { KEY_DOWN, "DOWN" }, { KEY_UP, "UP" },
    { KEY_LEFT, "LEFT" }, { KEY_RIGHT, "RIGHT" }, { KEY_HOME, "HOME" },
    { KEY_BACKSPACE, "BACKSPACE" }, { KEY_DL, "DL" }, { KEY_IL, "IL" },
    { KEY_DC, "DC" }, { KEY_IC, "IC" }, { KEY_EIC, "EIC" }, { KEY_CLEAR, "CLEAR" },
    { KEY_EOS, "EOS" }, { KEY_EOL, "EOL" }, { KEY_SF, "SF" }, { KEY_SR, "SR" },
    { KEY_NPAGE, "NPAGE" }, { KEY_PPAGE, "PPAGE" }, { KEY_STAB, "STAB" },
    { KEY_CTAB, "CTAB" }, { KEY_CATAB, "CATAB" }, { KEY_ENTER, "ENTER" },
    { KEY_SRESET, "SRESET" }, { KEY_RESET, "RESET" }, { KEY_PRINT, "PRINT" },
    { KEY_LL, "LL" }, { KEY_A1, "A1" }, { KEY_A3, "A3" }, { KEY_B2, "B2" },
    { KEY_C1, "C1" }, { KEY_C3, "C3" }, { KEY_BTAB, "BTAB" }, { KEY_BEG, "BEG" },
    { KEY_CANCEL, "CANCEL" }, { KEY_CLOSE, "CLOSE" }, { KEY_COMMAND, "COMMAND" },
    { KEY_COPY, "COPY" }, { KEY_CREATE, "CREATE" }, { KEY_END, "END" },
    { KEY_EXIT, "EXIT" }, { KEY_FIND, "FIND" }, { KEY_HELP, "HELP" },
    { KEY_MARK, "MARK" }, { KEY_MESSAGE, "MESSAGE" }, { KEY_MOVE, "MOVE" },
    { KEY_NEXT, "NEXT" }, { KEY_OPEN, "OPEN" }, { KEY_OPTIONS, "OPTIONS" },
    { KEY_PREVIOUS, "PREVIOUS" }, { KEY_REDO, "REDO" }, { KEY_REFERENCE, "REFERENCE" },
    { KEY_REFRESH, "REFRESH" }, { KEY_REPLACE, "REPLACE" }, { KEY_RESTART, "RESTART" },
    { KEY_RESUME, "RESUME" }, { KEY_SAVE, "SAVE" }, { KEY_SBEG, "SBEG" },
    { KEY_SCANCEL, "SCANCEL" }, { KEY_SCOMMAND, "SCOMMAND" }, { KEY_SCOPY, "SCOPY" },
    { KEY_SCREATE, "SCREATE" }, { KEY_SDC, "SDC" }, { KEY_SDL, "SDL" },
    { KEY_SELECT, "SELECT" }, { KEY_SEND, "SEND" }, { KEY_SEOL, "SEOL" },
    { KEY_SEXIT, "SEXIT" }, { KEY_SFIND, "SFIND" }, { KEY_SHELP, "SHELP" },
    { KEY_SHOME, "SHOME" }, { KEY_SIC, "SIC" }, { KEY_SLEFT, "SLEFT" },
    { KEY_SMESSAGE, "SMESSAGE" }, { KEY_SMOVE, "SMOVE" }, { KEY_SNEXT, "SNEXT" },
    { KEY_SOPTIONS, "SOPTIONS" }, { KEY_SPREVIOUS, "SPREVIOUS" },
    { KEY_SPRINT, "SPRINT" }, { KEY_SREDO, "SREDO" }, { KEY_SREPLACE, "SREPLACE" },
    { KEY_SRIGHT, "SRIGHT" }, { KEY_SRSUME, "SRSUME" }, { KEY_SSAVE, "SSAVE" },
    { KEY_SSUSPEND, "SSUSPEND" }, { KEY_SUNDO, "SUNDO" }, { KEY_SUSPEND, "SUSPEND" },
    { KEY_UNDO, "UNDO" }, { KEY_MOUSE, "MOUSE" }, { KEY_RESIZE, "RESIZE" },
    { 0, NULL }
};

// Returns c's printing form in gName, which is c itself, ^X for a control
// char, or ^? for DEL.
static char *
ctrlName(int c)
{
    if( (c < ' ') || (c == 0177) )
    {
        gName[0] = '^';
        gName[1] = (c ^ 0100);
        gName[2] = '\0';
    }
    else
    {
        gName[0] = c;
        gName[1] = '\0';
    }
    return gName;
}

// Puts KEY_ before the name that starts at gName's fifth char.
// Returns gName.
static char *
keyPrefix(void)
{
    gName[0] = 'K';
    gName[1] = 'E';
    gName[2] = 'Y';
    gName[3] = '_';
    return gName;
}

// Returns the name of key c, or NULL for a code no key has.
// Notes:
// - A char's name is its printing form, after M- when it has the eighth bit.
// - A function key's name is KEY_F(n), and any other key's is KEY_ and its
//   name.
// - The text is in one buffer that the next call reuses.
const char *
keyname(int c)
{
const KeyName *kP;
char *sP;

    if( (c >= 0) && (c < 0200) )
    {
        return ctrlName(c);
    }
    if( (c >= 0200) && (c < 0400) )
    {
        ctrlName(c & 0177);
        gName[4] = '\0';
        gName[3] = gName[1];
        gName[2] = gName[0];
        gName[0] = 'M';
        gName[1] = '-';
        return gName;
    }
    if( (c >= KEY_F0) && (c <= KEY_F(63)) )
    {
        c -= KEY_F0;
        sP = &gName[4];
        *sP++ = 'F';
        *sP++ = '(';
        if( c >= 10 )
        {
            *sP++ = ('0' + (c / 10));
        }
        *sP++ = ('0' + (c % 10));
        *sP++ = ')';
        *sP = '\0';
        return keyPrefix();
    }
    for( kP = gKeys; kP->nameP != NULL; kP++ )
    {
        if( kP->code == c )
        {
            strcpy(&gName[4], kP->nameP);
            return keyPrefix();
        }
    }
    return NULL;
}

// Returns the printing form of c's char without its attributes, which is the
// char itself, ^X for a control char, or ^? for DEL.
// The text is in one buffer that the next call reuses.
const char *
unctrl(chtype c)
{
    return ctrlName(c & A_CHARTEXT);
}

// Returns TRUE for a key code wgetch returns under keypad, the arrows and
// KEY_BACKSPACE, else FALSE.
int
has_key(int c)
{
    return ( (c == KEY_UP) || (c == KEY_DOWN) || (c == KEY_LEFT) || (c == KEY_RIGHT)
             || (c == KEY_BACKSPACE) );
}

// Returns the console's erase char, VERASE.
char
erasechar(void)
{
struct termios t;

    tcgetattr(0, &t);
    return t.c_cc[VERASE];
}

// Returns the console's kill char, VKILL.
char
killchar(void)
{
struct termios t;

    tcgetattr(0, &t);
    return t.c_cc[VKILL];
}

// Sets ESCDELAY, how long wgetch waits for the rest of a key's sequence.
// Returns ERR for a delay below 0, else OK.
int
set_escdelay(int ms)
{
    if( ms < 0 )
    {
        return ERR;
    }
    ESCDELAY = ms;
    return OK;
}

// Returns ESCDELAY.
int
get_escdelay(void)
{
    return ESCDELAY;
}

// Waits ms ms by napms.
// Returns OK.
int
delay_output(int ms)
{
    return napms(ms);
}
