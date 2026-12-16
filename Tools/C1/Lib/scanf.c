// scanf.c - c1's formatted input.
// sscanf and vsscanf read a string, scanf and vscanf the console, fscanf
// and vfscanf a stream, through one scanner that reads a char at a time
// and pushes back at most one, as C's does.
// The source is chosen by static words rather than a function pointer, as
// printf.c's sink is.
// Nothing here recurses, so the static frames are safe.
//
// Each source is compiled only for a program that names a function using
// it, as the compiler's devices.c finds, so a program carries no source it
// does not use.
// The string is always compiled, since it is reached only through sscanf.
// The console is compiled under __C1_SCANF_CON, for scanf and vscanf, and
// a stream under __C1_SCANF_FILE, for fscanf and vfscanf.
// Those four also compile ungetc, under __C1_UNGETC.
// ungetc puts the char a scan stopped at back on the stream, or on stdin
// for the console, so the next getchar or fgetc reads it.
// The console is getchar's edited line, or stdin wherever freopen put it.
//
// The conversions are %d %i %u %o %x %X %c %s %[ %p %n %%, with the *
// suppression, a width, and these lengths:
//     hh for a char, h, z and t for a word, l and j for a long, and L.
// ll, %a and %A and any other conversion stop the scan.
// The input item is the longest run, within the width, that is or begins
// a valid one.
// A run that only begins one is a matching failure, so "0xg" by %x and
// "1e+x" by %f fail at their last char.
// An integer's magnitude is gathered in its target's arithmetic and
// saturates at the target's limit with errno ERANGE, as strtol's does.
// Under __C1_LONG it is gathered in an unsigned long, and only there are l
// and j accepted.
// %e %f %g %E %G %F take the digits to fconv.am1's decimal conversion as
// strtod does, so the words are strtod's for the same text.
// They are compiled only when the program uses a floating type, under
// __C1_FLOAT.
//
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.
// 16-Dec-2026 claude - comments cleaned for the release.

#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>

#define WEND (-2)               // next's value when the width is used up
#define FIELD_MAX 0177777       // a width larger than any input, with room
                                // for unget's increment below INT_MAX
#define SZ_WORD 0               // no length, h, z or t
#define SZ_CHAR 1               // hh
#define SZ_LONG 2               // l or j

#ifdef __C1_LONG
typedef unsigned long Mag;      // an integer's magnitude as it is gathered
typedef long SVal;              // and its signed value
#else
typedef unsigned Mag;
typedef int SVal;
#endif

// The value of c as a digit, 36 for any other char, EOF and WEND
// included.
// It is stdlib.c's, which strtol's family shares.
int __c1_digitof(int c);

#ifdef __C1_FLOAT
// The decimal conversion's arithmetic, the run-time's fconv.am1, as
// stdlib.c's strtod uses it.
int __c1_fcvbeg(void);
int __c1_fcvdig(int v, int frac);
int __c1_fcvend(int x, double *p);
#endif

static const char *gStrP;       // sscanf's next char, or NULL for another source
#ifdef __C1_SCANF_FILE
static FILE *gFileP;            // fscanf's stream, or NULL for the console
#endif
static int gCount;              // chars this call has read, for %n
static int gLeft;               // chars the current field may still take

// Returns the source's next char, counted, or EOF at the end of the
// source's input.
static int
get(void)
{
int c;

    if( gStrP )
    {
        c = *gStrP;
        if( c == 0 )
        {
            return EOF;
        }
        gStrP++;
    }
#ifdef __C1_SCANF_FILE
    else if( gFileP )
    {
        c = fgetc(gFileP);
    }
#endif
    else
    {
#ifdef __C1_SCANF_CON
        c = getchar();
#else
        c = EOF;
#endif
    }
    if( c != EOF )
    {
        gCount++;
    }
    return c;
}

// Pushes c, the char get or next last returned, back on the source, and
// gives it back to the field's width.
// EOF and WEND, which are no char, are not pushed back.
static void
unget(int c)
{
    if( c < 0 )
    {
        return;
    }
    gCount--;
    gLeft++;
    if( gStrP )
    {
        gStrP--;
    }
#ifdef __C1_SCANF_FILE
    else if( gFileP )
    {
        ungetc(c, gFileP);
    }
#endif
#ifdef __C1_SCANF_CON
    else
    {
        ungetc(c, stdin);
    }
#endif
}

// Returns the field's next char, within its width, EOF at the end of the
// input, or WEND once the width is used.
static int
next(void)
{
    if( gLeft <= 0 )
    {
        return WEND;
    }
    gLeft--;
    return get();
}

// Returns nonzero for C's white space, blank, tab, newline, vertical tab,
// form feed and return, else 0.
static int
isBlank(int c)
{
    return ( (c == ' ') || ((c >= '\t') && (c <= '\r')) );
}

// Reads past white space, leaving the next char unread.
// Returns that char, or EOF when the input ended first.
static int
skipSpace(void)
{
int c;

    do
    {
        c = get();
    }
    while( isBlank(c) );
    unget(c);
    return c;
}


// Returns EOF, an input failure, when the input ended before the field read
// a char, else 0, a matching failure, for a field with no valid item.
// start is gCount when the field began, and c the char that ended it.
static int
failure(int start, int c)
{
    return ( ((c == EOF) && (gCount == start))?EOF:0 );
}

// Scans an integer field, an optional sign, then digits in base.
// Returns 1 with *magP and *negP set, and *overP when it saturated at limit
// with ERANGE, 0 for a matching failure, or EOF when the input ended first.
// Notes:
// - Base 0 takes the base from the digits, 0x hexadecimal and a leading 0
//   octal, and base 16 lets the digits begin with 0x.
static int
scanInt(int base, Mag limit, Mag *magP, int *negP, int *overP)
{
Mag acc;
Mag cutoff;
int cutdig;
int start;
int any;
int over;
int d;
int c;
#ifdef __C1_LONG
int w;
int wcut;
#endif

    start = gCount;
    *negP = 0;
    *overP = 0;
    c = next();
    if( (c == '+') || (c == '-') )
    {
        *negP = (c == '-');
        c = next();
    }
    any = 0;
    if( ((base == 0) || (base == 16)) && (c == '0') )
    {
        any = 1;
        c = next();
        if( (c == 'x') || (c == 'X') )
        {
            // 0x begins a hexadecimal item, which needs a digit after it.
            c = next();
            if( __c1_digitof(c) >= 16 )
            {
                unget(c);
                return 0;
            }
            base = 16;
        }
        else if( base == 0 )
        {
            base = 8;
        }
    }
    else if( base == 0 )
    {
        base = 10;
    }
    acc = 0;
    over = 0;
    d = __c1_digitof(c);
#ifdef __C1_LONG
    // Mag is an unsigned long here, so the digits are gathered first in an
    // int, w, while w * base + d cannot pass the lesser of limit and
    // INT_MAX, that is while w is no more than wcut.
    // Each digit is then a mul and an add, where Mag's are calls, so a %d
    // of an int costs no long arithmetic.
    // The digits after the hand-off go to Mag, whose cutoff is worked out
    // only then.
    if( d < base )
    {
        wcut = ( (limit < (Mag)INT_MAX)?(int)limit:INT_MAX );
        wcut = ((wcut - (base - 1)) / base);
        w = 0;
        do
        {
            w = ((w * base) + d);
            c = next();
            d = __c1_digitof(c);
        } while( (d < base) && (w <= wcut) );
        any = 1;
        acc = (Mag)(unsigned)w;
    }
#endif
    if( d < base )
    {
        // acc * base + d stays within limit while acc is below cutoff, or
        // equal to it with d no more than cutdig.
        any = 1;
        cutoff = (limit / base);
        cutdig = (int)(limit % base);
        do
        {
            if( over || (acc > cutoff) || ((acc == cutoff) && (d > cutdig)) )
            {
                over = 1;
            }
            else
            {
                acc = ((acc * base) + d);
            }
            c = next();
            d = __c1_digitof(c);
        } while( d < base );
    }
    unget(c);
    if( !any )
    {
        return failure(start, c);
    }
    if( over )
    {
        *overP = 1;
        errno = ERANGE;
        acc = limit;
    }
    *magP = acc;
    return 1;
}

// Stores an integer field's value, the magnitude mag with the sign neg, as
// the conversion's target, through cP for a char, else through wP, a word
// pointer to an int, an unsigned or a long.
static void
storeInt(char *cP, int *wP, int size, int isSigned, int neg, int over, Mag mag)
{
SVal v;

    if( isSigned )
    {
        // A value of 0 is stored as 0, never as the machine's -0.
        v = (SVal)mag;
        if( neg && (mag != 0) )
        {
            v = -v;
        }
        if( size == SZ_CHAR )
        {
            *(signed char *)cP = v;
        }
#ifdef __C1_LONG
        else if( size == SZ_LONG )
        {
            *(long *)wP = v;
        }
#endif
        else
        {
            *wP = v;
        }
    }
    else
    {
        // An unsigned value is negated in its type, as strtoul does, unless
        // it saturated.
        if( neg && !over && (mag != 0) )
        {
            mag = -mag;
        }
        if( size == SZ_CHAR )
        {
            *(unsigned char *)cP = mag;
        }
#ifdef __C1_LONG
        else if( size == SZ_LONG )
        {
            *(unsigned long *)wP = mag;
        }
#endif
        else
        {
            *(unsigned *)wP = mag;
        }
    }
}

// Returns the limit of an integer conversion's target of size, signed or not.
static Mag
limitOf(int size, int isSigned)
{
    if( size == SZ_CHAR )
    {
        return ( isSigned?SCHAR_MAX:UCHAR_MAX );
    }
#ifdef __C1_LONG
    if( size == SZ_LONG )
    {
        return ( isSigned?(Mag)LONG_MAX:ULONG_MAX );
    }
#endif
    return ( isSigned?(Mag)INT_MAX:UINT_MAX );
}

// Returns nonzero when c is in the scan set from sP up to eP, its ] not
// included, else 0.
// a-z is a range when the - stands between two chars, the first not above
// the second, and any other - is itself, as glibc reads a set.
static int
inSet(const char *sP, const char *eP, int c)
{
    while( sP < eP )
    {
        if( ((sP + 2) < eP) && (sP[1] == '-') && (sP[0] <= sP[2]) )
        {
            if( (c >= sP[0]) && (c <= sP[2]) )
            {
                return 1;
            }
            sP += 3;
        }
        else
        {
            if( c == sP[0] )
            {
                return 1;
            }
            sP++;
        }
    }
    return 0;
}

#ifdef __C1_FLOAT
// Scans a floating field, an optional sign, digits with an optional point,
// one digit at least, then an optional exponent, which once begun needs a
// digit.
// Returns 1 with *vP set, 0 for a matching failure, or EOF when the input
// ended first.
// Notes:
// - Past the range *vP is HUGE_VAL, and below it 0, each with ERANGE.
static int
scanFloat(double *vP)
{
int start;
int neg;
int digits;
int frac;
int x;
int xneg;
int c;

    start = gCount;
    neg = 0;
    c = next();
    if( (c == '+') || (c == '-') )
    {
        neg = (c == '-');
        c = next();
    }
    // The digits go to the decimal conversion as strtod's do.
    __c1_fcvbeg();
    digits = 0;
    frac = 0;
    for( ;; )
    {
        if( (c >= '0') && (c <= '9') )
        {
            __c1_fcvdig((c - '0'), frac);
            digits++;
        }
        else if( (c == '.') && !frac )
        {
            frac = 1;
        }
        else
        {
            break;
        }
        c = next();
    }
    if( digits == 0 )
    {
        unget(c);
        return failure(start, c);
    }
    x = 0;
    if( (c == 'e') || (c == 'E') )
    {
        xneg = 0;
        c = next();
        if( (c == '+') || (c == '-') )
        {
            xneg = (c == '-');
            c = next();
        }
        if( (c < '0') || (c > '9') )
        {
            unget(c);
            return 0;
        }
        while( (c >= '0') && (c <= '9') )
        {
            // x becomes x 10 + digit, saturating at 100000, far past the
            // range, without passing 17 bits.
            if( x >= 10000 )
            {
                x = 100000;
            }
            else
            {
                x = ((x * 10) + (c - '0'));
            }
            c = next();
        }
        if( xneg )
        {
            x = -x;
        }
    }
    unget(c);
    if( __c1_fcvend(x, vP) != 0 )
    {
        errno = ERANGE;
    }
    if( neg )
    {
        *vP = -*vP;
    }
    return 1;
}
#endif

// Reads the current source as fmtP directs, storing through the pointers
// in ap.
// Returns the count of items assigned, or EOF when the input ended before
// the first conversion completed.
static int
scan(const char *fmtP, va_list ap)
{
const char *setP;
const char *endP;
char *cP;
int *wP;
Mag mag;
int assigned;
int done;
int suppress;
int width;
int size;
int isDouble;
int isSigned;
int negate;
int base;
int start;
int neg;
int over;
int conv;
int fc;
int c;
int r;
int n;
#ifdef __C1_FLOAT
double v;
#endif

    gCount = 0;
    assigned = 0;
    done = 0;
    while( *fmtP )
    {
        fc = *fmtP;
        fmtP++;
        if( isBlank(fc) )
        {
            skipSpace();
            continue;
        }
        if( fc != '%' )
        {
            c = get();
            if( c != fc )
            {
                unget(c);
                if( c == EOF )
                {
                    goto ended;
                }
                return assigned;
            }
            continue;
        }

        // The suppression, the width and the length.
        suppress = 0;
        if( *fmtP == '*' )
        {
            suppress = 1;
            fmtP++;
        }
        width = 0;
        while( (*fmtP >= '0') && (*fmtP <= '9') )
        {
            width = ((width * 10) + (*fmtP - '0'));
            fmtP++;
        }
        size = SZ_WORD;
        isDouble = 0;
        if( *fmtP == 'h' )
        {
            fmtP++;
            if( *fmtP == 'h' )
            {
                size = SZ_CHAR;
                fmtP++;
            }
        }
        else if( *fmtP == 'l' )
        {
            fmtP++;
            if( *fmtP == 'l' )
            {
                // long long is not built.
                return assigned;
            }
            size = SZ_LONG;
            isDouble = 1;
        }
        else if( *fmtP == 'j' )
        {
            size = SZ_LONG;
            fmtP++;
        }
        else if( *fmtP == 'L' )
        {
            isDouble = 1;
            fmtP++;
        }
        else if( (*fmtP == 'z') || (*fmtP == 't') )
        {
            fmtP++;
        }
        conv = *fmtP;
        if( conv == 0 )
        {
            return assigned;
        }
        fmtP++;

        if( (conv != '[') && (conv != 'c') && (conv != 'n') )
        {
            if( skipSpace() == EOF )
            {
                goto ended;
            }
        }
        // The width is set after the skip, whose unget gives a char back to
        // the width.
        gLeft = ( (width > 0)?width:FIELD_MAX );
        cP = NULL;
        wP = NULL;
        switch( conv )
        {
        case 'd':
        case 'i':
        case 'u':
        case 'o':
        case 'x':
        case 'X':
        case 'n':
#ifndef __C1_LONG
            if( size == SZ_LONG )
            {
                return assigned;
            }
#endif
            if( !suppress )
            {
                if( size == SZ_CHAR )
                {
                    cP = va_arg(ap, char *);
                }
                else
                {
                    wP = va_arg(ap, int *);
                }
            }
            if( conv == 'n' )
            {
                if( !suppress )
                {
                    storeInt(cP, wP, size, 1, 0, 0, (Mag)gCount);
                }
                break;
            }
            isSigned = ( (conv == 'd') || (conv == 'i') );
            base = 10;
            if( conv == 'i' )
            {
                base = 0;
            }
            else if( conv == 'o' )
            {
                base = 8;
            }
            else if( (conv == 'x') || (conv == 'X') )
            {
                base = 16;
            }
            r = scanInt(base, limitOf(size, isSigned), &mag, &neg, &over);
            if( r != 1 )
            {
                goto failed;
            }
            if( !suppress )
            {
                storeInt(cP, wP, size, isSigned, neg, over, mag);
                assigned++;
            }
            done = 1;
            break;

        case 'p':
            // This reads printf's %p, the word address in octal, then +1 for
            // a low half.
            r = scanInt(8, 0177777, &mag, &neg, &over);
            if( r != 1 )
            {
                goto failed;
            }
            n = ((int)mag << 1);
            c = next();
            if( c == '+' )
            {
                c = next();
                if( c != '1' )
                {
                    unget(c);
                    return assigned;
                }
                n = (n | 1);
            }
            else
            {
                unget(c);
            }
            if( !suppress )
            {
                *va_arg(ap, char **) = (char *)n;
                assigned++;
            }
            done = 1;
            break;

        case 'c':
        case 's':
        case '[':
            if( size == SZ_LONG )
            {
                // Wide chars are not built.
                return assigned;
            }
            setP = NULL;
            endP = NULL;
            negate = 0;
            if( conv == '[' )
            {
                // In the set a ^ first negates it, and a ] after that is a
                // member.
                setP = fmtP;
                if( *setP == '^' )
                {
                    negate = 1;
                    setP++;
                }
                endP = setP;
                if( *endP == ']' )
                {
                    endP++;
                }
                while( *endP && (*endP != ']') )
                {
                    endP++;
                }
                if( *endP == 0 )
                {
                    return assigned;
                }
                fmtP = (endP + 1);
            }
            if( !suppress )
            {
                cP = va_arg(ap, char *);
            }
            start = gCount;
            if( conv == 'c' )
            {
                // %c reads exactly the width's chars, 1 when none, and
                // stores no 0 after them.
                if( width == 0 )
                {
                    width = 1;
                }
                for( n = 0; n < width; n++ )
                {
                    c = get();
                    if( c == EOF )
                    {
                        r = EOF;
                        goto failed;
                    }
                    if( cP )
                    {
                        cP[n] = c;
                    }
                }
            }
            else
            {
                n = 0;
                for( ;; )
                {
                    c = next();
                    if( c < 0 )
                    {
                        break;
                    }
                    if( conv == 's' )
                    {
                        if( isBlank(c) )
                        {
                            break;
                        }
                    }
                    else if( inSet(setP, endP, c) == negate )
                    {
                        break;
                    }
                    if( cP )
                    {
                        cP[n] = c;
                    }
                    n++;
                }
                unget(c);
                if( n == 0 )
                {
                    r = failure(start, c);
                    goto failed;
                }
                if( cP )
                {
                    cP[n] = 0;
                }
            }
            if( !suppress )
            {
                assigned++;
            }
            done = 1;
            break;

        case '%':
            c = get();
            if( c != '%' )
            {
                unget(c);
                if( c == EOF )
                {
                    goto ended;
                }
                return assigned;
            }
            break;

#ifdef __C1_FLOAT
        case 'e':
        case 'f':
        case 'g':
        case 'E':
        case 'F':
        case 'G':
            r = scanFloat(&v);
            if( r != 1 )
            {
                goto failed;
            }
            if( !suppress )
            {
                wP = va_arg(ap, int *);
                if( isDouble )
                {
                    *(double *)wP = v;
                }
                else
                {
                    *(float *)wP = v;
                }
                assigned++;
            }
            done = 1;
            break;
#endif

        default:
            // %a, %A and any conversion C does not have or c1 does not
            // build stop the scan.
            return assigned;
        }
        continue;

    failed:
        if( r == EOF )
        {
            goto ended;
        }
        return assigned;
    }
    return assigned;

ended:
    return ( done?assigned:EOF );
}

// Reads the string sP as fmtP directs.
// Returns the count of items assigned, or EOF when sP ended before the
// first conversion completed.
int
sscanf(const char *sP, const char *fmtP, ...)
{
va_list ap;
int count;

    va_start(ap, fmtP);
    gStrP = sP;
    count = scan(fmtP, ap);
    va_end(ap);
    return count;
}

// Reads as sscanf does, with its pointers in ap.
int
vsscanf(const char *sP, const char *fmtP, va_list ap)
{
    gStrP = sP;
    return scan(fmtP, ap);
}

#ifdef __C1_SCANF_CON
// Reads the console, or stdin wherever freopen put it, as fmtP directs.
// Returns the count of items assigned, or EOF when the input ended before
// the first conversion completed.
int
scanf(const char *fmtP, ...)
{
va_list ap;
int count;

    va_start(ap, fmtP);
    gStrP = NULL;
#ifdef __C1_SCANF_FILE
    gFileP = NULL;
#endif
    count = scan(fmtP, ap);
    va_end(ap);
    return count;
}

// Reads as scanf does, with its pointers in ap.
int
vscanf(const char *fmtP, va_list ap)
{
    gStrP = NULL;
#ifdef __C1_SCANF_FILE
    gFileP = NULL;
#endif
    return scan(fmtP, ap);
}
#endif

#ifdef __C1_SCANF_FILE
// Reads the stream as fmtP directs.
// Returns the count of items assigned, or EOF when the stream's input
// ended before the first conversion completed.
int
fscanf(FILE *streamP, const char *fmtP, ...)
{
va_list ap;
int count;

    va_start(ap, fmtP);
    gStrP = NULL;
    gFileP = streamP;
    count = scan(fmtP, ap);
    va_end(ap);
    return count;
}

// Reads as fscanf does, with its pointers in ap.
int
vfscanf(FILE *streamP, const char *fmtP, va_list ap)
{
    gStrP = NULL;
    gFileP = streamP;
    return scan(fmtP, ap);
}
#endif
