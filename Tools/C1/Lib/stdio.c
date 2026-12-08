// stdio.c - c1's console strings and lines.
// puts is over the run-time's putchar, and getchar and fgets over the
// run-time's __c1_getc, through a line the library collects and edits as
// a Unix terminal does.
// Backspace and DEL erase the last character, ^C interrupts (readLine),
// and RETURN or LF ends the line, which the program then reads to its
// newline.
// console_intr acts on a ^C read below the editor, by console_getc, as
// readLine does.
// On DCS2, whose echo is off, each character kept is echoed, an erasure
// as backspace, space, backspace; the typewriter prints what is typed
// itself, so nothing is echoed there.
// stdin, stdout and stderr are descriptors 0, 1 and 2.
// A program that names none of the stream functions (devices.c,
// __C1_STREAMS) has an fgets for the console alone; otherwise fgets reads
// any stream through fgetc (stream.c).
//
// In a program that names freopen (__C1_FREOPEN), getchar, gets, puts and
// the program's putchar (pfsplit.c's pfRedirectPutchar, which makes its
// calls __c1_sputchar's) follow stdin and stdout wherever freopen put
// them.
// The line editor is then __c1_congetc, which the console's descriptor
// reads.
// In a program that names ungetc (__C1_UNGETC), getchar reads the char
// pushed back on stdin first.
//
// 06-Dec-2026 claude - comments cleaned for the release.
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.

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
#ifdef __C1_UNGETC
extern int __c1_ungot[];        // stream.c's char pushed back, by descriptor
#define UNGOT 01000             // marks a char held; 0 is none
#endif
#if defined(__C1_STREAMS) && (defined(__C1_DEV_UFS) || defined(__C1_DEV_FS))
#define C1_FAST 1
int __c1_fdgets(int fd, char *sP, int n);   // fd.c's read window
#endif

FILE __c1_stdin;                // descriptor 0, as the start-up code zeroes it
FILE __c1_stdout = { 1 };
FILE __c1_stderr = { 2 };

static char gLine[LINE_SIZE];
static int gLineLen;            // characters in gLine
static int gLinePos;            // the next one getchar returns

// Write s and a newline to the console, or to stdout under freopen.
// Returns 0, or EOF when stdout refuses a char.
int
puts(const char *sP)
{
#ifdef __C1_FREOPEN
    // to stdout, wherever it is
    if( (fputs(sP, stdout) == EOF) || (fputc('\n', stdout) == EOF) )
    {
        return EOF;
    }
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
// The program's putchar once it names freopen, writing c to stdout.
// Returns c as a char, or EOF when stdout refuses it.
int
__c1_sputchar(int c)
{
    return fputc(c, stdout);
}
#endif

// Collect and edit one line from the console into gLine, waiting for it.
// Returns the line's length, 0 at the end of input; a line cut short by
// the end of input has no newline.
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
        // A ^C (003, a DCS2 caller's, or sense switch 3 turned on, which
        // the run-time hands up as 003) drops the line, echoes ^C on DCS2,
        // and raises SIGINT.
        // Under SIG_DFL the program ends as exit(130) does, and a handler
        // that returns has the read start again on an empty line.
        // Under SIG_IGN the ^C is dropped alone, even while another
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
            // dropped first, so a handler that reads again or leaves by
            // longjmp finds the editor empty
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
            // a handler returned, so the read starts again, empty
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
        // a character past the line's room is dropped unechoed, so the
        // newline always fits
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

// The next character of the console's input, a line collected first when
// the last is used up; it is getchar, but in a program that names freopen.
// Returns EOF at the end of input.
#ifdef __C1_FREOPEN
int __c1_congetc(void)
#else
int getchar(void)
#endif
{
    int c;

#if defined(__C1_UNGETC) && !defined(__C1_FREOPEN)
    // stdin is always descriptor 0 here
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
// stdin's next char, wherever freopen put it.
// The console's is __c1_congetc's, through its descriptor.
int
getchar(void)
{
    return fgetc(stdin);
}
#endif

// A line of stdin into sP, without its newline and without a bound, the
// line editor's on the console; gets is provided with no warning.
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

// Up to n-1 characters of streamP's input into sP, through the first
// newline, which is kept, and a 0 after them.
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

// Acts on a ^C read without the line editor (the curses' wgetch) as
// readLine acts on one, with no echo and no line to drop.
// Returns when SIGINT is ignored, or its handler returns.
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
