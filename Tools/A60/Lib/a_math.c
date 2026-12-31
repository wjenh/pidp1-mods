// a_math.c - rounding, real powers, and the standard functions of reals.
// a_linux.c and a_linux.h have Linux's forms of the functions that are left out
// here with A_LINUX.

#include <stdio.h>
#include <stdlib.h>

#include "algol.h"

// The most characters of a real number, larger than any that can matter.
#define MAX_NUMBER 64

// The natural logarithm of the largest float.
#define LN_MAX 176.7525

#ifndef A_LINUX

// Returns a real value as an integer.
// By the Modified Report's entier(value + 0.5), C would truncate.
int
a_round(double value)
{
    return( a_entier(value + 0.5) );
}

// Returns the largest integer that is not greater than the value.
// C truncates, which is correct for a value that is not negative and the test
// of its sign needs no floating-point routine.
int
a_entier(double value)
{
int result;

    result = (int)value;
    if( value >= 0.0 )
    {
        return( result );
    }
    return( (result > value)?(result - 1):result );
}
#endif

// Returns the magnitude of a value.
double
a_abs(double value)
{
    return( (value < 0.0)?-value:value );
}

// Returns 1, 0 or -1, the sign of a value.
int
a_sign(double value)
{
    return( (value > 0.0)?1:((value < 0.0)?-1:0) );
}

// Returns the larger of two values.
double
a_max(double left, double right)
{
    return( (left > right)?left:right );
}

// Returns the smaller of two values.
double
a_min(double left, double right)
{
    return( (left < right)?left:right );
}

// Returns the square of a value.
double
a_rsquare(double value)
{
    return( value * value );
}

// Returns the cube of a value.
double
a_rcube(double value)
{
    return( value * value * value );
}

// Returns a value to an integer power.
// The Modified Report, 3.3.4.3, has no value for 0 to the power 0, and a
// negative exponent of 0 would divide by it.
double
a_npower(double base, int exponent, int line)
{
double result;
int count;

    if( (base == 0.0) && (exponent <= 0) )
    {
        a_fault("0 is undefined to the power", exponent, line);
    }
    result = 1.0;
    count = (exponent < 0)?-exponent:exponent;
    while( count )
    {
        if( count & 1 )
        {
            result = A_RMUL(result, base, line);
        }
        count = count >> 1;
        if( count )
        {
            base = A_RMUL(base, base, line);
        }
    }
    return( (exponent < 0)?A_RDIV(1.0, result, line):result );
}

// Returns a value to a real power.
double
a_rpower(double base, double exponent, int line)
{
    if( base > 0.0 )
    {
        return( a_exp(exponent * log(base), line) );
    }
    if( (base < 0.0) || (exponent <= 0.0) )
    {
        a_fault("a real power is undefined for", base, line);
    }
    return( 0.0 );
}

// Returns the square root of a value.
double
a_sqrt(double value, int line)
{
    if( value < 0.0 )
    {
        a_fault("sqrt of a negative number", value, line);
    }
    return( sqrt(value) );
}

// Returns the natural logarithm of a value.
double
a_ln(double value, int line)
{
    if( value <= 0.0 )
    {
        a_fault("ln of a number not positive", value, line);
    }
    return( log(value) );
}

// Returns the exponential function of a value.
double
a_exp(double value, int line)
{
    if( value > LN_MAX )
    {
        a_fault("overflow in exp of", value, line);
    }
    return( exp(value) );
}

// Prints a message and a value and ends the program.
void
a_fault(const char *textP, double value, int line)
{
    fputs("fault: ", stdout);
    fputs(textP, stdout);
    printf(" %.7g", value);
    a_endFault(line);
}

// Finds the value of a real number's text and puts it in *valueP.
// Returns 0 if the text is not a number or is too large.
// The ten is an "e", in either case, or a "@", and it can just be its power.
int
a_realValue(const char *textP, double *valueP)
{
char number[MAX_NUMBER + 2];
char *endP;
int length;
int hasDigits;

    length = 0;
    hasDigits = 0;
    for( ; *textP; textP++ )
    {
        if( length >= MAX_NUMBER )
        {
            return( 0 );
        }
        if( (*textP == '@') || (*textP == 'e') || (*textP == 'E') )
        {
            if( !hasDigits )
            {
                number[length++] = '1';
            }
            hasDigits = 1;
            number[length++] = 'e';
            continue;
        }
        // strtod takes more than ALGOL can, such as "inf".
        if( ((*textP < '0') || (*textP > '9')) && (*textP != '.') && (*textP != '+') && (*textP != '-') )
        {
            return( 0 );
        }
        hasDigits = hasDigits || ((*textP != '+') && (*textP != '-'));
        number[length++] = *textP;
    }
    number[length] = 0;
    *valueP = strtod(number, &endP);
    return( length && !*endP && (a_abs(*valueP) <= FLT_MAX) );
}

#ifndef A_LINUX

// Returns the value of a real or long real variable.
static double
fetch(const int *atP, int type)
{
    return( (type & A_LONG)?*(const double *)atP:*(const float *)atP );
}

#endif

// Assigns to a real or long real variable.
static void
keep(int *atP, int type, double value)
{
    if( type & A_LONG )
    {
        *(double *)atP = value;
        return;
    }
    *(float *)atP = value;
}

#ifndef A_LINUX

// Returns the value of what an integer parameter by name refers to.
int
a_loadInteger(const int *atP, int type)
{
    return( (type & A_REAL)?a_round(fetch(atP, type)):*atP );
}

// Returns the value of what a real parameter by name refers to.
double
a_loadReal(const int *atP, int type)
{
double value;

    if( !(type & A_REAL) )
    {
        return( *atP );
    }
    value = fetch(atP, type);
    return( (type & A_ROUNDED)?a_round(value):value );
}
#endif

// Assigns to what an integer parameter by name refers to and returns the
// value.
int
a_storeInteger(int *atP, int type, int value, int line)
{
    a_variable(atP, type, line);
    if( type & A_REAL )
    {
        keep(atP, type, value);
        return( value );
    }
    *atP = value;
    return( value );
}

// Assigns to what a real parameter by name refers to and returns the value.
double
a_storeReal(int *atP, int type, double value, int line)
{
    a_variable(atP, type, line);
    if( (type & A_REAL) && !(type & A_ROUNDED) )
    {
        keep(atP, type, value);
        return( value );
    }
    return( a_storeInteger(atP, type, A_ROUND(value, line), line) );
}

// Returns the words of a variable of a type.
int
a_wordsOf(int type)
{
    if( type & A_LONG )
    {
        return( A_ELEMENT(double) );
    }
    return( (type & A_REAL)?A_ELEMENT(float):1 );
}

#ifndef A_LINUX

// Copies elements of one arithmetic type to another.
void
a_copyMixed(int *toP, int toType, const int *fromP, int fromType, int count)
{
    while( count )
    {
        if( toType & A_REAL )
        {
            a_storeReal(toP, toType, a_loadReal(fromP, fromType), 0);
        }
        else
        {
            *toP = a_loadInteger(fromP, fromType);
        }
        toP = toP + a_wordsOf(toType);
        fromP = fromP + a_wordsOf(fromType);
        count--;
    }
}
#endif
