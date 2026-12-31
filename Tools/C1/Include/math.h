/* math.h - c1's mathematical functions, Lib/math.c, Lib/fma.c and
   Lib/mathfl.c.
   sqrt, exp, log, sin, cos, tan and atan are am1 in fixed point.
   floor, ceil, trunc, round, fmod, remquo, fma and their kin are am1 on
   a double's words.
   The rest are C over these.
   Results are not correctly rounded.
   They are within about 2^-31 of the exact value, nine significant
   digits.
   Near a multiple of pi/2 other than 0, sin, cos and tan have instead an
   absolute error, up to 2^-44 for |x| below 1024 and 2^-36 past it.
   They are 0 for |x| of 2^31 and more.
   pow loses accuracy as |y ln x| grows, to about six digits at the
   range's edge.
   C99's are within about 2^-30.
   fma, floor, ceil, modf, fmod, frexp and ldexp are exact, and so are
   the C99 functions from copysign to scalbn.
   A domain error sets errno to EDOM and returns 0.
   A result past the range sets ERANGE and returns HUGE_VAL with its
   sign, and one below the range returns 0.
   The functions never stop under -fpcheck, which governs the operators
   only.

   There is no infinity and no NaN.
   INFINITY is a float constant that overflows, as C99 asks then, so c1
   warns where it is used, and under -fpcheck it is an error.
   NAN is not defined.
   isinf and isnan are 0, isfinite 1, and fpclassify FP_ZERO or
   FP_NORMAL, no value being subnormal.
   A float function computes as the double one, its result rounded to
   float.
   Past float's range it sets ERANGE and returns HUGE_VALF.
   long double is double.
   llround and llrint need long long, which c1 does not have.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_MATH_H
#define _C1_MATH_H

#define HUGE_VAL 1.6158503035e616           /* DBL_MAX */
#define HUGE_VALF 5.7896044e76F             /* FLT_MAX */
#define HUGE_VALL 1.6158503035e616L         /* LDBL_MAX */
#define INFINITY 1e1000F

/* FLT_EVAL_METHOD is 1, so float is evaluated as double. */
typedef double float_t;
typedef double double_t;

/* glibc's values. */
#define FP_NAN 0
#define FP_INFINITE 1
#define FP_ZERO 2
#define FP_SUBNORMAL 3
#define FP_NORMAL 4

#define FP_ILOGB0 (-131071)                 /* -INT_MAX */
#define FP_ILOGBNAN 131071                  /* INT_MAX, never returned */

#define MATH_ERRNO 1
#define MATH_ERREXCEPT 2
#define math_errhandling MATH_ERRNO

/* Each takes any real type and reads its argument once. */
#define fpclassify(x) (((x) == 0)?FP_ZERO:FP_NORMAL)
#define isfinite(x) ((void)(x), 1)
#define isinf(x) ((void)(x), 0)
#define isnan(x) ((void)(x), 0)
#define isnormal(x) ((x) != 0)
#define signbit(x) ((x) < 0)

/* With no NaN every pair is ordered, so these are the comparisons. */
#define isgreater(x, y) ((x) > (y))
#define isgreaterequal(x, y) ((x) >= (y))
#define isless(x, y) ((x) < (y))
#define islessequal(x, y) ((x) <= (y))
#define islessgreater(x, y) (((x) < (y)) || ((x) > (y)))
#define isunordered(x, y) ((void)(x), (void)(y), 0)

double acos(double x);
double asin(double x);
double atan(double x);
double atan2(double y, double x);
double cos(double x);
double sin(double x);
double tan(double x);
double acosh(double x);
double asinh(double x);
double atanh(double x);
double cosh(double x);
double sinh(double x);
double tanh(double x);
double exp(double x);
double exp2(double x);
double expm1(double x);
double frexp(double value, int *expP);
int ilogb(double x);
double ldexp(double x, int n);
double log(double x);
double log10(double x);
double log1p(double x);
double log2(double x);
double logb(double x);
double modf(double value, double *iptr);
double scalbn(double x, int n);
double scalbln(double x, long n);
double cbrt(double x);
double fabs(double x);
double hypot(double x, double y);
double pow(double x, double y);
double sqrt(double x);
double erf(double x);
double erfc(double x);
double lgamma(double x);
double tgamma(double x);
double ceil(double x);
double floor(double x);
double nearbyint(double x);
double rint(double x);
long lrint(double x);
double round(double x);
long lround(double x);
double trunc(double x);
double fmod(double x, double y);
double remainder(double x, double y);
double remquo(double x, double y, int *quo);
double copysign(double x, double y);
double nan(const char *tagp);
double nextafter(double x, double y);
double nexttoward(double x, long double y);
double fdim(double x, double y);
double fmax(double x, double y);
double fmin(double x, double y);
double fma(double x, double y, double z);

float acosf(float x);
float asinf(float x);
float atanf(float x);
float atan2f(float y, float x);
float cosf(float x);
float sinf(float x);
float tanf(float x);
float acoshf(float x);
float asinhf(float x);
float atanhf(float x);
float coshf(float x);
float sinhf(float x);
float tanhf(float x);
float expf(float x);
float exp2f(float x);
float expm1f(float x);
float frexpf(float value, int *expP);
int ilogbf(float x);
float ldexpf(float x, int n);
float logf(float x);
float log10f(float x);
float log1pf(float x);
float log2f(float x);
float logbf(float x);
float modff(float value, float *iptr);
float scalbnf(float x, int n);
float scalblnf(float x, long n);
float cbrtf(float x);
float fabsf(float x);
float hypotf(float x, float y);
float powf(float x, float y);
float sqrtf(float x);
float erff(float x);
float erfcf(float x);
float lgammaf(float x);
float tgammaf(float x);
float ceilf(float x);
float floorf(float x);
float nearbyintf(float x);
float rintf(float x);
long lrintf(float x);
float roundf(float x);
long lroundf(float x);
float truncf(float x);
float fmodf(float x, float y);
float remainderf(float x, float y);
float remquof(float x, float y, int *quo);
float copysignf(float x, float y);
float nanf(const char *tagp);
float nextafterf(float x, float y);
float nexttowardf(float x, long double y);
float fdimf(float x, float y);
float fmaxf(float x, float y);
float fminf(float x, float y);
float fmaf(float x, float y, float z);

long double acosl(long double x);
long double asinl(long double x);
long double atanl(long double x);
long double atan2l(long double y, long double x);
long double cosl(long double x);
long double sinl(long double x);
long double tanl(long double x);
long double acoshl(long double x);
long double asinhl(long double x);
long double atanhl(long double x);
long double coshl(long double x);
long double sinhl(long double x);
long double tanhl(long double x);
long double expl(long double x);
long double exp2l(long double x);
long double expm1l(long double x);
long double frexpl(long double value, int *expP);
int ilogbl(long double x);
long double ldexpl(long double x, int n);
long double logl(long double x);
long double log10l(long double x);
long double log1pl(long double x);
long double log2l(long double x);
long double logbl(long double x);
long double modfl(long double value, long double *iptr);
long double scalbnl(long double x, int n);
long double scalblnl(long double x, long n);
long double cbrtl(long double x);
long double fabsl(long double x);
long double hypotl(long double x, long double y);
long double powl(long double x, long double y);
long double sqrtl(long double x);
long double erfl(long double x);
long double erfcl(long double x);
long double lgammal(long double x);
long double tgammal(long double x);
long double ceill(long double x);
long double floorl(long double x);
long double nearbyintl(long double x);
long double rintl(long double x);
long lrintl(long double x);
long double roundl(long double x);
long lroundl(long double x);
long double truncl(long double x);
long double fmodl(long double x, long double y);
long double remainderl(long double x, long double y);
long double remquol(long double x, long double y, int *quo);
long double copysignl(long double x, long double y);
long double nanl(const char *tagp);
long double nextafterl(long double x, long double y);
long double nexttowardl(long double x, long double y);
long double fdiml(long double x, long double y);
long double fmaxl(long double x, long double y);
long double fminl(long double x, long double y);
long double fmal(long double x, long double y, long double z);

#endif
