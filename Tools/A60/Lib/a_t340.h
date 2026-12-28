// a_t340.h - the parts of a Type 340 list that a C macro can't provide ALGOL
// for Include/type340.a60.
//
// Each function is static, c1 drops it if it is not called.
//

#ifndef _A_T340_H
#define _A_T340_H

#include <pdp1/type340.h>

// The bits of an address in a subroutine word.
// The host's addresses are not a PDP-1's.
#ifndef A_T340_AT
#define A_T340_AT(pointer) ((int)(pointer) & 017777)
#endif

// Puts a text in a list from its word number 'at'.
// Returns the words it took.
static int
a_t340Text(int *listP, int at, const char *textP)
{
    return( t340_text(listP + at, textP) );
}

// Returns a vector's part for x.
// A macro would evaluate its argument more than once and a difference of 0
// can be -0, which the display would draw as 127.
static int
a_t340Dx(int delta)
{
    return( delta?T340_DX(delta):0 );
}

// Returns a vector's part for y.
static int
a_t340Dy(int delta)
{
    return( delta?T340_DY(delta):0 );
}

// Returns a word of four increments.
static int
a_t340Steps(int first, int second, int third, int fourth)
{
    return( T340_SET1(first) | T340_SET2(second) | T340_SET3(third) | T340_SET4(fourth) );
}

// Returns a word that goes on at an element.
static int
a_t340Jump(int *elementP)
{
    return( T340_JUMP | A_T340_AT(elementP) );
}

// Returns a word that goes on at an element and saves where it came from.
static int
a_t340Save(int *elementP)
{
    return( T340_SAVE | A_T340_AT(elementP) );
}

// Returns a word that puts in an element a jump back to where the last "save"
// came from.
static int
a_t340Deposit(int *elementP)
{
    return( T340_DEPOSIT | A_T340_AT(elementP) );
}

#endif
