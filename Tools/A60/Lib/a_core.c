// a_core.c - faults, integer powers, the simplest functions, the stack and
// landings, none of which uses floating point.
// A program with no real values must not bring in the floating point
// routines so nothing here has any floating point.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "algol.h"

#ifdef A_NATIVE
// The most elements and words an array can have, and the most a subscript
// times its step can be.
// a_take() makes the words an even number, which must still be an int.
#define MAX_ELEMENTS (INT_MAX - 1)
#define MAX_WORDS (INT_MAX - 1)
#define MAX_REACH INT_MAX
#else
// The most elements an array can have, all the words of the largest PDP-1.
// This is of course an impossible value.
#define MAX_ELEMENTS 65535
#define MAX_WORDS A_MAXINT
#define MAX_REACH A_MAXINT
#endif

int *a_topP;
int *a_limitP;
a_landing *a_landP;

// Returns an integer as text which the next call writes over.
// printf is not used since it is far larger.
char *
a_integerText(int value)
{
static char text[A_INTEGER_SIZE];
char *atP;
int isNegative;

    isNegative = (value < 0);
    if( isNegative )
    {
        value = -value;
    }
    atP = text + (sizeof(text) - 1);
    do
    {
        *--atP = '0' + (value % 10);
        value = value / 10;
    } while( value );
    if( isNegative )
    {
        *--atP = '-';
    }
    return( atP );
}

// Prints an integer.
void
a_putInteger(int value)
{
    fputs(a_integerText(value), stdout);
}

// Ends a fault's message with the line and the program with status 1.
void
a_endFault(int line)
{
    fputs(", line ", stdout);
#ifdef A_NAMES
    if( line < 0 )
    {
        // c1 1.10 gives a wrong result when "-line" is in each of the two
        // expressions below, so it is worked out once.
        line = -line;
        a_putInteger(line % A_LINES);
        fputs(" of ", stdout);
        fputs(a_fileNames[line / A_LINES], stdout);
    }
    else
#endif
    {
        a_putInteger(line);
    }
    putchar('\n');
    exit(1);
}

// Prints a fault about an integer and ends the program.
static void
integerFault(const char *beforeP, int value, const char *afterP, int line)
{
    fputs("fault: ", stdout);
    fputs(beforeP, stdout);
    a_putInteger(value);
    fputs(afterP, stdout);
    a_endFault(line);
}

// Reports a subscript outside its bounds.
// It never returns, and has a type only so that it can be in an expression.
int
a_subscript(int subscript, int line)
{
    integerFault("subscript ", subscript, " out of range", line);
    return( 0 );
}

// Reports a goto to an element that a switch does not have.
void
a_badSwitch(int index, int line)
{
    integerFault("switch index ", index, " out of range", line);
}

// Reports a case that has no statement.
void
a_badCase(int index, int line)
{
    integerFault("case ", index, " has no statement", line);
}

// Reports a row with fewer elements than the constants to fill it.
void
a_shortRow(int line)
{
    fputs("fault: more constants than the row has elements", stdout);
    a_endFault(line);
}

// Reports a function that ended without giving itself a value.
void
a_noValue(const char *nameP, int line)
{
    fputs("fault: no value was given to ", stdout);
    fputs(nameP, stdout);
    a_endFault(line);
}

// Reports an assignment to an actual parameter that is not a variable.
void
a_notVariable(int line)
{
    fputs("fault: assignment to an expression", stdout);
    a_endFault(line);
}

// Reports a call of a procedure that was passed for one with other
// parameters.
void
a_badParameters(const char *nameP, int line)
{
    fputs("fault: wrong parameters for ", stdout);
    fputs(nameP, stdout);
    a_endFault(line);
}

// Returns an integer to an integer power.
// The Modified Report, 3.3.4.3, has no value for a negative exponent, or for
// 0 to the power 0.
int
a_ipower(int base, int exponent, int line)
{
int result;

    if( exponent < 0 )
    {
        integerFault("an integer to the power ", exponent, " is undefined", line);
    }
    if( (exponent == 0) && (base == 0) )
    {
        integerFault("0 to the power ", exponent, " is undefined", line);
    }
    result = 1;
    while( exponent )
    {
        if( exponent & 1 )
        {
            result = A_MUL(result, base, line);
        }
        exponent = exponent >> 1;
        if( exponent )
        {
            base = A_MUL(base, base, line);
        }
    }
    return( result );
}

// Returns the square of an integer.
int
a_isquare(int value)
{
    return( value * value );
}

// Returns the cube of an integer.
int
a_icube(int value)
{
    return( value * value * value );
}

// Returns the magnitude of an integer.
int
a_iabs(int value)
{
    return( (value < 0)?-value:value );
}

// Returns 1, 0 or -1, the sign of an integer.
int
a_isign(int value)
{
    return( (value > 0)?1:((value < 0)?-1:0) );
}

// Returns the larger of two integers.
int
a_imax(int left, int right)
{
    return( (left > right)?left:right );
}

// Returns the smaller of two integers.
int
a_imin(int left, int right)
{
    return( (left < right)?left:right );
}

// Returns the number of characters in a string.
int
a_length(const char *textP)
{
    return( strlen(textP) );
}

// Ends the program.
void
a_stop(void)
{
    exit(0);
}

// Reports a full stack.
void
a_full(int line)
{
    fputs("fault: the stack is full", stdout);
    a_endFault(line);
}

// Takes words from the stack and returns the first.
int *
a_take(int words, int line)
{
int *atP;

    words = A_EVEN(words);
    if( (a_limitP - a_topP) < words )
    {
        a_full(line);
    }
    atP = a_topP;
    a_topP = a_topP + words;
    return( atP );
}

// Returns the values one subscript can have.
// The difference of its bounds can be too large for a PDP-1's integer.
static int
extentOf(const a_dim *dimP)
{
    if( dimP->a_upper < dimP->a_lower )
    {
        return( 0 );
    }
#ifndef A_NATIVE
    if( (dimP->a_lower < 0) && (dimP->a_upper >= (A_MAXINT + dimP->a_lower)) )
    {
        return( A_MAXINT );
    }
#endif
    return( (dimP->a_upper - dimP->a_lower) + 1 );
}

// Returns the elements of an array whose descriptor is complete.
int
a_elements(const a_dim *dimsP, int count)
{
    return( extentOf(dimsP) * ((count == 1)?1:dimsP->a_step) );
}

// Returns the index of an array's first element, counted from where the one
// with all subscripts 0 would be.
int
a_origin(const a_dim *dimsP, int count)
{
int origin;

    origin = 0;
    while( count )
    {
        origin = origin + (dimsP->a_lower * dimsP->a_step);
        dimsP++;
        count--;
    }
    return( origin );
}

// Completes a descriptor from its bounds, takes the array from the stack and
// returns its first word.
// Notes:
// - A subscript times its step must be an integer, or no reference could be
//   worked out.
int *
a_array(a_dim *dimsP, int count, int words, int line)
{
a_dim *dimP;
int elements;
int extent;
int farthest;
int reach;

    elements = 1;
    reach = 0;
    for( dimP = dimsP + count; dimP != dimsP; )
    {
        dimP--;
        dimP->a_step = elements;
        extent = extentOf(dimP);
        if( !elements || !extent )
        {
            elements = 0;
            continue;
        }
        if( extent > (MAX_ELEMENTS / elements) )
        {
            a_full(line);
        }
        farthest = a_iabs(dimP->a_lower);
        if( a_iabs(dimP->a_upper) > farthest )
        {
            farthest = a_iabs(dimP->a_upper);
        }
        if( farthest > ((MAX_REACH - reach) / elements) )
        {
            fputs("fault: the subscripts of an array are too large", stdout);
            a_endFault(line);
        }
        reach = reach + (farthest * elements);
        elements = elements * extent;
    }
    // The count of words must also be an integer.
    if( elements > (MAX_WORDS / words) )
    {
        a_full(line);
    }
    return( a_take(elements * words, line) );
}

// Copies words.
void
a_copy(int *toP, const int *fromP, int words)
{
    while( words )
    {
        *toP++ = *fromP++;
        words--;
    }
}

// Goes to a label of another procedure, by its number and the landing left in
// a_landP.
void
a_goTo(int number)
{
    longjmp(a_landP->a_where, number);
}

// Returns the address of what a parameter by name refers to, to assign to it.
int *
a_variable(int *atP, int type, int line)
{
    if( type & A_VALUE )
    {
        a_notVariable(line);
    }
    return( atP );
}
