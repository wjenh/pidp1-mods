// math.c - c1's <math.h>.
//
// sqrt, exp, log, sin, cos, tan and atan are each am1 in fixed point, the
// argument's reduction included, and C only answers a zero, an error and an
// end of the range.
// They work on a double's three words directly and make no call of the
// floating package, except tan's one division.
// Each result is within about 2^-31 of the exact value, not correctly
// rounded, with two exceptions.
// sin, cos and tan near a multiple of pi/2 other than 0 are held to about
// 2^-44 for |x| below 2^10 and 2^-36 past it, not to a part of the result.
// pow by exp(y log x) is within about 2^-32 |y ln x| more, to some 2^-22
// at the range's edge.
// sqrt is rounded to nearest, but for a root all but halfway between two
// doubles.
// The rest of C89's functions are built on these.
//
// C99's functions follow C89's, written in C over them and checked against
// the host's to the format's precision.
// copysign, fdim, fmax, fmin, trunc, round and its kin, remainder, remquo,
// nextafter, logb, ilogb and scalbn are exact, as C89's floor, ceil, modf,
// fmod, frexp and ldexp are.
// Those that round to an integer or divide are am1 on the double's words,
// and only fdim and logb call the floating package.
// The rest are within about 2^-30 of the exact value.
// erf, erfc, lgamma and tgamma are C over fxSeries, one am1 routine for a
// series in fixed point, and an integer power is am1 also, power.
// fma is Lib/fma.c's, exact, and the float and long double forms are
// Lib/mathfl.c's.
//
// A double's sign and zero are read from its middle word, not by the
// package's compare.
// The sign is that word's bit 0400000, and the value is 0 exactly when
// that word is, so each test is the package's answer without its calls.
// fabs clears the sign there, and a scaling known to stay in the range
// changes the exponent word in place.
// Arithmetic in C is still the package's.
//
// A domain error sets errno to EDOM and returns 0.
// A result past the range sets ERANGE and returns HUGE_VAL with its sign,
// and one below the range returns 0.
// A pole, such as log(0), atanh(1) or lgamma at a non-positive integer, is
// ERANGE and HUGE_VAL, signed as the function's side of it.
// Nothing here overflows an operator, so -fpcheck, which governs the
// operators, never stops in a function.
//

#include <math.h>
#include <errno.h>
#include <limits.h>

// The C89 functions' constants.
#define INVLN2 1.4426950409             // 1/ln 2
#define PIO2 1.5707963268               // pi/2
#define RSQRT2 7.071067812e-1           // 1/sqrt 2, log2's split
#define HALF 0.5
#define EXPLIM 1500.0                   // past which exp is out of range

// pi is exactly twice PIO2's words.
#define PI 3.14159265358979323846
#define INVLN10 0.43429448190325182765
#define TWO35 34359738368.0

// The C99 functions' constants.
#define LN2 0.69314718055994530942              // ln 2, in one part
#define THIRD 0.33333333333333333333
#define TWO20 1048576.0                         // 2^20, asinh's and acosh's log
#define EXP2LIM 4096.0                          // past which exp2 is out of range
#define ERFHALF 2.25                            // where erf's two outer series meet
#define ERFONE 4.625                            // from which erf is 1
#define ERFMID1 1.625                           // the outer series' middles
#define ERFMID2 1.71875                         // this one for x/2
#define ERFCSERIES 0.90625                      // from which erfc is by its series
#define ERFCZERO 38.0                           // from which erfc is below the range
#define GAMMAPROD 8.5                           // below which tgamma multiplies factors
#define GAMMAINT 18.0                           // and to which, for an integer
#define GAMMAMAX 302.0                          // from which tgamma is past the range
#define GAMMAMIN (-320.0)                       // below which it is below it

// fxSeries's tables.
// The first word is the count of steps, negative, and a coefficient's low and
// high words follow for each, the highest degree first.
// Each table is for a function less 1, through Chebyshev points of its range.
//
// erf x / x in x^2 - 1/2, for |x| < 1.
static const int kErf0[19] =
{
    -8,
    18192, 0, -35119, -1, 34386, 10, 58357, -74,
    21830, 456, 64827, -2397, 55808, 10408, 40302, -36841,
    -10680, -4526
};
// erf x in x - 13/8, for x from 1 to 9/4.
static const int kErf1[27] =
{
    -12,
    -19425, 10, 19951, -17, 19261, -46, 4565, 185,
    32286, -76, 51202, -811, 51831, 1889, 22773, -280,
    32523, -6517, 51063, 15052, 6897, -17140, -44573, 10548,
    -55443, -2825
};
// erf x in x/2 - 55/32, for x from 9/4 to 37/8.
static const int kErf2[31] =
{
    -14,
    1902, 49, 9550, -315, 35821, 467, 24816, -59,
    11287, -667, 5376, 1246, 40978, -1464, 64227, 1299,
    -20630, -900, 2645, 489, -65489, -206, -14250, 66,
    -1714, -15, 24088, 2, -20030, 0
};
// e^(x^2) (x + 2) erfc x in 1 - 4/(x + 2), for x from 1 to 38, and as close
// down to 29/32.
static const int kErfc[27] =
{
    -12,
    -63135, -2, 7454, -2, -9573, 25, -21540, 4,
    -42690, -88, -34740, -109, 25737, 405, 24289, 849,
    -58713, -2819, 58457, -4777, -4439, 36631, 62226, -90068,
    -14635, 2829
};
// 2 lgamma(2 + t) / t in t, for |t| <= 1/2.
static const int kLg2[25] =
{
    -11,
    43514, 6, 21253, -14, -26978, 26, 13147, -58,
    -46739, 134, 32488, -313, -35681, 758, -9599, -1936,
    17759, 5395, -224, -17656, -26475, 84533, 49380, -20242
};
// Gamma(2 + t) in t, for |t| <= 1/2, its last coefficient 0, so that
// Gamma(2) is exact.
static const int kGamma[27] =
{
    -12,
    43141, 19, -43418, -38, 37795, 63, 57933, -119,
    -13487, 276, -21269, -374, -3228, 1462, 2821, -35,
    -4390, 9732, 58934, 10692, -34631, 53981, 24690, 55415,
    0, 0
};
// Twice what lgamma x is over (x - 1/2)(log x - 1), in 1/x, for x from 5/2.
// It is ln(2 pi) - 1 and twice Stirling's series.
static const int kStir[17] =
{
    -7,
    -37073, 0, 49520, -113, 8708, 246, 334, -7,
    -62607, -727, -4530, 0, 43776, 21845, 29209, -21250
};

// A double v's words, v an lvalue.
// EXPW is its exponent, MIDW its middle word, the sign and M's top 17 bits.
// A v not zero has 2^(e-1) <= |v| < 2^e for its EXPW e, ones' complement.
// The word is read in place, since a function taking v would copy all
// three words in to read the first.
// |v| is MIDW's top bit cleared, a copy's in place of a call of fabs,
// which copies in and out.
// v was stored by the package, so its words are normalized or all 0, and a
// negative v's middle word keeps M's top bit.
// ISNEG is v < 0 and ISZERO v == 0, each the package's answer for any
// words v holds, since a middle word of 0 is 0 and any other is normalized
// with that sign.
// The words are unsigned, so the tests are of bit patterns, since 0777777
// is -0 to an int.
#define EXPW(v) (*(int *)&(v))
#define MIDW(v) (((unsigned *)&(v))[1])
#define ISNEG(v) ((MIDW(v) & 0400000) != 0)
#define ISZERO(v) (MIDW(v) == 0)

// LOWW is v's low word, M's low 18 bits.
// v with it cleared is v's top 17 bits, a split no operator rounds.
#define LOWW(v) (((unsigned *)&(v))[2])

// Returns x 2^k, exact, by the exponent word.
// Past the range it sets ERANGE and returns HUGE_VAL with x's sign, and
// below the range it returns 0.
static double
scale(double x, int k)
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

// Returns |x|, by clearing the sign bit.
// x, a parameter, was stored by the package, so its words are normalized
// or all 0, and a negative x's middle word keeps M's top bit.
double
fabs(double x)
{
    MIDW(x) = (MIDW(x) & 0377777);
    return x;
}

// The am1 the elementary functions share, each piece a run of lines for an
// __asm block.
// A fixed value is two words, hi 2^-17 + lo 2^-34.
// The two may differ in sign, so a step need not normalize.
// Where a value is 0 or more with each word positive, it is a pair, and a
// shift takes it as AC with lo doubled in IO.
//
// FXCAR is car, called by jda with AC the low word of a sum that overflowed
// once and IO the high word.
// It puts both right in AC and IO.
//
// FXHOR is hor, called by jsp, which does cn steps, cn negative, of
// p = p w + c.
// h2 and h3 address the table's low words and high words, and are left past
// the last one used.
// AC and IO are not preserved.
//
// FXSQR sets w to a a.
//
// FXHEAD starts p at c + x, x = (t w + n) w 2^-s, with s its two shifts and x
// not negative.
// FXHEADN starts it at c - x.
//
// FXPOS makes a value not negative, in p, a pair in AC and IO.
//
// FXSUB sets AC and IO to a double's words for V - x, x the pair in AC and IO
// and V the double whose fraction w holds and whose low word is l.
// It sets u to 1 when it moved the difference up one place, else to 0.
#define FXCAR \
    "car, 0\n" \
    "dap cx; lac car; sma; jmp cn; add [0377777]; swp; add [1]; swp\n" \
    "cx, jmp .\n" \
    "cn, add [0400000]; swp; sub [1]; swp; jmp cx\n"

#define FXHOR \
    "hor, dap hx\n" \
    "h1, lac %p1; mul %w0\n" \
    "h2, add .; dac %t\n" \
    "lac %p0; mul %w1; dac %u; lac %p1; mul %w1; rir 1s; swp\n" \
    "add %u; szo; jda car; add %t; szo; jda car; dac %p0; lai\n" \
    "h3, add .; dac %p1; idx h2; idx h3; isp %cn; jmp h1\n" \
    "hx, jmp .\n"

#define FXSQR(a1, a0) \
    "lac %" #a1 "; mul %" #a0 "; dac %t; lac %" #a1 "; mul %" #a1 "; rir 1s; swp\n" \
    "add %t; szo; jda car; add %t; szo; jda car; dac %w0; dio %w1\n"

#define FXHEAD(t, n, shifts, ch, cl) \
    "lac [" t "]; mul %w1; add [" n "]; mul %w1; " shifts "; add [" ch "]; dac %p1\n" \
    "lai; rar 1s; and [0377777]; add [" cl "]; dac %p0\n"

#define FXHEADN(t, n, shifts, ch, cl) \
    "lac [" t "]; mul %w1; add [" n "]; mul %w1; " shifts "; cma; add [" ch "]; dac %p1\n" \
    "lai; rar 1s; and [0377777]; cma; add [" cl "]; dac %p0\n"

#define FXPOS \
    "lac %p0; spa; jmp fp1; ral 1s; lia; lac %p1; jmp fp2\n" \
    "fp1, and [0377777]; add [1]; ral 1s; lia; lac %p1; sub [1]\n" \
    "fp2,\n"

#define FXSUB \
    "cma; add %w1; dac %p1; lai; rar 1s; and [0377777]; cma; add %w0; dac %t; sma; jmp fs1\n" \
    "and [0377777]; add [1]; dac %t; lac %p1; sub [1]; dac %p1\n" \
    "fs1, dzm %u; lac %l; and [1]; dac %cn; lac %t; ral 1s; ior %cn; lia\n" \
    "lac %p1; sub [0200000]; sma; jmp fs2; law 1; dac %u; lac %p1; rcl 1s; jmp fs3\n" \
    "fs2, lac %p1\n" \
    "fs3,\n"

// The am1 of the exact functions, which work on a double's words.
//
// FXFRAC is a table of masks 2^k - 1, k from 17 down to 0.
// A value whose exponent e is 1 to 17 has its point in the middle word, and
// entry e masks that word's bits below the point.
// One whose e is 18 to 34 has its point in the low word, masked by entry
// e - 18.
//
// FXTRUNC takes v toward zero to an integer.
//
// FXUP is what follows once v is to go away from zero to the next integer,
// t the mask.
// It is entered at um with the point in the middle word and at ul with it in
// the low word.
// The bits below the point are set and 1 is added in the last place, so the
// carry gives the integer.
// sign puts v's sign on AC, and the code goes on at ux.
//
// FXAWAY takes x away from zero to an integer, one being the middle word of
// 1 with x's sign.
//
// FXNORM moves the value h 2^18 + l, not 0, up until h's bit 0200000 is 1,
// and takes the places from e.
// c and t are scratch.
#define FXFRAC \
    "ftb, 0377777; 0177777; 077777; 037777; 017777; 07777; 03777; 01777; 0777\n" \
    "0377; 0177; 077; 037; 017; 7; 3; 1; 0\n"

#define FXTRUNC(v) \
    "lac %" #v "; sub [1]; spa; jmp tz; sub [0d17]; sma; jmp tl; add [ftb+0d18]; dap tm\n" \
    "tm, lac .; cma; and %" #v "+1; dac %" #v "+1; dzm %" #v "+2; jmp tx\n" \
    "tl, sub [0d17]; sma; jmp tx; add [ftb+0d17]; dap tn\n" \
    "tn, lac .; cma; and %" #v "+2; dac %" #v "+2; jmp tx\n" \
    "tz, dzm %" #v "; dzm %" #v "+1; dzm %" #v "+2; jmp tx\n" \
    FXFRAC \
    "tx, szo i spa sma"

#define FXUP(sign) \
    "um, dzm %x+2; lac %x+1; ior %t; and [0377777]; jmp u2\n" \
    "ul, lac %x+2; ior %t; dac %x+2; sad [0777777]; jmp u1; idx %x+2; jmp ux\n" \
    "u1, dzm %x+2; lac %x+1; and [0377777]\n" \
    "u2, add [1]; sma; jmp u3; idx %x; lac [0200000]\n" \
    "u3, " sign "dac %x+1; jmp ux\n"

#define FXAWAY(sign, one) \
    "lac %x; sub [1]; spa; jmp ao; sub [0d17]; sma; jmp al; add [ftb+0d18]; dap am\n" \
    "am, lac .; dac %t; and %x+1; ior %x+2; sza; jmp um; jmp ux\n" \
    "al, sub [0d17]; sma; jmp ux; add [ftb+0d17]; dap an\n" \
    "an, lac .; dac %t; and %x+2; sza; jmp ul; jmp ux\n" \
    "ao, lac %x+1; sza i; jmp ux; law 1; dac %x; lac [" one "]; dac %x+1; dzm %x+2; jmp ux\n" \
    FXUP(sign) \
    FXFRAC \
    "ux, szo i spa sma"

#define FXNORM(e, h, l) \
    "n0, lac %" #h "; sza; jmp n1; lac %" #l "; cli; rcr 1s; dac %" #h "; dio %" #l "\n" \
    "lac %" #e "; sub [0d17]; dac %" #e "; jmp n0\n" \
    "n1, and [0377000]; sza; jmp n2; lac %" #h "; lio %" #l "; rcl 8s; dac %" #h "; dio %" #l "\n" \
    "lac %" #e "; sub [0d8]; dac %" #e "\n" \
    "n2, dzm %c; lac %" #h "; lio %" #l "; rcl 1s\n" \
    "n3, spa; jmp n4; rcl 1s; dac %t; idx %c; lac %t; jmp n3\n" \
    "n4, rcr 1s; dac %" #h "; dio %" #l "; lac %" #e "; sub %c; dac %" #e "\n"

// Returns 1 and the series of the table cP at x, |x| < 1, for a sum in
// [1/4, 2).
// The error is a few times 2^-34, the least for a small x.
static double
fxSeries(double x, const int *cP)
{
int h;
int l;
int k;                              // places right to shift |x|
int w1;                             // x
int w0;
int p1;                             // the series so far
int p0;
int t;
int u;
int cn;                             // steps left, negative

    __asm(
        "lac %x+1; and [0377777]; dac %h; lac %x+2; dac %l; dzm %w1; dzm %w0\n"
        // An x under 2^-36 counts as 0.
        "lac %x; cma; add [0]; sub [0d36]; sma; jmp f3; add [0d27]\n"
        "f1, spa; jmp f2; dac %k; lac %h; lio %l; scr 9s; dac %h; dio %l; lac %k; sub [0d9]; jmp f1\n"
        "f2, add [fsr+0d9]; dap f4; lac %h; lio %l\n"
        "f4, xct .; dac %w1; lai; rar 1s; and [0377777]; dac %w0\n"
        "lac %x+1; sma; jmp f3; lac %w1; cma; dac %w1; lac %w0; cma; dac %w0\n"
        "f3, lac i %cP; dac %cn; idx %cP; lac i %cP; dac %p0; idx %cP; lac i %cP; dac %p1\n"
        // p = p x + c.
        "f5, lac %p1; mul %w0; dac %t; lac %p0; mul %w1; dac %u; lac %p1; mul %w1; rir 1s; swp\n"
        "add %t; szo; jda car; add %u; szo; jda car; dac %t; idx %cP; lac %t\n"
        "add i %cP; szo; jda car; dac %p0; idx %cP; lai; add i %cP; dac %p1; isp %cn; jmp f5\n"
        // 1 more, the low word made positive first.
        "f6, lac %p0; sma; jmp f7; and [0377777]; add [1]; dac %p0; lac %p1; sub [1]; dac %p1\n"
        "f7, lac %p0; ral 1s; lia; lac %p1; add [0400000]; spa; jmp f8\n"
        "dac %x+1; dio %x+2; dzm %x; and [0200000]; sza; jmp fx\n"
        "lac %x+1; rcl 1s; dac %x+1; dio %x+2; law i 1; dac %x; jmp fx\n"
        "f8, rcr 1s; dac %x+1; dio %x+2; law 1; dac %x; jmp fx\n"
        FXCAR
        // A shift right k places.
        "fsr, nop; scr 1s; scr 2s; scr 3s; scr 4s; scr 5s; scr 6s; scr 7s; scr 8s\n"
        "fx, szo i spa sma");
    return x;
}

// Returns f, from 1/2 to 1, with x^n = f 2^*kP, for x > 0 and n from 1 to
// 1,024, or with (x/e)^n when byE is 1.
// Notes:
// - A value is a fraction of three words, of 17, 17 and 14 bits, the last
//   three places up, so the error is about n 2^-44, and f is rounded.
// - The bits of n are taken from the top, a square for each and one more
//   product for a 1.
// - mp, called by jsp, is r = r q.
//   The columns below 2^-34 are summed in eighths, so that five of them fit
//   a word, and the one above them counts its carries as a 1 rotated left.
static double
power(double x, int n, int byE, int *kP)
{
int r2;
int r1;
int r0;
int re;                             // r's exponent
int q2;
int q1;
int q0;
int qe;
int b2;                             // x, or x/e
int b1;
int b0;
int be;
int m;                              // n's bits left, then a 1
int c;
int t;
int u;
int v;

    __asm(
        "lac %x; dac %re; lac %x+1; dac %r2; lac %x+2; rar 1s; and [0377777]; dac %r1\n"
        "lac %x+2; and [1]; rar 2s; dac %r0\n"
        "lac %n; ral 1s; add [1]\n"
        "k1, spa; jmp k2; ral 1s; jmp k1\n"
        "k2, and [0377777]; ral 1s; dac %m; lac %byE; sza i; jmp k3\n"
        // 1/e.
        "lac [0274265]; dac %q2; lac [0143305]; dac %q1; lac [0235720]; dac %q0; law i 1; dac %qe; jsp mp\n"
        "k3, lac %r2; dac %b2; lac %r1; dac %b1; lac %r0; dac %b0; lac %re; dac %be\n"
        "k4, lac %m; sad [0400000]; jmp k6\n"
        "lac %r2; dac %q2; lac %r1; dac %q1; lac %r0; dac %q0; lac %re; dac %qe; jsp mp\n"
        "lac %m; sma; jmp k5\n"
        "lac %b2; dac %q2; lac %b1; dac %q1; lac %b0; dac %q0; lac %be; dac %qe; jsp mp\n"
        "k5, lac %m; and [0377777]; ral 1s; dac %m; jmp k4\n"
        "mp, dap mx\n"
        "lac %r2; mul %q0; sar 3s; dac %c; lac %r0; mul %q2; sar 3s; add %c; dac %c\n"
        "lac %r1; mul %q1; sar 3s; add %c; dac %c\n"
        "lac %r2; mul %q1; dac %u; lai; rar 1s; sar 3s; add %c; dac %c\n"
        "lac %r1; mul %q2; dac %v; lai; rar 1s; sar 3s; add %c; cli\n"
        "scr 7s; scr 7s; rir 1s; dio %r0; dac %c\n"
        "lac %r2; mul %q2; dac %t; lai; rar 1s; lio [1]\n"
        "add %u; sma; jmp m1; and [0377777]; ril 1s\n"
        "m1, add %v; sma; jmp m2; and [0377777]; ril 1s\n"
        "m2, add %c; sma; jmp m3; and [0377777]; ril 1s\n"
        // 1, 2 or 4 is a carry of 0, 1 or 2.
        "m3, dac %r1; lai; rar 1s; and [3]; add %t; dac %r2; lac %re; add %qe; dac %re\n"
        "lac %r2; and [0200000]; sza; jmp mx\n"
        // Under a half, so up one place.
        "lac %re; sub [1]; dac %re; lac %r0; ral 1s; dac %c; and [0377777]; dac %r0\n"
        "lac %r1; ral 1s; lia; lac %r2; rcl 1s; dac %r2; lai; rar 1s; dac %r1\n"
        "lac %c; sma; jmp mx; idx %r1\n"
        "mx, jmp .\n"
        // f's low word takes r0's top bit, once a half is added below it.
        "k6, lac %r0; add [0100000]; dac %r0; sma; jmp k7\n"
        "idx %r1; sma; jmp k7; dzm %r1; idx %r2; sma; jmp k7; lac [0200000]; dac %r2; idx %re\n"
        "k7, lac %r0; and [0200000]; ral 2s; dac %c; lac %r1; ral 1s; ior %c; dac %x+2\n"
        "lac %r2; dac %x+1; dzm %x\n"
        "szo i spa sma");
    *kP = re;
    return x;
}

// Returns x truncated toward zero, exact.
static double
trunc0(double x)
{
    __asm(FXTRUNC(x));
    return x;
}

// Returns the square root of x, rounded to nearest.
// x's fraction M is taken as f in [1/4, 1), with x's exponent halved, and the
// root is a 2^18 + b over 2^35.
// Two Newton steps in one word from a straight line give a, the root of f's
// top 34 bits.
// One divide of the remainder gives b, and b's square over 8 a its
// correction, which the rounding takes in.
double
sqrt(double x)
{
int m;                              // the bit of M below f's 34
int k;                              // f's high word
int j;                              // and its low word
int a;
int b;
int r;                              // the remainder
int t;

    if( ISZERO(x) )
    {
        return x;
    }
    if( ISNEG(x) )
    {
        errno = EDOM;
        return 0;
    }
    __asm(
        // The exponent is e / 2 rounded up, and an odd e moves M down one
        // place.
        // The shift leaves its top bit 1 when e is even.
        "lac %x; add [0d2049]; rar 1s; dac %t; and [0377777]; sub [0d1024]; dac %x\n"
        "lac %t; sma; jmp q1\n"
        "lac %x+2; rar 1s; and [0400000]; dac %m\n"
        "lac %x+1; lio %x+2; sad [0377777]; jmp qt; jmp q2\n"
        "q1, lac %x+2; rar 2s; and [0600000]; dac %m; lac %x+1; lio %x+2; scr 1s\n"
        "q2, dac %k; dio %j\n"
        // A line through sqrt at 1/4 and 1, within 6% and above it, so the
        // divides fit.
        "mul [0252525]; add [0125254]; dac %a; lac %k; lio %j; div %a; nop\n"
        // The mean, rounded up, so that a is not too small.
        "sub %a; add [1]; sar 1s; add %a; dac %a; lac %k; lio %j; div %a; nop\n"
        "sub %a; sar 1s; add %a; dac %a\n"
        // The remainder, its high word -1, 0 or 1, added mod 2^18 - 1.
        "mul %a; rir 1s; dio %r; sub %k; cma; rar 1s; dac %t\n"
        "lac %j; rar 1s; and [0377777]; sub %r; add %t; dac %r\n"
        "sma; jmp q3; add %a; sma sza; jmp q3\n"
        // a is one too large.
        "lac %a; sub [1]; dac %a; add %a; add [1]; add %r; dac %r\n"
        "q3, lac %r; cli; spa; cli cmi; div %a; jmp qh; dac %b\n"
        // r is what is left over a, first 0 or more, then less the
        // correction.
        // It is brought to 0 or less before the bits below are added, so that
        // no sum overflows.
        "lai; sma; jmp q4; add %a; dac %r; lac %b; sub [1]; dac %b; lac %r\n"
        "q4, dac %r; lac %b; mul %b; sar 2s; cma; add %r; sma sza; jmp qp\n"
        "qn, dac %r; lac %m; rar 1s; add %r; dac %r\n"
        // Round, r against half of a.
        "lac %a; sar 1s; dac %t; lac %r; spa; jmp q6; sub %t; spa; jmp q7; idx %b; jmp q7\n"
        "qp, sub %a; dac %r; idx %b; lac %r; jmp qn\n"
        "q6, add %t; sma; jmp q7; lac %b; sub [1]; dac %b\n"
        "q7, lac %b; add [0]; sma; jmp q8\n"
        // b is negative, so 2^18 - |b| below, and one less above.
        // A b of -1 is the pattern 0777777.
        "add [1]; sza i; lac [0777777]; dac %x+2; lac %a; sub [1]; dac %x+1; jmp qx\n"
        "q8, dac %x+2; lac %a; dac %x+1; jmp qx\n"
        // The remainder is a, so b is 2^17, and 1 more when r is over a half.
        "qh, lac %a; sar 1s; dac %t; lac %m; rar 1s; sub [0100000]; sub %t\n"
        "sma; jmp q9; lac [0400000]; jmp q8\n"
        "q9, lac [0400001]; jmp q8\n"
        // f is 1 - d, d under 2^-17, and its root 1 - d/2.
        "qt, scr 1s; ior [0200000]; dac %x+1; dio %x+2\n"
        "qx, szo i spa sma");
    return x;
}

// Returns e^x.
// n is x / ln 2 rounded, and r = x - n ln 2 is taken mod 1, so only the
// fractions of x and of n ln 2 are formed.
// e^r is r + r^2 (c2 + ... + c8 r^6), plus 1, and n is added to its exponent.
double
exp(double x)
{
int n;
int k;                              // x's exponent and 1, or a shift
int a1;
int a0;
int w1;                             // r
int w0;
int p1;
int p0;
int t;
int u;
int cn;

    if( ISZERO(x) || (EXPW(x) < -34) )
    {
        return 1.0;
    }
    if( EXPW(x) <= 11 )
    {
        __asm(
            "lac %x+1; and [0377777]; dac %a1; lac %x; add [1]; dac %k; spa; jmp es\n"
            // n, for |x| of 1/4 and more.
            "add [xpw]; dap e1; lac %a1; mul [0270524]\n"
            "e1, mul .; spi; add [1]; dac %n\n"
            // The 34 bits of |x| below its point.
            "lac [xrt]; add %k; dap e3; lac %k; sub [0d11]; lio %x+2; spa; jmp e2\n"
            "lac e3; sub [2]; dac e3; lac %a1; scl 2s; jmp e3\n"
            "e2, lac %a1\n"
            "e3, xct .; and [0377777]; dac %a1; rir 1s; lai; and [0377777]; dac %a0\n"
            // Less n ln 2, ln 2 in three words.
            "lac %n; mul [0107173]; dac %t; lac %n; mul [0057737]; dac %u; rir 1s; dio %p0\n"
            "lac %a0; sub %t; sub %p0; cli; szo; jda car; dac %w0; dio %t\n"
            "lac %n; mul [0261344]; rir 1s; dio %p0; lac %a1; sub %p0; spa; add [0400000]\n"
            "sub %u; add %t; dac %w1; sub [0200000]; spa; jmp e4; sub [0200000]; dac %w1\n"
            // x's sign to r and n.
            "e4, lac %x+1; sma; jmp e5\n"
            "lac %w0; cma; dac %w0; lac %w1; cma; dac %w1; lac %n; cma; add [0]; dac %n\n"
            "e5, szo i spa sma\n"
            // The top terms in one word, 2^9 (c6 + c7 r + c8 r^2), then
            // c5 + r times them.
            "lac [0003205]; mul %w1; add [0032060]; mul %w1; add [0266026]; mul %w1; mul [0400]\n"
            "rir 1s; swp; add [0102577]; szo; jda car; dac %p0; lai; add [0002104]; dac %p1\n"
            // p = r (c2 + ...).
            "law etl; dap h2; law eth; dap h3; law i 4; dac %cn; jsp hor\n"
            // r + r p, with the products' lower halves summed in fourths, so
            // that this last step is rounded.
            "lac %p0; mul %w0; sar 2s; dac %u\n"
            "lac %p1; mul %w0; dac %t; rir 1s; lai; sar 2s; add %u; dac %u\n"
            "lac %p0; mul %w1; add %t; dac %t; rir 1s; lai; sar 2s; add %u\n"
            "add [040000]; mul [4]; add %t; dac %t\n"
            "lac %p1; mul %w1; rir 1s; swp; add %t; szo; jda car; add %w0; szo; jda car\n"
            // 1 more, the low word made positive first.
            "swp; add %w1; swp; sma; jmp e6; and [0377777]; add [1]; swp; sub [1]; swp\n"
            "e6, swp; add [0400000]; ril 1s; spa; jmp e7\n"
            "dac %x+1; dio %x+2; lac %n; jmp e8\n"
            "e7, rcr 1s; dac %x+1; dio %x+2; lac %n; add [1]\n"
            "e8, dac %x; jmp ex\n"
            // |x| under 1/4, so r = x, moved right by its exponent.
            "es, cma; add [1]; dac %k; lac %x+2; dac %a0; dzm %n\n"
            "e9, lac %k; sub [0d9]; sma; jmp e10; add [xrg+0d9]; dap e11; lac %a1; lio %a0\n"
            "e11, xct .; dac %w1; rir 1s; lai; and [0377777]; dac %w0; jmp e4\n"
            "e10, dac %k; lac %a1; lio %a0; scr 9s; dac %a1; dio %a0; jmp e9\n"
            FXCAR
            FXHOR
            // The coefficients, low words then high.
            "etl, 0125254; 0125270; 0000000; 0\n"
            "eth, 0012525; 0052525; 0200000; 0\n"
            // 2^k.
            "xpw, 1; 2; 4; 010; 020; 040; 0100; 0200; 0400; 01000; 02000; 04000; 010000\n"
            // A shift left k - 1 places, which drops the bits above the point.
            "xrt, scr 1s; nop; scl 1s; scl 2s; scl 3s; scl 4s; scl 5s; scl 6s; scl 7s; scl 8s; scl 9s\n"
            // A shift right k places.
            "xrg, nop; scr 1s; scr 2s; scr 3s; scr 4s; scr 5s; scr 6s; scr 7s; scr 8s\n"
            "ex, szo i spa sma");
        if( EXPW(x) < -2048 )
        {
            return 0;
        }
        if( EXPW(x) <= 2047 )
        {
            return x;
        }
    }
    else if( ISNEG(x) )
    {
        return 0;
    }
    errno = ERANGE;
    return HUGE_VAL;
}

// Returns the natural logarithm of x.
// With x = m 2^n, m in [1/sqrt 2, sqrt 2), z = m - 1 and s = z/(2 + z),
// log m is 2 s (1 + q), q = s^2 (c1 + ... + c4 s^6).
// For n = 0 the quotient 2s is taken with its leading zeros removed, k of
// them, so a result near 0 keeps its digits.
// Otherwise n ln 2 is added in fixed point.
double
log(double x)
{
int n;
int k;
int a;                              // 1 when m is under 1
int h;                              // the dividend
int l;
int d1;                             // the divisor
int d0;
int z1;                             // |2s| 2^k
int z0;
int a1;
int a0;
int w1;
int w0;
int p1;
int p0;
int t;
int u;
int cn;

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
    __asm(
        "lac %x+1; dac %h; lio %x+2; scr 1s; dac %d1; lai; rar 1s; and [0377777]; dac %d0\n"
        "lac %h; sub [0265012]; spa; jmp l2\n"
        // M, x's fraction, is m.
        // The divisor is (2 + z)/2 and the dividend 2 - 2m.
        "law 1; dac %a; lac %x; dac %n; lac %d1; add [0200000]; dac %d1\n"
        "lac %h; lio %x+2; rcl 1s; cma; dac %h; lai; rar 1s; sza i; jmp l1\n"
        "cma; add [0377777]; add [1]; ral 1s; dac %l; jmp l3\n"
        "l1, dac %l; idx %h; jmp l3\n"
        // M is m/2.
        // The divisor is (2 + z)/4 and the dividend m - 1.
        "l2, dzm %a; lac %x; sub [1]; dac %n; lac %d1; add [0100000]; dac %d1\n"
        "lac %h; sub [0200000]; lio %x+2; rcl 1s; dac %h; dio %l\n"
        "l3, law 1; dac %k; lac %n; sza; jmp l5\n"
        // n is 0, so the dividend moves up until the quotient is at least
        // about a half.
        "lac %h; ior %l; sza i; jmp lz; lac %d1; sar 1s; sub [0d700]; dac %t\n"
        "l4, lac %h; sub %t; sma; jmp l5\n"
        "lac %h; lio %l; rcl 1s; dac %h; dio %l; idx %k; jmp l4\n"
        // The quotient, a word at a time.
        "l5, lac %h; lio %l; div %d1; nop; dac %z1; dio %t\n"
        "mul %d0; cmi; dio %u; cma; add %t; sub [1]\n"
        "l6, sma; jmp l7; add %d1; dac %t; lac %z1; sub [1]; dac %z1; lac %t; jmp l6\n"
        "l7, lio %u; div %d1; nop; dac %z0\n"
        // 4s, by k - 1 places more.
        "dac %a0; lac %z1; dac %a1; law 1; sub %k; add [0]; sza i; jmp l9\n"
        "dac %cn; lac %a0; ral 1s; dac %a0\n"
        "l8, lac %a1; lio %a0; scr 1s; dac %a1; dio %a0; isp %cn; jmp l8\n"
        "lac %a0; rar 1s; and [0377777]; dac %a0\n"
        // w = 16 s^2, and p = 32 q.
        "l9,\n" FXSQR(a1, a0)
        FXHEAD("0007430", "0222071", "scr 9s", "0006315", "0723655")
        "law ltl; dap h2; law lth; dap h3; law i 2; dac %cn; jsp hor\n"
        // |log m| 2^k, 2s and 2s q.
        "lac %z1; dac %w1; lac %z0; dac %w0; law i 1; dac %cn; jsp hor\n"
        // p's low word is not negative, since every coefficient below c2 is
        // positive.
        "lac %p0; ral 1s; lia; lac %p1\n"
        "scr 5s; add %z1; dac %p1; lai; rar 1s; and [0377777]; add %z0; lio %p1\n"
        "szo; jda car; dac %p0; dio %p1\n"
        "lac %n; sza; jmp l11\n"
        // It is the result.
        "lac %p0; ral 1s; lia; lac %p1; sub [0200000]; sma; jmp l10\n"
        "idx %k; lac %p1; rcl 1s; dac %p1\n"
        "l10, dio %x+2; lac %k; cma; dac %x; lac %a; rar 1s; ior %p1; dac %x+1; jmp lx\n"
        "lz, dzm %x; dzm %x+1; dzm %x+2; jmp lx\n"
        // |n| 2 ln 2, and 2 log m added with n's sign times its own.
        // The value is k + p, k an integer.
        "l11, sma; jmp l12; cma; dac %u; lac %a; xor [1]; jmp l13\n"
        "l12, dac %u; lac %a\n"
        "l13, sza i; jmp l14; lac %p1; cma; dac %p1; lac %p0; cma; dac %p0\n"
        "l14, lac %u; mul [0137677]; add %p1; swp; rar 1s; add %p0; szo; jda car; dac %p0; dio %p1\n"
        "lac %u; mul [0142710]; add %u; dac %k; lai; rar 1s; add %p1; szo; jmp l15; dac %p1; jmp l16\n"
        "l15, and [0377777]; dac %p1; idx %k\n"
        // Each word is made positive.
        "l16, lac %p0; sma; jmp l17; and [0377777]; add [1]; dac %p0; lac %p1; sub [1]; dac %p1\n"
        "l17, lac %p1; sma; jmp l18; and [0377777]; add [1]; dac %p1; lac %k; sub [1]; dac %k\n"
        // k moves into the fraction, which is held in 36 bits.
        "l18, lac %p0; ral 1s; lia; lac %p1; rcl 1s; dac %h; dio %l; law i 1; dac %cn\n"
        "l19, lac %k; sza i; jmp l20; lac %h; lio %l; rcr 1s; dio %l\n"
        "lac %k; lio %h; scr 1s; dac %k; dio %h; idx %cn; jmp l19\n"
        "l20, lac %h; lio %l; rcr 1s; and [0377777]; dac %p1; dio %x+2; lac %cn; dac %x\n"
        "lac %n; and [0400000]; ior %p1; dac %x+1; jmp lx\n"
        FXCAR
        FXHOR
        "ltl, 0124773; 1; 0000036\n"
        "lth, 0252525; 0; 0\n"
        "lx, szo i spa sma");
    return x;
}

// Returns sin x for fn 0, cos x for fn 1 and tan x for fn 2.
// From |x| = 2^31 on, each is 0.
// Notes:
// - n is |x| 2/pi rounded, and v = |x|/2 - n pi/4 is taken mod 1 in three
//   words, so only the fractions of |x|/2 and of n pi/4 are formed.
//   An n past 17 bits takes away its high part first, as n 2^-17 times
//   2^17 pi/4, which is pi/4's words one along.
// - r = 2|v| is a double, s its exponent negated, so a sine near 0 keeps
//   its digits.
// - w = r^2, and cos r = 1 - p and sin r = r - r p/4, each p a series
//   in w.
static double
trig(double x, int fn)
{
double c;                           // the cosine's series, when tan needs both
int n;                              // mod 2^17
int m;                              // n, or its high part
int k;                              // 1 while m is n's high part
int h;                              // |x|, then r
int l;
int s;
int sx;                             // the sign x gives
int sg;                             // the sign of v
int a2;                             // v
int a1;
int a0;
int w1;
int w0;
int p1;
int p0;
int t;
int u;
int cn;

    if( ISZERO(x) )
    {
        return ( (fn == 1)?1.0:0.0 );
    }
    if( EXPW(x) > 31 )
    {
        return 0;
    }
    __asm(
        "lac %x+1; and [0377777]; dac %h; lac %x+2; dac %l; dzm %sg; dzm %n; dzm %k\n"
        "lac %fn; sad [1]; jmp t1; lac %x+1; jmp t2\n"
        "t1, cla\n"
        "t2, dac %sx; lac %x; spa; jmp tr; sub [0d11]; sma; jmp tb\n"
        // n for |x| under 2^10.
        // An n of 0 leaves r = |x|.
        "add [tpw+0d11]; dap t3; lac %h; mul [0242763]\n"
        "t3, mul .; spi; add [1]; sza i; jmp tr; dac %n; dac %m; lac %x; add [tst]; dap t5\n"
        // |x|/2 mod 1.
        // Its third word is 0 from |x| = 2 on.
        "t4, lac %h; lio %l\n"
        "t5, xct .; and [0377777]; dac %a1; lai; rar 1s; and [0377777]; dac %a0\n"
        "dzm %a2; lac %x; sub [2]; sma; jmp t8; lac %x; sza i; jmp t6\n"
        "lac %l; rar 2s; and [0200000]; jmp t7\n"
        "t6, lac %l; rar 3s; and [0300000]\n"
        "t7, dac %a2\n"
        // Less m pi/4, each word kept positive and the integer part dropped.
        "t8, law tpi; add %k\n"
        "t9, dap t14; add [1]; dap t11; add [1]; dap t10; lac %m\n"
        "t10, mul .; dac %u; lai; rar 1s; cma; add %a2; dac %a2; sma; jmp t36\n"
        "and [0377777]; add [1]; dac %a2; idx %u\n"
        "t36, lac %m\n"
        "t11, mul .; dac %t; lai; rar 1s; cma; add %a0; sma; jmp t12\n"
        "and [0377777]; add [1]; dac %a0; idx %t; lac %a0\n"
        "t12, sub %u; sma; jmp t13; and [0377777]; add [1]; dac %a0; idx %t; jmp t37\n"
        "t13, dac %a0\n"
        "t37, lac %m\n"
        "t14, mul .; lai; rar 1s; cma; add %a1; sma; jmp t15; and [0377777]; add [1]\n"
        "t15, sub %t; sma; jmp t16; and [0377777]; add [1]\n"
        "t16, dac %a1; lac %k; sza i; jmp t17\n"
        "dzm %k; lac %n; dac %m; law tpi; jmp t9\n"
        // v past a half is v - 1, and |v| its complement.
        "t17, lac %a1; sub [0200000]; spa; jmp t18; lac [0400000]; dac %sg\n"
        "lac %a1; xor [0377777]; dac %a1; lac %a0; xor [0377777]; dac %a0\n"
        "lac %a2; xor [0377777]; dac %a2\n"
        // r, moved up until its top bit is 1, the third word's bits
        // following.
        "t18, lac %a0; ral 1s; lia; lac %a1; rcl 1s; dac %h; dio %l; dzm %s\n"
        "lac %a2; ral 3s; dac %t; and [3]; ior %l; dac %l; lac %t; and [0777770]; dac %a2\n"
        "t19, lac %h; sub [0200000]; sma; jmp t20\n"
        "idx %s; lac %h; lio %l; rcl 1s; dac %h\n"
        "lai; lio %a2; spi; ior [1]; dac %l; ril 1s; dio %a2; jmp t19\n"
        "tr, lac %x; cma; add [0]; dac %s\n"
        // w = r^2, 0 for an r under 2^-18.
        "t20, dzm %w1; dzm %w0; lac %s; sub [0d18]; sma; jmp t23\n"
        "add [0d9]; spa; jmp t21; add [tsr]; dap t22; lac %h; lio %l; scr 9s; jmp t22\n"
        "t21, add [tsr+0d9]; dap t22; lac %h; lio %l\n"
        "t22, xct .; dac %a1; lai; rar 1s; and [0377777]; dac %a0\n"
        FXSQR(a1, a0)
        "t23, lac %fn; sad [2]; jmp tc; add %n; rar 1s; sma; jmp ts\n"
        // The cosine, 1 - p, and 1 when p is 0.
        "tc,\n" FXHEADN("0775560", "0320017", "scr 9s; scr 6s", "0000266", "0013264")
        "law tcl; dap h2; law tch; dap h3; law i 3; dac %cn; jsp hor\n"
        "lac %p0; ior %p1; sza i; jmp t25; dzm %c; lac [0377777]; sub %p1; dac %p1\n"
        "lac %p0; sma sza; jmp t24; cma; add [0]; ral 1s; lia; lac %p1; add [1]; jmp t26\n"
        "t24, cma; add [0377777]; add [1]; ral 1s; lia; lac %p1; jmp t26\n"
        "t25, law 1; dac %c; lac [0200000]; cli\n"
        "t26, dac %c+1; dio %c+2; lac %fn; sad [2]; jmp ts\n"
        // The sign is n + fn's second bit and x's.
        "add %n; rar 2s; xor %sx; and [0400000]; ior %c+1; dac %x+1\n"
        "lac %c; dac %x; dio %x+2; jmp tx\n"
        // The sine, r - r p/4.
        "ts,\n" FXHEADN("0777126", "0134354", "scr 9s; scr 6s", "0000150", "0006375")
        "law tsl; dap h2; law tsh; dap h3; law i 3; dac %cn; jsp hor\n"
        "lac %h; dac %w1; lac %l; rar 1s; and [0377777]; dac %w0; law i 1; dac %cn; jsp hor\n"
        FXPOS
        "scr 2s\n"
        FXSUB
        "dac %p1; dio %x+2; lac %s; add %u; cma; add [0]; dac %x\n"
        // The sign is n + fn's second bit, v's and x's.
        // For tan it is n's low bit in place of the second.
        "lac %fn; sad [2]; jmp t27; add %n; rar 2s; jmp t28\n"
        "t27, lac %n; rar 1s\n"
        "t28, xor %sg; xor %sx; and [0400000]; ior %p1; dac %x+1; jmp tx\n"
        // n for |x| of 2^10 and more, |x|'s fraction times 2/pi in 34 bits
        // and a correction from the bits below them.
        "tb, lac %h; mul [0006671]; dac %t; lai; rar 1s; sar 2s; dac %u\n"
        "lac %l; rar 1s; and [0377777]; mul [0242763]; dac %a2; lai; rar 1s; sar 2s\n"
        "add %u; add [0043062]; mul [4]; add %a2; dac %a2\n"
        "lac %h; mul [0242763]; rir 1s; swp; add %t; szo; jda car; add %a2; szo; jda car\n"
        "swp; ril 1s; dac %a1; dio %a0\n"
        // Down to an integer and the bit below it, 3 to 23 places.
        "lac [0d34]; sub %x\n"
        "t29, sub [0d9]; spa; jmp t30\n"
        "dac %u; lac %a1; lio %a0; scr 9s; dac %a1; dio %a0; lac %u; jmp t29\n"
        "t30, add [tsr+0d9]; dap t31; lac %a1; lio %a0\n"
        "t31, xct .; dac %m; rir 1s; lai; and [0377777]; spi; jmp t33\n"
        "t32, dac %n; law 1; dac %k\n"
        // |x|/2 mod 1, from |x|'s fraction up x's exponent less 1 places.
        "lac %x; sub [1]\n"
        "t34, sub [0d9]; spa; jmp t35\n"
        "dac %u; lac %h; lio %l; scl 9s; dac %h; dio %l; lac %u; jmp t34\n"
        "t35, add [tst+0d10]; dap t5; jmp t4\n"
        "t33, add [1]; szo i; jmp t32; idx %m; cla; jmp t32\n"
        FXCAR
        FXHOR
        // pi/4.
        "tpi, 0311037; 0265210; 0205506; 0021514\n"
        // The series, low words then high.
        "tcl, 0652526; 0; 0\n"
        "tch, 0765252; 0200000; 0\n"
        "tsl, 0756735; 0125253; 1; 2\n"
        "tsh, 0767356; 0252525; 0; 0\n"
        // 2^k.
        "tpw, 1; 2; 4; 010; 020; 040; 0100; 0200; 0400; 01000; 02000\n"
        // A shift left k - 1 places.
        "tst, scr 1s; nop; scl 1s; scl 2s; scl 3s; scl 4s; scl 5s; scl 6s; scl 7s; scl 8s; scl 9s\n"
        // A shift right k places.
        "tsr, nop; scr 1s; scr 2s; scr 3s; scr 4s; scr 5s; scr 6s; scr 7s; scr 8s\n"
        "tx, szo i spa sma");
    if( fn != 2 )
    {
        return x;
    }
    // Neither is 0, since no double under 2^31 but 0 reduces to an r of 0,
    // as going through every multiple of pi/2 has shown.
    return ( ((n & 1) != 0)?(c / x):(x / c) );
}

// Returns the sine of x.
double
sin(double x)
{
    return trig(x, 0);
}

// Returns the cosine of x.
double
cos(double x)
{
    return trig(x, 1);
}

// Returns the tangent of x.
double
tan(double x)
{
    return trig(x, 2);
}

// Returns the arc tangent of x, from t = |x|.
// Notes:
// - With c = 9/16 and at most one quotient, z is
//   t, and the result atan z, below about .27,
//   (t - c)/(1 + c t), and atan c + atan z, to 1,
//   (1 - c t)/(t + c), and pi/2 - atan c - atan z, to about 3.7,
//   1/t, and pi/2 - atan z, past it.
//   So |z| is under .285.
// - atan z is z - z p/8, p a series in w = (2z)^2.
double
atan(double x)
{
int f;                              // -1, 0 or 1, for no quotient, t < 1 and t >= 1
int g;                              // 1 when atan z is taken away
int h;                              // t
int l;
int s;                              // places left to shift the quotient
int k1;                             // the constant it is added to, less 1
int k0;
int d1;                             // the divisor
int d0;
int z1;                             // |2z|
int z0;
int w1;
int w0;
int p1;
int p0;
int t;
int u;
int cn;

    // Below 2^-17 the result is x, and from 2^35 pi/2.
    if( ISZERO(x) || (EXPW(x) < -17) )
    {
        return x;
    }
    if( EXPW(x) > 35 )
    {
        return ( ISNEG(x)?-PIO2:PIO2 );
    }
    __asm(
        "lac %x+1; and [0377777]; dac %h; lac %x+2; dac %l; dzm %f; dzm %g; dzm %s\n"
        "lac %x; sma sza; jmp a5; sza i; jmp a1; add [1]; sza; jmp a10\n"
        "lac %h; sub [0213412]; spa; jmp a10; lac %h; lio %l; scr 1s; jmp a2\n"
        // t to 1.
        // The divisor is (1 + c t)/2.
        "a1, lac %h; lio %l\n"
        "a2, dac %z1; lai; rar 1s; and [0377777]; dac %z0; mul [0110000]; dac %t\n"
        "lac %z1; mul [0110000]; rir 1s; swp; add %t; szo; jda car; dac %d0; lai; add [0200000]; dac %d1\n"
        "lac [0006260]; dac %k1; lac [0722466]; dac %k0; lac %z1; sub [0220000]; spa; jmp a4\n"
        "a3, dac %z1; jmp a11\n"
        "a4, cma; dac %z1; lac %z0; cma; add [0]; dac %z0; idx %g; jmp a11\n"
        // t from 1, m 2^e.
        "a5, idx %f; lac %x; sad [1]; jmp a6; sas [2]; jmp a8; lac %h; sub [0352703]; sma; jmp a8\n"
        // u is 2^-e, and the divisor (m + c u)/2.
        "a6, lac %x; rar 3s; cma; add [0300000]; dac %u; mul [0110000]; dac %t\n"
        "lac %h; lio %l; scr 1s; add %t; dac %d1; lai; rar 1s; and [0377777]; dac %d0\n"
        "lac [0016750]; dac %k1; lac [0601165]; dac %k0\n"
        "lac %l; rar 1s; and [0377777]; mul [0220000]; dac %t\n"
        "lac %h; mul [0220000]; rir 1s; swp; add %t; szo; jda car; dac %z0; lai; sub %u; spa; jmp a4\n"
        "jmp a3\n"
        // z = 1/t, the dividend 1/4 or 1/8 and the divisor m/2.
        "a8, idx %g; lac [0222077]; dac %k1; lac [0152421]; dac %k0; dzm %z0\n"
        "lac %h; lio %l; scr 1s; dac %d1; lai; rar 1s; and [0377777]; dac %d0\n"
        "lac [0100000]; dac %z1; lac %x; sub [3]; spa; jmp a11; dac %s; lac [040000]; dac %z1; jmp a11\n"
        // No quotient, and z = t, moved to its place.
        "a10, law i 1; dac %f; lac %x; cma; sub [0d10]; spa; jmp a20; add [asr]; dap a21\n"
        "lac %h; lio %l; scr 9s; jmp a21\n"
        "a20, add [asr+0d9]; dap a21; lac %h; lio %l\n"
        "a21, xct .; dac %z1; lai; rar 1s; and [0377777]; dac %z0; jmp a14\n"
        // The quotient, a word at a time.
        "a11, lac %z0; sma; jmp a12; and [0377777]; add [1]; dac %z0; lac %z1; sub [1]; dac %z1\n"
        "a12, lac %z0; ral 1s; lia; lac %z1; div %d1; nop; dac %z1; dio %t\n"
        "mul %d0; cmi; dio %u; cma; add %t; sub [1]\n"
        "a13, sma; jmp a15; add %d1; dac %t; lac %z1; sub [1]; dac %z1; lac %t; jmp a13\n"
        "a15, lio %u; div %d1; nop; dac %z0; lac %s; sza i; jmp a14\n"
        "cma; dac %cn; lac %z0; ral 1s; dac %z0\n"
        "a16, lac %z1; lio %z0; scr 1s; dac %z1; dio %z0; isp %cn; jmp a16\n"
        "lac %z0; rar 1s; and [0377777]; dac %z0\n"
        "a14,\n" FXSQR(z1, z0)
        FXHEADN("0731602", "0340564", "scr 8s", "0004443", "0255131")
        "law atl; dap h2; law ath; dap h3; law i 3; dac %cn; jsp hor\n"
        "lac %f; spa; jmp a17; lac %z1; dac %w1; lac %z0; dac %w0; jmp a18\n"
        "a17, lac %h; dac %w1; lac %l; rar 1s; and [0377777]; dac %w0\n"
        "a18, law i 1; dac %cn; jsp hor\n"
        FXPOS
        "scr 3s; dac %p1; dio %p0; lac %f; spa; jmp a30; sza i; jmp a22\n"
        // From t = 1 the sum is z's, and below it 2z's.
        "lac %p1; lio %p0; scr 1s; dac %p1; dio %p0\n"
        "lac %z0; ral 1s; lia; lac %z1; scr 1s; dac %z1; lai; rar 1s; and [0377777]; dac %z0\n"
        "a22, lac %p0; rar 1s; and [0377777]; cma; add %z0; dac %t; lac %p1; cma; add %z1; lio %t\n"
        "dac %t; lac %g; sza i; jmp a23; lac %t; cma; cmi; jmp a24\n"
        "a23, lac %t\n"
        "a24, add %k1; swp; add %k0; szo; jda car\n"
        // 1 more, the low word made positive first.
        "sma; jmp a25; and [0377777]; add [1]; swp; sub [1]; swp\n"
        "a25, ral 1s; swp; spa; jmp a26\n"
        "rcr 1s; ior [0200000]; dac %h; dio %x+2; lac %f; jmp a27\n"
        "a26, and [0377777]; add [1]; dac %h; dio %x+2; lac %f; sub [1]\n"
        "a27, dac %x; lac %x+1; and [0400000]; ior %h; dac %x+1; jmp ax\n"
        "a30, lac %p1; lio %p0\n"
        FXSUB
        "dac %h; dio %x+2; lac %x; sub %u; jmp a27\n"
        FXCAR
        FXHOR
        "atl, 0734606; 0124761; 1; 4\n"
        "ath, 0746314; 0252525; 0; 0\n"
        // A shift right k places.
        "asr, nop; scr 1s; scr 2s; scr 3s; scr 4s; scr 5s; scr 6s; scr 7s; scr 8s\n"
        "ax, szo i spa sma");
    return x;
}

// Returns atan(x / sqrt(1 - x^2)), with 1 - x^2 as (1 - |x|)(1 + |x|), the
// first factor exact, so x near 1 keeps its digits.
double
asin(double x)
{
double a;

    a = x;
    MIDW(a) = (MIDW(a) & 0377777);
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

// Returns 2 atan(sqrt((1 - x)/(1 + x))), which keeps its digits at both
// ends.
double
acos(double x)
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

// Returns the angle of (x, y), atan of the smaller over the larger, so the
// quotient never overflows, put in its quadrant.
// Both zero is EDOM.
double
atan2(double y, double x)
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

// Returns sinh x from e = exp(|x|), (e - 1/e)/2, and below 1 from
// t = e - 1, (t + t/(t + 1))/2, which keeps a small x's digits.
double
sinh(double x)
{
double a;
double e;
double s;

    a = x;
    MIDW(a) = (MIDW(a) & 0377777);
    if( ISZERO(a) || (EXPW(a) <= 0) )
    {
        e = expm1(a);
        s = ((e + (e / (e + 1.0))) * HALF);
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

// Returns cosh x, (e + 1/e)/2 with e = exp(|x|).
double
cosh(double x)
{
double e;

    e = exp(fabs(x));
    if( e == HUGE_VAL )
    {
        return HUGE_VAL;
    }
    return ((e + (1.0 / e)) * HALF);
}

// Returns tanh x, below 1/2 as t/(t + 2) with t = exp(2|x|) - 1, from 20 on
// as 1, and else as 1 - 2/(e + 1) with e = exp(2|x|).
double
tanh(double x)
{
double a;
double t;

    a = x;
    MIDW(a) = (MIDW(a) & 0377777);
    if( ISZERO(a) || (EXPW(a) < 0) )
    {
        t = expm1((a + a));
        t = (t / (t + 2.0));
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

// Returns log(x) / ln 10, with log's errors.
double
log10(double x)
{
    if( ISZERO(x) || ISNEG(x) )
    {
        return log(x);
    }
    return (log(x) * INVLN10);
}

// Returns x^y, EDOM for a negative x without an integer y or 0^y, y < 0.
// An integer y of at most 1024 whose result is well inside the range is
// power's, within about one last place, or two for a negative y.
// Any other is exp(y log x).
double
pow(double x, double y)
{
double r;
double lx;
int neg;
int n;
int ex;
int k;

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
        // x^n is within 2^+-2040 when 2^(ex-1) <= x < 2^ex.
        n = (int)fabs(y);
        ex = EXPW(x);
        if( ((ex >= 1) && (ex <= (2040 / n))) || ((ex < 1) && ((1 - ex) <= (2040 / n))) )
        {
            r = power(x, n, 0, &k);
            if( ISNEG(y) )
            {
                r = (1.0 / r);
                k = -k;
            }
            r = scale(r, k);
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

// Returns x's fraction, exact, and puts its integer part toward zero in *iP.
double
modf(double x, double *iP)
{
double i;
int s;                              // x's sign
int c;
int t;

    i = x;
    if( EXPW(x) <= 0 )
    {
        MIDW(i) = 0;
        LOWW(i) = 0;
        EXPW(i) = 0;
    }
    else
    {
        __asm(
            // The bits below the point, moved up, are the fraction.
            "lac %x; sub [0d18]; sma; jmp m2; add [ftb+0d18]; dap m1\n"
            "m1, lac .; dac %t; and %x+1; ior %x+2; sza i; jmp mz\n"
            "lac %t; cma; and %i+1; dac %i+1; dzm %i+2; lac %t; and %x+1; jmp m4\n"
            "m2, sub [0d17]; sma; jmp mz; add [ftb+0d17]; dap m3\n"
            "m3, lac .; dac %t; cma; and %i+2; dac %i+2; lac %t; and %x+2; sza i; jmp mz\n"
            "dac %x+2; cla\n"
            "m4, dac %t; lac %x+1; and [0400000]; dac %s; lac %t; dac %x+1\n"
            FXNORM(x, x+1, x+2)
            "lac %x+1; ior %s; dac %x+1; jmp mx\n"
            "mz, dzm %x; dzm %x+1; dzm %x+2; jmp mx\n"
            FXFRAC
            "mx, szo i spa sma");
    }
    *iP = i;
    return x;
}

// Returns the largest integer not above x.
double
floor(double x)
{
int t;

    if( ISNEG(x) )
    {
        __asm(FXAWAY("ior [0400000]; ", "0600000"));
    }
    else
    {
        __asm(FXTRUNC(x));
    }
    return x;
}

// Returns the smallest integer not below x.
double
ceil(double x)
{
int t;

    if( ISNEG(x) )
    {
        __asm(FXTRUNC(x));
    }
    else
    {
        __asm(FXAWAY("", "0200000"));
    }
    return x;
}

// The am1 of fmod and remquo, |x| 2^k mod |y| by long division, for x and y
// not zero.
// A magnitude M is held as 2 (h 2^17 + m) + b, h and m of 17 bits.
// The divisor is d1, dm and db, and h, m and b are the remainder so far,
// less than it.
// A digit of j places is 17, or at most 9 when fewer than 17 are left.
// The remainder moved up j places is A 2^18 + 2 z, and q = A / d1 is the
// digit, or up to 2 more.
//
// FXSTART unpacks x and y and makes the first digit, 0 or 1.
// FXDIGITS does k places more, and goes on at de with the remainder, or at dz
// when it is 0.
// qfix, qvar and qend keep the quotient, for remquo.
//
// FXTAIL is tl, called by jsp, which makes h, m less c, and b a remainder.
// It takes the borrows, and while the value is negative it adds the divisor
// and takes 1 from q.
// AC and IO are not preserved.
#define FXSTART \
    "lac %x+1; and [0377777]; sub %d1; dac %h\n" \
    "lac %x+2; and [1]; sub %db; dzm %c; sma; jmp d1a; law 1; dac %c\n" \
    "d1a, dac %b; lac %x+2; rar 1s; and [0377777]; sub %dm; dac %m; law 1; dac %q; jsp tl\n"

#define FXSPLIT \
    "lac %y+1; and [0377777]; dac %d1; lac %y+2; and [1]; dac %db\n" \
    "lac %y+2; rar 1s; and [0377777]; dac %dm\n"

#define FXDIGITS(qfix, qvar, qend) \
    "d0, lac %h; ior %m; ior %b; sza i; jmp dz; lac %k; sza i; jmp de\n" \
    "sub [0d17]; spa; jmp d2\n" \
    "dac %k; " qfix "lac %b; rar 2s; dac %z; lac %m; ral 1s; lia; lac %h; jmp d5\n" \
    "d2, lac %k; sub [0d9]; spa; jmp d3; dac %k; cla; jmp d4\n" \
    "d3, dzm %k; cma\n" \
    "d4, dac %t; add [dsr]; dap d6; lac %t; add [dsl]; dap d7; " qvar "\n" \
    "lac %m; ral 1s; ior %b; dac %t; lia; cla\n" \
    "d7, xct .; lai; and [0377777]; dac %z; lac %h; lio %t; scr 9s\n" \
    "d6, xct .; rcl 1s\n" \
    "d5, div %d1; jmp d8; dac %q; dio %h\n" \
    "d9, lac %q; mul %dm; dac %t; rir 1s; dio %u; lac %h; sub %t; dac %h\n" \
    "dzm %b; lac %db; sza i; jmp d10; lac %q; and [1]; dac %b; add %q; rar 1s\n" \
    "d10, dac %c; lac %z; sub %u; dac %m; jsp tl; " qend "jmp d0\n" \
    /* The top words are equal, so the digit is the largest there is. */ \
    "d8, lac [0377777]; dac %q; lac %m; add %d1; dac %h; jmp d9\n" \
    "dsr, nop; scr 1s; scr 2s; scr 3s; scr 4s; scr 5s; scr 6s; scr 7s; scr 8s\n" \
    "dsl, rcl 8s; rcl 7s; rcl 6s; rcl 5s; rcl 4s; rcl 3s; rcl 2s; rcl 1s; nop\n"

#define FXTAIL \
    "tl, dap t9\n" \
    "lac %m; sma; jmp t1; and [0377777]; add [1]; dac %m; lac %h; sub [1]; dac %h; lac %m\n" \
    "t1, sub %c; sma; jmp t2; and [0377777]; add [1]; dac %m; lac %h; sub [1]; dac %h; jmp t3\n" \
    "t2, dac %m\n" \
    "t3, lac %h; sma\n" \
    "t9, jmp .; add %d1; dac %h; lac %q; sub [1]; dac %q\n" \
    "lac %b; and %db; dac %t; lac %b; xor %db; dac %b\n" \
    "lac %m; add %dm; sma; jmp t4; and [0377777]; dac %m; idx %h; lac %m\n" \
    "t4, add %t; sma; jmp t2; dzm %m; idx %h; jmp t3\n"

// Returns x - n y with x's sign, |result| < |y|, exact, and EDOM for a y of 0.
double
fmod(double x, double y)
{
int k;                              // the places still to divide
int d1;                             // the divisor
int dm;
int db;
int h;                              // the remainder
int m;
int b;
int q;                              // a digit
int z;
int c;
int t;
int u;

    if( ISZERO(y) )
    {
        errno = EDOM;
        return 0;
    }
    k = (EXPW(x) - EXPW(y));
    if( (k < 0) || ISZERO(x) )
    {
        return x;
    }
    __asm(
        FXSPLIT
        FXSTART
        FXDIGITS("", "", "")
        "dz, dzm %x; dzm %x+1; dzm %x+2; jmp dx\n"
        // The remainder has y's exponent.
        "de, lac %y; dac %x; lac %m; ral 1s; ior %b; dac %m\n"
        FXNORM(x, h, m)
        "lac %x; add [0d2048]; spa; jmp dz\n"
        "lac %x+1; and [0400000]; ior %h; dac %x+1; lac %m; dac %x+2; jmp dx\n"
        FXTAIL
        "dx, szo i spa sma");
    return x;
}

// Returns m with x = m 2^*eP, m in [1/2, 1), or 0 for 0, by moving the
// exponent word out.
double
frexp(double x, int *eP)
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

// Returns x 2^k.
double
ldexp(double x, int k)
{
    return scale(x, k);
}

// C99's functions.

// Returns a b without the operator overflowing.
// A result past the range is ERANGE and HUGE_VAL with its sign, as scale
// gives it.
static double
mulChk(double a, double b)
{
int e;

    if( ISZERO(a) || ISZERO(b) )
    {
        return 0;
    }
    // A product below 2^2046 is formed as it is, any other from the two
    // magnitudes in [1/2, 1) and scaled, the same rounding either way.
    e = (EXPW(a) + EXPW(b));
    if( e <= 2046 )
    {
        return (a * b);
    }
    EXPW(a) = 0;
    EXPW(b) = 0;
    return scale((a * b), e);
}

// Returns a / b, b not zero, past the range as mulChk.
static double
divChk(double a, double b)
{
int e;

    if( ISZERO(a) )
    {
        return 0;
    }
    e = (EXPW(a) - EXPW(b));
    if( e <= 2045 )
    {
        return (a / b);
    }
    EXPW(a) = 0;
    EXPW(b) = 0;
    return scale((a / b), e);
}

// Returns a + b, past the range as mulChk.
// Two values below 2^2046 cannot pass it, and any other pair is halved
// first.
static double
addChk(double a, double b)
{
    if( ISZERO(a) || ISZERO(b) )
    {
        return (a + b);
    }
    if( (EXPW(a) < 2047) && (EXPW(b) < 2047) )
    {
        return (a + b);
    }
    return scale((scale(a, -1) + scale(b, -1)), 1);
}

// Returns |x| with y's sign.
// There is no -0, so a y of 0 gives |x|, and an x of 0 gives 0.
double
copysign(double x, double y)
{
    if( !ISZERO(x) )
    {
        MIDW(x) = ((MIDW(x) & 0377777) | (MIDW(y) & 0400000));
    }
    return x;
}

// Returns x - y when x > y, else 0.
double
fdim(double x, double y)
{
    if( !(x > y) )
    {
        return 0;
    }
    // Two values below 2^2046 cannot pass the range.
    if( (EXPW(x) < 2047) && (EXPW(y) < 2047) )
    {
        return (x - y);
    }
    return addChk(x, -y);
}

// Returns the larger of x and y.
double
fmax(double x, double y)
{
    return ( (x < y)?y:x );
}

// Returns the smaller of x and y.
double
fmin(double x, double y)
{
    return ( (x > y)?y:x );
}

// Returns x truncated toward zero.
double
trunc(double x)
{
    __asm(FXTRUNC(x));
    return x;
}

// Returns the nearest integer, a half away from zero.
// The first bit below the point decides.
double
round(double x)
{
int t;

    __asm(
        "lac %x; sub [1]; spa; jmp ro; sub [0d17]; sma; jmp rl; add [ftb+0d18]; dap rm\n"
        "rm, lac .; dac %t; sza i; jmp rn\n"
        // The mask's top bit.
        "rar 1s; xor %t; and [0377777]; and %x+1; sza; jmp um\n"
        "rt, lac %t; cma; and %x+1; dac %x+1; dzm %x+2; jmp ux\n"
        // The point is between the words.
        "rn, lac %x+2; spa; jmp um; jmp rt\n"
        "rl, sub [0d17]; sma; jmp ux; add [ftb+0d17]; dap rp\n"
        "rp, lac .; dac %t; rar 1s; xor %t; and [0377777]; and %x+2; sza; jmp ul\n"
        "lac %t; cma; and %x+2; dac %x+2; jmp ux\n"
        // |x| is under 1, and at least a half when e is 0 and x is not.
        "ro, add [1]; sza; jmp rz; lac %x+1; sza i; jmp ux\n"
        "law 1; dac %x; lac %x+1; and [0400000]; ior [0200000]; dac %x+1; dzm %x+2; jmp ux\n"
        "rz, dzm %x; dzm %x+1; dzm %x+2; jmp ux\n"
        FXUP("dac %t; lac %x+1; and [0400000]; ior %t; ")
        FXFRAC
        "ux, szo i spa sma");
    return x;
}

// Returns round(x), since the package's only rounding is to the nearest
// with a tie away from zero.
double
rint(double x)
{
    return round(x);
}

// Returns round(x), as rint does.
double
nearbyint(double x)
{
    return round(x);
}

// Returns round(x) as a long.
// Past a long's range it is ERANGE and LONG_MAX with the sign.
long
lround(double x)
{
long r;
int t;

    if( ISZERO(x) || (EXPW(x) < 0) )
    {
        return 0;
    }
    if( EXPW(x) >= 36 )
    {
        errno = ERANGE;
        return ( ISNEG(x)?-LONG_MAX:LONG_MAX );
    }
    __asm(
        // M moves down 35 - e places, the last one apart, since the bit it
        // drops rounds.
        "lac %x+1; and [0377777]; dac %r; lac %x+2; dac %r+1; lac [0d35]; sub %x; sza i; jmp l4\n"
        "sub [1]\n"
        "l1, sub [0d9]; spa; jmp l2\n"
        "dac %t; lac %r; lio %r+1; scr 9s; dac %r; dio %r+1; lac %t; jmp l1\n"
        "l2, add [lsr+0d9]; dap l3; lac %r; lio %r+1\n"
        "l3, xct .; dio %t; scr 1s; dac %r; dio %r+1; lac %t; and [1]; sza i; jmp l4\n"
        // idx would take 0777776 to 0, so an even word has its low bit set.
        "lac %r+1; sad [0777777]; jmp l5; ior [1]; sas %r+1; jmp l6; idx %r+1; jmp l4\n"
        "l5, dzm %r+1; idx %r; jmp l4\n"
        "l6, dac %r+1\n"
        "l4, lac %x+1; sma; jmp lx; lac %r; cma; dac %r; lac %r+1; cma; dac %r+1; jmp lx\n"
        "lsr, nop; scr 1s; scr 2s; scr 3s; scr 4s; scr 5s; scr 6s; scr 7s; scr 8s\n"
        "lx, szo i spa sma");
    return r;
}

// Returns lround(x), as rint is round.
long
lrint(double x)
{
    return lround(x);
}

// Returns x - n y, exact, n the integer nearest x/y with a tie to the even
// one.
// *quoP takes n's low 16 bits with x/y's sign, and a y of 0 is EDOM.
// Notes:
// - fmod's division gives the remainder R of |x|, and one more |y| is taken
//   when R is past half of it.
// - For an |x| under |y| but at least about half of it, R is x's own
//   magnitude against y's one place down.
// - An R under DBL_MIN is 0, as any result there, and takes no more.
double
remquo(double x, double y, int *quoP)
{
int k;
int d1;
int dm;
int db;
int h;
int m;
int b;
int q;
int z;
int c;
int t;
int u;
int n;                              // the quotient's low 16 bits
unsigned s;                         // its top bit is the quotient's sign

    *quoP = 0;
    if( ISZERO(y) )
    {
        errno = EDOM;
        return 0;
    }
    k = (EXPW(x) - EXPW(y));
    if( (k < -1) || ISZERO(x) )
    {
        return x;
    }
    n = 0;
    s = (MIDW(x) ^ MIDW(y));
    __asm(
        FXSPLIT
        FXSTART
        "lac %k; sma; jmp dq\n"
        // |x| 2 / |y| is q and more, and x is the result up to 1 exactly.
        "lac %h; ior %m; ior %b; sza i; jmp dx; lac %q; sza i; jmp dx; jmp r4\n"
        "dq, lac %q; dac %n\n"
        FXDIGITS("dzm %n; ", "lac %t; add [dsl]; dap d11; ",
                 "lac %n; sza i; jmp d12; ral 1s; lia; cla\n"
                 "d11, xct .; lai\n"
                 "d12, ior %q; and [0177777]; dac %n; ")
        // The rest is 0, and so are the k places of the quotient to come.
        "dz, lac %k; sub [0d16]; spa; jmp z1; dzm %n; jmp z2\n"
        "z1, lac %k; sza i; jmp z2; sub [1]; dac %k; lac %n; ral 1s; and [0177777]; dac %n; jmp z1\n"
        "z2, dzm %x; dzm %x+1; dzm %x+2; jmp dx\n"
        "de, lac %y; dac %x; sad [-0d2048]; jmp r0; jmp r1\n"
        "r0, lac %h; and [0200000]; sza i; jmp z2\n"
        // R against half of |y|, a word at a time.
        "r1, lac %d1; sar 1s; dac %t; lac %h; sub %t; sza; jmp r2\n"
        "lac %d1; rar 2s; and [0200000]; dac %t; lac %dm; sar 1s; ior %t; dac %t; lac %m; sub %t; sza; jmp r2\n"
        "lac %dm; and [1]; dac %t; lac %b; sub %t; sza; jmp r2\n"
        // Equal, so a tie for an even |y|.
        "lac %db; sza; jmp r5; lac %n; and [1]; sza i; jmp r5; jmp r4\n"
        "r2, spa; jmp r5\n"
        // |y| - R, with the other sign.
        "r4, lac %n; add [1]; and [0177777]; dac %n\n"
        "lac %d1; sub %h; dac %h; dzm %c; lac %db; sub %b; sma; jmp r3; law 1; dac %c\n"
        "r3, dac %b; lac %dm; sub %m; dac %m; jsp tl; lac %x+1; xor [0400000]; dac %x+1\n"
        "r5, lac %m; ral 1s; ior %b; dac %m\n"
        FXNORM(x, h, m)
        "lac %x; add [0d2048]; spa; jmp z2\n"
        "lac %x+1; and [0400000]; ior %h; dac %x+1; lac %m; dac %x+2; jmp dx\n"
        FXTAIL
        "dx, szo i spa sma");
    if( (n != 0) && ((s & 0400000) != 0) )
    {
        n = -n;
    }
    *quoP = n;
    return x;
}

// Returns remquo's result, its quotient bits dropped.
double
remainder(double x, double y)
{
int q;

    return remquo(x, y, &q);
}

// Returns the next double after x toward y, one more or one less in M's
// last place, a carry or borrow moving the exponent.
// From 0 the next is DBL_MIN, below it 0, past DBL_MAX ERANGE and HUGE_VAL.
double
nextafter(double x, double y)
{
unsigned *wP;
unsigned top;
unsigned low;
unsigned sign;
int e;
int up;

    if( (MIDW(x) == MIDW(y)) && (LOWW(x) == LOWW(y)) && (EXPW(x) == EXPW(y)) )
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

// Returns nextafter(x, y), since long double is double.
double
nexttoward(double x, long double y)
{
    return nextafter(x, y);
}

// Returns k with 2^k <= |x| < 2^(k+1), as a double.
// 0 is ERANGE and -HUGE_VAL, as log(0) is.
double
logb(double x)
{
    if( ISZERO(x) )
    {
        errno = ERANGE;
        return -HUGE_VAL;
    }
    return (double)(EXPW(x) - 1);
}

// Returns logb's k as an int, FP_ILOGB0 for 0.
int
ilogb(double x)
{
    if( ISZERO(x) )
    {
        return FP_ILOGB0;
    }
    return (EXPW(x) - 1);
}

// Returns x 2^n.
double
scalbn(double x, int n)
{
    return scale(x, n);
}

// Returns x 2^n.
// scale holds its count within 5000 itself, and a long n is held first.
double
scalbln(double x, long n)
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

// Returns the cube root of x.
// With |x| = f 2^(3k), f in [1/8, 1), y = exp(log(f)/3), one Newton step
// y += (f/y^2 - y)/3, then y 2^k with x's sign.
double
cbrt(double x)
{
double f;
double y;
int e;
int k;

    if( ISZERO(x) )
    {
        return x;
    }
    f = x;
    MIDW(f) = (MIDW(f) & 0377777);
    e = EXPW(f);
    k = (e / 3);
    if( (e - (3 * k)) > 0 )
    {
        k++;
    }
    // f and y 2^k are both in the range, so their exponent words are set in
    // place.
    EXPW(f) = (e - (3 * k));
    // The step's correction is small, so its rounding costs little.
    y = exp((log(f) * THIRD));
    y = (y + (((f / (y * y)) - y) * THIRD));
    EXPW(y) = (EXPW(y) + k);
    return ( ISNEG(x)?-y:y );
}

// Returns a sqrt(1 + (b/a)^2), a the larger magnitude, so no square
// overflows.
double
hypot(double x, double y)
{
double a;
double b;
double t;
double r;

    a = x;
    MIDW(a) = (MIDW(a) & 0377777);
    b = y;
    MIDW(b) = (MIDW(b) & 0377777);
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

// Returns 2^n exp(f ln 2), x = n + f with n the nearest integer, f exact,
// so the product's rounding is of a small value, not of x ln 2.
double
exp2(double x)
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

// Returns e^x - 1.
// Below 1 it is (e - 1) x/log(e) with e = exp(x), since the quotient undoes
// the digits e lost against the 1, and x where e is 1.
double
expm1(double x)
{
double e;
double t;

    e = exp(x);
    if( e == HUGE_VAL )
    {
        return HUGE_VAL;
    }
    t = (e - 1.0);
    if( ISZERO(x) || (EXPW(x) > 0) )
    {
        return t;
    }
    if( ISZERO(t) )
    {
        return x;
    }
    return ((t * x) / log(e));
}

// Returns log(1 + x), u the sum 1 + x rounded.
// Below 1 it is log(u) x/(u - 1), since the quotient undoes the digits u
// lost, and x where u is 1.
// -1 is ERANGE and -HUGE_VAL, and below it is EDOM.
double
log1p(double x)
{
double u;
double t;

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
    u = (1.0 + x);
    if( ISZERO(x) || (EXPW(x) > 0) )
    {
        return log(u);
    }
    t = (u - 1.0);
    if( ISZERO(t) )
    {
        return x;
    }
    return (log(u) * (x / t));
}

// Returns e + log(m)/ln 2, x = m 2^e with m in [1/sqrt 2, sqrt 2).
// e is exact, so a power of two is exact, and the errors are log's.
double
log2(double x)
{
double m;
double r;
int e;

    if( ISZERO(x) || ISNEG(x) )
    {
        return log(x);
    }
    e = EXPW(x);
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

// Returns asinh x, log(a + sqrt(a^2 + 1)) with a = |x| and x's sign.
// It is formed as log1p(a + a^2/(1 + sqrt(1 + a^2))), with no 1 to lose a
// small a's digits against, and from 2^20 as log(a) + ln 2.
double
asinh(double x)
{
double a;
double aa;
double r;

    a = x;
    MIDW(a) = (MIDW(a) & 0377777);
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

// Returns log(x + sqrt(x^2 - 1)), and below 1 EDOM.
// Below 2 it is log1p(t + sqrt(t (t + 2))), t = x - 1 exact, so x near 1
// keeps its digits, and from 2^20 it is log(x) + ln 2.
double
acosh(double x)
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

// Returns log1p(2a/(1 - a))/2 with a = |x| and x's sign.
// Past 1 it is EDOM, and at 1 ERANGE and HUGE_VAL.
double
atanh(double x)
{
double a;
double r;

    a = x;
    MIDW(a) = (MIDW(a) & 0377777);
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

// Returns e^-(a^2), a >= 0, as e^-(h^2) e^-((a - h)(a + h)) with h a's top
// 17 bits, so h^2 is exact and exp's argument keeps its digits.
static double
expMinusSq(double a)
{
double h;
double l;

    h = a;
    ((int *)&h)[2] = 0;
    l = (a - h);
    return (exp(-(h * h)) * exp(-(l * (a + h))));
}

// Returns erf x, by a series below 1 and two from there to 37/8, past which
// it rounds to 1.
double
erf(double x)
{
double a;
double r;

    a = x;
    MIDW(a) = (MIDW(a) & 0377777);
    if( a < 1.0 )
    {
        return (x * fxSeries(((x * x) - HALF), kErf0));
    }
    if( a < ERFHALF )
    {
        r = fxSeries((a - ERFMID1), kErf1);
    }
    else if( a < ERFONE )
    {
        EXPW(a) = (EXPW(a) - 1);
        r = fxSeries((a - ERFMID2), kErf2);
    }
    else
    {
        r = 1.0;
    }
    return ( ISNEG(x)?-r:r );
}

// Returns erfc x, below 29/32 as 1 - erf x, and from there as
// e^-(x^2)/(x + 2) times a series in 1 - 4/(x + 2).
// Nearer 1 the subtraction would magnify erf's error past 2^-30.
double
erfc(double x)
{
double t;
double r;

    if( x < ERFCSERIES )
    {
        return (1.0 - erf(x));
    }
    if( x >= ERFCZERO )
    {
        return 0;
    }
    t = (4.0 / (x + 2.0));
    r = fxSeries((1.0 - t), kErfc);
    EXPW(r) = (EXPW(r) - 2);
    return (expMinusSq(x) * (r * t));
}

// Returns lgamma(2 + t), |t| <= 1/2, by its series.
// It is 0 at t = 0, so lgamma(1) and lgamma(2) are exact.
static double
lg2(double t)
{
double r;

    r = fxSeries(t, kLg2);
    EXPW(r) = (EXPW(r) - 1);
    return (r * t);
}

// Returns lgamma x less (x - 1/2)(log x - 1), for x >= 2.5.
static double
stirling(double x)
{
double r;

    r = fxSeries((1.0 / x), kStir);
    EXPW(r) = (EXPW(r) - 1);
    return r;
}

// Returns lgamma(x), x > 0, below 2.5 from the series at 2 + t, t exact, by
// Gamma(x + 1) = x Gamma(x), and from there by Stirling's formula.
// Past the range it is ERANGE and HUGE_VAL.
static double
lgammaPos(double x)
{
double p;

    if( x < HALF )
    {
        return (lg2(x) - log((x * (x + 1.0))));
    }
    if( x < 1.5 )
    {
        return (lg2((x - 1.0)) - log(x));
    }
    if( x < 2.5 )
    {
        return lg2((x - 2.0));
    }
    p = mulChk((x - HALF), (log(x) - 1.0));
    if( p == HUGE_VAL )
    {
        return HUGE_VAL;
    }
    return (p + stirling(x));
}

// Returns sin(pi f), with x = n + f, n the nearest integer, put in *nP,
// and f exact, so the product's rounding is of |f| <= 1/2.
// sin(pi x) is (-1)^n times it.
static double
sinPiFrac(double x, double *nP)
{
double n;
double f;

    n = round(x);
    f = (x - n);
    *nP = n;
    return sin((PI * f));
}

// Returns log|Gamma(x)|, with ERANGE and HUGE_VAL at a non-positive integer.
// Below -1/2 by the reflection, log(pi/(|sin(pi x)| w)) - lgamma(w) with
// w = -x exact, where 1 - x would round.
double
lgamma(double x)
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
            return (lg2(x) - log((fabs(x) * (x + 1.0))));
        }
        s = sinPiFrac(x, &n);
        w = -x;
        return (log((PI / (fabs(s) * w))) - lgammaPos(w));
    }
    return lgammaPos(x);
}

// Returns p with Gamma(w) = p 2^*kP, 1/2 <= w < 322.
// Notes:
// - Below 1.5 it is from the series at 2 + t, and below 8.5 by the factors
//   down to [1.5, 2.5).
//   An integer to 18 is too, so every factorial a double holds is exact.
// - Any other is Stirling's formula with w = n + 1/2 + f, |f| <= 1/2, as
//   (w/e)^n e^(f (log w - 1) + stirling(w)).
//   The large power is power's, and exp's argument is small, so neither
//   loses digits.
static double
gammaParts(double w, int *kP)
{
double p;
double z;
int n;

    *kP = 0;
    if( w < 1.5 )
    {
        return (fxSeries((w - 1.0), kGamma) / w);
    }
    if( (w < GAMMAPROD) || ((w <= GAMMAINT) && (trunc0(w) == w)) )
    {
        p = 1.0;
        z = w;
        while( z >= 2.5 )
        {
            z = (z - 1.0);
            p = (p * z);
        }
        return (fxSeries((z - 2.0), kGamma) * p);
    }
    n = (int)w;
    p = (((w - (double)n) - HALF) * (log(w) - 1.0));
    p = exp((p + stirling(w)));
    return (power(w, n, 1, kP) * p);
}

// Returns Gamma(x), with ERANGE and HUGE_VAL at the pole 0, and EDOM at a
// negative integer.
// Notes:
// - A positive x passes the range from about 301.6.
// - Below -1/2 it is the reflection pi/(sin(pi x) w Gamma(w)), w = -x, and
//   below -320 it is below the range.
double
tgamma(double x)
{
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
        return divChk(fxSeries(x, kGamma), (x * (x + 1.0)));
    }
    if( !ISNEG(x) )
    {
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

// Returns 0, which C99 allows when there is no NaN.
// The text is not read.
double
nan(const char *tagP)
{
    return 0;
}
