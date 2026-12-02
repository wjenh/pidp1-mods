// math.c - c1's <math.h>.
//
// sqrt, exp, log, sin, cos and atan are FOCAL's FSQT, FEXP, FLOG, FSIN,
// FCOS and FATN, transcribed step for step from its released
// FunStuff/Focal/fpfunc.ac.
// Each operation here is the one the am1 makes, an operator of float.am1's
// package rounded once, half away from zero, or an exact step (a scaling
// by a power of two, a truncation), so the results are FOCAL's bit for bit.
// The constants and series are fncoef.ac's, each written as the shortest
// literal that reads back to the same three words.
// Each result is within about 2^-31 of the exact value, not correctly
// rounded, with two exceptions, both FOCAL's.
// sin, cos and tan keep that only while |x| is below 2^17 pi/2 (about
// 205887), past which n pi/2 is not exact and the digits fall away; pow by
// exp(y log x) is within about 2^-34 |y ln x| more, to some 2^-24 at the
// range's edge.
// The rest of C89's functions are built on these.
//
// C99's functions follow C89's, written in C over them and checked against
// the host's to the format's precision, not bit for bit with any am1
// source, since none exists for them.
// The exact ones (copysign, fdim, fmax, fmin, trunc, round and its kin,
// remainder, remquo, nextafter, logb, ilogb, scalbn) are exact steps; the
// rest are within about 2^-30 of the exact value, tgamma and erfc a little
// less where a product of many factors or a difference near 1 costs it.
// fma is lib/fma.c's, exact, and the float and long double forms are
// lib/mathfl.c's.
//
// A double's sign and zero are read from its middle word, not by the
// package's compare.
// The sign is that word's bit 0400000, and the value is 0 exactly when
// that word is, so each test is the package's answer without its calls.
// fabs clears the sign there, and a scaling known to stay in the range
// changes the exponent word in place.
// The arithmetic is still the package's, so every result is the same as by
// the compare.
//
// A domain error sets errno to EDOM and returns 0; a result past the range
// sets ERANGE and returns HUGE_VAL with its sign; one below it returns 0; a
// pole (log(0), atanh(1), lgamma at a non-positive integer) is ERANGE and
// HUGE_VAL, signed as the function's side of it.
// Nothing here overflows an operator, so -fpcheck, which governs the
// operators, never stops in a function.
//

#include <math.h>
#include <errno.h>
#include <limits.h>

// fncoef.ac's constants.
#define PIO2A 1.57079315186             // pi/2, its top 18 bits
#define PIO2B 3.1749368645e-6           // pi/2, the next 18
#define PIO2C 2.5633441516e-12          // pi/2, the rest
#define LN2A 6.9314718246e-1            // ln 2, its top 23 bits
#define LN2B (-1.9046543e-9)            // ln 2, the rest
#define INVLN2 1.4426950409             // 1/ln 2
#define TWOOPI 6.3661977235e-1          // 2/pi
#define PIO2 1.5707963268               // pi/2
#define PIO6 5.235987756e-1             // pi/6
#define SQRT3 1.73205080756             // sqrt 3
#define TANP12 2.6794919244e-1          // tan(pi/12), atan's last reduction
#define RSQRT2 7.071067812e-1           // 1/sqrt 2, log's split
#define HALF 0.5
#define EXPLIM 1500.0                   // past which exp is out of range
#define TRIGLIM 2147483648.0            // 2^31, from which sin and cos are 0
#define SQB 6.86291501e-1               // sqrt's first guess, its slope
#define SQA 3.431457505e-1              // and its constant

// Constants not from fncoef.ac are pi (exactly twice PIO2's words), 1/ln 10
// and 2^35.
#define PI 3.14159265358979323846
#define INVLN10 0.43429448190325182765
#define TWO35 34359738368.0

// The C99 functions' constants.
#define LN2 0.69314718055994530942              // ln 2, in one part
#define THIRD 0.33333333333333333333
#define LP1LO (-0.29289321881)                  // 1/sqrt 2 - 1, log1p's series
#define LP1HI 0.41421356237                     // sqrt 2 - 1
#define TWO20 1048576.0                         // 2^20, asinh's and acosh's log
#define LNPI 1.1447298858494001741              // ln pi
#define HLN2PIM 0.41893853320467274178          // ln(2 pi)/2 - 1/2
#define RSQPI 0.56418958354775628695            // 1/sqrt pi
#define CBA 0.4                                 // cbrt's first guess on [1/8, 1)
#define CBB 0.6                                 // and its slope
#define EXP2LIM 4096.0                          // past which exp2 is out of range
#define ERFONE 6.0                              // from which erf is 1
#define ERFCZERO 64.0                           // and erfc 0
#define GAMMAMAX 302.0                          // from which tgamma is past the range
#define GAMMAMIN (-320.0)                       // below which it is below it

// fncoef.ac's series, the highest degree first, for Horner's rule.
static const double kExp[9] =          // e^r in r
{
    2.4886129965e-5, 1.9917371191e-4, 1.3888798203e-3, 8.33326336e-3,
    4.1666667064e-2, 1.6666666905e-1, 0.5, 9.9999999997e-1, 1.0
};
static const double kSin[6] =          // sin r / r in r^2
{
    -2.4750670303e-8, 2.755518937e-6, -1.9841262899e-4, 8.333333323e-3,
    -1.66666666664e-1, 1.0
};
static const double kCos[6] =          // cos r in r^2
{
    -2.7165791702e-7, 2.4798821717e-5, -1.3888879875e-3, 4.1666666533e-2,
    -0.5, 1.0
};
static const double kLog[6] =          // log m / 2s in s^2
{
    9.8195222137e-2, 1.1086087058e-1, 1.4286107153e-1, 1.9999997221e-1,
    3.333333334e-1, 1.0
};
static const double kAtn[7] =          // atan t / t in t^2
{
    6.1960406198e-2, -8.946986459e-2, 1.11040874246e-1, -1.42855366976e-1,
    1.9999997852e-1, -3.3333333324e-1, 1.0
};
// sinh x / x in x^2, not FOCAL's, its Taylor series to x^10, whose next
// term is under 2^-40 of the sum for |x| < 1/2.
static const double kSinh[6] =
{
    2.5052108385441718775e-8, 2.7557319223985890653e-6,
    0.00019841269841269841270, 0.0083333333333333333333,
    0.16666666666666666667, 1.0
};
// expm1 x / x in x, 1/k! for k from 12 to 1.
// The next term is under 2^-40 of the sum for |x| < 1/2.
static const double kExpm1[12] =
{
    2.0876756987868098979e-9, 2.5052108385441718775e-8,
    2.7557319223985890653e-7, 2.7557319223985890653e-6,
    2.4801587301587301587e-5, 1.9841269841269841270e-4,
    1.3888888888888888889e-3, 8.3333333333333333333e-3,
    4.1666666666666666667e-2, 1.6666666666666666667e-1, 0.5, 1.0
};
// erf x / x in x^2, its Taylor series (2/sqrt pi) (-1)^n / (n! (2n + 1))
// for n from 16 to 0.
// The next term is under 2^-40 of the sum for |x| < 1.
static const double kErf[17] =
{
    1.6342614095367151894e-15, -2.7835162072109213549e-14,
    4.4632242632864773449e-13, -6.7113668551641103779e-12,
    9.4227590646504109706e-11, -1.2290555301717927353e-9,
    1.4807192815879217240e-8, -1.6365844691234924317e-7,
    1.6462114365889247402e-6, -1.4925650358406250978e-5,
    1.2055332981789664251e-4, -8.5483270234508528326e-4,
    5.2239776254421878421e-3, -2.6866170645131251759e-2,
    1.1283791670955125739e-1, -3.7612638903183752463e-1,
    1.1283791670955125739
};
// lgamma(2 + t) / t in t is 1 - Euler's gamma, then (-1)^k (zeta(k) - 1)/k
// for k from 2, here from k = 20 down.
// The next term is under 2^-41 for |t| <= 1/2.
static const double kLg2[20] =
{
    4.7698101693639805658e-8, -1.0043224823968099609e-7,
    2.1207184805554665869e-7, -4.4924691987645660433e-7,
    9.5514121304074198329e-7, -2.0392157538013662368e-6,
    4.3748667899074878042e-6, -9.4394882752683959040e-6,
    2.0507212775670691553e-5, -4.4926236738133141700e-5,
    9.9457512781808533715e-5, -2.2315475845357937976e-4,
    5.0966952474304242234e-4, -1.1927539117032609771e-3,
    2.8905103307415232858e-3, -7.3855510286739852663e-3,
    2.0580808427784547879e-2, -6.7352301053198095133e-2,
    3.2246703342411321824e-1, 4.2278433509846713939e-1
};
// Stirling's series for lgamma less its leading terms, in 1/x^2 times
// 1/x, -1/1680, 1/1260, -1/360 and 1/12, under 2^-40 from x = 10.
static const double kStir[4] =
{
    -5.9523809523809523810e-4, 7.9365079365079365079e-4,
    -2.7777777777777777778e-3, 8.3333333333333333333e-2
};

// A double v's words, v an lvalue.
// EXPW is its exponent, MIDW its middle word, the sign and M's top 17 bits.
// ISNEG is v < 0 and ISZERO v == 0, each the package's answer for any
// words v holds, since a middle word of 0 is 0 and any other is normalized
// with that sign.
// The words are unsigned, so the tests are of bit patterns (0777777 is -0
// to an int).
#define EXPW(v) (*(int *)&(v))
#define MIDW(v) (((unsigned *)&(v))[1])
#define ISNEG(v) ((MIDW(v) & 0400000) != 0)
#define ISZERO(v) (MIDW(v) == 0)

// x's exponent word e, 2^(e-1) <= |x| < 2^e; x is not zero.
// A double's first word is e, ones' complement.
static int expOf(double x)
{
    return *(int *)&x;
}

// x 2^k, exact, by the exponent word (FOCAL's fnScl); past the range
// ERANGE and HUGE_VAL with x's sign, below it 0.
static double scale(double x, int k)
{
    int e;

    if( ISZERO(x) )
    {
        return x;
    }
    // Past 5000 every x not zero is out of the range, so k is held within
    // it and the sum keeps to 17 bits.
    if( k > 5000 )
    {
        k = 5000;
    }
    if( k < -5000 )
    {
        k = -5000;
    }
    e = (EXPW(x) + k);
    if( e > 2047 )
    {
        errno = ERANGE;
        return ( ISNEG(x)?-HUGE_VAL:HUGE_VAL );
    }
    if( e < -2048 )
    {
        return 0;
    }
    EXPW(x) = e;
    return x;
}

// x truncated toward zero, exact (FOCAL's FITR).
// An x of 2^34 or more is an integer already, and any other fits a long.
static double trunc0(double x)
{
    int e;

    if( ISZERO(x) )
    {
        return x;
    }
    e = expOf(x);
    if( e >= 35 )
    {
        return x;
    }
    if( e <= 0 )
    {
        return 0;
    }
    return (double)(long)x;
}

// The series of n coefficients at cP, the highest degree first, at x, by
// Horner's rule (FOCAL's fnHor).
static double horner(const double *cP, int n, double x)
{
    double p;
    int i;

    p = cP[0];
    for( i = 1; i < n; i++ )
    {
        p = ((p * x) + cP[i]);
    }
    return p;
}

// |x|, by clearing the sign bit.
// x, a parameter, was stored by the package, so its words are normalized
// or all 0, and a negative x's middle word keeps M's top bit.
double fabs(double x)
{
    MIDW(x) = (MIDW(x) & 0377777);
    return x;
}

// FOCAL's FSQT.
// With x = f 2^k, k even and f in [1/4, 1), a straight line's guess at
// sqrt f, three Newton steps y = (f/y + y)/2, then y 2^(k/2).
double sqrt(double x)
{
    double y;
    int k;
    int i;

    if( ISZERO(x) )
    {
        return x;
    }
    if( ISNEG(x) )
    {
        errno = EDOM;
        return 0;
    }
    k = EXPW(x);
    if( (k % 2) != 0 )
    {
        k++;
    }
    // Each scaling stays in the range (x's to an exponent of 0 or -1, the
    // steps' halving of a value near 1, the last to within 2^+-1025), so
    // each changes the exponent word in place.
    EXPW(x) = (EXPW(x) - k);
    y = ((x * SQB) + SQA);
    for( i = 0; i < 3; i++ )
    {
        y = ((x / y) + y);
        EXPW(y) = (EXPW(y) - 1);
    }
    EXPW(y) = (EXPW(y) + (k / 2));
    return y;
}

// FOCAL's FEXP.
// n = x/ln 2 rounded, r = x - n ln 2, e^r by its series, then times 2^n,
// which may still pass the range at its edges.
double exp(double x)
{
    double t;
    double n;
    double r;

    if( ISZERO(x) )
    {
        return 1.0;
    }
    if( x > EXPLIM )
    {
        errno = ERANGE;
        return HUGE_VAL;
    }
    if( x < -EXPLIM )
    {
        return 0;
    }
    // n is the truncation of x (1/ln 2) plus a half of x's sign.
    t = (x * INVLN2);
    if( ISNEG(x) )
    {
        t = (t - HALF);
    }
    else
    {
        t = (t + HALF);
    }
    n = trunc0(t);
    // ln 2 in two parts, the first's product exact, so |r| <= (ln 2)/2
    // keeps its digits.
    r = (x - (n * LN2A));
    r = (r - (n * LN2B));
    return scale(horner(kExp, 9, r), (int)n);
}

// FOCAL's FLOG.
// With x = m 2^e, m in [1/sqrt 2, sqrt 2), and s = (m - 1)/(m + 1), log m
// = 2 s P(s^2) by its series, then e ln 2 added.
double log(double x)
{
    double m;
    double s;
    double p;
    double en;
    int e;

    if( ISZERO(x) )
    {
        errno = ERANGE;
        return -HUGE_VAL;
    }
    if( ISNEG(x) )
    {
        errno = EDOM;
        return 0;
    }
    // m = x 2^-e, in [1/2, 1); below 1/sqrt 2, twice that and e one less
    e = EXPW(x);
    m = x;
    EXPW(m) = 0;
    if( m < RSQRT2 )
    {
        EXPW(m) = 1;
        e--;
    }
    s = ((m - 1.0) / (m + 1.0));
    p = scale((horner(kLog, 6, (s * s)) * s), 1);
    if( e == 0 )
    {
        return p;
    }
    en = e;
    // ln 2 in two parts, the small part's product first.
    p = ((en * LN2B) + p);
    return ((en * LN2A) + p);
}

// FOCAL's FSIN and FCOS (fn 0 and 1), and tan's quotient of the two from
// one reduction (fn 2); from |x| = 2^31 on, 0.
static double trig(double x, int fn)
{
    double a;
    double n;
    double r;
    double u;
    double p;
    double c;
    int q;

    a = fabs(x);
    if( ISZERO(a) )
    {
        return ( (fn == 1)?1.0:0.0 );
    }
    if( a >= TRIGLIM )
    {
        return 0;
    }
    // r = a - n pi/2, pi/2 in three parts.
    // n is 0 or more, so its low two bits are n mod 4; q adds 1 for the
    // cosine.
    n = trunc0(((a * TWOOPI) + HALF));
    q = ((int)((long)n & 3L) + (fn == 1));
    r = (a - (n * PIO2A));
    r = (r - (n * PIO2B));
    r = (r - (n * PIO2C));
    // sin r or cos r by its series, negated in quadrants 2 and 3; the sine
    // takes x's sign at the end.
    u = (r * r);
    if( (q & 1) != 0 )
    {
        p = horner(kCos, 6, u);
    }
    else
    {
        p = (horner(kSin, 6, u) * r);
    }
    if( (q & 2) != 0 )
    {
        p = -p;
    }
    if( (fn != 1) && ISNEG(x) )
    {
        p = -p;
    }
    if( fn != 2 )
    {
        return p;
    }
    // tan's cosine is the other series, in quadrant q + 1.
    // Where it is 0, so is the sine from 2^31 on, giving 0.
    q = (q + 1);
    if( (q & 1) != 0 )
    {
        c = horner(kCos, 6, u);
    }
    else
    {
        c = (horner(kSin, 6, u) * r);
    }
    if( (q & 2) != 0 )
    {
        c = -c;
    }
    if( ISZERO(c) )
    {
        if( ISZERO(p) )
        {
            return 0;
        }
        errno = ERANGE;
        return ( ISNEG(p)?-HUGE_VAL:HUGE_VAL );
    }
    return (p / c);
}

double sin(double x)
{
    return trig(x, 0);
}

double cos(double x)
{
    return trig(x, 1);
}

double tan(double x)
{
    return trig(x, 2);
}

// FOCAL's FATN.
// t = |x|; above 1, pi/2 - atan(1/t); then above tan(pi/12), pi/6 +
// atan((t sqrt 3 - 1)/(t + sqrt 3)); then t P(t^2), with x's sign.
double atan(double x)
{
    double t;
    double p;
    int neg;
    int inv;
    int off;

    if( ISZERO(x) )
    {
        return x;
    }
    neg = ISNEG(x);
    t = fabs(x);
    inv = 0;
    off = 0;
    if( t > 1.0 )
    {
        inv = 1;
        t = (1.0 / t);
    }
    if( t > TANP12 )
    {
        off = 1;
        t = (((t * SQRT3) - 1.0) / (t + SQRT3));
    }
    p = (horner(kAtn, 7, (t * t)) * t);
    if( off )
    {
        p = (p + PIO6);
    }
    if( inv )
    {
        p = (PIO2 - p);
    }
    if( neg )
    {
        p = -p;
    }
    return p;
}

// atan(x / sqrt(1 - x^2)), 1 - x^2 as (1 - |x|)(1 + |x|), the first
// exact, so x near 1 keeps its digits.
double asin(double x)
{
    double a;

    a = fabs(x);
    if( a > 1.0 )
    {
        errno = EDOM;
        return 0;
    }
    if( a == 1.0 )
    {
        return ( ISNEG(x)?-PIO2:PIO2 );
    }
    return atan((x / sqrt(((1.0 - a) * (1.0 + a)))));
}

// 2 atan(sqrt((1 - x)/(1 + x))), which keeps its digits at both ends.
double acos(double x)
{
    if( fabs(x) > 1.0 )
    {
        errno = EDOM;
        return 0;
    }
    if( x == -1.0 )
    {
        return PI;
    }
    return (2.0 * atan(sqrt(((1.0 - x) / (1.0 + x)))));
}

// The angle of (x, y), atan of the smaller over the larger, so the
// quotient never overflows, put in its quadrant.
// Both zero is EDOM.
double atan2(double y, double x)
{
    double t;

    if( fabs(y) <= fabs(x) )
    {
        if( ISZERO(x) )
        {
            errno = EDOM;
            return 0;
        }
        t = atan((y / x));
        // x is not 0 here, so its sign alone is the test of x > 0.
        if( !ISNEG(x) )
        {
            return t;
        }
        return ( ISNEG(y)?(t - PI):(t + PI) );
    }
    t = atan((x / y));
    return ( ISNEG(y)?(-PIO2 - t):(PIO2 - t) );
}

// Below 1/2 by its series, x P(x^2); else (e - 1/e)/2, e = exp(|x|).
double sinh(double x)
{
    double a;
    double e;
    double s;

    a = fabs(x);
    if( a < HALF )
    {
        s = (horner(kSinh, 6, (a * a)) * a);
    }
    else
    {
        e = exp(a);
        if( e == HUGE_VAL )
        {
            s = HUGE_VAL;
        }
        else
        {
            s = ((e - (1.0 / e)) * HALF);
        }
    }
    return ( ISNEG(x)?-s:s );
}

// (e + 1/e)/2, e = exp(|x|).
double cosh(double x)
{
    double e;

    e = exp(fabs(x));
    if( e == HUGE_VAL )
    {
        return HUGE_VAL;
    }
    return ((e + (1.0 / e)) * HALF);
}

// Below 1/2, s / sqrt(1 + s^2), s = sinh x by its series; from 20 on, 1;
// else 1 - 2/(e + 1), e = exp(2|x|).
double tanh(double x)
{
    double a;
    double s;
    double t;

    a = fabs(x);
    if( a < HALF )
    {
        s = (horner(kSinh, 6, (a * a)) * a);
        t = (s / sqrt((1.0 + (s * s))));
    }
    else if( a >= 20.0 )
    {
        t = 1.0;
    }
    else
    {
        t = (1.0 - (2.0 / (exp((a + a)) + 1.0)));
    }
    return ( ISNEG(x)?-t:t );
}

// log(x) / ln 10; its errors are log's.
double log10(double x)
{
    if( ISZERO(x) || ISNEG(x) )
    {
        return log(x);
    }
    return (log(x) * INVLN10);
}

// x^y; a negative x without an integer y, or 0^y for y < 0, is EDOM.
// An integer y of at most 1024 whose result is well inside the range
// multiplies by squares; any other is exp(y log x).
double pow(double x, double y)
{
    double r;
    double b;
    double lx;
    int neg;
    int n;
    int ex;

    if( ISZERO(y) )
    {
        return 1.0;
    }
    if( ISZERO(x) )
    {
        if( ISNEG(y) )
        {
            errno = EDOM;
        }
        return 0;
    }
    neg = 0;
    if( ISNEG(x) )
    {
        if( trunc0(y) != y )
        {
            errno = EDOM;
            return 0;
        }
        if( fabs(y) < TWO35 )
        {
            neg = (((long)y % 2) != 0);
        }
        x = -x;
    }
    if( (trunc0(y) == y) && (fabs(y) <= 1024.0) )
    {
        // x^n within 2^+-2040 when 2^(ex-1) <= x < 2^ex, every square on
        // the way too
        n = (int)fabs(y);
        ex = expOf(x);
        if( ((ex >= 1) && (ex <= (2040 / n))) || ((ex < 1) && ((1 - ex) <= (2040 / n))) )
        {
            r = 1.0;
            b = x;
            while( n > 0 )
            {
                if( (n % 2) != 0 )
                {
                    r = (r * b);
                }
                n = (n / 2);
                if( n > 0 )
                {
                    b = (b * b);
                }
            }
            if( ISNEG(y) )
            {
                r = (1.0 / r);
            }
            return ( neg?-r:r );
        }
    }
    lx = log(x);
    if( ISZERO(lx) )
    {
        return ( neg?-1.0:1.0 );
    }
    // |y log x| past 1500 is past exp's range, found without the product
    if( fabs(y) > (EXPLIM / fabs(lx)) )
    {
        if( ISNEG(y) == ISNEG(lx) )
        {
            errno = ERANGE;
            r = HUGE_VAL;
        }
        else
        {
            r = 0;
        }
    }
    else
    {
        r = exp((y * lx));
    }
    return ( neg?-r:r );
}

// x's integer part toward zero, and the fraction, exact.
double modf(double x, double *iP)
{
    *iP = trunc0(x);
    return (x - *iP);
}

// The largest integer not above x.
double floor(double x)
{
    double t;

    t = trunc0(x);
    if( ISNEG(x) && (t != x) )
    {
        t = (t - 1.0);
    }
    return t;
}

// The smallest integer not below x.
double ceil(double x)
{
    double t;

    t = trunc0(x);
    if( !ISNEG(x) && (t != x) )
    {
        t = (t + 1.0);
    }
    return t;
}

// x - n y with x's sign, |result| < |y|, exact; a y of 0 is EDOM.
// |y| 2^k is taken away while it fits, each subtraction of two values
// within a factor of two exact.
double fmod(double x, double y)
{
    double r;
    double ay;
    double s;

    if( ISZERO(y) )
    {
        errno = EDOM;
        return 0;
    }
    r = fabs(x);
    ay = fabs(y);
    while( r >= ay )
    {
        s = scale(ay, (expOf(r) - expOf(ay)));
        if( s > r )
        {
            s = scale(ay, ((expOf(r) - expOf(ay)) - 1));
        }
        r = (r - s);
    }
    return ( ISNEG(x)?-r:r );
}

// x = m 2^*eP, m in [1/2, 1), 0 for 0, by moving the exponent word out.
double frexp(double x, int *eP)
{
    if( ISZERO(x) )
    {
        *eP = 0;
        return x;
    }
    *eP = EXPW(x);
    EXPW(x) = 0;
    return x;
}

double ldexp(double x, int k)
{
    return scale(x, k);
}

// C99's functions.

// a b, a result past the range ERANGE and HUGE_VAL with its sign, as scale
// gives it, so the operator never overflows.
static double mulChk(double a, double b)
{
    int e;

    if( ISZERO(a) || ISZERO(b) )
    {
        return 0;
    }
    // A product below 2^2046 is formed as it is, any other from the two
    // magnitudes in [1/2, 1) and scaled, the same rounding either way.
    e = (expOf(a) + expOf(b));
    if( e <= 2046 )
    {
        return (a * b);
    }
    EXPW(a) = 0;
    EXPW(b) = 0;
    return scale((a * b), e);
}

// a / b, b not zero, past the range as mulChk.
static double divChk(double a, double b)
{
    int e;

    if( ISZERO(a) )
    {
        return 0;
    }
    e = (expOf(a) - expOf(b));
    if( e <= 2045 )
    {
        return (a / b);
    }
    EXPW(a) = 0;
    EXPW(b) = 0;
    return scale((a / b), e);
}

// a + b, past the range as mulChk.
// Two values below 2^2046 cannot pass it; any other pair is halved first.
static double addChk(double a, double b)
{
    if( ISZERO(a) || ISZERO(b) )
    {
        return (a + b);
    }
    if( (expOf(a) < 2047) && (expOf(b) < 2047) )
    {
        return (a + b);
    }
    return scale((scale(a, -1) + scale(b, -1)), 1);
}

// |x| with y's sign; there is no -0, so a y of 0 gives |x|.
double copysign(double x, double y)
{
    double a;

    a = fabs(x);
    return ( ISNEG(y)?-a:a );
}

// x - y when x > y, else 0.
double fdim(double x, double y)
{
    if( !(x > y) )
    {
        return 0;
    }
    return addChk(x, -y);
}

double fmax(double x, double y)
{
    return ( (x < y)?y:x );
}

double fmin(double x, double y)
{
    return ( (x > y)?y:x );
}

double trunc(double x)
{
    return trunc0(x);
}

// The nearest integer, a half away from zero.
// The fraction is taken exactly, never added to, so a value just below a
// half stays below.
double round(double x)
{
    double t;
    double f;

    t = trunc0(x);
    f = (x - t);
    if( fabs(f) >= HALF )
    {
        if( ISNEG(x) )
        {
            t = (t - 1.0);
        }
        else
        {
            t = (t + 1.0);
        }
    }
    return t;
}

// The only rounding is the package's, to the nearest with a tie away
// from zero, so rint and nearbyint are round.
double rint(double x)
{
    return round(x);
}

double nearbyint(double x)
{
    return round(x);
}

// round(x) as a long; past a long's range ERANGE and LONG_MAX with the
// sign, the conversion never reached.
long lround(double x)
{
    double r;

    r = round(x);
    if( !ISZERO(r) && (expOf(r) >= 36) )
    {
        errno = ERANGE;
        return ( ISNEG(r)?-LONG_MAX:LONG_MAX );
    }
    return (long)r;
}

long lrint(double x)
{
    return lround(x);
}

// x - n y, n the integer nearest x/y with a tie to the even one, exact;
// *quoP takes n's low 16 bits with x/y's sign.
// A y of 0 is EDOM.
double remquo(double x, double y, int *quoP)
{
    double r;
    double ay;
    double s;
    double d;
    int q;
    int k;

    *quoP = 0;
    if( ISZERO(y) )
    {
        errno = EDOM;
        return 0;
    }
    r = fabs(x);
    ay = fabs(y);
    q = 0;
    // fmod's subtractions give |x| mod |y| and n's bits; then one more |y|
    // when the rest is past half of it.
    while( r >= ay )
    {
        k = (expOf(r) - expOf(ay));
        s = scale(ay, k);
        if( s > r )
        {
            k--;
            s = scale(ay, k);
        }
        r = (r - s);
        if( k < 16 )
        {
            q = ((q + (1 << k)) & 0177777);
        }
    }
    // |y| - r is exact where it decides, when r is near half of |y|.
    d = (ay - r);
    if( (r > d) || ((r == d) && ((q & 1) != 0)) )
    {
        r = -d;
        q = ((q + 1) & 0177777);
    }
    if( ISNEG(x) )
    {
        r = -r;
    }
    if( (q != 0) && (ISNEG(x) != ISNEG(y)) )
    {
        q = -q;
    }
    *quoP = q;
    return r;
}

double remainder(double x, double y)
{
    int q;

    return remquo(x, y, &q);
}

// The next double after x toward y, one more or one less in M's last place,
// a carry or borrow moving the exponent.
// From 0 the next is DBL_MIN, below it 0, past DBL_MAX ERANGE and HUGE_VAL.
double nextafter(double x, double y)
{
    unsigned *wP;
    unsigned top;
    unsigned low;
    unsigned sign;
    int e;
    int up;

    if( x == y )
    {
        return y;
    }
    if( ISZERO(x) )
    {
        return ( ISNEG(y)?-1.5471730237e-617:1.5471730237e-617 );
    }
    up = ((y > x) != ISNEG(x));
    wP = (unsigned *)&x;
    e = *(int *)&x;
    sign = (wP[1] & 0400000);
    top = ((wP[1] & 0377777) | 0200000);
    low = wP[2];
    if( up )
    {
        if( low == 0777777 )
        {
            low = 0;
            top = (top + 1);
            if( top == 0400000 )
            {
                top = 0200000;
                e++;
                if( e > 2047 )
                {
                    errno = ERANGE;
                    return ( (sign != 0)?-HUGE_VAL:HUGE_VAL );
                }
            }
        }
        else
        {
            low = (low + 1);
        }
    }
    else
    {
        if( low == 0 )
        {
            low = 0777777;
            if( top == 0200000 )
            {
                top = 0377777;
                e--;
                if( e < -2048 )
                {
                    return 0;
                }
            }
            else
            {
                top = (top - 1);
            }
        }
        else
        {
            low = (low - 1);
        }
    }
    *(int *)&x = e;
    wP[1] = (sign | top);
    wP[2] = low;
    return x;
}

// long double is double.
double nexttoward(double x, long double y)
{
    return nextafter(x, y);
}

// k with 2^k <= |x| < 2^(k+1), as a double; 0 is ERANGE and -HUGE_VAL,
// as log(0).
double logb(double x)
{
    if( ISZERO(x) )
    {
        errno = ERANGE;
        return -HUGE_VAL;
    }
    return (double)(expOf(x) - 1);
}

// logb's k as an int; 0 is FP_ILOGB0.
int ilogb(double x)
{
    if( ISZERO(x) )
    {
        return FP_ILOGB0;
    }
    return (expOf(x) - 1);
}

double scalbn(double x, int n)
{
    return scale(x, n);
}

// scale holds its count within 5000 itself; a long one is held first.
double scalbln(double x, long n)
{
    int k;

    if( n > 5000L )
    {
        k = 5000;
    }
    else if( n < -5000L )
    {
        k = -5000;
    }
    else
    {
        k = (int)n;
    }
    return scale(x, k);
}

// With |x| = f 2^(3k), f in [1/8, 1), a straight line's guess at cbrt f,
// four Newton steps y += (f/y^2 - y)/3, then y 2^k with x's sign.
double cbrt(double x)
{
    double f;
    double y;
    int e;
    int k;
    int i;

    if( ISZERO(x) )
    {
        return x;
    }
    f = fabs(x);
    e = EXPW(f);
    k = (e / 3);
    if( (e - (3 * k)) > 0 )
    {
        k++;
    }
    // f and y 2^k are both in the range, so their exponent words are set in
    // place.
    EXPW(f) = (e - (3 * k));
    y = ((f * CBB) + CBA);
    // The correction is small, so its rounding costs little.
    for( i = 0; i < 4; i++ )
    {
        y = (y + (((f / (y * y)) - y) * THIRD));
    }
    EXPW(y) = (EXPW(y) + k);
    return ( ISNEG(x)?-y:y );
}

// a sqrt(1 + (b/a)^2), a the larger magnitude, so no square overflows.
double hypot(double x, double y)
{
    double a;
    double b;
    double t;
    double r;

    a = fabs(x);
    b = fabs(y);
    if( a < b )
    {
        t = a;
        a = b;
        b = t;
    }
    if( ISZERO(a) )
    {
        return 0;
    }
    r = (b / a);
    return mulChk(a, sqrt((1.0 + (r * r))));
}

// 2^n exp(f ln 2), x = n + f with n the nearest integer, f exact, so the
// product's rounding is of a small value, not of x ln 2.
double exp2(double x)
{
    double n;
    double f;

    if( x > EXP2LIM )
    {
        errno = ERANGE;
        return HUGE_VAL;
    }
    if( x < -EXP2LIM )
    {
        return 0;
    }
    n = round(x);
    f = (x - n);
    return scale(exp((f * LN2)), (int)n);
}

// Below 1/2 by its series, x P(x), no 1 to lose digits against; else
// exp(x) - 1.
double expm1(double x)
{
    double e;

    if( fabs(x) < HALF )
    {
        return (horner(kExpm1, 12, x) * x);
    }
    e = exp(x);
    if( e == HUGE_VAL )
    {
        return HUGE_VAL;
    }
    return (e - 1.0);
}

// Where 1 + x is in [1/sqrt 2, sqrt 2), log's series in s = x/(x + 2), the
// sum 1 + x never formed; else log(1 + x).
// -1 is ERANGE and -HUGE_VAL, below it EDOM.
double log1p(double x)
{
    double s;

    if( !(x > -1.0) )
    {
        if( x == -1.0 )
        {
            errno = ERANGE;
            return -HUGE_VAL;
        }
        errno = EDOM;
        return 0;
    }
    if( (x >= LP1LO) && (x < LP1HI) )
    {
        if( ISZERO(x) )
        {
            return x;
        }
        s = (x / (x + 2.0));
        return scale((horner(kLog, 6, (s * s)) * s), 1);
    }
    return log((1.0 + x));
}

// e + log(m)/ln 2, x = m 2^e with m in [1/sqrt 2, sqrt 2); e is exact, so
// a power of two is exact, and the errors are log's.
double log2(double x)
{
    double m;
    double r;
    int e;

    if( ISZERO(x) || ISNEG(x) )
    {
        return log(x);
    }
    e = expOf(x);
    m = x;
    EXPW(m) = 0;
    if( m < RSQRT2 )
    {
        EXPW(m) = 1;
        e--;
    }
    r = (log(m) * INVLN2);
    if( e == 0 )
    {
        return r;
    }
    return ((double)e + r);
}

// log1p(a + a^2/(1 + sqrt(1 + a^2))), which is log(a + sqrt(a^2 + 1))
// with no 1 to lose a small a's digits against; from 2^20, log(a) + ln 2.
double asinh(double x)
{
    double a;
    double aa;
    double r;

    a = fabs(x);
    if( a >= TWO20 )
    {
        r = (log(a) + LN2);
    }
    else
    {
        aa = (a * a);
        r = log1p((a + (aa / (1.0 + sqrt((1.0 + aa))))));
    }
    return ( ISNEG(x)?-r:r );
}

// log(x + sqrt(x^2 - 1)); below 2 as log1p(t + sqrt(t (t + 2))), t = x - 1
// exact, so x near 1 keeps its digits; from 2^20, log(x) + ln 2.
// Below 1 EDOM.
double acosh(double x)
{
    double t;

    if( x < 1.0 )
    {
        errno = EDOM;
        return 0;
    }
    if( x < 2.0 )
    {
        t = (x - 1.0);
        return log1p((t + sqrt((t * (t + 2.0)))));
    }
    if( x >= TWO20 )
    {
        return (log(x) + LN2);
    }
    return log((x + sqrt(((x * x) - 1.0))));
}

// log1p(2a/(1 - a))/2 with x's sign; past 1 EDOM, at 1 ERANGE and
// HUGE_VAL.
double atanh(double x)
{
    double a;
    double r;

    a = fabs(x);
    if( a > 1.0 )
    {
        errno = EDOM;
        return 0;
    }
    if( a == 1.0 )
    {
        errno = ERANGE;
        return ( ISNEG(x)?-HUGE_VAL:HUGE_VAL );
    }
    r = (log1p(((a + a) / (1.0 - a))) * HALF);
    return ( ISNEG(x)?-r:r );
}

// e^-(a^2), a >= 0, as e^-(h^2) e^-((a - h)(a + h)) with h a's top 17
// bits, so h^2 is exact and exp's argument keeps its digits.
static double expMinusSq(double a)
{
    double h;
    double l;

    h = a;
    ((int *)&h)[2] = 0;
    l = (a - h);
    return (exp(-(h * h)) * exp(-(l * (a + h))));
}

// erfc(a), a >= 1, by the even part of Laplace's continued fraction
// (Abramowitz and Stegun 7.1.14), n levels from the deepest up:
// erfc a = 2a e^-(a^2) / (sqrt pi (2a^2 + 1 - 1.2/(2a^2 + 5 - 3.4/...))).
static double erfcFrac(double a, int n)
{
    double u2;
    double t;
    int k;

    u2 = (a * a);
    u2 = (u2 + u2);
    t = (u2 + (double)(1 + (4 * n)));
    for( k = n; k > 0; k-- )
    {
        t = ((u2 + (double)((4 * k) - 3)) - ((double)(((2 * k) - 1) * (2 * k)) / t));
    }
    return (((expMinusSq(a) * RSQPI) * (a + a)) / t);
}

// The fraction's levels that keep erfc(a) within 2^-34, a >= 1.
static int erfcLevels(double a)
{
    if( a < 1.5 )
    {
        return 60;
    }
    if( a < 2.0 )
    {
        return 34;
    }
    if( a < 3.0 )
    {
        return 20;
    }
    if( a < 5.0 )
    {
        return 11;
    }
    return 6;
}

// Below 1 by its series, from 1 as 1 - erfc, from 6 the value 1.
double erf(double x)
{
    double a;
    double r;

    a = fabs(x);
    if( a < 1.0 )
    {
        r = (horner(kErf, 17, (a * a)) * a);
    }
    else if( a >= ERFONE )
    {
        r = 1.0;
    }
    else
    {
        r = (1.0 - erfcFrac(a, erfcLevels(a)));
    }
    return ( ISNEG(x)?-r:r );
}

// Below 1 as 1 - erf, from 1 by the fraction, from 64 the value 0 (it is
// below the range from about 38); a negative x 2 - erfc(-x).
double erfc(double x)
{
    double a;
    double r;

    a = fabs(x);
    if( a < 1.0 )
    {
        r = (horner(kErf, 17, (a * a)) * a);
        return ( ISNEG(x)?(1.0 + r):(1.0 - r) );
    }
    if( a >= ERFCZERO )
    {
        r = 0;
    }
    else
    {
        r = erfcFrac(a, erfcLevels(a));
    }
    return ( ISNEG(x)?(2.0 - r):r );
}

// lgamma(2 + t), |t| <= 1/2, by its series; 0 at t = 0, so lgamma(1) and
// lgamma(2) are exact.
static double lg2(double t)
{
    return (horner(kLg2, 20, t) * t);
}

// lgamma(x), x >= 10, by Stirling's series: (x - 1/2)(log x - 1) +
// ln(2 pi)/2 - 1/2 + S(1/x), past the range ERANGE and HUGE_VAL.
static double stirling(double x)
{
    double lx;
    double p;
    double w;
    double s;

    lx = log(x);
    p = mulChk((x - HALF), (lx - 1.0));
    if( p == HUGE_VAL )
    {
        return HUGE_VAL;
    }
    w = (1.0 / x);
    s = (horner(kStir, 4, (w * w)) * w);
    return (p + (HLN2PIM + s));
}

// lgamma(x), x > 0; below 2.5 from the series at 2 + t, t exact, by
// Gamma(x + 1) = x Gamma(x); to 10 by the factors down to [1.5, 2.5);
// from 10 by Stirling's series.
static double lgammaPos(double x)
{
    double p;
    double z;

    if( x < HALF )
    {
        return ((lg2(x) - log(x)) - log1p(x));
    }
    if( x < 1.5 )
    {
        return (lg2((x - 1.0)) - log(x));
    }
    if( x < 2.5 )
    {
        return lg2((x - 2.0));
    }
    if( x < 10.0 )
    {
        p = 1.0;
        z = x;
        while( z >= 2.5 )
        {
            z = (z - 1.0);
            p = (p * z);
        }
        return (lg2((z - 2.0)) + log(p));
    }
    return stirling(x);
}

// sin(pi f), x = n + f with n the nearest integer (*nP) and f exact, so
// the product's rounding is of |f| <= 1/2.
// sin(pi x) is (-1)^n times it.
static double sinPiFrac(double x, double *nP)
{
    double n;
    double f;

    n = round(x);
    f = (x - n);
    *nP = n;
    return sin((PI * f));
}

// log|Gamma(x)|; a non-positive integer is a pole, ERANGE and HUGE_VAL.
// Below -1/2 by the reflection, log(pi/|sin(pi x)|) - log w - lgamma(w)
// with w = -x exact, where 1 - x would round.
double lgamma(double x)
{
    double s;
    double n;
    double w;

    if( ISZERO(x) || ISNEG(x) )
    {
        if( trunc0(x) == x )
        {
            errno = ERANGE;
            return HUGE_VAL;
        }
        if( x > -HALF )
        {
            return ((lg2(x) - log(fabs(x))) - log1p(x));
        }
        s = sinPiFrac(x, &n);
        w = -x;
        return (((LNPI - log(fabs(s))) - log(w)) - lgammaPos(w));
    }
    return lgammaPos(x);
}

// Gamma(w) = p 2^*kP, 1/2 <= w < 322; below 1.5 from the series at 2 + t,
// else the factors down to [1.5, 2.5), their product's exponent moved out
// to *kP whenever it passes 1000, so it never overflows.
static double gammaParts(double w, int *kP)
{
    double p;
    double z;
    int k;

    *kP = 0;
    if( w < 1.5 )
    {
        return (exp(lg2((w - 1.0))) / w);
    }
    k = 0;
    p = 1.0;
    z = w;
    while( z >= 2.5 )
    {
        z = (z - 1.0);
        p = (p * z);
        if( expOf(p) > 1000 )
        {
            k = (k + expOf(p));
            EXPW(p) = 0;
        }
    }
    *kP = k;
    return (exp(lg2((z - 2.0))) * p);
}

// Gamma(x); 0 is a pole, ERANGE and HUGE_VAL, and a negative integer EDOM.
// Positive, past the range from about 301.6; below -1/2 by the reflection
// pi/(sin(pi x) w Gamma(w)), w = -x, below the range under -320.
double tgamma(double x)
{
    double g;
    double s;
    double n;
    double w;
    double p;
    int k;

    if( ISZERO(x) )
    {
        errno = ERANGE;
        return HUGE_VAL;
    }
    // Below 1/2 in magnitude, Gamma(x + 2)/(x (x + 1)).
    if( fabs(x) < HALF )
    {
        g = exp(lg2(x));
        return divChk(g, (x * (x + 1.0)));
    }
    if( !ISNEG(x) )
    {
        if( x < 1.5 )
        {
            return (exp(lg2((x - 1.0))) / x);
        }
        if( x >= GAMMAMAX )
        {
            errno = ERANGE;
            return HUGE_VAL;
        }
        p = gammaParts(x, &k);
        return scale(p, k);
    }
    if( trunc0(x) == x )
    {
        errno = EDOM;
        return 0;
    }
    if( x < GAMMAMIN )
    {
        return 0;
    }
    s = sinPiFrac(x, &n);
    if( ((int)n % 2) != 0 )
    {
        s = -s;
    }
    w = -x;
    p = gammaParts(w, &k);
    return scale((PI / ((s * w) * p)), -k);
}

// With no NaN, C99 has nan return 0; the text is not read.
double nan(const char *tagP)
{
    return 0;
}
