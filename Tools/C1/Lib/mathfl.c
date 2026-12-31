// mathfl.c - c1's float and long double forms of <math.h>'s functions.
// A float function computes as the double one, float arithmetic being
// done at double's 35 bits, and rounds the result to float once.
// A result past float's range is ERANGE and HUGE_VALF with its sign, the
// conversion that would overflow never reached, so -fpcheck never stops
// here.
// long double is double, so each l form is the double function.
// Three are written separately, fmaf, rounded once to float's 27 bits by
// fma.c's __c1_fma27, and nextafterf and nexttowardf, which step a float's
// last place.
//

#include <math.h>
#include <errno.h>
#include <float.h>

// (2^28 - 1) 2^227, FLT_MAX and half its last place.
// A double from here on rounds past float's range.
#define FLTOVER 5.7896044403e76

// The f and l forms of a function of one argument, and of two.
// Each float form is toFloat's of the double function, each l form that
// function.
#define FORMS1(NAME) \
float NAME##f(float x) \
{ \
    return toFloat(NAME(x)); \
} \
long double NAME##l(long double x) \
{ \
    return NAME(x); \
}

#define FORMS2(NAME) \
float NAME##f(float x, float y) \
{ \
    return toFloat(NAME(x, y)); \
} \
long double NAME##l(long double x, long double y) \
{ \
    return NAME(x, y); \
}

double __c1_fma27(double x, double y, double z);

// A double v's words, v an lvalue, as math.c reads them.
// EXPW is its exponent, MIDW its middle word, the sign and M's top 17
// bits, and LOWW its last.
// A middle word of 0 is 0.
// The words are unsigned, so the tests are of bit patterns.
#define EXPW(v) (*(int *)&(v))
#define MIDW(v) (((unsigned *)&(v))[1])
#define LOWW(v) (((unsigned *)&(v))[2])

// Returns d as a float, or from FLTOVER on, HUGE_VALF with d's sign and
// ERANGE.
static float
toFloat(double d)
{
    // The tests read d's words, not the package's compares.
    // FLTOVER's words are 255, 0377777 and 0777600, so |d| reaches it past
    // that exponent, or at it with M's top 24 bits all set.
    // 0 has exponent 0.
    if( (EXPW(d) > 255)
        || ((EXPW(d) == 255) && ((MIDW(d) & 0377777) == 0377777) && ((LOWW(d) & 0777600) == 0777600)) )
    {
        errno = ERANGE;
        return ( ((MIDW(d) & 0400000) != 0)?-HUGE_VALF:HUGE_VALF );
    }
    return (float)d;
}

FORMS1(acos)
FORMS1(asin)
FORMS1(atan)
FORMS1(cos)
FORMS1(sin)
FORMS1(tan)
FORMS1(acosh)
FORMS1(asinh)
FORMS1(atanh)
FORMS1(cosh)
FORMS1(sinh)
FORMS1(tanh)
FORMS1(exp)
FORMS1(exp2)
FORMS1(expm1)
FORMS1(log)
FORMS1(log10)
FORMS1(log1p)
FORMS1(log2)
FORMS1(logb)
FORMS1(cbrt)
FORMS1(fabs)
FORMS1(sqrt)
FORMS1(erf)
FORMS1(erfc)
FORMS1(lgamma)
FORMS1(tgamma)
FORMS1(ceil)
FORMS1(floor)
FORMS1(nearbyint)
FORMS1(rint)
FORMS1(round)
FORMS1(trunc)

FORMS2(atan2)
FORMS2(hypot)
FORMS2(pow)
FORMS2(fmod)
FORMS2(remainder)
FORMS2(copysign)
FORMS2(fdim)
FORMS2(fmax)
FORMS2(fmin)

// Returns frexp's fraction, in [1/2, 1), which a float holds exactly.
float
frexpf(float value, int *expP)
{
    return (float)frexp(value, expP);
}

// Returns frexp's fraction, long double being double.
long double
frexpl(long double value, int *expP)
{
    return frexp(value, expP);
}

// Returns x 2^n as a float, or HUGE_VALF with ERANGE past float's range.
float
ldexpf(float x, int n)
{
    return toFloat(ldexp(x, n));
}

// Returns x 2^n.
long double
ldexpl(long double x, int n)
{
    return ldexp(x, n);
}

// Returns value's fraction and stores its integer part at iptrP.
// Both parts of a float are floats exactly.
float
modff(float value, float *iptrP)
{
double i;
float f;

    f = (float)modf(value, &i);
    *iptrP = (float)i;
    return f;
}

// Returns value's fraction and stores its integer part at iptrP.
long double
modfl(long double value, long double *iptrP)
{
double i;
double f;

    f = modf(value, &i);
    *iptrP = i;
    return f;
}

// Returns x 2^n as a float, or HUGE_VALF with ERANGE past float's range.
float
scalbnf(float x, int n)
{
    return toFloat(scalbn(x, n));
}

// Returns x 2^n.
long double
scalbnl(long double x, int n)
{
    return scalbn(x, n);
}

// Returns x 2^n as a float, or HUGE_VALF with ERANGE past float's range.
float
scalblnf(float x, long n)
{
    return toFloat(scalbln(x, n));
}

// Returns x 2^n.
long double
scalblnl(long double x, long n)
{
    return scalbln(x, n);
}

// Returns x's binary exponent, as ilogb gives it.
int
ilogbf(float x)
{
    return ilogb(x);
}

// Returns x's binary exponent, as ilogb gives it.
int
ilogbl(long double x)
{
    return ilogb(x);
}

// Returns x rounded to a long, as lrint gives it.
long
lrintf(float x)
{
    return lrint(x);
}

// Returns x rounded to a long, as lrint gives it.
long
lrintl(long double x)
{
    return lrint(x);
}

// Returns x rounded to a long, as lround gives it.
long
lroundf(float x)
{
    return lround(x);
}

// Returns x rounded to a long, as lround gives it.
long
lroundl(long double x)
{
    return lround(x);
}

// Returns remquo's remainder as a float, its quotient bits stored at quoP.
float
remquof(float x, float y, int *quoP)
{
    return toFloat(remquo(x, y, quoP));
}

// Returns remquo's remainder, its quotient bits stored at quoP.
long double
remquol(long double x, long double y, int *quoP)
{
    return remquo(x, y, quoP);
}

// Returns 0, as nan does, since there is no NaN.
float
nanf(const char *tagP)
{
    return 0;
}

// Returns 0, as nan does, since there is no NaN.
long double
nanl(const char *tagP)
{
    return 0;
}

// Returns the next float after x toward y.
// Past FLT_MAX it returns HUGE_VALF with ERANGE, below FLT_MIN 0, and from
// 0 FLT_MIN.
static float
nextFloat(float x, double y)
{
// A float's magnitude bits, its exponent field above its fraction,
// count up as its values do, so one more or one less in the last place
// is the next value either way.
unsigned *wP;
unsigned top;
unsigned low;
unsigned sign;
int up;
double d;

    // Two doubles are equal exactly when their words are.
    d = x;
    if( (MIDW(d) == MIDW(y)) && (LOWW(d) == LOWW(y)) && (EXPW(d) == EXPW(y)) )
    {
        return x;
    }
    // A float's first word is 0 only for 0.
    wP = (unsigned *)&x;
    if( wP[0] == 0 )
    {
        return ( ((MIDW(y) & 0400000) != 0)?-FLT_MIN:FLT_MIN );
    }
    sign = (wP[0] & 0400000);
    // It goes up when y is on x's side of 0 and has the larger magnitude.
    if( (MIDW(y) == 0) || (((MIDW(d) ^ MIDW(y)) & 0400000) != 0) )
    {
        up = 0;
    }
    else if( EXPW(d) != EXPW(y) )
    {
        up = (EXPW(y) > EXPW(d));
    }
    else if( MIDW(d) != MIDW(y) )
    {
        up = (MIDW(y) > MIDW(d));
    }
    else
    {
        up = (LOWW(y) > LOWW(d));
    }
    top = (wP[0] & 0377777);
    low = wP[1];
    if( up )
    {
        if( low == 0777777 )
        {
            low = 0;
            top = (top + 1);
            if( top == 0400000 )
            {
                errno = ERANGE;
                return ( (sign != 0)?-HUGE_VALF:HUGE_VALF );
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
            top = (top - 1);
        }
        else
        {
            low = (low - 1);
        }
        // an exponent field of 0 is below float's range
        if( top < 0400 )
        {
            return 0;
        }
    }
    wP[0] = (sign | top);
    wP[1] = low;
    return x;
}

// Returns the next float after x toward y.
float
nextafterf(float x, float y)
{
    return nextFloat(x, y);
}

// Returns the next float after x toward y.
float
nexttowardf(float x, long double y)
{
    return nextFloat(x, y);
}

// Returns the next long double, a double, after x toward y.
long double
nextafterl(long double x, long double y)
{
    return nextafter(x, y);
}

// Returns the next long double, a double, after x toward y.
long double
nexttowardl(long double x, long double y)
{
    return nextafter(x, y);
}

// Returns x y + z rounded once to float's 27 bits, then checked against
// float's range.
float
fmaf(float x, float y, float z)
{
    return toFloat(__c1_fma27(x, y, z));
}
