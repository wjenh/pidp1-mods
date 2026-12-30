// stdlib.c - c1's general utilities, abs, labs, div, ldiv, atoi, atol,
// atof, strtod, strtof, strtold, strtol, strtoul, the pseudo-random
// generator, qsort, bsearch, getenv and system, atexit's table and its
// run, and _Exit.
// getenv's values are the program's #pragma env and c1's -env, which c1
// gives as __C1_ENV, and before them the command line's settings, which
// args.c finds under __C1_ARGS_ENV.
// A program with none gets NULL for every name.
// exit is the run-time's, in the start-up code, since it ends where main's
// return does.
// abort is the run-time's fault 6, in fault.am1.
//
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.
// 16-Dec-2026 claude - comments cleaned for the release.
// 19-Dec-2026 claude - comments cleaned for the release.

#include <stdlib.h>
#include <errno.h>
#include <limits.h>

// The decimal conversion's arithmetic, the run-time's fconv.am1, modeled
// on FOCAL's fpconv.ac, takes a number's digits, one at a time, then its
// power of ten.
// __c1_fcvend returns 1 past the range, -1 below it.
int __c1_fcvbeg(void);
int __c1_fcvdig(int v, int frac);
int __c1_fcvend(int x, double *p);

// The generator is x = (x * RMUL + RADD) mod 2^17, the 18-bit unsigned
// arithmetic's result masked to RAND_MAX, so rand() is never a negative
// int.
// RMUL is 5 mod 8 and RADD odd, so every 17-bit value comes round once in
// 2^17 calls.
// RMUL is the low 17 bits of the ANSI C example generator's multiplier.
// The low bits of such a generator repeat with short periods.
// Where that matters, take rand() / k, not rand() % k.
#define RMUL 20077u
#define RADD 12345u

// The most an int can hold for atol's next digit to keep it an int,
// (INT_MAX - 9) / 10.
// It is used at -O alone.
#define ATOL_WCUT ((INT_MAX - 9) / 10)

// The generator's state, xor 1.
// The start-up code zeroes it on every start, which is then srand(1), as
// C requires without a call to srand.
static unsigned gState;

// Returns the magnitude of n.
// In ones' complement every int's magnitude is an int.
int
abs(int n)
{
    if( n < 0 )
    {
        return -n;
    }
    return n;
}

// Returns the magnitude of n, a long.
long
labs(long n)
{
    if( n < 0 )
    {
        return -n;
    }
    return n;
}

// Returns the decimal number at the front of s, after white space and an
// optional sign, or 0 when there is none.
// Overflow is not detected.
int
atoi(const char *sP)
{
int n;
int neg;
int c;

    // The char is loaded once into c, here and in the other readers below,
    // since a char through a pointer is a call.
    c = *sP;
    while( (c == ' ') || ((c >= '\t') && (c <= '\r')) )
    {
        sP++;
        c = *sP;
    }
    neg = (c == '-');
    if( neg || (c == '+') )
    {
        sP++;
        c = *sP;
    }
    n = 0;
    while( (c >= '0') && (c <= '9') )
    {
        n = ((n * 10) + (c - '0'));
        sP++;
        c = *sP;
    }
    return ( neg?(-n):n );
}

// Returns atoi's number as a long, up to LONG_MAX.
long
atol(const char *sP)
{
long n;
#ifdef __C1_OPT_SPEED
int w;
#endif
int neg;
int c;

    c = *sP;
    while( (c == ' ') || ((c >= '\t') && (c <= '\r')) )
    {
        sP++;
        c = *sP;
    }
    neg = (c == '-');
    if( neg || (c == '+') )
    {
        sP++;
        c = *sP;
    }
#ifdef __C1_OPT_SPEED
    // At -O the digits are gathered in an int, w, while w * 10 + 9 cannot
    // pass INT_MAX, that is while w is no more than ATOL_WCUT.
    // Each digit is then a mul and an add, where in the long it is a long
    // multiply and a long add, each a call.
    // The rest go on in the long, as strtoMag's do.
    w = 0;
    while( (c >= '0') && (c <= '9') && (w <= ATOL_WCUT) )
    {
        w = ((w * 10) + (c - '0'));
        sP++;
        c = *sP;
    }
    n = w;
#else
    n = 0;
#endif
    while( (c >= '0') && (c <= '9') )
    {
        n = ((n * 10) + (c - '0'));
        sP++;
        c = *sP;
    }
    return ( neg?(-n):n );
}

// Returns the floating number at the front of sP, rounded once, half away
// from zero, as the same text in source is, or 0 when there is none.
// Past the range it returns HUGE_VAL with the sign, and below it 0, each
// with ERANGE.
// Notes:
// - *endPP, when endPP is not NULL, is set to the char after the number,
//   or to sP when there is none.
double
strtod(const char *sP, char **endPP)
{
// The number is white space and an optional sign, then digits, an
// optional point and digits, one digit at least, then an optional
// exponent, taken only when it has a digit.
// The exponent's digits saturate at 100000, far past the range either
// way.
const char *pP;
const char *kP;
double v;
int neg;
int digits;
int frac;
int x;
int xneg;
int status;
int c;

    pP = sP;
    c = *pP;
    while( (c == ' ') || ((c >= '\t') && (c <= '\r')) )
    {
        pP++;
        c = *pP;
    }
    neg = (c == '-');
    if( neg || (c == '+') )
    {
        pP++;
        c = *pP;
    }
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
        pP++;
        c = *pP;
    }
    if( digits == 0 )
    {
        if( endPP )
        {
            *endPP = (char *)sP;
        }
        return 0;
    }
    x = 0;
    if( (c == 'e') || (c == 'E') )
    {
        kP = (pP + 1);
        c = *kP;
        xneg = (c == '-');
        if( xneg || (c == '+') )
        {
            kP++;
            c = *kP;
        }
        if( (c >= '0') && (c <= '9') )
        {
            // x becomes x 10 + digit, saturating at 100000 without passing
            // 17 bits.
            while( (c >= '0') && (c <= '9') )
            {
                if( x >= 10000 )
                {
                    x = 100000;
                }
                else
                {
                    x = ((x * 10) + (c - '0'));
                }
                kP++;
                c = *kP;
            }
            if( xneg )
            {
                x = -x;
            }
            pP = kP;
        }
    }
    if( endPP )
    {
        *endPP = (char *)pP;
    }
    status = __c1_fcvend(x, &v);
    if( status != 0 )
    {
        errno = ERANGE;
    }
    return ( neg?(-v):v );
}

// Returns strtod's number at the front of sP, or 0 when there is none.
double
atof(const char *sP)
{
    return strtod(sP, (char **)0);
}

// Returns the next pseudo-random number, 0 to RAND_MAX.
int
rand(void)
{
unsigned x;

    // Masked to 17 bits before the multiply and the add as well as after.
    // The value is the same modulo 2^17, and with both operands below 2^17
    // c1 writes the short multiply and add, not the 18-bit ones.
    x = ((gState ^ 1u) & RAND_MAX);
    x = ((((x * RMUL) & RAND_MAX) + RADD) & RAND_MAX);
    gState = (x ^ 1u);
    return x;
}

// Starts the generator's sequence again from seed.
void
srand(unsigned seed)
{
    gState = (seed ^ 1u);
}

// Returns the quotient and remainder of num by denom, the quotient
// truncated toward zero, as C99's / and % are.
div_t
div(int num, int denom)
{
div_t r;

    r.quot = (num / denom);
    r.rem = (num % denom);
    return r;
}

// Returns div's quotient and remainder for longs.
ldiv_t
ldiv(long num, long denom)
{
ldiv_t r;

    // The remainder is num less the quotient's multiple of denom, a long
    // multiply where % would be a second long division.
    // It is +0 when exact, since __lsub's result is never -0.
    r.quot = (num / denom);
    r.rem = (num - (r.quot * denom));
    return r;
}

// Returns strtod's number as a float, which it converts to.
float
strtof(const char *sP, char **endPP)
{
    return strtod(sP, endPP);
}

// Returns strtod's number, a long double being a double.
long double
strtold(const char *sP, char **endPP)
{
    return strtod(sP, endPP);
}

// Returns the value of c as a digit, letters 10 to 35 in either case, or
// 36, past every base, for any other char, EOF and scanf.c's WEND included.
// One copy serves strtol's family here and scanf.c's integer fields.
int
__c1_digitof(int c)
{
    if( (c >= '0') && (c <= '9') )
    {
        return (c - '0');
    }
    if( (c >= 'a') && (c <= 'z') )
    {
        return ((c - 'a') + 10);
    }
    if( (c >= 'A') && (c <= 'Z') )
    {
        return ((c - 'A') + 10);
    }
    return 36;
}

// Returns the magnitude at the front of s for strtol and strtoul, limit
// when it overflows, 0 for no number, or 0 with EINVAL for a base outside
// 0 and 2 to 36.
// Notes:
// - *negP is the sign, *overP is set past limit, and *endPP is as strtol
//   gives it.
static unsigned long
strtoMag(const char *sP, char **endPP, int base, unsigned long limit, int *negP, int *overP)
{
// The number is white space, an optional sign, then digits in base 2
// to 36.
// Base 0 takes the base from the digits as a constant in source does.
// 0x is hexadecimal, a leading 0 octal, and anything else decimal.
// Base 16 allows the 0x.
// Past limit the digits are still consumed.
const char *pP;
unsigned long acc;
unsigned long cutoff;
int cutdig;
int over;
int w;
int wcut;
int d;
int c;

    *negP = 0;
    *overP = 0;
    if( endPP )
    {
        *endPP = (char *)sP;
    }
    if( (base < 0) || (base == 1) || (base > 36) )
    {
        errno = EINVAL;
        return 0;
    }
    pP = sP;
    c = *pP;
    while( (c == ' ') || ((c >= '\t') && (c <= '\r')) )
    {
        pP++;
        c = *pP;
    }
    if( (c == '-') || (c == '+') )
    {
        *negP = (c == '-');
        pP++;
        c = *pP;
    }
    // A 0x is the base's only when a hexadecimal digit follows it.
    // Otherwise the number is the 0 alone and ends at the x.
    if( ((base == 0) || (base == 16)) && (c == '0') && ((pP[1] == 'x') || (pP[1] == 'X')) && (__c1_digitof(pP[2]) < 16) )
    {
        pP += 2;
        c = *pP;
        base = 16;
    }
    else if( base == 0 )
    {
        base = ( (c == '0')?8:10 );
    }
    d = __c1_digitof(c);
    if( d >= base )
    {
        *negP = 0;
        return 0;
    }
    // The digits are gathered in an int, w, while w * base + d cannot pass
    // INT_MAX, that is while w is no more than wcut.
    // Each digit is then a mul and an add, where in the unsigned long it is
    // two long compares, a long multiply and a long add, each a call.
    // limit is past INT_MAX for both callers, so the int never reaches it.
    // The digits after the hand-off go to the unsigned long, acc, whose
    // cutoff is worked out only then.
    wcut = ((INT_MAX - (base - 1)) / base);
    w = 0;
    do
    {
        w = ((w * base) + d);
        pP++;
        d = __c1_digitof(*pP);
    } while( (d < base) && (w <= wcut) );
    acc = (unsigned long)(unsigned)w;
    over = 0;
    if( d < base )
    {
        // acc * base + d stays within limit while acc is below cutoff, or
        // equal to it with d no more than cutdig.
        cutoff = (limit / base);
        cutdig = (int)(limit - (cutoff * base));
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
            pP++;
            d = __c1_digitof(*pP);
        } while( d < base );
    }
    if( endPP )
    {
        *endPP = (char *)pP;
    }
    if( over )
    {
        *overP = 1;
        errno = ERANGE;
        return limit;
    }
    return acc;
}

// Returns the integer at the front of s in base 0 or 2 to 36, as strtoMag
// reads it, and sets *endPP, when endPP is not NULL, to the char after it,
// or to s.
// Past the range it returns LONG_MAX or LONG_MIN with ERANGE.
long
strtol(const char *sP, char **endPP, int base)
{
unsigned long mag;
int neg;
int over;

    // LONG_MIN in ones' complement is -LONG_MAX, so one limit serves both
    // signs.
    mag = strtoMag(sP, endPP, base, (unsigned long)LONG_MAX, &neg, &over);
    if( neg )
    {
        return -(long)mag;
    }
    return (long)mag;
}

// Returns strtol's number as an unsigned long, or ULONG_MAX with ERANGE
// past the range.
// A minus sign negates the value in the unsigned type, as C has it, so
// "-1" is ULONG_MAX.
unsigned long
strtoul(const char *sP, char **endPP, int base)
{
unsigned long mag;
int neg;
int over;

    mag = strtoMag(sP, endPP, base, ULONG_MAX, &neg, &over);
    if( neg && !over )
    {
        return -mag;
    }
    return mag;
}

// Swaps the size chars at a and b.
// Notes:
// - They go by words when both are at a word and size is even, as every
//   element of a qsort is when its base and size are.
//   A word is loaded and stored each way, where a char is four byte calls.
//   Otherwise they go a char at a time.
// - At -O qsort decides that once, as wide, for every swap.
#ifdef __C1_OPT_SPEED
static void
swapChars(char *aP, char *bP, int size, int wide)
#else
static void
swapChars(char *aP, char *bP, int size)
#endif
{
char *endP;
unsigned *wP;
unsigned *vP;
unsigned *wEndP;
unsigned w;
char t;

    endP = aP + size;
#ifdef __C1_OPT_SPEED
    if( wide )
#else
    if( ((((unsigned)aP | (unsigned)bP) | (unsigned)size) & 1u) == 0 )
#endif
    {
        wP = (unsigned *)aP;
        vP = (unsigned *)bP;
        wEndP = (unsigned *)endP;
        while( wP != wEndP )
        {
            w = *wP;
            *wP = *vP;
            *vP = w;
            wP++;
            vP++;
        }
        return;
    }
    while( aP != endP )
    {
        t = *aP;
        *aP = *bP;
        *bP = t;
        aP++;
        bP++;
    }
}

#ifdef __C1_OPT_SPEED
// Moves element root of the heap of n elements at base down until neither
// child is above it, the larger child taking its place at each level.
// wide is as swapChars takes it.
// Notes:
// - At -O the root's char offset, off, is multiplied once.
//   A child's, (2 root + 1) size, is then twice it and one size more, an
//   add instead of a multiply.
//   It is worked only once child is below n, so it stays within the object.
// - Root 0, every call of the sort's second phase, needs no multiply.
static void
siftDown(char *baseP, int root, int n, int size, int wide, int (*comparP)(const void *, const void *))
{
int child;
int off;
char *rootP;
char *childP;

    off = 0;
    if( root != 0 )
    {
        off = (root * size);
    }
    rootP = baseP + off;
    for( ;; )
    {
        child = ((root * 2) + 1);
        if( child >= n )
        {
            break;
        }
        off = ((off + off) + size);
        childP = baseP + off;
        if( ((child + 1) < n) && ((*comparP)(childP, (childP + size)) < 0) )
        {
            child++;
            off = (off + size);
            childP = childP + size;
        }
        if( (*comparP)(rootP, childP) >= 0 )
        {
            break;
        }
        swapChars(rootP, childP, size, wide);
        root = child;
        rootP = childP;
    }
}
#else
// Moves element root of the heap of n elements at base down until neither
// child is above it, the larger child taking its place at each level.
static void
siftDown(char *baseP, int root, int n, int size, int (*comparP)(const void *, const void *))
{
int child;
char *rootP;
char *childP;

    for( ;; )
    {
        child = ((root * 2) + 1);
        if( child >= n )
        {
            break;
        }
        childP = baseP + (child * size);
        if( ((child + 1) < n) && ((*comparP)(childP, (childP + size)) < 0) )
        {
            child++;
            childP = childP + size;
        }
        rootP = baseP + (root * size);
        if( (*comparP)(rootP, childP) >= 0 )
        {
            break;
        }
        swapChars(rootP, childP, size);
        root = child;
    }
}
#endif

// Sorts the n elements of size chars at base into the order compar gives,
// by a heap sort with no recursion, so nothing on the recursion stack, and
// n log n compares at worst.
// Notes:
// - An element's index times its size is a char offset within one object,
//   below 2^17, so the arithmetic is in int.
#ifdef __C1_OPT_SPEED
// At -O swapChars' path is decided once, as wide, and the second loop's
// element steps back by a subtract, not a multiply.
void
qsort(void *baseP, size_t n, size_t size, int (*comparP)(const void *, const void *))
{
char *bP;
char *lastP;
int count;
int width;
int wide;
int i;

    if( n < 2 )
    {
        return;
    }
    bP = baseP;
    count = (int)n;
    width = (int)size;
    wide = ( (((unsigned)bP | (unsigned)width) & 1u) == 0 );
    // Make the heap from the last parent back to the root.
    for( i = ((count / 2) - 1); i >= 0; i-- )
    {
        siftDown(bP, i, count, width, wide, comparP);
    }
    // The largest goes to the end of the part still a heap.
    lastP = bP + ((count - 1) * width);
    for( i = (count - 1); i > 0; i-- )
    {
        swapChars(bP, lastP, width, wide);
        siftDown(bP, 0, i, width, wide, comparP);
        lastP = lastP - width;
    }
}
#else
void
qsort(void *baseP, size_t n, size_t size, int (*comparP)(const void *, const void *))
{
char *bP;
int count;
int width;
int i;

    if( n < 2 )
    {
        return;
    }
    bP = baseP;
    count = (int)n;
    width = (int)size;
    // Make the heap from the last parent back to the root.
    for( i = ((count / 2) - 1); i >= 0; i-- )
    {
        siftDown(bP, i, count, width, comparP);
    }
    // The largest goes to the end of the part still a heap.
    for( i = (count - 1); i > 0; i-- )
    {
        swapChars(bP, (bP + (i * width)), width);
        siftDown(bP, 0, i, width, comparP);
    }
}
#endif

// Finds by halving the element of the n of size chars at base, sorted in
// compar's order, that compar finds equal to key.
// Returns a pointer to it, or NULL when there is none.
void *
bsearch(const void *keyP, const void *baseP, size_t n, size_t size, int (*comparP)(const void *, const void *))
{
const char *bP;
const char *midP;
int lo;
int hi;
int mid;
int c;

    bP = baseP;
    lo = 0;
    hi = (int)n;
    while( lo < hi )
    {
        mid = (lo + ((hi - lo) / 2));
        midP = bP + (mid * (int)size);
        c = (*comparP)(keyP, midP);
        if( c < 0 )
        {
            hi = mid;
        }
        else if( c > 0 )
        {
            lo = (mid + 1);
        }
        else
        {
            return (void *)midP;
        }
    }
    return NULL;
}

#if defined(__C1_ENV) || defined(__C1_ARGS_ENV)

#include <string.h>

#ifdef __C1_ENV
// The names and values the program's #pragma env lines and -env give, each
// name followed by its value, as c1 defines __C1_ENV.
static const char *const gEnvPairs[] = { __C1_ENV, NULL };
#endif

#ifdef __C1_ARGS_ENV
char *__c1_argsenv(const char *nameP);
#endif

// Returns the value given for nameP, compared exactly, or NULL for a name
// given none.
// The command line's holds over the table's.
// Notes:
// - A name has one value, so every call for it returns the same pointer.
char *
getenv(const char *nameP)
{
#ifdef __C1_ARGS_ENV
char *valueP;
#endif
#ifdef __C1_ENV
int i;
#endif

#ifdef __C1_ARGS_ENV
    valueP = __c1_argsenv(nameP);
    if( valueP )
    {
        return valueP;
    }
#endif
#ifdef __C1_ENV
    for( i = 0; gEnvPairs[i]; i += 2 )
    {
        if( strcmp(gEnvPairs[i], nameP) == 0 )
        {
            return (char *)gEnvPairs[i + 1];
        }
    }
#endif
    return NULL;
}

#else

// Returns NULL for every name, since the PDP-1 has no environment and the
// program is given no value for one.
char *
getenv(const char *nameP)
{
    return NULL;
}

#endif

// Runs no command, since the PDP-1 has no command processor.
// Returns 0 for NULL, which asks whether there is one, and -1 for a
// command.
int
system(const char *commandP)
{
    if( !commandP )
    {
        return 0;
    }
    return -1;
}

// atexit's functions, registered in order.
// At the end of main and at exit the start-up code calls __c1_atexitrun,
// which calls them last first (C89 7.10.4.2), with breaks off and before
// the descriptors are closed.
// __fault, and so abort, and _Exit run none.
// C asks for at least 32.
#define ATEXIT_MAX 32

static void (*gAtexit[ATEXIT_MAX])(void);
static int gAtexitCount;        // the start-up code zeroes it on every start

// Registers func to be called at the program's normal end.
// Returns 0, or nonzero when the table is full.
int
atexit(void (*funcP)(void))
{
    if( gAtexitCount >= ATEXIT_MAX )
    {
        return -1;
    }
    gAtexit[gAtexitCount] = funcP;
    gAtexitCount++;
    return 0;
}

// Calls the functions atexit registered, the last first.
// The start-up code calls it by its label, at main's return and at exit,
// only when atexit is reached, as the compiler's callgraph.c finds.
void
__c1_atexitrun(void)
{
    // Each is taken off the table before its call, so one that calls exit
    // runs only those left.
    // C leaves such a call undefined.
    while( gAtexitCount > 0 )
    {
        gAtexitCount--;
        (*gAtexit[gAtexitCount])();
    }
}

// Ends the program as exit does, with none of atexit's functions run.
void
_Exit(int status)
{
    gAtexitCount = 0;
    exit(status);
}
