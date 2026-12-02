// printf.c - c1's formatted output.
// printf writes to the console and sprintf into a buffer, through one
// formatter whose sink is chosen by a static pointer rather than a
// function pointer, which would cost each sink a pointer entry and each
// character a call through __args.
// Neither calls the other, so the static frames are safe without recursion.
//
// The conversions are %d %i %u %o %x %X %c %s %%, with a width or * for it
// and the - and 0 flags; an h is accepted and ignored, since short is int.
// %o and %x show an int's 18 bits as the machine holds them, so -1 is
// 777776 and 3fffe, and -0 is 777777 and 3ffff.
// Any other conversion is written out as it stands.
//
// With an l, %ld %li %lu %lo %lx %lX take a long or an unsigned long, %lo
// and %lx showing its 36 bits as stored; an l before any other conversion
// is ignored.
// They are compiled only when the program uses a long (__C1_LONG,
// devices.c), so a program without one pays nothing for them; there, %ld
// is written out as it stands.
//
// fprintf, with the stream layer (devices.c, __C1_STREAMS), is a third
// sink, a stream written through fputc; a program that names no stream
// function has a formatter without it.
//
// %e %f %g %E %G take a double (an L, for long double, the same), with a
// precision (.N or .*, 6 when none) and the +, space and # flags besides -
// and 0.
// They are compiled only when the program uses a floating type
// (__C1_FLOAT, devices.c), as the long conversions are; the precision and
// the three flags are read only then, and only these conversions use them.
// Each digit is the exact binary value rounded at the last place written,
// half away from zero, by fconv.am1's decimal conversions, which give
// R = |x| 10^k rounded, k the places after the point, in five-digit groups.
// k is held to 900, and to 35 - e for x below 2^e, below which every place
// of the binary value is 0; the places past k are written as 0, which only
// the 900 changes.
//
// When c1 splits a call whose format is a string literal, it defines
// __C1_PF_ENTRIES.
// The call becomes calls of the __pf_ entries below, the format read at
// compile time, and format, for the calls kept, reads its format and calls
// the same entries, so both give the same characters and count.
// Without the define, format writes each conversion itself.
//
// C99's length modifiers hh, z, j and t, %p and %n are compiled only when
// one of the program's string literals holds such a conversion
// (__C1_PF_C99, pfsplit.c's pfFormatsC99), so a program with none pays
// nothing for them.
// hh converts the argument to a signed char for %d and %i and to an
// unsigned char for the others, as C's (signed char) and (unsigned char)
// do here, ones' complement in 9 bits, so 300 by %hhd is -211 and -1 by
// %hhx is 1ff.
// z and t are a word, int or unsigned; j is l, intmax_t being long; ll is
// written out as it stands, long long not being built.
// %p prints the pointer's word address in six octal digits, then +1 when
// it names the word's low half; %n stores the count so far.
//
// snprintf and vsnprintf bound the buffer (__C1_PF_BOUND, compiled when
// the program names either); the chars past n - 1 are counted, not stored.
// In a program that names freopen (__C1_FREOPEN) the console sink is
// stdout, wherever it was reopened.
//

#include <stdio.h>
#include <stdarg.h>

#ifdef __C1_PF_ENTRIES
// A split call writes a character as __pf_chr, so emit is that entry.
#define emit __pf_chr
#define PF_STATIC
#else
#define PF_STATIC static
#endif

#ifdef __C1_LONG
#define DIGITS 12           // a long's octal digits
#else
#define DIGITS 8
#endif

static char *gBufP;         // sprintf's next char, or NULL for the console
static int gCount;          // chars written by this call
#ifdef __C1_STREAMS
static FILE *gFileP;        // fprintf's stream, or NULL
static int gFailed;         // fprintf's stream refused a char
#endif
#ifdef __C1_PF_BOUND
#define ROOM_ANY 0777777    // sprintf's room, more than memory holds
static unsigned gRoom;      // the chars gBufP may still take
static char gSpill;         // snprintf's buffer when n is 0, never written
#endif
#ifdef __C1_PF_C99
#define SZ_CHAR 1           // hh
#define SZ_LONG 2           // l or j
#endif

// One character to the current sink.
PF_STATIC void emit(int c)
{
    if( gBufP )
    {
#ifdef __C1_PF_BOUND
        if( gRoom )
        {
            *gBufP = c;
            gBufP++;
            gRoom--;
        }
#else
        *gBufP = c;
        gBufP++;
#endif
    }
#ifdef __C1_STREAMS
    else if( gFileP )
    {
        if( fputc(c, gFileP) == EOF )
        {
            gFailed = 1;
        }
    }
#endif
    else
    {
#ifdef __C1_FREOPEN
        fputc(c, stdout);
#else
        putchar(c);
#endif
    }
    gCount++;
}

// n copies of c; nothing when n is 0 or less.
static void pad(int c, int n)
{
    while( n > 0 )
    {
        emit(c);
        n--;
    }
}

// The decimal digits of u into digitsP, least significant first.
// Returns their count, at least 1.
static int decimalDigits(int *digitsP, unsigned u)
{
    int count;

    count = 0;
    do
    {
        digitsP[count] = (u % 10);
        u = (u / 10);
        count++;
    } while( u != 0 );
    return count;
}

// The 18 bits of raw as octal (shift 3) or hexadecimal (shift 4) digits
// into digitsP, least significant first, leading zeros dropped.
// Returns the count, at least 1.
static int bitDigits(int *digitsP, int raw, int shift)
{
    int count;

    // A loop for each shift, so that neither tests the shift at each digit.
    if( shift == 3 )
    {
        for( count = 0; count < 6; count++ )
        {
            digitsP[count] = (raw & 7);
            raw = (raw >> 3);
        }
    }
    else
    {
        for( count = 0; count < 5; count++ )
        {
            digitsP[count] = (raw & 15);
            raw = (raw >> 4);
        }
        // raw is shifted with sar, which copies the sign bit in from the
        // left, so the top hex digit, which has only two bits of the word,
        // is masked to them.
        digitsP[4] = (digitsP[4] & 3);
    }
    while( (count > 1) && (digitsP[count - 1] == 0) )
    {
        count--;
    }
    return count;
}

#ifdef __C1_PF_C99
// The pointer pP by %p, its word address in six octal digits, then +1
// when it is a byte address of a word's low half, padded to width with
// spaces before, or after when left.
static void fmtPtr(const char *pP, int left, int width)
{
    int digits[6];
    int raw;
    int len;
    int i;

    raw = (int)pP;
    len = ( (raw & 1)?8:6 );
    if( !left )
    {
        pad(' ', (width - len));
    }
    // bitDigits fills all six places before it drops the leading zeros,
    // which %p keeps.
    bitDigits(digits, (raw >> 1), 3);
    for( i = 5; i >= 0; i-- )
    {
        emit(('0' + digits[i]));
    }
    if( raw & 1 )
    {
        emit('+');
        emit('1');
    }
    if( left )
    {
        pad(' ', (width - len));
    }
}
#endif

#ifdef __C1_LONG
#define GROUP 100000uL      // five decimal digits, a divisor within 17 bits

// The decimal digits of u into digitsP, least significant first, five at
// a time.
// Returns their count, at least 1.
static int longDecimal(int *digitsP, unsigned long u)
{
    unsigned long q;
    unsigned group;
    int count;
    int end;

    count = 0;
    while( u >= GROUP )
    {
        // Each group is split off by one long division by GROUP, which
        // within 17 bits is three div steps, and its remainder by a
        // multiply.
        q = (u / GROUP);
        group = (unsigned)(u - (q * GROUP));
        // A group is below 2^17, so its digits come by an unsigned's div,
        // all five of an inner group, its zeros kept, and the top one's by
        // decimalDigits.
        for( end = (count + 5); count < end; count++ )
        {
            digitsP[count] = (group % 10);
            group = (group / 10);
        }
        u = q;
    }
    return (count + decimalDigits((digitsP + count), (unsigned)u));
}

// A long's 36 bits as octal (shift 3, 12 digits) or hexadecimal (shift 4,
// 9 digits) into digitsP, least significant first, leading zeros dropped.
// Returns the count, at least 1.
static int longBitDigits(int *digitsP, long raw, int shift)
{
    int count;

    // The shifts copy the sign in from the left, but each digit is masked
    // to bits the long holds.
    if( shift == 3 )
    {
        for( count = 0; count < 12; count++ )
        {
            digitsP[count] = (int)(raw & 7);
            raw = (raw >> 3);
        }
    }
    else
    {
        for( count = 0; count < 9; count++ )
        {
            digitsP[count] = (int)(raw & 15);
            raw = (raw >> 4);
        }
    }
    while( (count > 1) && (digitsP[count - 1] == 0) )
    {
        count--;
    }
    return count;
}
#endif

#ifdef __C1_FLOAT
// fconv.am1's decimal conversions.
// __c1_fcvexp gives X with 10^X <= |*xP| < 10^(X+1); __c1_fcvrnd makes
// R = |*xP| 10^k rounded, kept in the run-time; __c1_fcvchk gives R's next
// five digits, the lowest first, -1 once R is used up.
int __c1_fcvexp(double *xP);
int __c1_fcvrnd(double *xP, int k);
int __c1_fcvchk(void);

#define CHUNKS 140          // R's five-digit groups, at most 2176 bits
#define PLACES_MAX 900

static int gChunks[CHUNKS]; // R's groups, the lowest first
static int gDigN;           // R's digits, 0 for 0
static int gZeros;          // the places below R's, every one 0

// R = |*xP| 10^p rounded half away from zero, as R' 10^(p-k) with R' =
// |*xP| 10^k rounded, k = p held to PLACES_MAX and to 35 - e, past which
// the binary value has no place that is not 0 (*xP below 2^e); *xP >= 0.
static void roundAt(double *xP, int p)
{
    int k;
    int lim;
    int count;
    int c;

    k = p;
    if( *xP != 0 )
    {
        lim = (35 - *(int *)xP);
        if( lim < 0 )
        {
            lim = 0;
        }
        if( k > lim )
        {
            k = lim;
        }
    }
    if( k > PLACES_MAX )
    {
        k = PLACES_MAX;
    }
    __c1_fcvrnd(xP, k);
    count = 0;
    while( (c = __c1_fcvchk()) >= 0 )
    {
        gChunks[count] = c;
        count++;
    }
    gDigN = 0;
    if( count > 0 )
    {
        gDigN = (5 * (count - 1));
        c = gChunks[count - 1];
        do
        {
            gDigN++;
            c = (c / 10);
        } while( c != 0 );
    }
    gZeros = (p - k);
}

// The powers of ten that bring a group's digit to its units, by place.
static const int gPow10[5] = { 1, 10, 100, 1000, 10000 };

// The digit at place j of R 10^gZeros, place 0 the units; 0 past its top.
// A group is below 100000, within an int.
static int digitAt(int j)
{
    j = (j - gZeros);
    if( (j < 0) || (j >= gDigN) )
    {
        return 0;
    }
    return ((gChunks[j / 5] / gPow10[j % 5]) % 10);
}

// x by %e, %f or %g (c, E and G in upper case), with its flags, width
// and precision (-1 for none), to the current sink.
static void fmtFloat(int c, double x, int prec, int left, int zero, int width, int plus, int space, int alt)
{
    int neg;
    int upper;
    int fixed;
    int strip;
    int p;
    int x10;
    int top;
    int intLen;
    int fracLen;
    int ax;
    int expLen;
    int len;
    int sign;
    int i;

    neg = (x < 0);
    if( neg )
    {
        x = -x;
    }
    upper = ((c == 'E') || (c == 'G'));
    if( prec < 0 )
    {
        prec = 6;
    }
    fixed = ((c == 'f'));
    strip = 0;
    x10 = 0;
    // %g is %f or %e by X at prec - 1 places, its trailing zeros dropped
    // without #.
    if( (c == 'g') || (c == 'G') )
    {
        p = ( (prec == 0)?1:prec );
        if( x != 0 )
        {
            x10 = __c1_fcvexp(&x);
            roundAt(&x, ((p - 1) - x10));
            if( (gDigN + gZeros) > p )
            {
                x10++;
            }
        }
        if( (x10 >= -4) && (x10 < p) )
        {
            fixed = 1;
            prec = ((p - 1) - x10);
        }
        else
        {
            prec = (p - 1);
        }
        strip = !alt;
    }

    // The body's places and length.
    // %f is R's places for prec digits after the point, at least one before
    // it; %e is R's top prec + 1 places for X - prec, X one more when R
    // carried to a place more.
    if( fixed )
    {
        roundAt(&x, prec);
        intLen = ((gDigN + gZeros) - prec);
        if( intLen < 1 )
        {
            intLen = 1;
        }
        fracLen = prec;
        if( strip )
        {
            while( (fracLen > 0) && (digitAt(prec - fracLen) == 0) )
            {
                fracLen--;
            }
        }
        len = intLen;
        top = 0;
        expLen = 0;
        ax = 0;
    }
    else
    {
        x10 = 0;
        top = prec;
        // Not read in this form; set so c1's "may be used uninitialized",
        // which does not follow that both tests are of fixed, stays quiet.
        intLen = 0;
        gDigN = 0;
        gZeros = 0;
        if( x != 0 )
        {
            x10 = __c1_fcvexp(&x);
            roundAt(&x, (prec - x10));
            top = ((gDigN + gZeros) - 1);
            if( top > prec )
            {
                x10++;
            }
        }
        fracLen = prec;
        if( strip )
        {
            while( (fracLen > 0) && (digitAt(top - fracLen) == 0) )
            {
                fracLen--;
            }
        }
        ax = ( (x10 < 0)?-x10:x10 );
        expLen = ( (ax >= 100)?3:2 );
        len = (1 + 2 + expLen);
    }
    if( (fracLen > 0) || alt )
    {
        len = (len + 1 + fracLen);
    }
    sign = ( neg?'-':(plus?'+':(space?' ':0)) );
    if( sign )
    {
        len++;
    }

    // The padding, spaces before or after, or zeros after the sign.
    if( left )
    {
        zero = 0;
    }
    if( !left && !zero )
    {
        pad(' ', (width - len));
    }
    if( sign )
    {
        emit(sign);
    }
    if( zero )
    {
        pad('0', (width - len));
    }
    if( fixed )
    {
        for( i = (intLen - 1); i >= 0; i-- )
        {
            emit(('0' + digitAt(prec + i)));
        }
    }
    else
    {
        emit(('0' + digitAt(top)));
    }
    if( (fracLen > 0) || alt )
    {
        emit('.');
    }
    for( i = 1; i <= fracLen; i++ )
    {
        emit(('0' + digitAt(( fixed?prec:top ) - i)));
    }
    if( !fixed )
    {
        emit(( upper?'E':'e' ));
        emit(( (x10 < 0)?'-':'+' ));
        if( expLen == 3 )
        {
            emit(('0' + (ax / 100)));
        }
        emit(('0' + ((ax / 10) % 10)));
        emit(('0' + (ax % 10)));
    }
    if( left )
    {
        pad(' ', (width - len));
    }
}
#endif

#ifndef __C1_PF_ENTRIES
// Write fmtP to the current sink, taking the arguments from ap.
// Returns the count of chars written.
static int format(const char *fmtP, va_list ap)
{
    int digits[DIGITS];
    const char *strP;
    int c;
    int left;
    int zero;
    int width;
    int neg;
    int len;
    int letter;
    int value;
    int i;
#ifdef __C1_LONG
    int isLong;
    long lvalue;
#endif
#ifdef __C1_FLOAT
    int plus;
    int space;
    int alt;
    int prec;
#endif
#ifdef __C1_PF_C99
    int size;
#endif

    gCount = 0;
    while( (c = *fmtP) != '\0' )
    {
        fmtP++;
        if( c != '%' )
        {
            emit(c);
            continue;
        }

        // The flags, then the width, from the format or from *.
        // c is the format's char at fmtP from here to the conversion,
        // loaded once after each step, since a char through a pointer is a
        // call.
        left = 0;
        zero = 0;
        width = 0;
        c = *fmtP;
#ifdef __C1_FLOAT
        plus = 0;
        space = 0;
        alt = 0;
        for( ;; )
        {
            if( c == '-' )
            {
                left = 1;
            }
            else if( c == '0' )
            {
                zero = 1;
            }
            else if( c == '+' )
            {
                plus = 1;
            }
            else if( c == ' ' )
            {
                space = 1;
            }
            else if( c == '#' )
            {
                alt = 1;
            }
            else
            {
                break;
            }
            fmtP++;
            c = *fmtP;
        }
#else
        while( (c == '-') || (c == '0') )
        {
            if( c == '-' )
            {
                left = 1;
            }
            else
            {
                zero = 1;
            }
            fmtP++;
            c = *fmtP;
        }
#endif
        if( c == '*' )
        {
            width = va_arg(ap, int);
            fmtP++;
            c = *fmtP;
            if( width < 0 )
            {
                left = 1;
                width = -width;
            }
        }
        else
        {
            while( (c >= '0') && (c <= '9') )
            {
                width = ((width * 10) + (c - '0'));
                fmtP++;
                c = *fmtP;
            }
        }
#ifdef __C1_FLOAT
        // The precision, from the format or from *; -1 for none, as a
        // negative * gives.
        prec = -1;
        if( c == '.' )
        {
            fmtP++;
            c = *fmtP;
            prec = 0;
            if( c == '*' )
            {
                prec = va_arg(ap, int);
                fmtP++;
                c = *fmtP;
                if( prec < 0 )
                {
                    prec = -1;
                }
            }
            else
            {
                while( (c >= '0') && (c <= '9') )
                {
                    prec = ((prec * 10) + (c - '0'));
                    fmtP++;
                    c = *fmtP;
                }
            }
        }
        if( c == 'L' )
        {
            fmtP++;
            c = *fmtP;
        }
#endif
#ifdef __C1_PF_C99
        // The length, hh a char, h a short (an int), z and t a word, and
        // with a long l and j; ll is written out as it stands.
        size = 0;
        if( c == 'h' )
        {
            fmtP++;
            c = *fmtP;
            if( c == 'h' )
            {
                size = SZ_CHAR;
                fmtP++;
                c = *fmtP;
            }
        }
        else if( (c == 'z') || (c == 't') )
        {
            fmtP++;
            c = *fmtP;
        }
#ifdef __C1_LONG
        else if( (c == 'l') || (c == 'j') )
        {
            if( (c == 'l') && (fmtP[1] == 'l') )
            {
                emit('%');
                emit('l');
                emit('l');
                fmtP += 2;
                continue;
            }
            size = SZ_LONG;
            fmtP++;
            c = *fmtP;
        }
        isLong = (size == SZ_LONG);
#endif
#else
        if( c == 'h' )
        {
            fmtP++;
            c = *fmtP;
        }
#ifdef __C1_LONG
        isLong = 0;
        if( c == 'l' )
        {
            isLong = 1;
            fmtP++;
            c = *fmtP;
        }
#endif
#endif
        if( c == '\0' )
        {
            break;
        }
        fmtP++;

#ifdef __C1_FLOAT
        if( (c == 'e') || (c == 'f') || (c == 'g') || (c == 'E') || (c == 'G') )
        {
            fmtFloat(c, va_arg(ap, double), prec, left, zero, width, plus, space, alt);
            continue;
        }
#endif
#ifdef __C1_PF_C99
        if( c == 'p' )
        {
            fmtPtr(va_arg(ap, char *), left, width);
            continue;
        }
        if( c == 'n' )
        {
#ifdef __C1_LONG
            if( size == SZ_LONG )
            {
                *va_arg(ap, long *) = gCount;
                continue;
            }
#endif
            if( size == SZ_CHAR )
            {
                *va_arg(ap, signed char *) = gCount;
                continue;
            }
            *va_arg(ap, int *) = gCount;
            continue;
        }
#endif

        // The conversion, a string or digits with an optional sign.
        neg = 0;
        len = 0;
        strP = NULL;
        letter = 'a';
#ifdef __C1_LONG
        if( isLong )
        {
            switch( c )
            {
            case 'd':
            case 'i':
                lvalue = va_arg(ap, long);
                if( lvalue < 0 )
                {
                    neg = 1;
                    lvalue = -lvalue;
                }
                len = longDecimal(digits, (unsigned long)lvalue);
                break;
            case 'u':
                len = longDecimal(digits, va_arg(ap, unsigned long));
                break;
            case 'o':
                len = longBitDigits(digits, va_arg(ap, long), 3);
                break;
            case 'X':
                letter = 'A';
                len = longBitDigits(digits, va_arg(ap, long), 4);
                break;
            case 'x':
                len = longBitDigits(digits, va_arg(ap, long), 4);
                break;
            default:
                // An l before any other conversion is ignored.
                isLong = 0;
                break;
            }
        }
        if( !isLong )
        {
#endif
        switch( c )
        {
        case 'd':
        case 'i':
            value = va_arg(ap, int);
#ifdef __C1_PF_C99
            if( size == SZ_CHAR )
            {
                value = (signed char)value;
            }
#endif
            if( value < 0 )
            {
                neg = 1;
                value = -value;
            }
            len = decimalDigits(digits, value);
            break;
        case 'u':
#ifdef __C1_PF_C99
            if( size == SZ_CHAR )
            {
                len = decimalDigits(digits, (unsigned char)va_arg(ap, int));
                break;
            }
#endif
            // Read as an unsigned, all 18 bits, since an int converted by
            // value would make UINT_MAX, -0 as an int, 0.
            len = decimalDigits(digits, va_arg(ap, unsigned));
            break;
        case 'o':
#ifdef __C1_PF_C99
            if( size == SZ_CHAR )
            {
                len = bitDigits(digits, (unsigned char)va_arg(ap, int), 3);
                break;
            }
#endif
            len = bitDigits(digits, va_arg(ap, int), 3);
            break;
        case 'X':
            letter = 'A';
#ifdef __C1_PF_C99
            if( size == SZ_CHAR )
            {
                len = bitDigits(digits, (unsigned char)va_arg(ap, int), 4);
                break;
            }
#endif
            len = bitDigits(digits, va_arg(ap, int), 4);
            break;
        case 'x':
#ifdef __C1_PF_C99
            if( size == SZ_CHAR )
            {
                len = bitDigits(digits, (unsigned char)va_arg(ap, int), 4);
                break;
            }
#endif
            len = bitDigits(digits, va_arg(ap, int), 4);
            break;
        case 'c':
            digits[0] = va_arg(ap, int);
            len = 1;
            zero = 0;
            break;
        case 's':
            strP = va_arg(ap, char *);
            if( !strP )
            {
                strP = "(null)";
            }
            while( strP[len] )
            {
                len++;
            }
            zero = 0;
            break;
        case '%':
            emit('%');
            continue;
        default:
            emit('%');
            emit(c);
            continue;
        }
#ifdef __C1_LONG
        }
#endif

        // The padding, spaces before or after, or zeros after the sign.
        if( left )
        {
            zero = 0;
        }
        if( !zero )
        {
            if( !left )
            {
                pad(' ', (width - (len + neg)));
            }
        }
        if( neg )
        {
            emit('-');
        }
        if( zero )
        {
            pad('0', (width - (len + neg)));
        }
        if( strP )
        {
            for( i = 0; i < len; i++ )
            {
                emit(strP[i]);
            }
        }
        else if( c == 'c' )
        {
            emit(digits[0]);
        }
        else
        {
            for( i = (len - 1); i >= 0; i-- )
            {
                if( digits[i] < 10 )
                {
                    emit(('0' + digits[i]));
                }
                else
                {
                    emit((letter + (digits[i] - 10)));
                }
            }
        }
        if( left )
        {
            pad(' ', (width - (len + neg)));
        }
    }
    return gCount;
}

// Formatted output to the console.
// Returns the count of chars written.
int printf(const char *fmtP, ...)
{
    va_list ap;
    int count;

    va_start(ap, fmtP);
    gBufP = NULL;
    count = format(fmtP, ap);
    va_end(ap);
    return count;
}

// Formatted output into bufP, with a terminating zero.
// Returns the count of chars written, the zero not counted.
int sprintf(char *bufP, const char *fmtP, ...)
{
    va_list ap;
    int count;

    va_start(ap, fmtP);
    gBufP = bufP;
#ifdef __C1_PF_BOUND
    gRoom = ROOM_ANY;
#endif
    count = format(fmtP, ap);
    *gBufP = '\0';
    gBufP = NULL;
    va_end(ap);
    return count;
}

#ifdef __C1_STREAMS
// Formatted output to streamP.
// Returns the count of chars written, or -1 when the stream refused one.
int fprintf(FILE *streamP, const char *fmtP, ...)
{
    va_list ap;
    int count;

    va_start(ap, fmtP);
    gBufP = NULL;
    gFileP = streamP;
    gFailed = 0;
    count = format(fmtP, ap);
    gFileP = NULL;
    va_end(ap);
    return ( gFailed?-1:count );
}

// fprintf with the arguments in ap.
int vfprintf(FILE *streamP, const char *fmtP, va_list ap)
{
    int count;

    gBufP = NULL;
    gFileP = streamP;
    gFailed = 0;
    count = format(fmtP, ap);
    gFileP = NULL;
    return ( gFailed?-1:count );
}
#endif

// printf with the arguments in ap.
int vprintf(const char *fmtP, va_list ap)
{
    gBufP = NULL;
    return format(fmtP, ap);
}

// sprintf with the arguments in ap.
int vsprintf(char *bufP, const char *fmtP, va_list ap)
{
    int count;

    gBufP = bufP;
#ifdef __C1_PF_BOUND
    gRoom = ROOM_ANY;
#endif
    count = format(fmtP, ap);
    *gBufP = '\0';
    gBufP = NULL;
    return count;
}

#ifdef __C1_PF_BOUND
// sprintf into bufP's n chars at most, the terminating zero among them;
// nothing is stored when n is 0, when bufP may be NULL.
// Returns the count of chars the whole output has, stored or not.
int vsnprintf(char *bufP, size_t n, const char *fmtP, va_list ap)
{
    int count;

    gBufP = ( n?bufP:&gSpill );
    gRoom = ( n?(n - 1):0 );
    count = format(fmtP, ap);
    if( n )
    {
        *gBufP = '\0';
    }
    gBufP = NULL;
    return count;
}

// vsnprintf with the arguments after fmtP.
int snprintf(char *bufP, size_t n, const char *fmtP, ...)
{
    va_list ap;
    int count;

    va_start(ap, fmtP);
    count = vsnprintf(bufP, n, fmtP, ap);
    va_end(ap);
    return count;
}
#endif

#else

// A conversion's how, its letter and its flags, as c1 writes them for a
// split call (gen.c's PF_ values must match).
#define PF_CONV 0177        // the conversion's letter
#define PF_LEFT 0200        // -
#define PF_ZERO 0400        // 0
#define PF_PLUS 01000       // +, the floating forms only
#define PF_SPACE 02000      // space, the floating forms only
#define PF_ALT 04000        // #, the floating forms only
#define PF_LONG 010000      // l

static int gDigits[DIGITS]; // the conversion's digits, least significant first

// Starts a split call's output to the console.
void __pf_con(void)
{
    gBufP = NULL;
#ifdef __C1_STREAMS
    gFileP = NULL;
#endif
    gCount = 0;
}

// Starts a split sprintf's output into bufP.
void __pf_buf(char *bufP)
{
    gBufP = bufP;
#ifdef __C1_PF_BOUND
    gRoom = ROOM_ANY;
#endif
    gCount = 0;
}

#ifdef __C1_STREAMS
// Starts a split fprintf's output to streamP.
void __pf_file(FILE *streamP)
{
    gBufP = NULL;
    gFileP = streamP;
    gFailed = 0;
    gCount = 0;
}
#endif

// A run of the format's literal characters.
void __pf_str(const char *textP)
{
    int c;

    while( (c = *textP) != '\0' )
    {
        emit(c);
        textP++;
    }
}

// A converted value to the current sink, strP's len chars, or the char in
// gDigits[0] for %c, or gDigits' len digits after a '-' when neg; padded
// to width with spaces before or after, or zeros after the sign.
static void put(const char *strP, int len, int neg, int how, int width)
{
    int c;
    int left;
    int zero;
    int letter;
    int i;

    c = (how & PF_CONV);
    left = ((how & PF_LEFT) != 0);
    zero = (((how & PF_ZERO) != 0) && !left && (c != 'c') && (c != 's'));
    letter = ( (c == 'X')?'A':'a' );
    if( !zero && !left )
    {
        pad(' ', (width - (len + neg)));
    }
    if( neg )
    {
        emit('-');
    }
    if( zero )
    {
        pad('0', (width - (len + neg)));
    }
    if( strP )
    {
        for( i = 0; i < len; i++ )
        {
            emit(strP[i]);
        }
    }
    else if( c == 'c' )
    {
        emit(gDigits[0]);
    }
    else
    {
        for( i = (len - 1); i >= 0; i-- )
        {
            if( gDigits[i] < 10 )
            {
                emit(('0' + gDigits[i]));
            }
            else
            {
                emit((letter + (gDigits[i] - 10)));
            }
        }
    }
    if( left )
    {
        pad(' ', (width - (len + neg)));
    }
}

// value by %d %i %u %o %x %X or %c, as how says.
void __pf_int(int value, int how, int width)
{
    int c;
    int neg;
    int len;

    c = (how & PF_CONV);
    neg = 0;
    if( (c == 'd') || (c == 'i') )
    {
        if( value < 0 )
        {
            neg = 1;
            value = -value;
        }
        len = decimalDigits(gDigits, value);
    }
    else if( c == 'u' )
    {
        // The argument's 18 bits, as passed, since an int converted by
        // value would make UINT_MAX, -0 as an int, 0.
        len = decimalDigits(gDigits, (unsigned)(__word)value);
    }
    else if( c == 'o' )
    {
        len = bitDigits(gDigits, value, 3);
    }
    else if( c == 'c' )
    {
        gDigits[0] = value;
        len = 1;
    }
    else
    {
        len = bitDigits(gDigits, value, 4);
    }
    put(NULL, len, neg, how, width);
}

// strP by %s, "(null)" for NULL.
void __pf_s(const char *strP, int how, int width)
{
    int len;

    if( !strP )
    {
        strP = "(null)";
    }
    len = 0;
    while( strP[len] )
    {
        len++;
    }
    put(strP, len, 0, how, width);
}

#ifdef __C1_LONG
// value by %ld %li %lu %lo %lx or %lX, as how says.
void __pf_long(long value, int how, int width)
{
    int c;
    int neg;
    int len;

    c = (how & PF_CONV);
    neg = 0;
    if( (c == 'd') || (c == 'i') )
    {
        if( value < 0 )
        {
            neg = 1;
            value = -value;
        }
        len = longDecimal(gDigits, (unsigned long)value);
    }
    else if( c == 'u' )
    {
        // The argument comes as an unsigned long's bits, which its
        // conversion to long kept, so they are read back through a pointer.
        // Converting the long would add 1 to a negative pattern and make
        // all ones, ULONG_MAX, 0.
        len = longDecimal(gDigits, *(unsigned long *)&value);
    }
    else if( c == 'o' )
    {
        len = longBitDigits(gDigits, value, 3);
    }
    else
    {
        len = longBitDigits(gDigits, value, 4);
    }
    put(NULL, len, neg, how, width);
}
#endif

#ifdef __C1_FLOAT
// x by %e %f %g %E or %G, as how says, prec -1 for none.
void __pf_flt(double x, int how, int width, int prec)
{
    fmtFloat((how & PF_CONV), x, prec, ((how & PF_LEFT) != 0), ((how & PF_ZERO) != 0), width,
             ((how & PF_PLUS) != 0), ((how & PF_SPACE) != 0), ((how & PF_ALT) != 0));
}
#endif

// The count of a printf; the count of a sprintf, with its terminating
// zero written; the count of an fprintf, or -1 when the stream refused a
// char.
int __pf_cnt(void)
{
    return gCount;
}

int __pf_sz(void)
{
    *gBufP = '\0';
    return gCount;
}

#ifdef __C1_STREAMS
int __pf_fend(void)
{
    return ( gFailed?-1:gCount );
}
#endif

// Write fmtP to the current sink, which the caller chose, taking the
// arguments from ap.
// Each conversion is read from the format, then written by the entry a
// split call would call for it.
static void format(const char *fmtP, va_list ap)
{
    int c;
    int how;
    int width;
#ifdef __C1_FLOAT
    int prec;
#endif
#ifdef __C1_PF_C99
    int size;
    int value;
#endif

    while( (c = *fmtP) != '\0' )
    {
        fmtP++;
        if( c != '%' )
        {
            emit(c);
            continue;
        }

        // The flags, then the width, from the format or from *.
        // c is the format's char at fmtP, as in the other build's format.
        how = 0;
        width = 0;
        c = *fmtP;
        for( ;; )
        {
            if( c == '-' )
            {
                how = (how | PF_LEFT);
            }
            else if( c == '0' )
            {
                how = (how | PF_ZERO);
            }
#ifdef __C1_FLOAT
            else if( c == '+' )
            {
                how = (how | PF_PLUS);
            }
            else if( c == ' ' )
            {
                how = (how | PF_SPACE);
            }
            else if( c == '#' )
            {
                how = (how | PF_ALT);
            }
#endif
            else
            {
                break;
            }
            fmtP++;
            c = *fmtP;
        }
        if( c == '*' )
        {
            width = va_arg(ap, int);
            fmtP++;
            c = *fmtP;
            if( width < 0 )
            {
                how = (how | PF_LEFT);
                width = -width;
            }
        }
        else
        {
            while( (c >= '0') && (c <= '9') )
            {
                width = ((width * 10) + (c - '0'));
                fmtP++;
                c = *fmtP;
            }
        }
#ifdef __C1_FLOAT
        // The precision, from the format or from *; -1 for none, as a
        // negative * gives.
        prec = -1;
        if( c == '.' )
        {
            fmtP++;
            c = *fmtP;
            prec = 0;
            if( c == '*' )
            {
                prec = va_arg(ap, int);
                fmtP++;
                c = *fmtP;
                if( prec < 0 )
                {
                    prec = -1;
                }
            }
            else
            {
                while( (c >= '0') && (c <= '9') )
                {
                    prec = ((prec * 10) + (c - '0'));
                    fmtP++;
                    c = *fmtP;
                }
            }
        }
        if( c == 'L' )
        {
            fmtP++;
            c = *fmtP;
        }
#endif
#ifdef __C1_PF_C99
        // The length, as the other build's format reads it.
        size = 0;
        if( c == 'h' )
        {
            fmtP++;
            c = *fmtP;
            if( c == 'h' )
            {
                size = SZ_CHAR;
                fmtP++;
                c = *fmtP;
            }
        }
        else if( (c == 'z') || (c == 't') )
        {
            fmtP++;
            c = *fmtP;
        }
#ifdef __C1_LONG
        else if( (c == 'l') || (c == 'j') )
        {
            if( (c == 'l') && (fmtP[1] == 'l') )
            {
                emit('%');
                emit('l');
                emit('l');
                fmtP += 2;
                continue;
            }
            size = SZ_LONG;
            how = (how | PF_LONG);
            fmtP++;
            c = *fmtP;
        }
#endif
#else
        if( c == 'h' )
        {
            fmtP++;
            c = *fmtP;
        }
#ifdef __C1_LONG
        if( c == 'l' )
        {
            how = (how | PF_LONG);
            fmtP++;
            c = *fmtP;
        }
#endif
#endif
        if( c == '\0' )
        {
            break;
        }
        fmtP++;

        switch( c )
        {
#ifdef __C1_FLOAT
        case 'e':
        case 'f':
        case 'g':
        case 'E':
        case 'G':
            __pf_flt(va_arg(ap, double), (how | c), width, prec);
            break;
#endif
#ifdef __C1_PF_C99
        case 'p':
            fmtPtr(va_arg(ap, char *), ((how & PF_LEFT) != 0), width);
            break;
        case 'n':
#ifdef __C1_LONG
            if( size == SZ_LONG )
            {
                *va_arg(ap, long *) = gCount;
                break;
            }
#endif
            if( size == SZ_CHAR )
            {
                *va_arg(ap, signed char *) = gCount;
                break;
            }
            *va_arg(ap, int *) = gCount;
            break;
#endif
        case 'd':
        case 'i':
        case 'u':
        case 'o':
        case 'x':
        case 'X':
#ifdef __C1_LONG
            if( how & PF_LONG )
            {
                __pf_long(va_arg(ap, long), (how | c), width);
                break;
            }
#endif
#ifdef __C1_PF_C99
            if( size == SZ_CHAR )
            {
                // the argument made a char first, signed for %d and %i
                value = va_arg(ap, int);
                if( (c == 'd') || (c == 'i') )
                {
                    value = (signed char)value;
                }
                else
                {
                    value = (unsigned char)value;
                }
                __pf_int(value, (how | c), width);
                break;
            }
#endif
            __pf_int(va_arg(ap, int), (how | c), width);
            break;
        case 'c':
            // An l before any other conversion is ignored.
            __pf_int(va_arg(ap, int), (how | c), width);
            break;
        case 's':
            __pf_s(va_arg(ap, char *), (how | c), width);
            break;
        case '%':
            emit('%');
            break;
        default:
            emit('%');
            emit(c);
            break;
        }
    }
}

// Formatted output to the console.
// Returns the count of chars written.
int printf(const char *fmtP, ...)
{
    va_list ap;

    va_start(ap, fmtP);
    __pf_con();
    format(fmtP, ap);
    va_end(ap);
    return gCount;
}

// Formatted output into bufP, with a terminating zero.
// Returns the count of chars written, the zero not counted.
int sprintf(char *bufP, const char *fmtP, ...)
{
    va_list ap;

    va_start(ap, fmtP);
    __pf_buf(bufP);
    format(fmtP, ap);
    va_end(ap);
    return __pf_sz();
}

#ifdef __C1_STREAMS
// Formatted output to streamP.
// Returns the count of chars written, or -1 when the stream refused one.
int fprintf(FILE *streamP, const char *fmtP, ...)
{
    va_list ap;

    va_start(ap, fmtP);
    __pf_file(streamP);
    format(fmtP, ap);
    va_end(ap);
    return __pf_fend();
}

// fprintf with the arguments in ap.
int vfprintf(FILE *streamP, const char *fmtP, va_list ap)
{
    __pf_file(streamP);
    format(fmtP, ap);
    return __pf_fend();
}
#endif

// printf with the arguments in ap.
int vprintf(const char *fmtP, va_list ap)
{
    __pf_con();
    format(fmtP, ap);
    return gCount;
}

// sprintf with the arguments in ap.
int vsprintf(char *bufP, const char *fmtP, va_list ap)
{
    __pf_buf(bufP);
    format(fmtP, ap);
    return __pf_sz();
}

#ifdef __C1_PF_BOUND
// sprintf into bufP's n chars at most, the terminating zero among them;
// nothing is stored when n is 0, when bufP may be NULL.
// Returns the count of chars the whole output has, stored or not.
int vsnprintf(char *bufP, size_t n, const char *fmtP, va_list ap)
{
    __pf_con();
    gBufP = ( n?bufP:&gSpill );
    gRoom = ( n?(n - 1):0 );
    format(fmtP, ap);
    if( n )
    {
        *gBufP = '\0';
    }
    gBufP = NULL;
    return gCount;
}

// vsnprintf with the arguments after fmtP.
int snprintf(char *bufP, size_t n, const char *fmtP, ...)
{
    va_list ap;
    int count;

    va_start(ap, fmtP);
    count = vsnprintf(bufP, n, fmtP, ap);
    va_end(ap);
    return count;
}
#endif

#endif
