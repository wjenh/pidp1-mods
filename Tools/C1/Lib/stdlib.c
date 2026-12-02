// stdlib.c - c1's general utilities, abs, labs, div, ldiv, atoi, atol,
// atof, strtod, strtof, strtold, strtol, strtoul, the pseudo-random
// generator, qsort, bsearch, getenv and system, atexit's table and its
// run, and _Exit.
// exit is the run-time's, in the start-up code, since it ends where main's
// return does; abort is the run-time's fault 6 (fault.am1).
//

#include <stdlib.h>
#include <errno.h>
#include <limits.h>

// The decimal conversion's arithmetic, the run-time's fconv.am1 (after
// FOCAL's fpconv.ac), takes a number's digits, one at a time, then its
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
// The low bits of such a generator repeat with short periods; take
// rand() / k, not rand() % k, where that matters.
#define RMUL 20077u
#define RADD 12345u

// The generator's state, xor 1.
// The start-up code zeroes it on every start, which is then srand(1), as
// C requires without a call to srand.
static unsigned gState;

// The magnitude of n; in ones' complement every int's magnitude is an int.
int abs(int n)
{
    if( n < 0 )
    {
        return -n;
    }
    return n;
}

// The magnitude of n, a long.
long labs(long n)
{
    if( n < 0 )
    {
        return -n;
    }
    return n;
}

// The decimal number at the front of s, after white space and an
// optional sign; 0 when there is none, and overflow is not detected.
// The char is loaded once into c, here and in the other readers below,
// since a char through a pointer is a call.
int atoi(const char *sP)
{
    int n;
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
    n = 0;
    while( (c >= '0') && (c <= '9') )
    {
        n = ((n * 10) + (c - '0'));
        sP++;
        c = *sP;
    }
    return ( neg?(-n):n );
}

// atoi's number as a long, up to LONG_MAX.
long atol(const char *sP)
{
    long n;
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
    n = 0;
    while( (c >= '0') && (c <= '9') )
    {
        n = ((n * 10) + (c - '0'));
        sP++;
        c = *sP;
    }
    return ( neg?(-n):n );
}

// The floating number at the front of sP, rounded once, half away from
// zero, as the same text in source is; *endPP, when endPP is not NULL, is
// the char after it, or sP when there is none, the result then 0.
// Past the range it is HUGE_VAL with the sign and ERANGE; a number not
// zero below it is 0 and ERANGE.
double strtod(const char *sP, char **endPP)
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
            // x 10 + digit, saturating at 100000 without passing 17 bits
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

// strtod's number at the front of sP, 0 when there is none.
double atof(const char *sP)
{
    return strtod(sP, (char **)0);
}

// The next pseudo-random number, 0 to RAND_MAX.
int rand(void)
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

// Start the generator's sequence again from seed.
void srand(unsigned seed)
{
    gState = (seed ^ 1u);
}

// The quotient and remainder of num by denom, the quotient truncated
// toward zero, as C99's / and % are.
div_t div(int num, int denom)
{
    div_t r;

    r.quot = (num / denom);
    r.rem = (num % denom);
    return r;
}

// div for longs.
// The remainder is num less the quotient's multiple of denom, a long
// multiply where % would be a second long division, and +0 when exact,
// __lsub's result never being -0.
ldiv_t ldiv(long num, long denom)
{
    ldiv_t r;

    r.quot = (num / denom);
    r.rem = (num - (r.quot * denom));
    return r;
}

// strtod's number made a float, which it converts to.
float strtof(const char *sP, char **endPP)
{
    return strtod(sP, endPP);
}

// strtod's number, a long double being a double.
long double strtold(const char *sP, char **endPP)
{
    return strtod(sP, endPP);
}

// The value of c as a digit, letters 10 to 35 in either case, one copy for
// strtol's family here and scanf.c's integer fields.
// Returns the value, or 36, past every base, for any other char, EOF and
// scanf.c's WEND included.
int __c1_digitof(int c)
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

// The magnitude at the front of s, for strtol and strtoul, with *negP its
// sign, *overP set past limit, and *endPP as strtol gives it.
// Returns the magnitude, limit when it overflowed, 0 for no number or a
// base outside 0 and 2 to 36 (errno then EINVAL).
static unsigned long strtoMag(const char *sP, char **endPP, int base, unsigned long limit, int *negP, int *overP)
{
    // The number is white space, an optional sign, then digits in base 2
    // to 36.
    // Base 0 takes the base from the digits as a constant in source does
    // (0x hexadecimal, a leading 0 octal, else decimal), and base 16
    // allows the 0x.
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
    // A 0x is the base's only when a hexadecimal digit follows it; else
    // the number is the 0 alone and ends at the x.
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
    // INT_MAX (w no more than wcut), each digit then a mul and an add,
    // where in the unsigned long it is two long compares, a long multiply
    // and a long add, each a call.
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

// The integer at the front of s in base 0 or 2 to 36, as strtoMag reads
// it; *endPP, when endPP is not NULL, is the char after it, or s.
// Past the range it is LONG_MAX or LONG_MIN with ERANGE; LONG_MIN in ones'
// complement is -LONG_MAX, so one limit serves both signs.
long strtol(const char *sP, char **endPP, int base)
{
    unsigned long mag;
    int neg;
    int over;

    mag = strtoMag(sP, endPP, base, (unsigned long)LONG_MAX, &neg, &over);
    if( neg )
    {
        return -(long)mag;
    }
    return (long)mag;
}

// strtol's number as an unsigned long, past the range ULONG_MAX with
// ERANGE.
// A minus sign negates the value in the unsigned type, as C has it, so
// "-1" is ULONG_MAX.
unsigned long strtoul(const char *sP, char **endPP, int base)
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

// Swap the size chars at a and b.
// They go by words when both are at a word and size is even, as every
// element of a qsort is when its base and size are, a word loaded and
// stored each way where a char is four byte calls; else a char at a time.
static void swapChars(char *aP, char *bP, int size)
{
    char *endP;
    unsigned *wP;
    unsigned *vP;
    unsigned *wEndP;
    unsigned w;
    char t;

    endP = aP + size;
    if( ((((unsigned)aP | (unsigned)bP) | (unsigned)size) & 1u) == 0 )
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

// Move element root of the heap of n elements at base down until neither
// child is above it, the larger child taking its place at each level.
static void siftDown(char *baseP, int root, int n, int size, int (*comparP)(const void *, const void *))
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

// Sort the n elements of size chars at base into the order compar gives,
// by a heap sort, with no recursion, so nothing on the recursion stack,
// and n log n compares at worst.
// An element's index times its size is a char offset within one object,
// below 2^17, so the arithmetic is in int.
void qsort(void *baseP, size_t n, size_t size, int (*comparP)(const void *, const void *))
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

// The element of the n of size chars at base, sorted in compar's order,
// that compar finds equal to key, by halving.
// Returns a pointer to it, or NULL when there is none.
void *bsearch(const void *keyP, const void *baseP, size_t n, size_t size, int (*comparP)(const void *, const void *))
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

// The environment's value for name; the PDP-1 has no environment.
// Returns NULL for every name.
char *getenv(const char *nameP)
{
    return NULL;
}

// Run a command; the PDP-1 has no command processor.
// Returns 0 for NULL, which asks whether there is one, and -1 for a
// command.
int system(const char *commandP)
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
// __fault (so abort) and _Exit run none.
// C asks for at least 32.
#define ATEXIT_MAX 32

static void (*gAtexit[ATEXIT_MAX])(void);
static int gAtexitCount;        // the start-up code zeroes it on every start

// Register func to be called at the program's normal end.
// Returns 0, or nonzero when the table is full.
int atexit(void (*funcP)(void))
{
    if( gAtexitCount >= ATEXIT_MAX )
    {
        return -1;
    }
    gAtexit[gAtexitCount] = funcP;
    gAtexitCount++;
    return 0;
}

// Call the functions atexit registered, the last first.
// The start-up code calls it by its label, at main's return and at exit,
// only when atexit is reached (callgraph.c).
void __c1_atexitrun(void)
{
    // Each is taken off the table before its call, so one that calls exit
    // (which C leaves undefined) runs only those left.
    while( gAtexitCount > 0 )
    {
        gAtexitCount--;
        (*gAtexit[gAtexitCount])();
    }
}

// End the program as exit does, with none of atexit's functions run.
void _Exit(int status)
{
    gAtexitCount = 0;
    exit(status);
}
