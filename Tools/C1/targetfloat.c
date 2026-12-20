// targetfloat.c - floating constants and their folding, bit for bit as the
// run-time's floating package computes them.
//
// A floating constant's TaBits are a double's three words, word 0 in bits
// 53 to 36.
// Word 0 is the exponent e, ones' complement.
// Word 1 is the sign, then M's top 17 bits, and word 2 is M's low 18 bits.
// The value is M * 2^(e - 35), with 2^34 <= M < 2^35.
// Zero is all zero, never -0.
// A float-typed constant has the same form with M's low 8 bits zero, since
// a float is a storage format.
// taFloatWords packs it into its two words only when it is stored.
//
// Every result is the exact one rounded once, half away from zero.
// Past the type's top it is the largest value with the sign, with
// TA_OVERFLOW.
// Below the type's bottom it is zero, with TA_UNDERFLOW for literals only.

#include <stdlib.h>
#include <string.h>

#include "diag.h"
#include "targetarith.h"

#define W18 0777777ULL
#define M35_TOP (1ULL << 34)
#define M35_LIM (1ULL << 35)

typedef unsigned __int128 U128;

// A floating format, its significant bits and exponent range.
typedef struct FFormat
{
    int bits;
    int emin;
    int emax;
} FFormat;

static const FFormat gDouble = { 35, -2048, 2047 };
static const FFormat gFloat = { 27, -255, 255 };

// An unpacked value, s the sign, e the exponent and m the magnitude, with
// 2^34 <= m < 2^35.
// m is 0 for zero.
typedef struct FVal
{
    int s;
    int e;
    unsigned long long m;
} FVal;

// Returns the format of a floating kind, float's for TA_F27, else double's.
static const FFormat *
formatOf(TaKind kind)
{
    return ( (kind == TA_F27)?&gFloat:&gDouble );
}

// Returns a constant's words unpacked.
static FVal
unpackBits(TaBits bits)
{
FVal v;
unsigned long long w0;
unsigned long long w1;
unsigned long long w2;

    w0 = ((bits >> 36) & W18);
    w1 = ((bits >> 18) & W18);
    w2 = (bits & W18);
    v.m = (((w1 & 0377777ULL) << 18) | w2);
    if( v.m == 0 )
    {
        v.s = 0;
        v.e = 0;
        return v;
    }
    v.s = (int)(w1 >> 17);
    v.e = (w0 & 0400000ULL)?-(int)(w0 ^ W18):(int)w0;
    return v;
}

// Returns an unpacked value packed into a constant's words.
static TaBits
packBits(FVal v)
{
unsigned long long w0;
unsigned long long w1;

    if( v.m == 0 )
    {
        return 0;
    }
    w0 = (v.e >= 0)?(unsigned long long)v.e:((~(unsigned long long)(-v.e)) & W18);
    w1 = (((unsigned long long)v.s << 17) | (v.m >> 18));
    return ( (w0 << 36) | (w1 << 18) | (v.m & W18) );
}

// Returns the largest value of the format, with sign s.
static FVal
largest(const FFormat *fP, int s)
{
FVal v;

    v.s = s;
    v.e = fP->emax;
    v.m = (((1ULL << fP->bits) - 1) << (35 - fP->bits));
    return v;
}

// Returns the number of bits in n, up to its highest one.
static int
bitLength(U128 n)
{
int b;

    b = 0;
    while( n )
    {
        n >>= 1;
        b++;
    }
    return b;
}

// Returns n * 2^z with sign s, n > 0, rounded to the format's bits half away
// from zero.
// The exponent is not checked against the range.
static FVal
roundTo(int s, U128 n, int z, const FFormat *fP)
{
FVal v;
int b;
int k;
U128 m;

    b = bitLength(n);
    if( b <= fP->bits )
    {
        m = (n << (fP->bits - b));
    }
    else
    {
        k = (b - fP->bits);
        m = (n >> k);
        if( (n >> (k - 1)) & 1 )
        {
            m++;
            if( m == ((U128)1 << fP->bits) )
            {
                m = ((U128)1 << (fP->bits - 1));
                b++;
            }
        }
    }
    v.s = s;
    v.e = (b + z);
    v.m = ((unsigned long long)m << (35 - fP->bits));
    return v;
}

// Returns roundTo's value checked against the range.
// Past the top it is the largest value, with TA_OVERFLOW, and below the
// bottom it is zero.
static FVal
finish(int s, U128 n, int z, const FFormat *fP, TaStatus *statusP)
{
FVal v;

    v = roundTo(s, n, z, fP);
    if( v.e > fP->emax )
    {
        *statusP = TA_OVERFLOW;
        return largest(fP, s);
    }
    if( v.e < fP->emin )
    {
        v.s = 0;
        v.e = 0;
        v.m = 0;
    }
    return v;
}

// Returns nonzero when the constant is zero.
int
taFloatIsZero(TaBits bits)
{
    return ( unpackBits(bits).m == 0 );
}

// Returns -1, 0 or 1 as a is below, equal to or above b.
int
taFloatCompare(TaBits a, TaBits b)
{
FVal x;
FVal y;
int sx;
int sy;
int c;

    x = unpackBits(a);
    y = unpackBits(b);
    sx = (x.m == 0)?0:(x.s?-1:1);
    sy = (y.m == 0)?0:(y.s?-1:1);
    if( sx != sy )
    {
        return ( (sx < sy)?-1:1 );
    }
    if( sx == 0 )
    {
        return 0;
    }
    // Same sign, so compare the magnitudes, then flip for negatives.
    if( x.e != y.e )
    {
        c = (x.e < y.e)?-1:1;
    }
    else
    {
        c = (x.m < y.m)?-1:((x.m > y.m)?1:0);
    }
    return ( (sx < 0)?-c:c );
}

// Returns -a, zero staying zero.
TaBits
taFloatNeg(TaBits a)
{
FVal v;

    v = unpackBits(a);
    if( v.m != 0 )
    {
        v.s = (1 - v.s);
    }
    return packBits(v);
}

// Returns a op b for TA_ADD, TA_SUB, TA_MUL and TA_DIV at double's 35 bits.
// A division by zero gives TA_DIVZERO and the largest value with the
// dividend's sign, or zero for 0 / 0.
TaBits
taFloatBinary(TaOp op, TaBits a, TaBits b, TaStatus *statusP)
{
FVal x;
FVal y;
FVal t;
int d;
U128 n;
U128 q;
U128 r;

    *statusP = TA_OK;
    x = unpackBits(a);
    y = unpackBits(b);
    if( op == TA_SUB )
    {
        if( y.m != 0 )
        {
            y.s = (1 - y.s);
        }
        op = TA_ADD;
    }
    switch( op )
    {
    case TA_ADD:
        if( y.m == 0 )
        {
            return packBits(x);
        }
        if( x.m == 0 )
        {
            return packBits(y);
        }
        if( (x.e < y.e) || ((x.e == y.e) && (x.m < y.m)) )
        {
            t = x;
            x = y;
            y = t;
        }
        d = (x.e - y.e);
        if( d >= 37 )
        {
            return packBits(x);
        }
        n = ((U128)x.m << d);
        n = (x.s == y.s)?(n + y.m):(n - y.m);
        if( n == 0 )
        {
            return 0;
        }
        return packBits(finish(x.s, n, y.e - 35, &gDouble, statusP));
    case TA_MUL:
        if( (x.m == 0) || (y.m == 0) )
        {
            return 0;
        }
        return packBits(finish(x.s ^ y.s, (U128)x.m * y.m, (x.e + y.e) - 70, &gDouble, statusP));
    case TA_DIV:
        if( y.m == 0 )
        {
            *statusP = TA_DIVZERO;
            if( x.m == 0 )
            {
                return 0;
            }
            return packBits(largest(&gDouble, x.s));
        }
        if( x.m == 0 )
        {
            return 0;
        }
        // 38 quotient bits, then a sticky bit for a remainder.
        q = (((U128)x.m << 37) / y.m);
        r = (((U128)x.m << 37) % y.m);
        n = ((q << 1) | (r?1:0));
        return packBits(finish(x.s ^ y.s, n, (x.e - y.e) - 38, &gDouble, statusP));
    default:
        return 0;
    }
}

// Returns a double rounded to float, as the conversion does.
// Past float's top it is the largest value with the sign, with TA_OVERFLOW,
// and below float's bottom it is zero.
TaBits
taFloatToFloat(TaBits a, TaStatus *statusP)
{
FVal v;

    *statusP = TA_OK;
    v = unpackBits(a);
    if( v.m == 0 )
    {
        return 0;
    }
    return packBits(finish(v.s, v.m, v.e - 35, &gFloat, statusP));
}

// Returns an integer constant of kind fromKind as a double, -0 being 0.
// The conversion is exact for every signed type, since 35 bits hold its
// values.
TaBits
taFloatFromInt(TaKind fromKind, TaBits bits)
{
long long value;
TaStatus status;
FVal v;

    value = taToValue(fromKind, bits);
    if( value == 0 )
    {
        return 0;
    }
    status = TA_OK;
    // An unsigned long from 2^35 is halved, its low bit dropped, and
    // doubled, as float.am1's __fltou does.
    // An odd one truncates toward 0, to the nearest lower double.
    if( value >= (long long)M35_LIM )
    {
        v = finish(0, (U128)(value >> 1), 1, &gDouble, &status);
        return packBits(v);
    }
    v = finish((value < 0)?1:0, (U128)((value < 0)?-value:value), 0, &gDouble, &status);
    return packBits(v);
}

// Returns a floating constant as integer kind toKind, truncated toward zero.
// Out of the kind's range it is the largest value with the sign, with
// TA_OVERFLOW.
TaBits
taFloatToInt(TaBits a, TaKind toKind, TaStatus *statusP)
{
FVal v;
long long n;
long long max;
TaBits out;

    *statusP = TA_OK;
    v = unpackBits(a);
    if( (v.m == 0) || (v.e <= 0) )
    {
        return 0;
    }
    max = taMaxValue(toKind);
    if( v.e > 36 )
    {
        n = max + 1;
    }
    else if( v.e == 36 )
    {
        // From 2^35 to 2^36, twice the mantissa, in an unsigned long's
        // range and past every other kind's.
        n = (long long)(v.m << 1);
    }
    else
    {
        n = (long long)(v.m >> (35 - v.e));
    }
    if( n > max )
    {
        *statusP = TA_OVERFLOW;
        n = max;
    }
    if( v.s )
    {
        n = -n;
    }
    // A negative value to an unsigned kind converts as the signed one of
    // its width, then modulo, as an int converts.
    if( !taIsSigned(toKind) && (toKind != TA_W18) )
    {
        if( n < 0 )
        {
            n += (max + 1);
        }
        out = (TaBits)n;
        return out;
    }
    if( toKind == TA_W18 )
    {
        // A __word takes the bits of the int conversion.
        if( !taFromValue(TA_S18, (n < -0377777)?-0377777:((n > 0377777)?0377777:n), &out) )
        {
            out = 0;
        }
        return out;
    }
    if( !taFromValue(toKind, n, &out) )
    {
        out = 0;
    }
    return out;
}

// Puts in wordsP the words a double or float constant is stored in, three
// for TA_F35 and two for TA_F27.
// Returns the count.
int
taFloatWords(TaBits bits, TaKind kind, unsigned long wordsP[3])
{
FVal v;
unsigned long long f;

    if( kind != TA_F27 )
    {
        wordsP[0] = (unsigned long)((bits >> 36) & W18);
        wordsP[1] = (unsigned long)((bits >> 18) & W18);
        wordsP[2] = (unsigned long)(bits & W18);
        return 3;
    }
    v = unpackBits(bits);
    if( v.m == 0 )
    {
        wordsP[0] = 0;
        wordsP[1] = 0;
        return 2;
    }
    // The 26 bits below the leading one, the leading one not stored.
    f = ((v.m >> 8) - (1ULL << 26));
    wordsP[0] = (unsigned long)(((unsigned long long)v.s << 17) | ((unsigned long long)(v.e + 256) << 8) | (f >> 18));
    wordsP[1] = (unsigned long)(f & W18);
    return 2;
}

// Returns the value as a host long double, for the tree dump only.
// x86's long double holds every value exactly.
long double
taFloatHost(TaBits bits)
{
FVal v;
long double x;
int e;

    v = unpackBits(bits);
    x = (long double)v.m;
    for( e = (v.e - 35); e > 0; e-- )
    {
        x = (x * 2.0L);
    }
    for( ; e < 0; e++ )
    {
        x = (x / 2.0L);
    }
    return ( v.s?-x:x );
}

// Decimal input.
// The digits' integer D and the power of ten can be any size, so the exact
// conversion uses a small multiword integer of 32-bit limbs, least
// significant first.

typedef struct Big
{
    unsigned int *limbsP;
    int count;
    int cap;
} Big;

// Starts an empty big integer with room for cap limbs, 4 at least.
static void
bigInit(Big *bP, int cap)
{
    bP->cap = (cap < 4)?4:cap;
    bP->limbsP = calloc((size_t)bP->cap, sizeof(unsigned int));
    if( !bP->limbsP )
    {
        diagFatal("out of memory");
    }
    bP->count = 0;
}

// Frees a big integer's limbs.
static void
bigFree(Big *bP)
{
    free(bP->limbsP);
    bP->limbsP = NULL;
}

// Grows a big integer's room to at least need limbs, the added limbs zero.
static void
bigGrow(Big *bP, int need)
{
int old;

    if( need <= bP->cap )
    {
        return;
    }
    old = bP->cap;
    bP->cap = (need * 2);
    bP->limbsP = realloc(bP->limbsP, (size_t)bP->cap * sizeof(unsigned int));
    if( !bP->limbsP )
    {
        diagFatal("out of memory");
    }
    memset(bP->limbsP + old, 0, (size_t)(bP->cap - old) * sizeof(unsigned int));
}

// Sets b to b * mul + add.
static void
bigMulAdd(Big *bP, unsigned int mul, unsigned int add)
{
unsigned long long carry;
int i;

    carry = add;
    for( i = 0; i < bP->count; i++ )
    {
        carry += ((unsigned long long)bP->limbsP[i] * mul);
        bP->limbsP[i] = (unsigned int)carry;
        carry >>= 32;
    }
    if( carry )
    {
        bigGrow(bP, bP->count + 1);
        bP->limbsP[bP->count] = (unsigned int)carry;
        bP->count++;
    }
}

// Returns the number of bits in b, up to its highest one.
static int
bigBits(const Big *bP)
{
unsigned int top;
int b;

    if( bP->count == 0 )
    {
        return 0;
    }
    top = bP->limbsP[bP->count - 1];
    b = 0;
    while( top )
    {
        top >>= 1;
        b++;
    }
    return ( ((bP->count - 1) * 32) + b );
}

// Returns bit i of b, 0 outside its limbs.
static int
bigBit(const Big *bP, int i)
{
    if( (i < 0) || ((i / 32) >= bP->count) )
    {
        return 0;
    }
    return (int)((bP->limbsP[i / 32] >> (i % 32)) & 1);
}

// Sets dst to src * 2^k.
static void
bigShl(Big *dstP, const Big *srcP, int k)
{
int i;
int limbs;
int bits;
unsigned long long w;

    limbs = (k / 32);
    bits = (k % 32);
    bigGrow(dstP, srcP->count + limbs + 1);
    memset(dstP->limbsP, 0, (size_t)dstP->cap * sizeof(unsigned int));
    for( i = 0; i < srcP->count; i++ )
    {
        w = ((unsigned long long)srcP->limbsP[i] << bits);
        dstP->limbsP[i + limbs] |= (unsigned int)w;
        dstP->limbsP[i + limbs + 1] |= (unsigned int)(w >> 32);
    }
    dstP->count = (srcP->count + limbs + 1);
    while( (dstP->count > 0) && (dstP->limbsP[dstP->count - 1] == 0) )
    {
        dstP->count--;
    }
}

// Returns -1, 0 or 1 as a is below, equal to or above b.
static int
bigCmp(const Big *aP, const Big *bP)
{
int i;

    if( aP->count != bP->count )
    {
        return ( (aP->count < bP->count)?-1:1 );
    }
    for( i = (aP->count - 1); i >= 0; i-- )
    {
        if( aP->limbsP[i] != bP->limbsP[i] )
        {
            return ( (aP->limbsP[i] < bP->limbsP[i])?-1:1 );
        }
    }
    return 0;
}

// Sets a to a - b, a >= b.
static void
bigSub(Big *aP, const Big *bP)
{
long long borrow;
long long d;
int i;

    borrow = 0;
    for( i = 0; i < aP->count; i++ )
    {
        d = ((long long)aP->limbsP[i] - ((i < bP->count)?(long long)bP->limbsP[i]:0)) - borrow;
        borrow = (d < 0)?1:0;
        aP->limbsP[i] = (unsigned int)(d + (borrow?((long long)1 << 32):0));
    }
    while( (aP->count > 0) && (aP->limbsP[aP->count - 1] == 0) )
    {
        aP->count--;
    }
}

// Returns floor(num / den), when it is below 2^60, by binary long division.
// num is consumed.
static U128
bigQuotient(Big *numP, const Big *denP)
{
Big t;
U128 q;
int i;

    q = 0;
    bigInit(&t, numP->count + 2);
    for( i = (bigBits(numP) - bigBits(denP)); i >= 0; i-- )
    {
        bigShl(&t, denP, i);
        if( bigCmp(numP, &t) >= 0 )
        {
            bigSub(numP, &t);
            q |= ((U128)1 << i);
        }
    }
    bigFree(&t);
    return q;
}

// The digits' integer D takes no digit once it reaches 2^DIGIT_BITS, as
// the run-time's strtod in float.am1 does, whose D stops at 20 17-bit limbs.
// A digit dropped before the point counts as a power of ten, one after it
// not at all, so a constant and atof of the same text agree.
#define DIGIT_BITS 323

// Reads C's decimal floating form at textP into *bitsP, rounded once to kind.
// *countP is the count of characters read, 0 for no number.
// Returns TA_OK, TA_OVERFLOW with the largest value or TA_UNDERFLOW with zero.
TaStatus
taFloatRead(const char *textP, TaKind kind, TaBits *bitsP, int *countP)
{
const FFormat *fP;
const char *pP;
const char *kP;
Big d;
Big den;
Big num;
Big wide;
int digits;
int sig;
int frac;
int dropped;
long x;
int xsign;
long e10;
long size;
int b;
int k;
long q;
U128 n;
FVal v;
TaStatus status;

    fP = formatOf(kind);
    *bitsP = 0;
    *countP = 0;
    pP = textP;
    digits = 0;
    sig = 0;
    frac = 0;
    dropped = 0;
    bigInit(&d, (int)(strlen(textP) / 9) + 4);
    // No sign is read.
    // A constant's minus is an operator, and strtod reads the sign itself.
    // At least one digit, before or after an optional point, is needed.
    while( (*pP >= '0') && (*pP <= '9') )
    {
        if( bigBits(&d) > DIGIT_BITS )
        {
            dropped++;
        }
        else
        {
            bigMulAdd(&d, 10, (unsigned int)(*pP - '0'));
            if( (d.count > 0) )
            {
                sig++;
            }
        }
        digits++;
        pP++;
    }
    if( *pP == '.' )
    {
        pP++;
        while( (*pP >= '0') && (*pP <= '9') )
        {
            if( bigBits(&d) <= DIGIT_BITS )
            {
                bigMulAdd(&d, 10, (unsigned int)(*pP - '0'));
                if( (d.count > 0) )
                {
                    sig++;
                }
                frac++;
            }
            digits++;
            pP++;
        }
    }
    if( digits == 0 )
    {
        bigFree(&d);
        return TA_OK;
    }
    x = 0;
    // An exponent is taken only when it has a digit.
    if( (*pP == 'e') || (*pP == 'E') )
    {
        kP = (pP + 1);
        xsign = 1;
        if( (*kP == '+') || (*kP == '-') )
        {
            xsign = (*kP == '-')?-1:1;
            kP++;
        }
        if( (*kP >= '0') && (*kP <= '9') )
        {
            while( (*kP >= '0') && (*kP <= '9') )
            {
                x = (x * 10) + (*kP - '0');
                if( x > 100000 )
                {
                    x = 100000;
                }
                kP++;
            }
            x = (x * xsign);
            pP = kP;
        }
    }
    *countP = (int)(pP - textP);
    if( d.count == 0 )
    {
        bigFree(&d);
        return TA_OK;
    }
    e10 = ((x + dropped) - frac);
    // sig counts D's digits from its first nonzero one.
    // Past 10^700 either way no digit string reaches the range, which ends
    // near 10^+-617.
    size = (e10 + sig);
    if( size > 700 )
    {
        bigFree(&d);
        *bitsP = packBits(largest(fP, 0));
        return TA_OVERFLOW;
    }
    if( size < -700 )
    {
        bigFree(&d);
        return TA_UNDERFLOW;
    }
    // n * 2^z holds the value's first fP->bits + 1 bits or all of them,
    // which is all half-away rounding reads.
    bigInit(&num, d.count + 4);
    if( e10 >= 0 )
    {
        for( q = 0; q < e10; q++ )
        {
            bigMulAdd(&d, 10, 0);
        }
        b = bigBits(&d);
        n = 0;
        k = (b > 60)?(b - 60):0;
        for( q = (b - 1); q >= k; q-- )
        {
            n = ((n << 1) | (U128)bigBit(&d, (int)q));
        }
        v = roundTo(0, n, k, fP);
    }
    else
    {
        bigInit(&den, 4);
        bigMulAdd(&den, 1, 1);
        for( q = 0; q < -e10; q++ )
        {
            bigMulAdd(&den, 10, 0);
        }
        // The quotient D 2^k / 10^-e10 has fP->bits + 5 or 6 bits, all that
        // half-away rounding reads, and fits in a U128.
        // A D longer than that over the divisor, up to 2^323 over as little
        // as 10, takes a k below 0.
        // The divisor is then shifted up instead, for the same quotient.
        k = ((fP->bits + 5) + bigBits(&den)) - bigBits(&d);
        if( k >= 0 )
        {
            bigShl(&num, &d, k);
            n = bigQuotient(&num, &den);
        }
        else
        {
            bigShl(&num, &d, 0);
            bigInit(&wide, den.count + 4);
            bigShl(&wide, &den, -k);
            n = bigQuotient(&num, &wide);
            bigFree(&wide);
        }
        v = roundTo(0, n, -k, fP);
        bigFree(&den);
    }
    bigFree(&num);
    bigFree(&d);
    status = TA_OK;
    if( v.e > fP->emax )
    {
        *bitsP = packBits(largest(fP, 0));
        return TA_OVERFLOW;
    }
    if( v.e < fP->emin )
    {
        return TA_UNDERFLOW;
    }
    *bitsP = packBits(v);
    return status;
}
