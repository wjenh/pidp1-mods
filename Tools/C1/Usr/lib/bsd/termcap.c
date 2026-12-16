// The termcap calls for the BSD compatibility package, over one built-in
// VT100 entry.
// The console is a fixed 80 by 24 VT100, so every terminal name finds it.
// Nothing needs padding, so tputs() sends a string's chars alone.
//
// 16-Dec-2026 claude - comments cleaned for the release.

#include <termcap.h>
#include <string.h>

char PC;
char *BC;
char *UP;
short ospeed;

static const struct
{
    char id[3];
    const char *valueP;
} gStrings[] =
{
    { "cl", "\033[H\033[J" },   // clear the screen, the cursor home
    { "ho", "\033[H" },         // the cursor home
    { "cm", "\033[%i%d;%dH" },  // move the cursor to a row and column
    { "ce", "\033[K" },         // clear to the line's end
    { "cd", "\033[J" },         // clear to the screen's end
    { "up", "\033[A" },         // up a row
    { "do", "\n" },             // down a row
    { "le", "\b" },             // left a column
    { "nd", "\033[C" },         // right a column
    { "cr", "\r" },             // to the row's start
    { "nl", "\n" },             // a new line
    { "so", "\033[7m" },        // standout on, reverse video
    { "se", "\033[m" },         // and off
    { "us", "\033[4m" },        // underline on
    { "ue", "\033[m" },         // and off
    { "md", "\033[1m" },        // bold
    { "mr", "\033[7m" },        // reverse
    { "me", "\033[m" },         // every attribute off
    { "ks", "\033[?1h\033=" },  // keypad transmit on
    { "ke", "\033[?1l\033>" },  // and off
    { "sc", "\0337" },          // save the cursor
    { "rc", "\0338" },          // restore it
    { "cs", "\033[%i%d;%dr" },  // set the scrolling region
    { "sf", "\n" },             // scroll forward
    { "sr", "\033M" },          // scroll back
    { "", NULL }
};

static const struct
{
    char id[3];
    int value;
} gNums[] =
{
    { "co", 80 },
    { "li", 24 },
    { "it", 8 },
    { "", 0 }
};

static const char *const gFlags[] = { "am", "bs", "ms", "pt", "xn", NULL };

// Finds the VT100's entry for every name, keeping it here, not in bpP.
// Returns 1.
int
tgetent(char *bpP, const char *nameP)
{
    (void)bpP;
    (void)nameP;
    return 1;
}

// Copies the string capability idP to *areaPP, which moves past its NUL.
// With areaPP NULL it gives the entry's string instead.
// Returns the copy, or NULL when the entry has none.
char *
tgetstr(const char *idP, char **areaPP)
{
int i;
char *copyP;

    for( i = 0; gStrings[i].valueP; i++ )
    {
        if( strcmp(gStrings[i].id, idP) == 0 )
        {
            if( !areaPP )
            {
                return (char *)gStrings[i].valueP;
            }
            copyP = *areaPP;
            strcpy(copyP, gStrings[i].valueP);
            *areaPP = (copyP + strlen(copyP) + 1);
            return copyP;
        }
    }
    return NULL;
}

// Returns 1 when the entry has the flag idP, else 0.
int
tgetflag(const char *idP)
{
int i;

    for( i = 0; gFlags[i]; i++ )
    {
        if( strcmp(gFlags[i], idP) == 0 )
        {
            return 1;
        }
    }
    return 0;
}

// Returns the number idP, or -1 when the entry has none.
int
tgetnum(const char *idP)
{
int i;

    for( i = 0; gNums[i].id[0]; i++ )
    {
        if( strcmp(gNums[i].id, idP) == 0 )
        {
            return gNums[i].value;
        }
    }
    return -1;
}

#define GOTO_MAX 32             // the longest result, its NUL included

// Puts value's decimal digits at *pPP, at least minDigits of them, moving
// *pPP past them, unless they would pass endP.
// Returns 0, or -1 when they would not fit.
static int
putDecimal(char **pPP, char *endP, int value, int minDigits)
{
char digits[8];
int n;

    n = 0;
    if( value < 0 )
    {
        value = 0;
    }
    do
    {
        digits[n] = (char)('0' + (value % 10));
        n++;
        value = (value / 10);
    }
    while( value > 0 );
    while( n < minDigits )
    {
        digits[n] = '0';
        n++;
    }
    if( (*pPP + n) >= endP )
    {
        return -1;
    }
    while( n > 0 )
    {
        n--;
        **pPP = digits[n];
        (*pPP)++;
    }
    return 0;
}

// Puts destline and destcol into the cursor-move string cmP, the line first
// unless %r.
// Returns the result in a static buffer, or "OOPS" for a % form it does
// not know or a result too long.
// Notes:
// - The forms are %d, %2 and %3 as decimals, %2 and %3 at least that many
//   digits, %. as a char, %+c as a char plus c, %>xy adding y to the next
//   value when it is above x, %i making both one more, and %% a '%'.
char *
tgoto(const char *cmP, int destcol, int destline)
{
static char result[GOTO_MAX];
char *pP;
char *endP;
int args[2];
int which;
int t;

    args[0] = destline;
    args[1] = destcol;
    which = 0;
    pP = result;
    endP = (result + GOTO_MAX);
    while( *cmP )
    {
        if( *cmP != '%' )
        {
            if( (pP + 1) >= endP )
            {
                return (char *)"OOPS";
            }
            *pP = *cmP;
            pP++;
            cmP++;
            continue;
        }
        cmP++;
        switch( *cmP )
        {
        case 'd':
        case '2':
        case '3':
            if( (which > 1) || (putDecimal(&pP, endP, args[which], ((*cmP == 'd')?1:(*cmP - '0'))) < 0) )
            {
                return (char *)"OOPS";
            }
            which++;
            break;
        case '.':
        case '+':
            if( (which > 1) || ((pP + 1) >= endP) )
            {
                return (char *)"OOPS";
            }
            if( *cmP == '+' )
            {
                cmP++;
                if( !*cmP )
                {
                    return (char *)"OOPS";
                }
                args[which] = (args[which] + *cmP);
            }
            *pP = (char)args[which];
            pP++;
            which++;
            break;
        case '>':
            if( (which > 1) || !cmP[1] || !cmP[2] )
            {
                return (char *)"OOPS";
            }
            if( args[which] > cmP[1] )
            {
                args[which] = (args[which] + cmP[2]);
            }
            cmP = (cmP + 2);
            break;
        case 'r':
            t = args[0];
            args[0] = args[1];
            args[1] = t;
            break;
        case 'i':
            args[0]++;
            args[1]++;
            break;
        case '%':
            if( (pP + 1) >= endP )
            {
                return (char *)"OOPS";
            }
            *pP = '%';
            pP++;
            break;
        default:
            return (char *)"OOPS";
        }
        cmP++;
    }
    *pP = '\0';
    return result;
}

// Sends strP through outc, its leading padding count of digits, a '.' and
// a '*' skipped, and sends nothing for a NULL strP.
// Returns 0.
int
tputs(const char *strP, int affcnt, int (*outc)(int))
{
    (void)affcnt;
    if( !strP )
    {
        return 0;
    }
    while( ((*strP >= '0') && (*strP <= '9')) || (*strP == '.') )
    {
        strP++;
    }
    if( *strP == '*' )
    {
        strP++;
    }
    while( *strP )
    {
        (*outc)((unsigned char)*strP);
        strP++;
    }
    return 0;
}
