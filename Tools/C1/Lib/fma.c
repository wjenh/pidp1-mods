// fma.c - c1's fma and fmal, x y + z rounded once, as C99 7.12.13.1 asks
// and the package's operators, each rounding its result, cannot give.
// Each function is one block of am1, with no call of the floating package.
// The sum is rounded once, half away from zero as the package rounds, to
// 35 bits, or to 27 for mathfl.c's fmaf.
// Past the range the result is HUGE_VAL with the sum's sign and ERANGE.
// Below the range it is 0.
// -fpcheck never stops here.
//
// The method, for M a double's 35-bit magnitude, its value M 2^(e-35):
// - The product P of two magnitudes is exact, 70 bits in the five 17-bit
//   limbs of p, the lowest first.
//   With M 2^34 and two limbs, P is 2^68, their cross sums and four mul's.
// - z's M is placed against it in w, whose words 2 to 6 are p's places.
//   A multiply by a power of two places it, since mul leaves a product in
//   two limbs.
//   Its lowest bit goes at most 48 places above P's, and a larger z moves P
//   down by whole limbs.
// - What falls below p's foot is kept as a 1 in the lowest bit.
//   It is more than 30 places below the last bit kept, so it only borrows.
// - P - z is ~(~P + z) when no carry leaves the top limb, and otherwise the
//   sum and 1 more is z - P.
//   One chain of adds so serves both signs.
// - The top 35 bits of the sum are taken by one shift of each pair of limbs,
//   by the count of the top limb's bits.
//

#include <math.h>
#include <errno.h>

double __c1_fma27(double x, double y, double z);

// A double v is zero exactly when its middle word is.
#define ISZERO(v) (((unsigned *)&(v))[1] == 0)

// FXHALF puts the two limbs of v's M below its leading 1 in hi and lo.
//
// FXLIMB adds a limb of z to one of P, or of ~P for m 0377777, with the
// carry c.
// The sum is tested before the carry is added, since 0777777 would be left
// as 0.
//
// FXPAIR leaves in IO the 18 bits of the limbs hi and lo that start v's
// count of bits into hi, u and v being the shifts.
#define FXHALF(v, hi, lo) \
    "lac %" #v "+1; lio %" #v "+2; rcl 1s; and [0377777]; dac %" #hi "\n" \
    "rir 1s; lai; and [0377777]; dac %" #lo "\n"

#define FXLIMB(p, w, nn, nx) \
    "lac %" p "; xor %m; add %" w "; sma; jmp " nn "; and [0377777]; add %c; lio [1]; jmp " nx "\n" \
    nn ", add %c; cli; sma; jmp " nx "; cla; lio [1]\n" \
    nx ", dac %" p "; dio %c\n"

#define FXPAIR(hi, lo) \
    "lac %" lo "; ral 1s; lia; lac %" hi "; xct %u; xct %v\n"

// The whole of x y + z for x and y not zero, left in x.
// round rounds h and l, going on at rh to add 1 to h and at pk with neither
// to change.
// over is set to 1 past the range.
#define FXFMA(round) \
    FXHALF(x, a1, a0) \
    FXHALF(y, b1, b0) \
    "lac %x+1; xor %y+1; dac %s; lac %x; add %y; dac %e\n" \
    "lac %a0; mul %b0; dac %h; rir 1s; dio %p\n" \
    "lac %a1; mul %b0; dac %t; rir 1s; dio %u\n" \
    "lac %a0; mul %b1; dac %k; rir 1s; dio %v\n" \
    "lac %a1; mul %b1; dac %l; rir 1s; dio %c\n" \
    /* IO counts this column's carries as a 1 rotated left. */ \
    "lac %h; lio [1]; add %u; sma; jmp c1; and [0377777]; ril 1s\n" \
    "c1, add %v; sma; jmp c2; and [0377777]; ril 1s\n" \
    "c2, dac %p+1; sir 1s; lai\n" \
    /* The two high limbs and those carries are at most 2^18 - 2. */ \
    "add %t; add %k; cli; sma; jmp c3; and [0377777]; lio [1]\n" \
    "c3, add %a0; sma; jmp c4; and [0377777]; swp; add [1]; swp\n" \
    "c4, add %b0; sma; jmp c5; and [0377777]; swp; add [1]; swp\n" \
    "c5, add %c; sma; jmp c6; and [0377777]; swp; add [1]; swp\n" \
    "c6, dac %p+2; lai; lio [1]\n" \
    "add %a1; sma; jmp c7; and [0377777]; ril 1s\n" \
    "c7, add %b1; sma; jmp c8; and [0377777]; ril 1s\n" \
    "c8, add %l; sma; jmp c9; and [0377777]; ril 1s\n" \
    "c9, dac %p+3; sir 1s; lai; add [1]; dac %p+4\n" \
    /* k is the place of z's lowest bit over P's. */ \
    "lac %z+1; sza i; jmp nm\n" \
    "lac %z; sub %e; add [0d35]; dac %k\n" \
    "g1, sub [0d48]; sma sza; jmp g5\n" \
    /* 34 more, so that the place is one in w. */ \
    "add [0d82]; spa; cla; ral 1s; lia; cla; div [0d17]; nop\n" \
    "dac %k; dio %t; lac %t; add [fpw]; dap g2; law %w; add %k; dap g3; add [1]; dap g4; add [1]; dap g6\n" \
    "dzm %w; dzm %w+1; dzm %w+2; dzm %w+3; dzm %w+4; dzm %w+5; dzm %w+6\n" \
    FXHALF(z, b1, b0) \
    "g2, lac .; dac %a0; mul %b0; dac %t; rir 1s\n" \
    "g3, dio .; lac %b1; mul %a0; dac %u; rir 1s; lai; ior %t\n" \
    "g4, dac .; lac %u; ior %a0\n" \
    "g6, dac .; lac %w; ior %w+1; sza; law 1; ior %w+2; dac %w+2; jmp g8\n" \
    /* z is far larger, so P moves down a limb, or to its foot at once. */ \
    "g5, dac %t; sub [0d85]; sma; jmp g7\n" \
    "lac %p; sza; law 1; ior %p+1; dac %p; lac %p+2; dac %p+1; lac %p+3; dac %p+2\n" \
    "lac %p+4; dac %p+3; dzm %p+4; lac %e; add [0d17]; dac %e; lac %k; sub [0d17]; dac %k; jmp g1\n" \
    "g7, law 1; dac %p; dzm %p+1; dzm %p+2; dzm %p+3; dzm %p+4\n" \
    "lac %e; add %t; dac %e; lac [0d48]; dac %k; jmp g1\n" \
    /* The sum, m all ones to subtract. */ \
    "g8, dzm %m; dzm %c; lac %s; xor %z+1; sma; jmp s0; lac [0377777]; dac %m\n" \
    "s0,\n" \
    FXLIMB("p", "w+2", "s1", "s2") \
    FXLIMB("p+1", "w+3", "s3", "s4") \
    FXLIMB("p+2", "w+4", "s5", "s6") \
    FXLIMB("p+3", "w+5", "s7", "s8") \
    FXLIMB("p+4", "w+6", "s9", "s10") \
    "lac %m; sza i; jmp nm; lac %c; sza; jmp s11\n" \
    "lac %p; xor %m; dac %p; lac %p+1; xor %m; dac %p+1; lac %p+2; xor %m; dac %p+2\n" \
    "lac %p+3; xor %m; dac %p+3; lac %p+4; xor %m; dac %p+4; jmp nm\n" \
    /* z is the larger, so its sign, and 1 more. */ \
    "s11, lac %z+1; dac %s; law %p; dap s12; dap s13\n" \
    "s12, lac .; add [1]; spa; cla\n" \
    "s13, dac .; sza; jmp nm; idx s12; idx s13; jmp s12\n" \
    /* The top limb not 0, n its count of bits. */ \
    "nm, lac %p+4; sza; jmp n1\n" \
    "lac %p+3; ior %p+2; ior %p+1; ior %p; sza i; jmp fz\n" \
    "lac %p+3; dac %p+4; lac %p+2; dac %p+3; lac %p+1; dac %p+2; lac %p; dac %p+1; dzm %p\n" \
    "lac %e; sub [0d17]; dac %e; jmp nm\n" \
    "n1, dac %t; and [0377000]; sza; jmp n2; lac fsh; dac %u; lac %t; jmp n3\n" \
    "n2, lac fsh+0d9; dac %u; lac %e; add [0d9]; dac %e; lac %t; sar 9s\n" \
    "n3, lio [1]; dio %k\n" \
    "n4, sar 1s; sza i; jmp n5; dac %t; idx %k; lac %t; jmp n4\n" \
    "n5, lac %k; add [fsh]; dap n6; lac %e; add %k; sub [2]; dac %e\n" \
    "n6, lac .; dac %v\n" \
    FXPAIR("p+4", "p+3") \
    "rir 1s; lai; and [0377777]; dac %h\n" \
    FXPAIR("p+3", "p+2") \
    "dio %l\n" \
    round \
    "rh, dzm %l; lac %h; add [1]; sma; jmp r9; idx %e; lac [0200000]\n" \
    "r9, dac %h\n" \
    "pk, lac %e; add [0d2048]; spa; jmp fz; sub [0d4096]; sma; jmp fv\n" \
    "lac %e; dac %x; lac %l; dac %x+2; lac %s; and [0400000]; ior %h; dac %x+1; jmp fx\n" \
    "fz, dzm %x; dzm %x+1; dzm %x+2; jmp fx\n" \
    "fv, law 1; dac %over; lac [0d2047]; dac %x; lac %s; ior [0377777]; dac %x+1\n" \
    "lac [0777777]; dac %x+2; jmp fx\n" \
    "fsh, nop; scr 1s; scr 2s; scr 3s; scr 4s; scr 5s; scr 6s; scr 7s; scr 8s; scr 9s\n" \
    "fpw, 1; 2; 4; 010; 020; 040; 0100; 0200; 0400; 01000; 02000; 04000; 010000\n" \
    "020000; 040000; 0100000; 0200000\n" \
    "fx, szo i spa sma"

// The locals of FXFMA.
#define FMAVARS \
int p[5];                           /* P, then the sum */ \
int w[7];                           /* z, two limbs below p's and p's five */ \
int a1;                             /* x's limbs */ \
int a0; \
int b1;                             /* y's, then z's */ \
int b0; \
int e;                              /* the value is p's 2^(e - 70) */ \
int s;                              /* the sign, its top bit */ \
int m; \
int c; \
int k; \
int h;                              /* the result's words */ \
int l; \
int t; \
int u; \
int v; \
int over;

// Returns x y + z rounded once to 35 bits.
// A zero product gives z as it is.
double
fma(double x, double y, double z)
{
FMAVARS

    if( ISZERO(x) || ISZERO(y) )
    {
        return z;
    }
    over = 0;
    __asm(FXFMA(
        // The next bit rounds.
        FXPAIR("p+2", "p+1")
        "lai; and [0200000]; sza i; jmp pk\n"
        // idx would take 0777776 to 0, so an even word has its low bit set.
        "lac %l; sad [0777777]; jmp rh; ior [1]; sas %l; jmp r1; idx %l; jmp pk\n"
        "r1, dac %l; jmp pk\n"));
    if( over != 0 )
    {
        errno = ERANGE;
    }
    return x;
}

// Returns x y + z rounded once to float's 27 bits, for mathfl.c's fmaf,
// which then checks float's range.
double
__c1_fma27(double x, double y, double z)
{
FMAVARS

    if( ISZERO(x) || ISZERO(y) )
    {
        return z;
    }
    over = 0;
    __asm(FXFMA(
        "lac %l; and [0200]; dac %t; lac %l; and [0777400]; dac %l\n"
        "lac %t; sza i; jmp pk; lac %l; sad [0777400]; jmp rh; add [0400]; dac %l; jmp pk\n"));
    if( over != 0 )
    {
        errno = ERANGE;
    }
    return x;
}

// Returns fma's result, long double being double.
long double
fmal(long double x, long double y, long double z)
{
    return fma(x, y, z);
}
