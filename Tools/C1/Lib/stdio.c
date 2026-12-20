// stdio.c - c1's console strings and lines.
// puts writes through the run-time's putchar, or at -O through its block
// write, __c1_conputs, which fputs and printf share.
// getchar and fgets read through the run-time's __c1_getc, by a line the
// library collects and edits as a Unix terminal does.
// Backspace and DEL erase the last character, ^C interrupts, and RETURN
// or LF ends the line.
// The program then reads the line to its newline.
// console_intr acts on a ^C read below the editor, by console_getc, as
// readLine does.
// On DCS2, whose echo is off, each character kept is echoed, and an
// erasure is echoed as backspace, space, backspace.
// The typewriter prints what is typed, so nothing is echoed there.
// stdin, stdout and stderr are descriptors 0, 1 and 2.
// A program that names none of the stream functions, so lacks
// __C1_STREAMS, has an fgets for the console alone.
// Otherwise fgets reads any stream through fgetc, in stream.c.
//
// In a program that names freopen, under __C1_FREOPEN, getchar, gets, puts
// and the program's putchar follow stdin and stdout wherever freopen put
// them.
// c1 makes the program's putchar calls into calls of __c1_sputchar there.
// The line editor is then __c1_congetc, which the console's descriptor
// reads.
// In a program that names ungetc, under __C1_UNGETC, getchar reads the
// char pushed back on stdin first.
// In a program that names tcsetattr or tcflush, under __C1_TERMIOS, the
// editor follows the console's termios settings in termios.c.
// These are character mode, echo, the signal keys and the Return's
// mapping.
// When the program's files name tcsetattr, under __C1_TERMIOS_ALL, the
// editor follows the rest of the settings <termios.h> lists.
// read(0) in character mode is __c1_conread.
//
// 06-Dec-2026 claude - comments cleaned for the release.
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.
// 16-Dec-2026 claude - comments cleaned for the release.
// 18-Dec-2026 claude - the console's getchar laid out to the standard.

#include <stdio.h>
#include <stdlib.h>
#include <pdp1/console.h>
#ifdef __C1_SIGNAL
#include <signal.h>
extern void (*__c1_sigdisp[])(int);     // signal.c's dispositions
void __c1_sigint(void);                 // signal.c's SIGINT for a ^C
#endif

#define LINE_SIZE 128           // a line's characters, its newline included
#define CTRL_C 003              // a DCS2 caller's ^C, or sense switch 3
#define EXIT_SIGINT 130         // 128 + SIGINT, as a Unix shell reports it

int __c1_getc(void);
#ifdef __C1_OPT_SPEED
// At -O alone the console's strings go by the run-time's block write.
// At the default and -Os they go by putchar a char at a time.
int __c1_conrun(const char *sP, int n);     // console.am1's block write
#define RUN_ANY 0377777         // a run that only its NUL ends, the largest int
#endif
#ifdef __C1_UNGETC
extern int __c1_ungot[];        // stream.c's char pushed back, by descriptor
#define UNGOT 01000             // marks a char held, and 0 is none
#endif
#if defined(__C1_STREAMS) && (defined(__C1_DEV_UFS) || defined(__C1_DEV_FS))
#define C1_FAST 1
int __c1_fdgets(int fd, char *sP, int n);   // fd.c's read window
#endif
#ifdef __C1_TERMIOS
// The console's termios settings, in termios.c, which tcsetattr changes.
// The core the curses set is always compiled here.
// The rest is compiled only when the program's files name tcsetattr,
// under __C1_TERMIOS_ALL.
// __c1_tio holds each setting as its difference from the default.
// A flag set at every start is on while its bit there is clear, and a
// flag clear at every start is on while its bit is set.
// A key is its entry XOR its default.
#include <termios.h>
extern struct termios __c1_tio;
int __c1_ttyrdy(void);                          // devio.am1's key struck
#define T_LON(f) (!(__c1_tio.c_lflag & (f)))    // ICANON, ECHO, ECHOE, ECHOK, ISIG, IEXTEN
#define T_ICRNL (!(__c1_tio.c_iflag & ICRNL))
#ifdef __C1_TERMIOS_ALL
#include <signal.h>
#include <pdp1/clock.h>
#define T_LSET(f) (__c1_tio.c_lflag & (f))      // ECHONL, NOFLSH
#define T_ISET(f) (__c1_tio.c_iflag & (f))      // IGNCR, ISTRIP
#define T_CC(i, d) (__c1_tio.c_cc[(i)] ^ (d))
#define T_KEY(c, i) (((c) != _POSIX_VDISABLE) && ((c) == T_CC((i), 0)))
#define NONE (-2)               // conChar's char dropped by IGNCR
#define MS_WRAP 60000           // clk_ms wraps each minute
#endif
#endif

// freopen can move stdout and stderr, so in a program that reaches it the
// start-up code sets their descriptors again at every start.
FILE __c1_stdin;                // descriptor 0, as the start-up code zeroes it
FILE __c1_stdout = { 1 };
FILE __c1_stderr = { 2 };

static char gLine[LINE_SIZE];
static int gLineLen;            // characters in gLine
static int gLinePos;            // the next one getchar returns

// Writes up to n chars of s to the console by __c1_conrun in console.am1,
// stopping before a NUL, for puts, fputs and printf.
// Returns the chars taken.
// Notes:
// - A run that dropped the DCS2 caller stops short, after SIGHUP's handler
//   returned, and the rest goes on from the char after.
// - A handler that called console_dcs has the rest sent to the next
//   caller.
//   Otherwise the lost line drops it, as putchar a char at a time would.
#ifdef __C1_OPT_SPEED
int
__c1_conputs(const char *sP, int n)
{
int done;

    done = 0;
    do
    {
        done = (done + __c1_conrun((sP + done), (n - done)));
    } while( (done < n) && sP[done] );
    return done;
}
#endif

// Writes s and a newline to the console, or to stdout under freopen.
// Returns 0, or EOF when stdout refuses a char.
int
puts(const char *sP)
{
#ifdef __C1_FREOPEN
    // stdout can be anywhere freopen put it.
    if( (fputs(sP, stdout) == EOF) || (fputc('\n', stdout) == EOF) )
    {
        return EOF;
    }
#elif defined(__C1_OPT_SPEED)
    __c1_conputs(sP, RUN_ANY);
    putchar('\n');
#else
    while( *sP )
    {
        putchar(*sP);
        sP++;
    }
    putchar('\n');
#endif
    return 0;
}

#ifdef __C1_FREOPEN
// Writes c to stdout, as the program's putchar when it names freopen.
// Returns c as a char, or EOF when stdout refuses it.
int
__c1_sputchar(int c)
{
    return fputc(c, stdout);
}
#endif

#ifndef __C1_TERMIOS
// Collects and edits one line from the console into gLine, waiting for it.
// Returns the line's length, or 0 at the end of input.
// A line cut short by the end of input has no newline.
static int
readLine(void)
{
int c;
int echo;

    echo = ( console_which() == CONSOLE_DCS );
    gLineLen = 0;
    gLinePos = 0;
    for( ;; )
    {
        c = __c1_getc();
        if( c == EOF )
        {
            return gLineLen;
        }
        if( (c == '\r') || (c == '\n') )
        {
            gLine[gLineLen] = '\n';
            gLineLen++;
            if( echo )
            {
                putchar('\n');
            }
            return gLineLen;
        }
        // A ^C drops the line, echoes ^C on DCS2, and raises SIGINT.
        // It is 003 from a DCS2 caller, or sense switch 3 turned on, which
        // the run-time hands up as 003.
        // Under SIG_DFL the program ends as exit(130) does, and a handler
        // that returns has the read start again on an empty line.
        // Under SIG_IGN the ^C alone is dropped, even while another
        // signal's handler runs, since ignoring it changes nothing.
        // A program that never names signal has only the default, so exit
        // is called directly and signal.c is not linked.
        if( c == CTRL_C )
        {
#ifdef __C1_SIGNAL
            if( __c1_sigdisp[SIGINT] == SIG_IGN )
            {
                continue;
            }
#endif
            // The line is dropped first, so a handler that reads again or
            // leaves by longjmp finds the editor empty.
            gLineLen = 0;
            gLinePos = 0;
            if( echo )
            {
                putchar('^');
                putchar('C');
                putchar('\n');
            }
#ifdef __C1_SIGNAL
            __c1_sigint();
#else
            exit(EXIT_SIGINT);
#endif
            // A handler returned, so the read starts again, empty.
            continue;
        }
        if( (c == '\b') || (c == 0177) )
        {
            if( gLineLen > 0 )
            {
                gLineLen--;
                if( echo )
                {
                    putchar('\b');
                    putchar(' ');
                    putchar('\b');
                }
            }
        }
        // A character past the line's room is dropped unechoed, so the
        // newline always fits.
        else if( gLineLen < (LINE_SIZE - 1) )
        {
            gLine[gLineLen] = c;
            gLineLen++;
            if( echo )
            {
                putchar(c);
            }
        }
    }
}
#endif

#ifdef __C1_TERMIOS
// Returns nonzero when a read of the console would not wait.
// A char is waiting, or the read gives the end of input or a ^C
// immediately, as console_ready reports, or the console is the punch,
// which has no input.
static int
conWaiting(void)
{
    switch( console_which() )
    {
    case CONSOLE_DCS:
        return console_ready();
    case CONSOLE_TTY:
        return __c1_ttyrdy();
    }
    return 1;
}

// Returns nonzero while the line collected has chars left.
// fd.c's read uses it to end at the end of a line that VEOF ended, which
// has no newline.
int
__c1_conheld(void)
{
    return ( gLinePos < gLineLen );
}

// Drops the console's input, the line collected and every char waiting,
// for tcflush and TCSAFLUSH in termios.c.
void
__c1_conflush(void)
{
    gLineLen = 0;
    gLinePos = 0;
    while( conWaiting() )
    {
        if( __c1_getc() == EOF )
        {
            break;
        }
    }
}

#ifdef __C1_TERMIOS_ALL
#ifdef __C1_ALARM
// The alarm's test in signal.am1, which raises SIGALRM when it is due.
void __c1_alwait(void);
#endif

// Waits up to tenths tenths of a second, VTIME's unit, for conWaiting.
// Returns nonzero when a char came in time.
// Notes:
// - The wait is timed by the clock's counter, which wraps each minute.
// - 0 tenths tests once.
// - Under __C1_ALARM each pass tests the alarm.
static int
conWait(int tenths)
{
int start;
int ms;

    start = clk_ms();
    for( ;; )
    {
        if( conWaiting() )
        {
            return 1;
        }
#ifdef __C1_ALARM
        __c1_alwait();
#endif
        ms = (clk_ms() - start);
        if( ms < 0 )
        {
            ms = (ms + MS_WRAP);
        }
        if( ms >= (tenths * 100) )
        {
            return 0;
        }
    }
}
#endif

// Returns the console's next char after the input settings, waiting for it.
// Returns EOF at the end of input, or NONE for a char dropped.
// Notes:
// - DCS2 and the typewriter give a Return as one char, 012, or 015 from a
//   caller sending CR alone.
//   It is the terminal's CR, read as '\n' under ICRNL and '\r' without it.
// - Under ISTRIP bit 7 is cleared, and under IGNCR the Return is dropped.
static int
conChar(void)
{
int c;

    c = __c1_getc();
#ifdef __C1_TERMIOS_ALL
    if( (c != EOF) && T_ISET(ISTRIP) )
    {
        c = (c & 0177);
    }
#endif
    if( (c == '\r') || (c == '\n') )
    {
#ifdef __C1_TERMIOS_ALL
        if( T_ISET(IGNCR) )
        {
            return NONE;
        }
#endif
        c = ( T_ICRNL?'\n':'\r' );
    }
    return c;
}

// Acts on c when it is a signal key under ISIG.
// Returns nonzero when c was a signal key whose handler returned or whose
// signal is ignored, so the read goes on, or 0 for any other char.
// Notes:
// - VINTR raises SIGINT as the line editor's ^C does.
//   Under SIG_DFL the program ends as exit(130) does, and under SIG_IGN
//   the key alone is dropped.
// - VQUIT and VSUSP raise SIGQUIT and SIGTSTP.
//   Both are off unless the program sets them.
// - The line collected is dropped first, unless NOFLSH is set.
//   The key is echoed as ^, its letter and a newline when echo is set.
// - Without __C1_TERMIOS_ALL the only signal key is ^C.
static int
conSignal(int c, int echo)
{
#ifdef __C1_TERMIOS_ALL
int sig;
#endif

    if( !T_LON(ISIG) )
    {
        return 0;
    }
#ifdef __C1_TERMIOS_ALL
    if( (c != _POSIX_VDISABLE) && (c == T_CC(VINTR, __C1_TIO_INTR)) )
    {
        sig = SIGINT;
    }
    else if( T_KEY(c, VQUIT) )
    {
        sig = SIGQUIT;
    }
    else if( T_KEY(c, VSUSP) )
    {
        sig = SIGTSTP;
    }
    else
    {
        return 0;
    }
#else
    if( c != CTRL_C )
    {
        return 0;
    }
#endif
#ifdef __C1_SIGNAL
#ifdef __C1_TERMIOS_ALL
    if( __c1_sigdisp[sig] == SIG_IGN )
#else
    if( __c1_sigdisp[SIGINT] == SIG_IGN )
#endif
    {
        return 1;
    }
#endif
    // The line is dropped first, so a handler that reads again or leaves
    // by longjmp finds the editor empty.
#ifdef __C1_TERMIOS_ALL
    if( !T_LSET(NOFLSH) )
#endif
    {
        gLineLen = 0;
        gLinePos = 0;
    }
    if( echo )
    {
        putchar('^');
        putchar((c & 037) + '@');
        putchar('\n');
    }
#ifdef __C1_TERMIOS_ALL
    if( sig != SIGINT )
    {
        raise(sig);
        return 1;
    }
#endif
#ifdef __C1_SIGNAL
    __c1_sigint();
#else
    exit(EXIT_SIGINT);
#endif
    return 1;
}

// Echoes an erasure of c.
// Under ECHOE, the default, the echo is BS, space, BS.
// Otherwise it is the erase key itself.
static void
echoErase(int c)
{
#ifdef __C1_TERMIOS_ALL
    if( !T_LON(ECHOE) )
    {
        putchar(c);
        return;
    }
#else
    (void)c;
#endif
    putchar('\b');
    putchar(' ');
    putchar('\b');
}

// Collects one line, or in character mode one char, from the console into
// gLine as the settings in termios.c say, waiting for it.
// Returns the length, or 0 at the end of input.
// Notes:
// - A line cut short by the end of input, or ended by VEOF, has no newline.
// - In canonical mode a line is edited by the erase key, and also by BS
//   while VERASE is DEL, as the line editor erases.
// - Under __C1_TERMIOS_ALL a line is also edited by VKILL, by VWERASE under
//   IEXTEN, and by VEOF and VEOL.
// - A newline or VEOL ends a line.
// - In character mode, with ICANON cleared, each char is taken as it comes,
//   and the edit keys are data.
//   Under VMIN 0 no char waiting is the end of input, after VTIME's tenths
//   when VTIME is not 0.
// - Echo is on DCS2 alone, since the typewriter prints what is typed.
static int
readLine(void)
{
int c;
int echo;
int echoNl;
int dcs;
#ifdef __C1_TERMIOS_ALL
int erase;
#endif

    dcs = ( console_which() == CONSOLE_DCS );
    echo = ( dcs && T_LON(ECHO) );
#ifdef __C1_TERMIOS_ALL
    echoNl = ( dcs && (T_LON(ECHO) || T_LSET(ECHONL)) );
    erase = T_CC(VERASE, __C1_TIO_ERASE);
#else
    echoNl = echo;
#endif
    gLineLen = 0;
    gLinePos = 0;
#ifdef __C1_TERMIOS_ALL
    if( !T_LON(ICANON) && (T_CC(VMIN, __C1_TIO_MIN) == 0) && !conWait(T_CC(VTIME, 0)) )
    {
        return 0;
    }
#endif
    for( ;; )
    {
        c = conChar();
        if( c == EOF )
        {
            return gLineLen;
        }
#ifdef __C1_TERMIOS_ALL
        if( c == NONE )
        {
            continue;
        }
#endif
        if( conSignal(c, echo) )
        {
            continue;
        }
        if( !T_LON(ICANON) )
        {
            gLine[0] = c;
            gLineLen = 1;
            if( (c == '\n')?echoNl:echo )
            {
                putchar(c);
            }
            return 1;
        }
#ifdef __C1_TERMIOS_ALL
        if( (c == '\n') || T_KEY(c, VEOL) )
#else
        if( c == '\n' )
#endif
        {
            gLine[gLineLen] = c;
            gLineLen++;
            if( (c == '\n')?echoNl:echo )
            {
                putchar(c);
            }
            return gLineLen;
        }
#ifdef __C1_TERMIOS_ALL
        if( T_KEY(c, VEOF) )
        {
            // This gives the line so far, or at its start the end of input.
            return gLineLen;
        }
        if( T_KEY(c, VKILL) )
        {
            // Under ECHOK a newline shows the line gone.
            // Otherwise each char is erased.
            if( echo && T_LON(ECHOK) )
            {
                putchar('\n');
            }
            for( ; gLineLen > 0; gLineLen-- )
            {
                if( echo && !T_LON(ECHOK) )
                {
                    echoErase(c);
                }
            }
            continue;
        }
        if( T_LON(IEXTEN) && T_KEY(c, VWERASE) )
        {
            // This erases the blanks before the cursor, then the word
            // before them.
            while( (gLineLen > 0) && ((gLine[(gLineLen - 1)] == ' ') || (gLine[(gLineLen - 1)] == '\t')) )
            {
                gLineLen--;
                if( echo )
                {
                    echoErase(c);
                }
            }
            while( (gLineLen > 0) && (gLine[(gLineLen - 1)] != ' ') && (gLine[(gLineLen - 1)] != '\t') )
            {
                gLineLen--;
                if( echo )
                {
                    echoErase(c);
                }
            }
            continue;
        }
        if( ((c != _POSIX_VDISABLE) && (c == erase)) || ((c == '\b') && (erase == __C1_TIO_ERASE)) )
#else
        if( (c == '\b') || (c == 0177) )
#endif
        {
            if( gLineLen > 0 )
            {
                gLineLen--;
                if( echo )
                {
                    echoErase(c);
                }
            }
        }
        // A character past the line's room is dropped unechoed, so the
        // newline always fits.
        else if( gLineLen < (LINE_SIZE - 1) )
        {
            gLine[gLineLen] = c;
            gLineLen++;
            if( echo )
            {
                putchar(c);
            }
        }
    }
}

// Reads up to n chars into bufP for read(0) in character mode in fd.c, as
// VMIN and VTIME give them in POSIX's four cases.
// Returns the count, or 0 at the end of input or when nothing came in time.
// Notes:
// - The rest of a line collected before the switch to character mode comes
//   first.
// - Past VMIN only the chars waiting are taken.
// - Without __C1_TERMIOS_ALL, VMIN is 1 and VTIME 0.
//   The first char is waited for, and the rest are taken while waiting.
int
__c1_conread(char *bufP, int n)
{
int count;
int min;
#ifdef __C1_TERMIOS_ALL
int tenths;
#endif

    count = 0;
#ifdef __C1_TERMIOS_ALL
    min = T_CC(VMIN, __C1_TIO_MIN);
    tenths = T_CC(VTIME, 0);
#else
    min = 1;
#endif
    if( min > n )
    {
        min = n;
    }
    while( count < n )
    {
        if( gLinePos >= gLineLen )
        {
#ifdef __C1_TERMIOS_ALL
            if( count < min )
            {
                // VTIME times the gap between chars once the first came.
                if( (count > 0) && (tenths > 0) && !conWait(tenths) )
                {
                    break;
                }
            }
            else if( (count == 0) && (tenths > 0) )
            {
                // Under VMIN 0 the read takes the first char, or nothing
                // after VTIME.
                if( !conWait(tenths) )
                {
                    break;
                }
            }
            else if( !conWaiting() )
            {
                break;
            }
#else
            if( (count >= min) && !conWaiting() )
            {
                break;
            }
#endif
            if( readLine() == 0 )
            {
                break;
            }
        }
        bufP[count] = gLine[gLinePos];
        gLinePos++;
        count++;
    }
    return count;
}
#endif

// Returns the next character of the console's input, collecting a line
// first when the last is used up, or EOF at the end of input.
// It is getchar, except in a program that names freopen.
int
#ifdef __C1_FREOPEN
__c1_congetc(void)
#else
getchar(void)
#endif
{
int c;

#if defined(__C1_UNGETC) && !defined(__C1_FREOPEN)
    // stdin is always descriptor 0 here.
    if( __c1_ungot[0] )
    {
        c = (__c1_ungot[0] & 0777);
        __c1_ungot[0] = 0;
        return c;
    }
#endif
    if( gLinePos >= gLineLen )
    {
        if( readLine() == 0 )
        {
            return EOF;
        }
    }
    c = gLine[gLinePos];
    gLinePos++;
    return c;
}

#ifdef __C1_FREOPEN
// Returns stdin's next char, wherever freopen put it, or EOF.
// The console's char comes from __c1_congetc, through its descriptor.
int
getchar(void)
{
    return fgetc(stdin);
}
#endif

// Reads a line of stdin into sP, without its newline and without a bound.
// On the console the line comes from the line editor, and c1 gives no
// warning for gets.
// Returns sP, or NULL when the input ended before any character was read.
char *
gets(char *sP)
{
int i;
int c;

    i = 0;
    for( ;; )
    {
        c = getchar();
        if( (c == EOF) || (c == '\n') )
        {
            break;
        }
        sP[i] = c;
        i++;
    }
    if( (c == EOF) && (i == 0) )
    {
        return NULL;
    }
    sP[i] = 0;
    return sP;
}

// Reads up to n-1 characters of streamP's input into sP, through the first
// newline, which is kept, and stores a 0 after them.
// Returns sP, or NULL when the input ended before any character was read.
char *
fgets(char *sP, int n, FILE *streamP)
{
int i;
int c;
#ifdef C1_FAST
int k;
#endif

    if( n <= 0 )
    {
        return NULL;
    }
    i = 0;
    c = 0;
    // Without the stream layer streamP is not used, since the console is
    // the only input.
    // A host or volume file's chars are taken a run at a time from fd.c's
    // read window while it is open on the stream, a char pushed back first.
    while( (i < (n - 1)) && (c != '\n') )
    {
#ifdef C1_FAST
#ifdef __C1_UNGETC
        k = ( __c1_ungot[streamP->__fd]?0:__c1_fdgets(streamP->__fd, (sP + i), ((n - 1) - i)) );
#else
        k = __c1_fdgets(streamP->__fd, (sP + i), ((n - 1) - i));
#endif
        if( k > 0 )
        {
            i += k;
            c = sP[(i - 1)];
            continue;
        }
#endif
#ifdef __C1_STREAMS
        c = fgetc(streamP);
#else
        c = getchar();
#endif
        if( c == EOF )
        {
            break;
        }
        sP[i] = c;
        i++;
    }
    if( (c == EOF) && (i == 0) )
    {
        return NULL;
    }
    sP[i] = 0;
    return sP;
}

// Acts on a ^C read without the line editor, as by the curses' wgetch, as
// readLine acts on one, with no echo and no line to drop.
// Returns when SIGINT is ignored, or when its handler returns.
void
console_intr(void)
{
#ifdef __C1_SIGNAL
    if( __c1_sigdisp[SIGINT] == SIG_IGN )
    {
        return;
    }
    __c1_sigint();
#else
    exit(EXIT_SIGINT);
#endif
}
