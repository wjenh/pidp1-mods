// rotate.c - <pdp1/rotate.h>'s rotates out of line.
// These are the routines a rotate by a count not constant calls, one for
// each width, which gen.c's genRotateCalls makes of each such rotate
// before what main reaches is found, and the six names' bodies, which only
// a program taking one's address reaches.
//
// A direct call of one of the six names is a rotate (check.c's
// callRotate), not a call.
// So a body's call of its own name is its rotate, by its count not
// constant, and becomes a call of the routine for its width, and a
// routine's rotate by 1 or 9 is one instruction, inline.
// A right turn is passed to its routine as the left turn by minus its
// count.
//
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.

#include <pdp1/rotate.h>

// x's 18 bits turned n places left, n taken modulo 18 and a negative n
// turning right, by a turn of 9 places at most once, then turns of 1.
__word
__c1_rot18(__word x, int n)
{
    n = (n % 18);
    if( n < 0 )
    {
        n = (n + 18);
    }
    if( n >= 9 )
    {
        x = __ral(x, 9);
        n = (n - 9);
    }
    for( ; n > 0; n-- )
    {
        x = __ral(x, 1);
    }
    return x;
}

// x's 36 bits, AC and IO as one register, turned n places left, n taken
// modulo 36 and a negative n turning right, by turns of 9 places, then of
// 1.
long
__c1_rot36(long x, int n)
{
    n = (n % 36);
    if( n < 0 )
    {
        n = (n + 36);
    }
    for( ; n >= 9; n = (n - 9) )
    {
        x = __rcl(x, 9);
    }
    for( ; n > 0; n-- )
    {
        x = __rcl(x, 1);
    }
    return x;
}

// x's 9 bits turned n places left within themselves, n taken modulo 9 and
// a negative n turning right.
// x is copied into both halves of a word and the word turned, so the low
// half's top bits come from the high half's copy; the conversion to
// unsigned char keeps the low half.
unsigned char
__c1_rot9(unsigned char x, int n)
{
__word w;

    n = (n % 9);
    if( n < 0 )
    {
        n = (n + 9);
    }
    w = (__ral(x, 9) | (__word)x);
    for( ; n > 0; n-- )
    {
        w = __ral(w, 1);
    }
    return (unsigned char)w;
}

// The six names' bodies, for a pointer to one.
// Each is the rotate its name is, by the count passed.

__word
__ral(__word x, int n)
{
    return __ral(x, n);
}

__word
__rar(__word x, int n)
{
    return __rar(x, n);
}

long
__rcl(long x, int n)
{
    return __rcl(x, n);
}

long
__rcr(long x, int n)
{
    return __rcr(x, n);
}

unsigned char
__ral9(unsigned char x, int n)
{
    return __ral9(x, n);
}

unsigned char
__rar9(unsigned char x, int n)
{
    return __rar9(x, n);
}
