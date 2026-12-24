// printf.c - c1's formatted output.
// printf writes to the console and sprintf into a buffer, through one
// formatter whose sink is chosen by a static pointer rather than a
// function pointer.
// A function pointer would cost each sink a pointer entry and each
// character a call through __args.
// Neither calls the other, so the static frames are safe without recursion.
//
// The conversions are %d %i %u %o %x %X %c %s %%, with a width or * for it
// and the - and 0 flags.
// An h is accepted and ignored, since short is int.
// %o and %x show an int's 18 bits as the machine holds them, so -1 is
// 777776 and 3fffe, and -0 is 777777 and 3ffff.
// Any other conversion is written out as it stands.
// In a program compiled with __C1_PF_PREC, described below, that is all of
// it from its '%' to its letter, flags, width, precision and length
// included.
// Elsewhere it is its '%' and its letter, the rest of the spec lost.
//
// With an l, %ld %li %lu %lo %lx %lX take a long or an unsigned long, %lo
// and %lx showing its 36 bits as stored.
// An l before any other conversion is ignored.
// They are compiled only when the program uses a long, __C1_LONG in
// devices.c, so a program without one pays nothing for them.
// In such a program %ld is written out as it stands.
//
// fprintf, with the stream layer, __C1_STREAMS in devices.c, is a third
// sink, a stream written through fputc.
// A program that names no stream function has a formatter without it.
//
// %e %f %g %E %G take a double, or with an L a long double, which is the
// same.
// They take a precision, .N or .*, 6 when none, and the +, space and #
// flags besides - and 0.
// They are compiled only when the program uses a floating type,
// __C1_FLOAT in devices.c, as the long conversions are.
//
// On %d and %i, and with an l their long forms, + writes a '+' before a
// value not negative and a space a blank, + winning when both are given.
// # writes a 0 before %o's digits when they do not begin with one, and 0x
// or 0X before a nonzero %x or %X.
// The 0 flag's zeros go after them, and the other conversions ignore the
// three.
// That is compiled only when one of the program's string literals holds
// one of the three on a conversion other than the floating ones, so a
// program with none pays nothing.
// The define is __C1_PF_FLAGS, set by pfsplit.c's pfFormatsFlags.
// Without it the three are read only in a program with a floating type,
// and ignored on the other conversions there.
// Elsewhere the flag is taken as the conversion, an unknown one.
//
// A precision on %s is the most chars written, the string read no
// further.
// NULL is "(null)" by a precision of 6 or more, else nothing, as glibc
// writes it.
// On %d %i %u %o %x %X, and with an l their long forms, a precision is the
// least digits, 0 by a precision of 0 writes none, and the 0 flag is
// ignored.
// On %c a precision is ignored.
// That is compiled only when one of the program's string literals holds a
// precision on a conversion other than the floating ones, so a program
// with none pays nothing.
// The define is __C1_PF_PREC, set by pfsplit.c's pfFormatsPrec.
// Without it a precision is read only in a program with a floating type,
// and ignored on the other conversions there.
// Elsewhere its '.' is taken as the conversion, an unknown one.
// Each floating digit is the exact binary value rounded at the last place
// written, half away from zero, by fconv.am1's decimal conversions.
// These give R = |x| 10^k rounded, k the places after the point, in
// five-digit groups.
// k is held to 900, and to 35 - e for x below 2^e, below which every place
// of the binary value is 0.
// The places past k are written as 0, which only the 900 changes.
//
// When c1 splits a call whose format is a string literal, it defines
// __C1_PF_ENTRIES.
// The call becomes calls of the __pf_ entries below, the format read at
// compile time.
// format, for the calls kept, reads its format and calls the same entries,
// so both give the same characters and count.
// Without the define, format writes each conversion itself.
//
// C99's length modifiers hh, z, j and t, %p and %n are compiled only when
// one of the program's string literals holds such a conversion, so a
// program with none pays nothing for them.
// The define is __C1_PF_C99, set by pfsplit.c's pfFormatsC99.
// hh converts the argument to a signed char for %d and %i and to an
// unsigned char for the others, as C's (signed char) and (unsigned char)
// do here, ones' complement in 9 bits.
// 300 by %hhd is thus -211, and -1 by %hhx is 1ff.
// z and t are a word, int or unsigned, and j is l, intmax_t being long.
// ll is written out as it stands, long long not being built.
// %p prints the pointer's word address in six octal digits, then +1 when
// it names the word's low half.
// %n stores the count so far.
//
// snprintf and vsnprintf bound the buffer, the chars past n - 1 counted,
// not stored.
// That is __C1_PF_BOUND, compiled when the program names either.
// In a program that names freopen, __C1_FREOPEN, the console sink is
// stdout, wherever it was reopened.
// Under __C1_NO_CONSOLE there is no console sink, so sprintf and fprintf
// link no console, and c1 refuses a program that reaches printf.
//
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.
// 16-Dec-2026 claude - comments cleaned for the release.
// 23-Dec-2026 claude - #pragma console(none), under __C1_NO_CONSOLE.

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

#ifdef __C1_OPT_SPEED
// At -O alone a string or a run of the format's text goes as one run.
// At the default and -Os it goes a char at a time by emit.
int __c1_conputs(const char *sP, int n);    // stdio.c's, the console's runs
#define RUN_ANY 0377777     // a run that only its NUL ends, the largest int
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

// Writes one character to the current sink.
PF_STATIC void
emit(int c)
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
#ifndef __C1_NO_CONSOLE
    else
    {
#ifdef __C1_FREOPEN
        fputc(c, stdout);
#else
        putchar(c);
#endif
    }
#endif
    gCount++;
}

// Writes up to n chars of sP to the current sink, stopping before a NUL.
// Returns the chars taken.
// Notes:
// - The sink is tested once a run, not once a char.
// - The console takes the run by stdio.c's block write, __c1_conputs, and
//   sprintf's buffer by a copy on locals.
// - A stream, or stdout under freopen, takes it a char at a time by emit.
#ifdef __C1_OPT_SPEED
static int
emitRun(const char *sP, int n)
{
char *bufP;
int i;
int c;
#ifdef __C1_PF_BOUND
unsigned room;
#endif

    i = 0;
    bufP = gBufP;
    if( bufP )
    {
#ifdef __C1_PF_BOUND
        room = gRoom;
        while( (i != n) && ((c = sP[i]) != '\0') )
        {
            if( room )
            {
                *bufP = c;
                bufP++;
                room--;
            }
            i++;
        }
        gRoom = room;
#else
        while( (i != n) && ((c = sP[i]) != '\0') )
        {
            *bufP = c;
            bufP++;
            i++;
        }
#endif
        gBufP = bufP;
        gCount = (gCount + i);
        return i;
    }
#if defined(__C1_FREOPEN) || defined(__C1_NO_CONSOLE)
    // stdout may be a file, so its chars go as emit sends them.
    // With no console the sink left is a stream, which emit also sends to.
    while( (i != n) && ((c = sP[i]) != '\0') )
    {
        emit(c);
        i++;
    }
#else
#ifdef __C1_STREAMS
    if( gFileP )
    {
        while( (i != n) && ((c = sP[i]) != '\0') )
        {
            emit(c);
            i++;
        }
        return i;
    }
#endif
    i = __c1_conputs(sP, n);
    gCount = (gCount + i);
#endif
    return i;
}
#endif

// Writes n copies of c, nothing when n is 0 or less.
static void
pad(int c, int n)
{
    while( n > 0 )
    {
        emit(c);
        n--;
    }
}

// Puts the decimal digits of u into digitsP, least significant first.
// Returns their count, at least 1.
static int
decimalDigits(int *digitsP, unsigned u)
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

// Puts the 18 bits of raw as octal (shift 3) or hexadecimal (shift 4)
// digits into digitsP, least significant first, leading zeros dropped.
// Returns the count, at least 1.
static int
bitDigits(int *digitsP, int raw, int shift)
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
// Writes the pointer pP by %p, its word address in six octal digits, then
// +1 when it is a byte address of a word's low half.
// It is padded to width with spaces before, or after when left.
static void
fmtPtr(const char *pP, int left, int width)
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

// Puts the decimal digits of u into digitsP, least significant first, five
// at a time.
// Returns their count, at least 1.
static int
longDecimal(int *digitsP, unsigned long u)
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

// Puts a long's 36 bits as octal (shift 3, 12 digits) or hexadecimal
// (shift 4, 9 digits) into digitsP, least significant first, leading zeros
// dropped.
// Returns the count, at least 1.
static int
longBitDigits(int *digitsP, long raw, int shift)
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
// __c1_fcvexp gives X with 10^X <= |*xP| < 10^(X+1).
// __c1_fcvrnd makes R = |*xP| 10^k rounded, kept in the run-time.
// __c1_fcvchk gives R's next five digits, the lowest first, or -1 once R
// is used up.
int __c1_fcvexp(double *xP);
int __c1_fcvrnd(double *xP, int k);
int __c1_fcvchk(void);

#define CHUNKS 140          // R's five-digit groups, at most 2176 bits
#define PLACES_MAX 900

static int gChunks[CHUNKS]; // R's groups, the lowest first
static int gDigN;           // R's digits, 0 for 0
static int gZeros;          // the places below R's, every one 0

// Makes R = |*xP| 10^p rounded half away from zero, *xP >= 0, as R' 10^(p-k).
// R' is |*xP| 10^k rounded, k being p held to PLACES_MAX and to 35 - e for
// *xP below 2^e, past which the binary value has no place that is not 0.
static void
roundAt(double *xP, int p)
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

// Returns the digit at place j of R 10^gZeros, place 0 the units, or 0
// past its top.
// A group is below 100000, within an int.
static int
digitAt(int j)
{
    j = (j - gZeros);
    if( (j < 0) || (j >= gDigN) )
    {
        return 0;
    }
    return ((gChunks[j / 5] / gPow10[j % 5]) % 10);
}

// Writes x by %e, %f or %g to the current sink, with its flags, width and
// precision, -1 for none.
// A c of E or G writes in upper case.
static void
fmtFloat(int c, double x, int prec, int left, int zero, int width, int plus, int space, int alt)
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
    // it.
    // %e is R's top prec + 1 places for X - prec, X one more when R carried
    // to a place more.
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

#ifdef __C1_PF_FLAGS
// The chars a conversion writes before its zeros, by prefix.
// They are ints, since a char stored through a pointer is a call.
static int gPre[2];

// Puts in gPre the chars a conversion c writes before its zeros.
// Returns the count.
// Notes:
// - neg gives a '-', else on %d and %i plus gives a '+' and space a blank.
// - By alt, %o gets a '0' when the digits written do not begin with one,
//   and %x and %X a 0x or 0X when the value is not 0 (C89 7.9.6.1).
// - The digits are digitsP's len, the most significant last, after zeros
//   zeros of a precision.
// - The other conversions write only the '-'.
static int
prefix(int c, int neg, int plus, int space, int alt, const int *digitsP, int len, int zeros)
{
    if( neg )
    {
        gPre[0] = '-';
        return 1;
    }
    if( (c == 'd') || (c == 'i') )
    {
        if( plus || space )
        {
            gPre[0] = ( plus?'+':' ' );
            return 1;
        }
        return 0;
    }
    if( !alt )
    {
        return 0;
    }
    if( c == 'o' )
    {
        // A precision's zeros, or a top digit of 0, which only 0 has, are
        // the 0 already.
        // A precision of 0 on 0 writes no digit, so it takes the 0.
        if( (zeros == 0) && ((len == 0) || (digitsP[len - 1] != 0)) )
        {
            gPre[0] = '0';
            return 1;
        }
        return 0;
    }
    if( ((c == 'x') || (c == 'X')) && (len > 0) && ((len > 1) || (digitsP[0] != 0)) )
    {
        gPre[0] = '0';
        gPre[1] = c;
        return 2;
    }
    return 0;
}
#endif

#ifdef __C1_PF_PREC
// Writes an unknown conversion as it stands, its '%', then the chars from
// specP, just past the '%', to endP, just past its letter.
// Without __C1_PF_PREC the format writes only the '%' and the letter.
static void
asItStands(const char *specP, const char *endP)
{
    emit('%');
    while( specP != endP )
    {
        emit(*specP);
        specP++;
    }
}
#endif

#ifndef __C1_PF_ENTRIES
// Writes fmtP to the current sink, taking the arguments from ap.
// Returns the count of chars written.
static int
format(const char *fmtP, va_list ap)
{
int digits[DIGITS];
const char *strP;
#ifdef __C1_OPT_SPEED
const char *runP;
#endif
#ifdef __C1_PF_PREC
const char *specP;
#endif
int c;
int left;
int zero;
int width;
int neg;                    // a '-', or under __C1_PF_FLAGS gPre's count
int len;
int letter;
int value;
int i;
#ifdef __C1_LONG
int isLong;
long lvalue;
#endif
#if defined(__C1_FLOAT) || defined(__C1_PF_FLAGS)
int plus;
int space;
int alt;
#endif
#if defined(__C1_FLOAT) || defined(__C1_PF_PREC)
int prec;
#endif
#ifdef __C1_PF_PREC
int zeros;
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
#ifdef __C1_OPT_SPEED
            // The format's text up to the next '%' goes as one run.
            runP = (fmtP - 1);
            while( ((c = *fmtP) != '\0') && (c != '%') )
            {
                fmtP++;
            }
            emitRun(runP, (int)(fmtP - runP));
#else
            emit(c);
#endif
            continue;
        }
#ifdef __C1_PF_PREC
        specP = fmtP;
#endif

        // The flags, then the width, from the format or from *.
        // c is the format's char at fmtP from here to the conversion,
        // loaded once after each step, since a char through a pointer is a
        // call.
        left = 0;
        zero = 0;
        width = 0;
        c = *fmtP;
#if defined(__C1_FLOAT) || defined(__C1_PF_FLAGS)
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
#if defined(__C1_FLOAT) || defined(__C1_PF_PREC)
        // The precision, from the format or from *, -1 for none, as a
        // negative * gives.
        // Without __C1_PF_PREC only the floating forms use it.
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
#endif
#ifdef __C1_FLOAT
        if( c == 'L' )
        {
            fmtP++;
            c = *fmtP;
        }
#endif
#ifdef __C1_PF_C99
        // The length, hh a char, h a short, which is an int, z and t a
        // word, and with a long l and j.
        // ll is written out as it stands.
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
#ifdef __C1_PF_PREC
                fmtP += 2;
                asItStands(specP, fmtP);
#else
                emit('%');
                emit('l');
                emit('l');
                fmtP += 2;
#endif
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
#ifdef __C1_PF_PREC
            // At most prec chars, the string read no further, so an array
            // needs no '\0' within them.
            // NULL is "(null)" where it fits, else nothing, as glibc writes
            // it.
            if( !strP )
            {
                strP = ( ((prec >= 0) && (prec < 6))?"":"(null)" );
            }
#ifdef __C1_OPT_SPEED
            // With no width nothing is padded, so the string goes as it is
            // read, to its NUL or its precision, not counted first.
            if( width == 0 )
            {
                len = ( (prec >= 0)?prec:RUN_ANY );
            }
            else
            {
                while( strP[len] && (len != prec) )
                {
                    len++;
                }
            }
#else
            while( strP[len] && (len != prec) )
            {
                len++;
            }
#endif
#else
            if( !strP )
            {
                strP = "(null)";
            }
#ifdef __C1_OPT_SPEED
            // With no width nothing is padded, so the string goes as it is
            // read, not counted first.
            if( width == 0 )
            {
                len = RUN_ANY;
            }
            else
            {
                while( strP[len] )
                {
                    len++;
                }
            }
#else
            while( strP[len] )
            {
                len++;
            }
#endif
#endif
            zero = 0;
            break;
        case '%':
            emit('%');
            continue;
        default:
#ifdef __C1_PF_PREC
            asItStands(specP, fmtP);
#else
            emit('%');
            emit(c);
#endif
            continue;
        }
#ifdef __C1_LONG
        }
#endif

#ifdef __C1_PF_PREC
        // A precision on an integer gives at least prec digits, which are
        // zeros taken out of the width, none for 0 by a precision of 0,
        // and the 0 flag ignored.
        zeros = 0;
        if( (prec >= 0) && !strP && (c != 'c') )
        {
            zero = 0;
            if( (prec == 0) && (len == 1) && (digits[0] == 0) )
            {
                len = 0;
            }
            if( prec > len )
            {
                zeros = (prec - len);
                width = (width - zeros);
            }
        }
#endif
#ifdef __C1_PF_FLAGS
        // The sign or prefix before the zeros, counted as the '-' was.
#ifdef __C1_PF_PREC
        neg = prefix(c, neg, plus, space, alt, digits, len, zeros);
#else
        neg = prefix(c, neg, plus, space, alt, digits, len, 0);
#endif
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
#ifdef __C1_PF_FLAGS
        for( i = 0; i < neg; i++ )
        {
            emit(gPre[i]);
        }
#else
        if( neg )
        {
            emit('-');
        }
#endif
        if( zero )
        {
            pad('0', (width - (len + neg)));
        }
#ifdef __C1_PF_PREC
        pad('0', zeros);
#endif
        if( strP )
        {
#ifdef __C1_OPT_SPEED
            emitRun(strP, len);
#else
            for( i = 0; i < len; i++ )
            {
                emit(strP[i]);
            }
#endif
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

// Writes formatted output to the console.
// Returns the count of chars written.
int
printf(const char *fmtP, ...)
{
va_list ap;
int count;

    va_start(ap, fmtP);
    gBufP = NULL;
    count = format(fmtP, ap);
    va_end(ap);
    return count;
}

// Writes formatted output into bufP, with a terminating zero.
// Returns the count of chars written, the zero not counted.
int
sprintf(char *bufP, const char *fmtP, ...)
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
// Writes formatted output to streamP.
// Returns the count of chars written, or -1 when the stream refused one.
int
fprintf(FILE *streamP, const char *fmtP, ...)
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

// Works as fprintf, with the arguments in ap.
int
vfprintf(FILE *streamP, const char *fmtP, va_list ap)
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

// Works as printf, with the arguments in ap.
int
vprintf(const char *fmtP, va_list ap)
{
    gBufP = NULL;
    return format(fmtP, ap);
}

// Works as sprintf, with the arguments in ap.
int
vsprintf(char *bufP, const char *fmtP, va_list ap)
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
// Works as sprintf into bufP's n chars at most, the terminating zero among
// them, storing nothing when n is 0, when bufP may be NULL.
// Returns the count of chars the whole output has, stored or not.
int
vsnprintf(char *bufP, size_t n, const char *fmtP, va_list ap)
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

// Works as vsnprintf, with the arguments after fmtP.
int
snprintf(char *bufP, size_t n, const char *fmtP, ...)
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
// split call.
// gen.c's PF_ values must match.
#define PF_CONV 0177        // the conversion's letter
#define PF_LEFT 0200        // -
#define PF_ZERO 0400        // 0
#define PF_PLUS 01000       // +, the integers' under __C1_PF_FLAGS
#define PF_SPACE 02000      // space, likewise
#define PF_ALT 04000        // #, likewise
#define PF_LONG 010000      // l

static int gDigits[DIGITS]; // the conversion's digits, least significant first
#ifdef __C1_PF_PREC
// The precision of the conversion being written, -1 for none.
// Only __pf_sp, __pf_ip and __pf_lp set it, each putting -1 back, so the
// entries without a precision keep their three arguments.
static int gPrec = -1;
#endif

// Starts a split call's output to the console.
void
__pf_con(void)
{
    gBufP = NULL;
#ifdef __C1_STREAMS
    gFileP = NULL;
#endif
    gCount = 0;
}

// Starts a split sprintf's output into bufP.
void
__pf_buf(char *bufP)
{
    gBufP = bufP;
#ifdef __C1_PF_BOUND
    gRoom = ROOM_ANY;
#endif
    gCount = 0;
}

#ifdef __C1_STREAMS
// Starts a split fprintf's output to streamP.
void
__pf_file(FILE *streamP)
{
    gBufP = NULL;
    gFileP = streamP;
    gFailed = 0;
    gCount = 0;
}
#endif

// Writes a run of the format's literal characters.
void
__pf_str(const char *textP)
{
#ifdef __C1_OPT_SPEED
    emitRun(textP, RUN_ANY);
#else
int c;

    while( (c = *textP) != '\0' )
    {
        emit(c);
        textP++;
    }
#endif
}

// Writes a converted value to the current sink, strP's len chars, the char
// in gDigits[0] for %c, or gDigits' len digits after a '-' when neg.
// Under __C1_PF_FLAGS the sign or prefix how's flags give comes first.
// Notes:
// - The value is padded to width with spaces before or after, or zeros
//   after the sign.
static void
put(const char *strP, int len, int neg, int how, int width)
{
int c;
int left;
int zero;
int letter;
int i;
#ifdef __C1_PF_PREC
int zeros;
#endif

    c = (how & PF_CONV);
    left = ((how & PF_LEFT) != 0);
    zero = (((how & PF_ZERO) != 0) && !left && (c != 'c') && (c != 's'));
    letter = ( (c == 'X')?'A':'a' );
#ifdef __C1_PF_PREC
    // A precision on an integer, as the other build's format writes it.
    zeros = 0;
    if( (gPrec >= 0) && !strP && (c != 'c') )
    {
        zero = 0;
        if( (gPrec == 0) && (len == 1) && (gDigits[0] == 0) )
        {
            len = 0;
        }
        if( gPrec > len )
        {
            zeros = (gPrec - len);
            width = (width - zeros);
        }
    }
#endif
#ifdef __C1_PF_FLAGS
    // The sign or prefix before the zeros, counted as the '-' was.
#ifdef __C1_PF_PREC
    neg = prefix(c, neg, ((how & PF_PLUS) != 0), ((how & PF_SPACE) != 0), ((how & PF_ALT) != 0), gDigits, len,
                 zeros);
#else
    neg = prefix(c, neg, ((how & PF_PLUS) != 0), ((how & PF_SPACE) != 0), ((how & PF_ALT) != 0), gDigits, len, 0);
#endif
#endif
    if( !zero && !left )
    {
        pad(' ', (width - (len + neg)));
    }
#ifdef __C1_PF_FLAGS
    for( i = 0; i < neg; i++ )
    {
        emit(gPre[i]);
    }
#else
    if( neg )
    {
        emit('-');
    }
#endif
    if( zero )
    {
        pad('0', (width - (len + neg)));
    }
#ifdef __C1_PF_PREC
    pad('0', zeros);
#endif
    if( strP )
    {
#ifdef __C1_OPT_SPEED
        emitRun(strP, len);
#else
        for( i = 0; i < len; i++ )
        {
            emit(strP[i]);
        }
#endif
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

// Writes value by %d %i %u %o %x %X or %c, as how says.
void
__pf_int(int value, int how, int width)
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

// Writes strP by %s, "(null)" for NULL.
void
__pf_s(const char *strP, int how, int width)
{
int len;

#ifdef __C1_PF_PREC
    // At most gPrec chars, the string read no further.
    // NULL is "(null)" where it fits, else nothing, as glibc writes it.
    if( !strP )
    {
        strP = ( ((gPrec >= 0) && (gPrec < 6))?"":"(null)" );
    }
#ifdef __C1_OPT_SPEED
    // With no width nothing is padded, so the string goes as it is read,
    // to its NUL or its precision, not counted first.
    if( width == 0 )
    {
        len = ( (gPrec >= 0)?gPrec:RUN_ANY );
    }
    else
    {
        len = 0;
        while( strP[len] && (len != gPrec) )
        {
            len++;
        }
    }
#else
    len = 0;
    while( strP[len] && (len != gPrec) )
    {
        len++;
    }
#endif
#else
    if( !strP )
    {
        strP = "(null)";
    }
#ifdef __C1_OPT_SPEED
    // With no width nothing is padded, so the string goes as it is read,
    // not counted first.
    if( width == 0 )
    {
        len = RUN_ANY;
    }
    else
    {
        len = 0;
        while( strP[len] )
        {
            len++;
        }
    }
#else
    len = 0;
    while( strP[len] )
    {
        len++;
    }
#endif
#endif
    put(strP, len, 0, how, width);
}

#ifdef __C1_PF_PREC
// Writes strP by %s with a precision of prec, -1 for none.
void
__pf_sp(const char *strP, int how, int width, int prec)
{
    gPrec = prec;
    __pf_s(strP, how, width);
    gPrec = -1;
}

// Writes value by %d %i %u %o %x %X with a precision of prec, -1 for none.
void
__pf_ip(int value, int how, int width, int prec)
{
    gPrec = prec;
    __pf_int(value, how, width);
    gPrec = -1;
}
#endif

#ifdef __C1_LONG
// Writes value by %ld %li %lu %lo %lx or %lX, as how says.
void
__pf_long(long value, int how, int width)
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

#ifdef __C1_PF_PREC
// Writes value by %ld %li %lu %lo %lx or %lX with a precision of prec, -1
// for none.
void
__pf_lp(long value, int how, int width, int prec)
{
    gPrec = prec;
    __pf_long(value, how, width);
    gPrec = -1;
}
#endif
#endif

#ifdef __C1_FLOAT
// Writes x by %e %f %g %E or %G, as how says, prec -1 for none.
void
__pf_flt(double x, int how, int width, int prec)
{
    fmtFloat((how & PF_CONV), x, prec, ((how & PF_LEFT) != 0), ((how & PF_ZERO) != 0), width,
             ((how & PF_PLUS) != 0), ((how & PF_SPACE) != 0), ((how & PF_ALT) != 0));
}
#endif

// Returns the count of a split printf.
int
__pf_cnt(void)
{
    return gCount;
}

// Writes a split sprintf's terminating zero and returns its count.
int
__pf_sz(void)
{
    *gBufP = '\0';
    return gCount;
}

#ifdef __C1_STREAMS
// Returns the count of a split fprintf, or -1 when the stream refused a
// char.
int
__pf_fend(void)
{
    return ( gFailed?-1:gCount );
}
#endif

// Writes fmtP to the sink the caller chose, taking the arguments from ap.
// Each conversion is read from the format, then written by the entry a
// split call would call for it.
static void
format(const char *fmtP, va_list ap)
{
#ifdef __C1_PF_PREC
const char *specP;
#endif
#ifdef __C1_OPT_SPEED
const char *runP;
#endif
int c;
int how;
int width;
#if defined(__C1_FLOAT) || defined(__C1_PF_PREC)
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
#ifdef __C1_OPT_SPEED
            // The format's text up to the next '%' goes as one run.
            runP = (fmtP - 1);
            while( ((c = *fmtP) != '\0') && (c != '%') )
            {
                fmtP++;
            }
            emitRun(runP, (int)(fmtP - runP));
#else
            emit(c);
#endif
            continue;
        }
#ifdef __C1_PF_PREC
        specP = fmtP;
#endif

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
#if defined(__C1_FLOAT) || defined(__C1_PF_FLAGS)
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
#if defined(__C1_FLOAT) || defined(__C1_PF_PREC)
        // The precision, from the format or from *, -1 for none, as a
        // negative * gives.
        // Without __C1_PF_PREC only the floating forms use it.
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
#endif
#ifdef __C1_FLOAT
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
#ifdef __C1_PF_PREC
                fmtP += 2;
                asItStands(specP, fmtP);
#else
                emit('%');
                emit('l');
                emit('l');
                fmtP += 2;
#endif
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

#ifdef __C1_PF_PREC
        // The precision for the entry, as __pf_sp, __pf_ip and __pf_lp
        // give it to a split call's.
        // It is put back after the conversion.
        gPrec = prec;
#endif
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
                // The argument is made a char first, signed for %d and %i.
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
#ifdef __C1_PF_PREC
            asItStands(specP, fmtP);
#else
            emit('%');
            emit(c);
#endif
            break;
        }
#ifdef __C1_PF_PREC
        gPrec = -1;
#endif
    }
}

// Writes formatted output to the console.
// Returns the count of chars written.
int
printf(const char *fmtP, ...)
{
va_list ap;

    va_start(ap, fmtP);
    __pf_con();
    format(fmtP, ap);
    va_end(ap);
    return gCount;
}

// Writes formatted output into bufP, with a terminating zero.
// Returns the count of chars written, the zero not counted.
int
sprintf(char *bufP, const char *fmtP, ...)
{
va_list ap;

    va_start(ap, fmtP);
    __pf_buf(bufP);
    format(fmtP, ap);
    va_end(ap);
    return __pf_sz();
}

#ifdef __C1_STREAMS
// Writes formatted output to streamP.
// Returns the count of chars written, or -1 when the stream refused one.
int
fprintf(FILE *streamP, const char *fmtP, ...)
{
va_list ap;

    va_start(ap, fmtP);
    __pf_file(streamP);
    format(fmtP, ap);
    va_end(ap);
    return __pf_fend();
}

// Works as fprintf, with the arguments in ap.
int
vfprintf(FILE *streamP, const char *fmtP, va_list ap)
{
    __pf_file(streamP);
    format(fmtP, ap);
    return __pf_fend();
}
#endif

// Works as printf, with the arguments in ap.
int
vprintf(const char *fmtP, va_list ap)
{
    __pf_con();
    format(fmtP, ap);
    return gCount;
}

// Works as sprintf, with the arguments in ap.
int
vsprintf(char *bufP, const char *fmtP, va_list ap)
{
    __pf_buf(bufP);
    format(fmtP, ap);
    return __pf_sz();
}

#ifdef __C1_PF_BOUND
// Works as sprintf into bufP's n chars at most, the terminating zero among
// them, storing nothing when n is 0, when bufP may be NULL.
// Returns the count of chars the whole output has, stored or not.
int
vsnprintf(char *bufP, size_t n, const char *fmtP, va_list ap)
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

// Works as vsnprintf, with the arguments after fmtP.
int
snprintf(char *bufP, size_t n, const char *fmtP, ...)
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
