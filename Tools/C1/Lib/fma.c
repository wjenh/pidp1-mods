// fma.c - c1's fma and fmal, x y + z rounded once, as C99 7.12.13.1 asks
// and the package's operators, each rounding its result, cannot give.
// The product of the two 35-bit magnitudes is formed exactly in 17-bit
// limbs and added to z in a window of 136 bits.
// A part that falls below the window is kept as one sticky bit at its
// foot.
// The sum is rounded once, half away from zero as the package rounds, to
// 35 bits, or to 27 for mathfl.c's fmaf.
// Past the range the result is HUGE_VAL with the sum's sign and ERANGE.
// Below the range it is 0.
// Only the tests for zero are floating operations, so -fpcheck never
// stops here.
//
// The core, __c1_fma, takes and gives its values unpacked and keeps int,
// unsigned and unsigned long within their least widths, so gcc compiles
// it as it stands.
// Built with __C1_HOSTTEST defined, which leaves out the functions over
// c1's words, the core can be checked on the host.
//
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.
// 16-Dec-2026 claude - comments cleaned for the release.

#ifndef __C1_HOSTTEST
#include <math.h>
#include <errno.h>
#endif

#define LIMB_BITS 17
#define LIMB_MASK 0377777
#define WINDOW 8                        // limbs, 136 bits
#define WINDOW_TOP 134                  // an operand's bits below 2^134

// A value unpacked, its sign s, 0 or 1, exponent e and magnitude
// M = hi 2^18 + lo, 2^34 <= M < 2^35, so the value is M 2^(e - 35).
// hi is 0 for zero.
struct __c1_fmav
{
    int s;
    int e;
    unsigned hi;
    unsigned lo;
};

int __c1_fma(int bits, struct __c1_fmav *xP, struct __c1_fmav *yP,
             struct __c1_fmav *zP, struct __c1_fmav *rP);

// Stores M's three limbs at lP, the lowest first, 17 bits, 17 bits and the
// leading one.
static void
toLimbs(struct __c1_fmav *vP, unsigned *lP)
{
    lP[0] = (vP->lo & LIMB_MASK);
    lP[1] = ((vP->lo >> 17) | ((vP->hi & 0177777) << 1));
    lP[2] = (vP->hi >> 16);
}

// Places the n limbs at srcP in the window at wP, their lowest bit at the
// window's bit sh, which can be negative and keeps their top below WINDOW_TOP.
// What falls below the window sets the window's lowest bit when not zero.
static void
place(unsigned *srcP, int n, int sh, unsigned *wP)
{
unsigned long v;
int q;
int b;
int i;
int sticky;

    for( i = 0; i < WINDOW; i++ )
    {
        wP[i] = 0;
    }
    if( sh >= 0 )
    {
        q = (sh / LIMB_BITS);
        b = (sh % LIMB_BITS);
        for( i = 0; (i < n) && ((i + q) < WINDOW); i++ )
        {
            v = ((unsigned long)srcP[i] << b);
            wP[(i + q)] = (wP[(i + q)] | (unsigned)(v & LIMB_MASK));
            if( (i + q + 1) < WINDOW )
            {
                wP[(i + q + 1)] = (unsigned)(v >> LIMB_BITS);
            }
        }
        return;
    }
    q = ((-sh) / LIMB_BITS);
    b = ((-sh) % LIMB_BITS);
    sticky = 0;
    for( i = 0; i < n; i++ )
    {
        if( i < q )
        {
            if( srcP[i] != 0 )
            {
                sticky = 1;
            }
            continue;
        }
        v = (unsigned long)srcP[i];
        if( (i == q) && ((srcP[i] & ((1u << b) - 1)) != 0) )
        {
            sticky = 1;
        }
        wP[(i - q)] = (wP[(i - q)] | (unsigned)(v >> b));
        if( (i - q) >= 1 )
        {
            wP[((i - q) - 1)] = (wP[((i - q) - 1)] | (unsigned)((v << (LIMB_BITS - b)) & LIMB_MASK));
        }
    }
    if( sticky )
    {
        wP[0] = (wP[0] | 1);
    }
}

// Adds bP to aP, the window's room above WINDOW_TOP taking the carry.
static void
addWindow(unsigned *aP, unsigned *bP)
{
unsigned t;
unsigned carry;
int i;

    carry = 0;
    for( i = 0; i < WINDOW; i++ )
    {
        t = ((aP[i] + bP[i]) + carry);
        aP[i] = (t & LIMB_MASK);
        carry = (t >> LIMB_BITS);
    }
}

// Subtracts bP from aP, aP not the smaller.
static void
subWindow(unsigned *aP, unsigned *bP)
{
unsigned borrow;
int i;

    borrow = 0;
    for( i = 0; i < WINDOW; i++ )
    {
        if( aP[i] >= (bP[i] + borrow) )
        {
            aP[i] = ((aP[i] - bP[i]) - borrow);
            borrow = 0;
        }
        else
        {
            aP[i] = (((aP[i] + 0400000) - bP[i]) - borrow);
            borrow = 1;
        }
    }
}

// Returns the sign of aP - bP, -1, 0 or 1.
static int
compareWindow(unsigned *aP, unsigned *bP)
{
int i;

    for( i = (WINDOW - 1); i >= 0; i-- )
    {
        if( aP[i] != bP[i] )
        {
            return ( (aP[i] > bP[i])?1:-1 );
        }
    }
    return 0;
}

// Sets *rP to x y + z, x and y not zero, rounded once to bits, 35 or 27.
// Returns 1 past the range, *rP then the largest value with the sum's sign.
// Returns 0 otherwise, *rP zero below the range.
int
__c1_fma(int bits, struct __c1_fmav *xP, struct __c1_fmav *yP,
             struct __c1_fmav *zP, struct __c1_fmav *rP)
{
unsigned xl[3];
unsigned yl[3];
unsigned zl[3];
unsigned pl[6];
unsigned a[WINDOW];
unsigned b[WINDOW];
unsigned long acc;
unsigned long m;
unsigned top;
unsigned mask;
int sp;
int ep;
int high;
int w;
int s;
int c;
int t;
int bl;
int msb;
int e;
int i;
int j;
int k;

    // P = Mx My exactly, 70 bits in five limbs, the value being P 2^(ep - 70).
    toLimbs(xP, xl);
    toLimbs(yP, yl);
    acc = 0;
    for( k = 0; k < 6; k++ )
    {
        for( i = 0; i < 3; i++ )
        {
            j = (k - i);
            if( (j >= 0) && (j < 3) )
            {
#ifdef __C1_OPT_SPEED
                // At -O, x and y are not zero, so each top limb is 1, M
                // being at least 2^34.
                // A product with that limb is the other limb, an add.
                // Only the four products of the low limbs are long
                // multiplies.
                if( (i == 2) || (j == 2) )
                {
                    acc = (acc + ( (i == 2)?yl[j]:xl[i] ));
                }
                else
                {
                    acc = (acc + ((unsigned long)xl[i] * yl[j]));
                }
#else
                acc = (acc + ((unsigned long)xl[i] * yl[j]));
#endif
            }
        }
        pl[k] = (unsigned)(acc & LIMB_MASK);
        acc = (acc >> LIMB_BITS);
    }
    sp = (xP->s ^ yP->s);
    ep = (xP->e + yP->e);

    // The window's foot is 2^w, the larger operand's top just below
    // WINDOW_TOP.
    // Each operand is below 2^ep or 2^e.
    high = ep;
    if( (zP->hi != 0) && (zP->e > high) )
    {
        high = zP->e;
    }
    w = (high - WINDOW_TOP);
    place(pl, 6, ((ep - 70) - w), a);
    s = sp;
    if( zP->hi != 0 )
    {
        toLimbs(zP, zl);
        place(zl, 3, ((zP->e - 35) - w), b);
        if( zP->s == sp )
        {
            addWindow(a, b);
        }
        else
        {
            c = compareWindow(a, b);
            if( c == 0 )
            {
                rP->s = 0;
                rP->e = 0;
                rP->hi = 0;
                rP->lo = 0;
                return 0;
            }
            if( c > 0 )
            {
                subWindow(a, b);
            }
            else
            {
                subWindow(b, a);
                for( i = 0; i < WINDOW; i++ )
                {
                    a[i] = b[i];
                }
                s = zP->s;
            }
        }
    }

    // This finds the sum's top bit msb, at mask in a[t], then takes its top
    // bits and the next one.
    // mask walks down the window a limb at a time, so no bit costs a
    // division, and a bit below its foot is 0.
    // The top bits are then rounded at that next one.
    t = (WINDOW - 1);
    while( a[t] == 0 )
    {
        t--;
    }
    top = a[t];
    bl = 1;
    mask = 1;
    while( (top >> 1) != 0 )
    {
        top = (top >> 1);
        mask = (mask << 1);
        bl++;
    }
    msb = (((t * LIMB_BITS) + bl) - 1);
    top = a[t];
    m = 0;
    for( k = 0; k <= bits; k++ )
    {
        m = (m << 1);
        if( (top & mask) != 0 )
        {
            m = (m | 1);
        }
        mask = (mask >> 1);
        if( mask == 0 )
        {
            mask = 0200000;
            t--;
            top = 0;
            if( t >= 0 )
            {
                top = a[t];
            }
        }
    }
    top = (unsigned)(m & 1);
    m = (m >> 1);
    if( top != 0 )
    {
        m = (m + 1);
        if( (m >> bits) != 0 )
        {
            m = (m >> 1);
            msb++;
        }
    }
    e = ((w + msb) + 1);
    rP->s = s;
    if( e > 2047 )
    {
        rP->e = 2047;
        rP->hi = 0377777;
        rP->lo = 0777777;
        return 1;
    }
    if( e < -2048 )
    {
        rP->s = 0;
        rP->e = 0;
        rP->hi = 0;
        rP->lo = 0;
        return 0;
    }
    m = (m << (35 - bits));
    rP->e = e;
    rP->hi = (unsigned)(m >> 18);
    rP->lo = (unsigned)(m & 0777777);
    return 0;
}

#ifndef __C1_HOSTTEST

double __c1_fmabits(double x, double y, double z, int bits);

// Unpacks x's words into *vP, M's bit 34 set as the package's load sets it.
static void
unpack(double x, struct __c1_fmav *vP)
{
unsigned *wP;

    wP = (unsigned *)&x;
    vP->e = *(int *)&x;
    vP->s = (int)(wP[1] >> 17);
    vP->hi = ((wP[1] & 0377777) | 0200000);
    vP->lo = wP[2];
}

// Returns the double whose words *vP gives.
static double
packed(struct __c1_fmav *vP)
{
double r;
unsigned *wP;

    if( vP->hi == 0 )
    {
        return 0;
    }
    wP = (unsigned *)&r;
    *(int *)&r = vP->e;
    wP[1] = ( (vP->s != 0)?(vP->hi | 0400000):vP->hi );
    wP[2] = vP->lo;
    return r;
}

// Returns x y + z rounded once to bits, 35, or 27 for mathfl.c's fmaf,
// which then checks float's range.
// A zero product gives z as it is.
double
__c1_fmabits(double x, double y, double z, int bits)
{
struct __c1_fmav xv;
struct __c1_fmav yv;
struct __c1_fmav zv;
struct __c1_fmav rv;

    if( (x == 0) || (y == 0) )
    {
        return z;
    }
    unpack(x, &xv);
    unpack(y, &yv);
    zv.hi = 0;
    if( z != 0 )
    {
        unpack(z, &zv);
    }
    if( __c1_fma(bits, &xv, &yv, &zv, &rv) )
    {
        errno = ERANGE;
    }
    return packed(&rv);
}

// Returns x y + z rounded once.
double
fma(double x, double y, double z)
{
    return __c1_fmabits(x, y, z, 35);
}

// Returns fma's result, long double being double.
long double
fmal(long double x, long double y, long double z)
{
    return __c1_fmabits(x, y, z, 35);
}

#endif
