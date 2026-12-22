// terminfo.c - the terminfo calls, for the one VT100 the console is.
//
// The entry is the BSD layer's termcap entry under terminfo's names, so
// tigetstr and tgetstr give the same strings.
// The capability names in term.h are the same values as constants.
// Curses.h and the BSD layer's term.h both name this package, so a curses
// program and a BSD program each reach these calls without the other's
// package.
// For that reason this file includes neither header and declares what it
// needs from them.
//
// Tparm and tiparm put their parameters into a string by terminfo's %
// language, which has a stack of numbers and strings, variables and
// conditionals.
// The result is in one static buffer.
// Their parameters are ints, since a varargs call cannot tell a pointer from
// a number.
// A string that prints a parameter by %s, or takes its length by %l, gives
// NULL.
// Ncurses 6.6 does the same for a string that is not one of the terminal's
// capabilities, and no capability of the VT100 takes a string.
// Tiparm_s passes strings, and its mask tells which parameters they are.
// The variables a to z are cleared at each call, and A to Z keep their values
// from one call to the next, as in ncurses.
// A + after the colon is the sign flag, as terminfo(5) describes, where
// ncurses 6.6 takes it as the operator.
// The numbers are formatted here, not by sprintf, since c1 compiles sprintf's
// flags only for a format written as a literal.
// Nothing needs padding, so putp leaves out a string's $<..> delays.
//
// 21-Dec-2026 claude - initial version.
// 22-Dec-2026 claude - comments cleaned for the release.

#include <stdio.h>
#include <stdarg.h>
#include <string.h>

#define OK 0
#define ERR (-1)
#define PARAMS 9                // %p1 to %p9
#define STACK_MOST 20
#define OUT_MOST 255            // the longest string tparm makes, in chars
#define NUM_MOST 40             // a number printed with its width

typedef struct term
{
    int fd;
} TERMINAL;

// One value on tparm's stack, a number or a string.
typedef struct Value
{
    int num;
    char *strP;
} Value;

// Tparm's state while it makes one string.
typedef struct Tparm
{
    Value stack[STACK_MOST];
    int depth;
    int num[PARAMS];
    char *strP[PARAMS];
    char *outP;                 // the next char of gOut
    char *endP;                 // gOut's last char, kept for the NUL
} Tparm;

static const struct
{
    const char *nameP;
    const char *valueP;
} gStrings[] =
{
    { "clear", "\033[H\033[J" },
    { "home", "\033[H" },
    { "cup", "\033[%i%p1%d;%p2%dH" },
    { "el", "\033[K" },
    { "ed", "\033[J" },
    { "cuu1", "\033[A" },
    { "cud1", "\n" },
    { "cub1", "\b" },
    { "cuf1", "\033[C" },
    { "cr", "\r" },
    { "smso", "\033[7m" },
    { "rmso", "\033[m" },
    { "smul", "\033[4m" },
    { "rmul", "\033[m" },
    { "bold", "\033[1m" },
    { "rev", "\033[7m" },
    { "sgr0", "\033[m" },
    { "smkx", "\033[?1h\033=" },
    { "rmkx", "\033[?1l\033>" },
    { "sc", "\0337" },
    { "rc", "\0338" },
    { "csr", "\033[%i%p1%d;%p2%dr" },
    { "ind", "\n" },
    { "ri", "\033M" },
    { "ht", "\t" },
    { NULL, NULL }
};

static const struct
{
    const char *nameP;
    int value;
} gNums[] =
{
    { "cols", 80 },
    { "lines", 24 },
    { "it", 8 },
    { NULL, 0 }
};

static const char *const gFlags[] = { "am", "xenl", "msgr", NULL };

static TERMINAL gTerm;
TERMINAL *cur_term;

static char gOut[OUT_MOST + 1];
static int gDynamic[26];        // %Pa to %Pz, cleared at each call
static int gStatic[26];         // %PA to %PZ, kept from one call to the next

// Returns the index of nameP among the string capabilities, or -1.
static int
findString(const char *nameP)
{
int i;

    for( i = 0; gStrings[i].nameP; i++ )
    {
        if( strcmp(gStrings[i].nameP, nameP) == 0 )
        {
            return i;
        }
    }
    return -1;
}

// Returns the index of nameP among the numbers, or -1.
static int
findNum(const char *nameP)
{
int i;

    for( i = 0; gNums[i].nameP; i++ )
    {
        if( strcmp(gNums[i].nameP, nameP) == 0 )
        {
            return i;
        }
    }
    return -1;
}

// Returns the index of nameP among the flags, or -1.
static int
findFlag(const char *nameP)
{
int i;

    for( i = 0; gFlags[i]; i++ )
    {
        if( strcmp(gFlags[i], nameP) == 0 )
        {
            return i;
        }
    }
    return -1;
}

// Takes the VT100 for every terminal name, and makes it cur_term.
// Returns OK, with 1 in *errretP when it is given.
int
setupterm(const char *termP, int fd, int *errretP)
{
    gTerm.fd = fd;
    cur_term = &gTerm;
    if( errretP != NULL )
    {
        *errretP = 1;
    }
    return OK;
}

// Returns OK, as setupterm does.
int
restartterm(const char *termP, int fd, int *errretP)
{
    return setupterm(termP, fd, errretP);
}

// Makes termP cur_term.
// Returns the terminal that was cur_term.
TERMINAL *
set_curterm(TERMINAL *termP)
{
TERMINAL *oldP;

    oldP = cur_term;
    cur_term = termP;
    return oldP;
}

// Clears cur_term when termP is the current terminal.
// Returns OK.
int
del_curterm(TERMINAL *termP)
{
    if( termP == cur_term )
    {
        cur_term = NULL;
    }
    return OK;
}

// Returns 1 when the VT100 has the flag, 0 when it lacks it, and -1 for a
// name that is one of its numbers or strings.
int
tigetflag(const char *capnameP)
{
    if( findFlag(capnameP) >= 0 )
    {
        return 1;
    }
    if( (findNum(capnameP) >= 0) || (findString(capnameP) >= 0) )
    {
        return -1;
    }
    return 0;
}

// Returns the VT100's number, -1 when it lacks it, and -2 for a name that is
// one of its flags or strings.
int
tigetnum(const char *capnameP)
{
int i;

    i = findNum(capnameP);
    if( i >= 0 )
    {
        return gNums[i].value;
    }
    if( (findFlag(capnameP) >= 0) || (findString(capnameP) >= 0) )
    {
        return -2;
    }
    return -1;
}

// Returns the VT100's string, NULL when it lacks it, and (char *)-1 for a
// name that is one of its flags or numbers.
char *
tigetstr(const char *capnameP)
{
int i;

    i = findString(capnameP);
    if( i >= 0 )
    {
        return (char *)gStrings[i].valueP;
    }
    if( (findFlag(capnameP) >= 0) || (findNum(capnameP) >= 0) )
    {
        return (char *)-1;
    }
    return NULL;
}

// Finds which parameters strP uses, and which of them it takes as strings.
// Returns OK, with the highest parameter in *countP and the strings' bits in
// *maskP, bit 0 for %p1.
// Notes:
// - It follows the string's stack.
//   A %pN whose value %s or %l pops is a string.
int
tiscan_s(int *countP, int *maskP, const char *strP)
{
int pushed[STACK_MOST];
int depth;
int top;
int count;
unsigned mask;
int c;

    depth = 0;
    count = 0;
    mask = 0;
    while( *strP != '\0' )
    {
        if( *strP++ != '%' )
        {
            continue;
        }
        c = *strP;
        if( c == '\0' )
        {
            break;
        }
        strP++;
        // A print's flags, width and precision, up to its conversion.
        while( (c == ':') || (c == '#') || (c == ' ') || (c == '.') || ((c >= '0') && (c <= '9'))
               || ((c == '-') && (strP[-2] == ':')) || ((c == '+') && (strP[-2] == ':')) )
        {
            c = *strP;
            if( c == '\0' )
            {
                break;
            }
            strP++;
        }
        top = ( (depth > 0)?pushed[depth - 1]:0 );
        if( (c == 'p') && (*strP >= '1') && (*strP <= '9') )
        {
            if( (*strP - '0') > count )
            {
                count = (*strP - '0');
            }
            if( depth < STACK_MOST )
            {
                pushed[depth++] = (*strP - '0');
            }
            strP++;
        }
        else if( (c == 's') || (c == 'l') )
        {
            if( top > 0 )
            {
                mask |= (1u << (top - 1));
            }
            if( depth > 0 )
            {
                depth--;
            }
            if( (c == 'l') && (depth < STACK_MOST) )
            {
                pushed[depth++] = 0;
            }
        }
        else if( (c == 'g') || (c == '{') || (c == '\'') )
        {
            // A variable or a constant, its text skipped.
            if( c == '{' )
            {
                while( (*strP != '\0') && (*strP != '}') )
                {
                    strP++;
                }
            }
            else if( c == '\'' )
            {
                while( (*strP != '\0') && (*strP != '\'') )
                {
                    strP++;
                }
            }
            if( *strP != '\0' )
            {
                strP++;
            }
            if( depth < STACK_MOST )
            {
                pushed[depth++] = 0;
            }
        }
        else if( (c == 'P') || (c == 't') || (c == 'c') || (c == 'd') || (c == 'o')
                 || (c == 'x') || (c == 'X') )
        {
            if( c == 'P' )
            {
                strP++;
            }
            if( depth > 0 )
            {
                depth--;
            }
        }
        else if( (strchr("+-*/m&|^=<>AO", c) != NULL) && (depth > 0) )
        {
            // Two popped, one pushed.
            if( depth > 1 )
            {
                depth--;
            }
            pushed[depth - 1] = 0;
        }
        else if( ((c == '!') || (c == '~')) && (depth > 0) )
        {
            pushed[depth - 1] = 0;
        }
    }
    *countP = count;
    *maskP = (int)mask;
    return OK;
}

// Adds c to tparm's string, when it has room.
static void
putOut(Tparm *tP, int c)
{
    if( tP->outP < tP->endP )
    {
        *tP->outP++ = (char)c;
    }
}

// Pushes a number.
static void
pushNum(Tparm *tP, int n)
{
    if( tP->depth < STACK_MOST )
    {
        tP->stack[tP->depth].num = n;
        tP->stack[tP->depth].strP = NULL;
        tP->depth++;
    }
}

// Pushes a string.
static void
pushStr(Tparm *tP, char *sP)
{
    if( tP->depth < STACK_MOST )
    {
        tP->stack[tP->depth].num = 0;
        tP->stack[tP->depth].strP = sP;
        tP->depth++;
    }
}

// Pops and returns the top number, or 0 from an empty stack.
static int
popNum(Tparm *tP)
{
    if( tP->depth == 0 )
    {
        return 0;
    }
    tP->depth--;
    return tP->stack[tP->depth].num;
}

// Pops and returns the top string, or "" from an empty stack or a number.
static char *
popStr(Tparm *tP)
{
char *sP;

    if( tP->depth == 0 )
    {
        return "";
    }
    tP->depth--;
    sP = tP->stack[tP->depth].strP;
    return ( (sP == NULL)?"":sP );
}

// Adds n in base 8, 10 or 16, as printf's d, o, x and X do with the flags
// given.
// It has at least prec digits and at least width chars.
static void
putNum(Tparm *tP, int n, int conv, int width, int prec, int left, int zero,
       int sign, int space, int alt)
{
char digits[NUM_MOST];
char prefix[3];
const char *setP;
unsigned u;
unsigned base;
int nDigits;
int nPrefix;
int pad;
int i;

    setP = ( (conv == 'X')?"0123456789ABCDEF":"0123456789abcdef" );
    base = ( (conv == 'o')?8u:(((conv == 'x') || (conv == 'X'))?16u:10u) );
    nPrefix = 0;
    if( conv == 'd' )
    {
        if( n < 0 )
        {
            prefix[nPrefix++] = '-';
            u = (unsigned)(-n);
        }
        else
        {
            u = (unsigned)n;
            if( sign )
            {
                prefix[nPrefix++] = '+';
            }
            else if( space )
            {
                prefix[nPrefix++] = ' ';
            }
        }
    }
    else
    {
        u = (unsigned)n;
        if( alt && (conv != 'o') && (u != 0) )
        {
            prefix[nPrefix++] = '0';
            prefix[nPrefix++] = (char)( (conv == 'X')?'X':'x' );
        }
    }
    nDigits = 0;
    while( (u != 0) && (nDigits < (NUM_MOST - 1)) )
    {
        digits[nDigits++] = setP[u % base];
        u = (u / base);
    }
    if( (prec < 0) && (nDigits == 0) )
    {
        digits[nDigits++] = '0';
    }
    while( (nDigits < prec) && (nDigits < (NUM_MOST - 1)) )
    {
        digits[nDigits++] = '0';
    }
    if( alt && (conv == 'o') && (nDigits > 0) && (digits[nDigits - 1] != '0') )
    {
        digits[nDigits++] = '0';
    }
    pad = (width - nDigits - nPrefix);
    if( zero && !left && (prec < 0) )
    {
        while( pad > 0 )
        {
            digits[nDigits++] = '0';
            pad--;
        }
    }
    while( !left && (pad > 0) )
    {
        putOut(tP, ' ');
        pad--;
    }
    for( i = 0; i < nPrefix; i++ )
    {
        putOut(tP, prefix[i]);
    }
    while( nDigits > 0 )
    {
        putOut(tP, digits[--nDigits]);
    }
    while( pad > 0 )
    {
        putOut(tP, ' ');
        pad--;
    }
}

// Adds at most prec chars of sP, padded to width, as printf's s does.
static void
putStr(Tparm *tP, const char *sP, int width, int prec, int left)
{
int len;
int i;

    len = (int)strlen(sP);
    if( (prec >= 0) && (prec < len) )
    {
        len = prec;
    }
    for( i = len; !left && (i < width); i++ )
    {
        putOut(tP, ' ');
    }
    for( i = 0; i < len; i++ )
    {
        putOut(tP, sP[i]);
    }
    for( i = len; left && (i < width); i++ )
    {
        putOut(tP, ' ');
    }
}

// Skips the rest of one part of a conditional, with any conditional nested in
// it.
// Returns sP past the %; that ends the conditional, or past the part's %e when
// stopAtElse is set.
static const char *
skipPart(const char *sP, int stopAtElse)
{
int level;

    level = 0;
    while( *sP != '\0' )
    {
        if( *sP++ != '%' )
        {
            continue;
        }
        if( *sP == '?' )
        {
            level++;
        }
        else if( *sP == ';' )
        {
            if( level == 0 )
            {
                return (sP + 1);
            }
            level--;
        }
        else if( (*sP == 'e') && (level == 0) && stopAtElse )
        {
            return (sP + 1);
        }
        if( *sP != '\0' )
        {
            sP++;
        }
    }
    return sP;
}

// Makes strP's string from the parameters in tP, by terminfo's % language.
// Returns gOut.
static char *
expand(Tparm *tP, const char *strP)
{
int c;
int a;
int b;
int width;
int prec;
int left;
int zero;
int sign;
int space;
int alt;
int i;

    tP->depth = 0;
    tP->outP = gOut;
    tP->endP = &gOut[OUT_MOST];
    for( i = 0; i < 26; i++ )
    {
        gDynamic[i] = 0;
    }
    while( *strP != '\0' )
    {
        c = *strP++;
        if( c != '%' )
        {
            putOut(tP, c);
            continue;
        }
        c = *strP++;
        if( c == '\0' )
        {
            break;
        }
        // A print with flags is %:-3d or %03x.
        // A - or a + needs the colon, since without it each is an operator.
        left = 0;
        zero = 0;
        sign = 0;
        space = 0;
        alt = 0;
        width = 0;
        prec = -1;
        if( (c == ':') || (c == '#') || (c == ' ') || ((c >= '0') && (c <= '9')) || (c == '.') )
        {
            if( c == ':' )
            {
                c = *strP++;
            }
            while( (c == '-') || (c == '+') || (c == '#') || (c == ' ') || (c == '0') )
            {
                left |= (c == '-');
                sign |= (c == '+');
                alt |= (c == '#');
                space |= (c == ' ');
                zero |= (c == '0');
                c = *strP++;
            }
            while( (c >= '0') && (c <= '9') )
            {
                width = ((width * 10) + (c - '0'));
                c = *strP++;
            }
            if( c == '.' )
            {
                prec = 0;
                c = *strP++;
                while( (c >= '0') && (c <= '9') )
                {
                    prec = ((prec * 10) + (c - '0'));
                    c = *strP++;
                }
            }
            if( c == '\0' )
            {
                break;
            }
        }
        switch( c )
        {
        case '%':
            putOut(tP, '%');
            break;
        case 'd':
        case 'o':
        case 'x':
        case 'X':
            putNum(tP, popNum(tP), c, width, prec, left, zero, sign, space, alt);
            break;
        case 's':
            putStr(tP, popStr(tP), width, prec, left);
            break;
        case 'c':
            a = popNum(tP);
            // A NUL cannot be sent in a C string, so it goes as a 0200, as ncurses sends it.
            putOut(tP, ( (a == 0)?0200:a ));
            break;
        case 'p':
            i = (*strP - '1');
            if( (i >= 0) && (i < PARAMS) )
            {
                strP++;
                if( tP->strP[i] != NULL )
                {
                    pushStr(tP, tP->strP[i]);
                }
                else
                {
                    pushNum(tP, tP->num[i]);
                }
            }
            break;
        case 'P':
            a = popNum(tP);
            if( (*strP >= 'a') && (*strP <= 'z') )
            {
                gDynamic[*strP - 'a'] = a;
            }
            else if( (*strP >= 'A') && (*strP <= 'Z') )
            {
                gStatic[*strP - 'A'] = a;
            }
            if( *strP != '\0' )
            {
                strP++;
            }
            break;
        case 'g':
            if( (*strP >= 'a') && (*strP <= 'z') )
            {
                pushNum(tP, gDynamic[*strP - 'a']);
            }
            else if( (*strP >= 'A') && (*strP <= 'Z') )
            {
                pushNum(tP, gStatic[*strP - 'A']);
            }
            if( *strP != '\0' )
            {
                strP++;
            }
            break;
        case '\'':
            pushNum(tP, (unsigned char)*strP);
            if( *strP != '\0' )
            {
                strP++;
            }
            if( *strP == '\'' )
            {
                strP++;
            }
            break;
        case '{':
            a = 0;
            while( (*strP >= '0') && (*strP <= '9') )
            {
                a = ((a * 10) + (*strP - '0'));
                strP++;
            }
            if( *strP == '}' )
            {
                strP++;
            }
            pushNum(tP, a);
            break;
        case 'l':
            pushNum(tP, (int)strlen(popStr(tP)));
            break;
        case 'i':
            if( tP->strP[0] == NULL )
            {
                tP->num[0]++;
            }
            if( tP->strP[1] == NULL )
            {
                tP->num[1]++;
            }
            break;
        case '!':
            pushNum(tP, !popNum(tP));
            break;
        case '~':
            pushNum(tP, ~popNum(tP));
            break;
        case '?':
            break;
        case 't':
            if( popNum(tP) == 0 )
            {
                strP = skipPart(strP, 1);
            }
            break;
        case 'e':
            // The then part ran, so the rest of the conditional is skipped.
            strP = skipPart(strP, 0);
            break;
        case ';':
            break;
        default:
            // The two-operand operators, b popped first.
            b = popNum(tP);
            a = popNum(tP);
            switch( c )
            {
            case '+':
                pushNum(tP, (a + b));
                break;
            case '-':
                pushNum(tP, (a - b));
                break;
            case '*':
                pushNum(tP, (a * b));
                break;
            case '/':
                pushNum(tP, ( (b == 0)?0:(a / b) ));
                break;
            case 'm':
                pushNum(tP, ( (b == 0)?0:(a % b) ));
                break;
            case '&':
                pushNum(tP, (a & b));
                break;
            case '|':
                pushNum(tP, (a | b));
                break;
            case '^':
                pushNum(tP, (a ^ b));
                break;
            case '=':
                pushNum(tP, (a == b));
                break;
            case '<':
                pushNum(tP, (a < b));
                break;
            case '>':
                pushNum(tP, (a > b));
                break;
            case 'A':
                pushNum(tP, (a && b));
                break;
            case 'O':
                pushNum(tP, (a || b));
                break;
            default:
                break;
            }
            break;
        }
    }
    *tP->outP = '\0';
    return gOut;
}

// Reads count parameters from ap, each as a string where mask has its bit.
static void
readParams(Tparm *tP, int count, unsigned mask, va_list ap)
{
int i;

    for( i = 0; i < PARAMS; i++ )
    {
        tP->num[i] = 0;
        tP->strP[i] = NULL;
    }
    for( i = 0; i < count; i++ )
    {
        if( mask & (1u << i) )
        {
            tP->strP[i] = va_arg(ap, char *);
        }
        else
        {
            tP->num[i] = va_arg(ap, int);
        }
    }
}

// Returns strP with its parameters put in, as tiparm does.
// Its numbers are ints, not longs.
char *
tparm(const char *strP, ...)
{
Tparm t;
va_list ap;
int count;
int mask;

    if( strP == NULL )
    {
        return NULL;
    }
    tiscan_s(&count, &mask, strP);
    if( mask != 0 )
    {
        return NULL;
    }
    va_start(ap, strP);
    readParams(&t, count, (unsigned)mask, ap);
    va_end(ap);
    return expand(&t, strP);
}

// Returns strP with its parameters put in, each read as an int, or NULL when
// strP takes one as a string.
// The string is in a static buffer that the next call changes.
char *
tiparm(const char *strP, ...)
{
Tparm t;
va_list ap;
int count;
int mask;

    if( strP == NULL )
    {
        return NULL;
    }
    tiscan_s(&count, &mask, strP);
    if( mask != 0 )
    {
        return NULL;
    }
    va_start(ap, strP);
    readParams(&t, count, (unsigned)mask, ap);
    va_end(ap);
    return expand(&t, strP);
}

// Returns strP with expected parameters put in, each read as a string where
// mask has its bit, else as an int.
// Returns NULL when strP uses more parameters or other strings.
char *
tiparm_s(int expected, int mask, const char *strP, ...)
{
Tparm t;
va_list ap;
int count;
int used;

    if( strP == NULL )
    {
        return NULL;
    }
    tiscan_s(&count, &used, strP);
    if( (count > expected) || ((used & ~mask) != 0) )
    {
        return NULL;
    }
    va_start(ap, strP);
    readParams(&t, expected, (unsigned)mask, ap);
    va_end(ap);
    return expand(&t, strP);
}

// Sends strP to the console without its $<..> delays.
// Returns ERR for NULL, else OK.
int
putp(const char *strP)
{
    if( strP == NULL )
    {
        return ERR;
    }
    while( *strP != '\0' )
    {
        if( (strP[0] == '$') && (strP[1] == '<') && (strchr(strP, '>') != NULL) )
        {
            strP = (strchr(strP, '>') + 1);
            continue;
        }
        putchar(*strP);
        strP++;
    }
    return OK;
}
