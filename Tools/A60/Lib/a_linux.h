// a_linux.h - what a program that gcc builds for Linux has in place of c1's.
//
// gcc includes it before every file of the program, the library's and the
// user's C among them.
//
// The PDP-1's limits are kept, so that a program that is correct on Linux is
// likely to be correct on a PDP-1.
// a60 -native defines A_NATIVE, and the limits on memory are then Linux's.
// A result that exceeds a limit is a fault with the ALGOL line, where the PDP-1
// can give a wrong answer with no message.

#ifndef _A_LINUX_H
#define _A_LINUX_H

#include <errno.h>
#include <float.h>
#include <limits.h>
#include <math.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// Tells the library that it is not on a PDP-1.
#define A_LINUX

// A real is a double.
// c1's float has 27 bits and an exponent to 10^76, and gcc's float holds
// neither.
#undef FLT_MAX
#undef FLT_MIN
#undef FLT_EPSILON
#define FLT_MAX 5.7896044e76
#define FLT_MIN 8.6361686e-78
#define FLT_EPSILON 1.49011612e-8
#define float double

// A double, and a pointer of a 64-bit machine, are two ints on ALGOL's stack.
#define A_EVEN(words) (((words) + 1) / 2 * 2)
#define A_ALIGNED __attribute__((aligned(16)))

// The largest integer, A_MAXINT in algol.h.
#define A_LARGEST 131071

// The characters of any int, since a user's C can give a larger one.
#define A_INTEGER_SIZE 12

void a_integerOverflow(int line) __attribute__((noreturn, cold));
void a_realOverflow(int line) __attribute__((noreturn, cold));
void a_zeroDivide(int line) __attribute__((noreturn, cold));
void a_tooDeep(int line) __attribute__((noreturn, cold));
int a_loadIntegerLine(const int *atP, int type, int line);
double a_loadRealLine(const int *atP, int type, int line);
void a_copyMixedLine(int *toP, int toType, const int *fromP, int fromType, int count, int line);
void a_readClock(unsigned *highP, unsigned *lowP);
double a_sinceStart(void);
FILE *a_linuxOpen(const char *nameP, const char *modeP);
int a_linuxClose(FILE *fileP);

#ifdef A_NATIVE
int a_program(void);                // the ALGOL program, which a60 writes
void a_startStack(int words);
#endif

#define fopen a_linuxOpen
#define fclose a_linuxClose

// Returns the 18 bits a PDP-1 has for an integer.
// Its negative numbers are one's complement.
static inline unsigned
a_linuxBits(int value)
{
    return( (unsigned)((value < 0)?(0777777 + value):value) & 0777777 );
}

// Returns the integer that a PDP-1 has the 18 bits for.
static inline int
a_linuxInt(unsigned bits)
{
    bits = bits & 0777777;
    return( (bits & 0400000)?-(int)(~bits & 0777777):(int)bits );
}

#define A_BITS(value) a_linuxBits(value)
#define A_INT(bits) a_linuxInt(bits)

// Returns a result as an integer, or reports one that is too large.
static inline int
a_fit(long long value, int line)
{
    if( (value > A_LARGEST) || (value < -A_LARGEST) )
    {
        a_integerOverflow(line);
    }
    return( (int)value );
}

// Returns a divisor, or reports one that is 0.
static inline int
a_divisor(int value, int line)
{
    if( value == 0 )
    {
        a_zeroDivide(line);
    }
    return( value );
}

// Integer arithmetic.
// These are macros because the left operand must be evaluated first.
// gcc can evaluate a function's arguments in any order.
#define A_ADD(left, right, line) ({ int a_one = (left); int a_two = (right); a_fit((long long)a_one + a_two, line); })
#define A_SUB(left, right, line) ({ int a_one = (left); int a_two = (right); a_fit((long long)a_one - a_two, line); })
#define A_MUL(left, right, line) ({ int a_one = (left); int a_two = (right); a_fit((long long)a_one * a_two, line); })
#define A_DIV(left, right, line) ({ int a_one = (left); int a_two = (right); a_one / a_divisor(a_two, line); })
#define A_MOD(left, right, line) ({ int a_one = (left); int a_two = (right); a_one % a_divisor(a_two, line); })

// Real arithmetic, which is tested only with -check.
#ifdef A_CHECK

// Returns a result, or reports one that is too large for a PDP-1's real.
static inline double
a_fitReal(double value, int line)
{
    // A value that is not a number is not less than anything.
    if( !(fabs(value) <= FLT_MAX) )
    {
        a_realOverflow(line);
    }
    return( value );
}

// Returns a divisor, or reports one that is 0.
static inline double
a_realDivisor(double value, int line)
{
    if( value == 0.0 )
    {
        a_zeroDivide(line);
    }
    return( value );
}

#define A_RADD(left, right, line) ({ double a_one = (left); double a_two = (right); a_fitReal(a_one + a_two, line); })
#define A_RSUB(left, right, line) ({ double a_one = (left); double a_two = (right); a_fitReal(a_one - a_two, line); })
#define A_RMUL(left, right, line) ({ double a_one = (left); double a_two = (right); a_fitReal(a_one * a_two, line); })
#define A_RDIV(left, right, line) \
    ({ double a_one = (left); double a_two = (right); a_fitReal(a_one / a_realDivisor(a_two, line), line); })
#else
// Only the library uses these without -check.
#define A_RMUL(left, right, line) ((left) * (right))
#define A_RDIV(left, right, line) ((left) / (right))
#endif

// Returns the largest integer not greater than a value, or reports one that
// is too large.
static inline int
a_entierLine(double value, int line)
{
    value = floor(value);
    if( !((value <= A_LARGEST) && (value >= -A_LARGEST)) )
    {
        a_integerOverflow(line);
    }
    return( (int)value );
}

// Returns a real value rounded to an integer, or reports one that is too
// large.
static inline int
a_roundLine(double value, int line)
{
    return( a_entierLine(value + 0.5, line) );
}

// The library's names for the functions that are given the line.
#define A_ROUND(value, line) a_roundLine(value, line)
#define A_LOADINTEGER(atP, type, line) a_loadIntegerLine(atP, type, line)
#define A_LOADREAL(atP, type, line) a_loadRealLine(atP, type, line)

// Reports a recursion that has filled the C stack.
// Each recursive procedure begins with A_DEEP().
extern char *a_deepestP;            // as far down as the stack can be used
#define A_DEEP(line) \
    do \
    { \
        if( (char *)__builtin_frame_address(0) < a_deepestP ) \
        { \
            a_tooDeep(line); \
        } \
    } while( 0 )

#endif
