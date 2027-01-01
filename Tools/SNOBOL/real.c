// real.c - real numbers.
// It changes them from text and to text, does their arithmetic, and changes them to and from integers.
//
// A real is c1's float, 27 bits with an exponent from -255 to 255, in the two words of its block.
// What is worked out on the way to one is a double, which c1 rounds to 35 bits at every step.
// The host rounds the same way and has the same two words in a block, so that both print the same
// digits.
// Everything here is reached only when an operand is not an integer, so integers are as quick as
// they would be without it.
#include "snobol.h"

// Each operation is one of doubles, even when both operands are ints.
#ifdef __c1__
#define SINGLE(number) ((float)(number))
#define PLUS(left, right) ((double)(left) + (right))
#define MINUS(left, right) ((double)(left) - (right))
#define TIMES(left, right) ((double)(left) * (right))
#define OVER(left, right) ((double)(left) / (right))
#define WHOLE(number) ((long)(number))
#define SHORT_WHOLE(number) ((int)(long)(number))
#define LOAD(wordP) (*(const float *)(wordP))
#define KEEP(wordP, number) (*(float *)(wordP) = (float)(number))
#else
#include <math.h>
#define SINGLE(number) roundedTo(number, 27)
#define PLUS(left, right) roundedTo((long double)(left) + (right), 35)
#define MINUS(left, right) roundedTo((long double)(left) - (right), 35)
#define TIMES(left, right) roundedTo((long double)(left) * (right), 35)
#define OVER(left, right) roundedTo((long double)(left) / (right), 35)
#define WHOLE(number) wholeOf(number)
#define SHORT_WHOLE(number) ((int)(wholeOf(number) % (MOST_WHOLE + 1)))
#define LOAD(wordP) loadSingle(wordP)
#define KEEP(wordP, number) keepSingle(wordP, number)
#endif

// A comparison is by a subtraction, which leaves c1's routine for comparing out of the program.
#define IS_LESS(left, right) (MINUS(left, right) < 0)

#define LIMIT 5.7896044618658098e76     // 2 to the 255th, the first number past the largest real
#define BEYOND 1e100                    // stands for a result that there is not
#define DIGITS_LIMIT 1e7                // a real is written with 7 digits
#define DIGITS_LEAST 1e6
#define MOST_WHOLE 0377777              // the largest int of the PDP-1
#define LONGEST_REAL 88                 // the characters of the longest, a small negative one

#define EXPONENT_BIAS 256
#define EXPONENT_UNIT 0400              // 1 in the exponent, which is above 8 bits in the first word
#define HALF_ROOT 0.70710678118655      // the square root of one half
#define LOG_TWO 0.69314718055995
#define LOG_SCALE 2.8853900817779       // 2 divided by LOG_TWO

#ifndef __c1__
// Returns a number rounded to some bits, half away from zero as c1 does.
static double
roundedTo(long double number, int bits)
{
long double part;
int exponent;

    if( !isfinite(number) || (number == 0) )
    {
        return( (number == 0)? 0: (double)number );
    }
    part = ldexpl(frexpl(number, &exponent), bits);
    part = (long double)(long)((part < 0)? (part - 0.5L): (part + 0.5L));
    return( (double)ldexpl(part, exponent - bits) );
}

// Returns the integer part of a number, or the largest integer when that is past it.
static long
wholeOf(double number)
{
    if( (number >= (double)LARGEST) || (number <= -(double)LARGEST) )
    {
        return( (number < 0)? -LARGEST: LARGEST );
    }
    return( (long)number );
}

// Puts a number in two words as c1's float.
// They hold its sign, its exponent and the 26 bits after the first.
static void
keepSingle(word *wordP, double number)
{
long bits;
int exponent;
word sign;

    sign = (number < 0)? INTEGER: 0;
    number = frexp(roundedTo((number < 0)? -number: number, 27), &exponent);
    bits = (long)ldexp(number, 27) & 0377777777L;
    if( (number == 0) || (exponent < -255) )
    {
        wordP[0] = 0;
        wordP[1] = 0;
        return;
    }
    if( exponent > 255 )
    {
        exponent = 255;
        bits = 0377777777L;
    }
    wordP[0] = sign | ((word)(exponent + EXPONENT_BIAS) << 8) | (word)(bits >> 18);
    wordP[1] = (word)bits & WORD;
}

// Returns the number in two such words.
static double
loadSingle(const word *wordP)
{
double number;
long bits;

    if( (wordP[0] | wordP[1]) == 0 )
    {
        return( 0 );
    }
    bits = 0400000000L | ((long)(wordP[0] & 0377) << 18) | (long)wordP[1];
    number = ldexp((double)bits, (int)((wordP[0] >> 8) & 0777) - EXPONENT_BIAS - 27);
    return( ((wordP[0] & INTEGER) != 0)? -number: number );
}
#endif

static word chars[LONGEST_REAL / 2];      // of the real that was last written
static int charsAt;             // where the first of them is

// Returns 1 when a number is too large to be a real, or 0.
static int
isBeyond(double number)
{
    return( !IS_LESS(number, LIMIT) || !IS_LESS(-LIMIT, number) );
}

// Finds the real that a value stands for.
// Returns 1, or 0 when it is not a number, or is one too large or too small to be a real.
static int
toReal(word value, double *realP)
{
static struct text text;
const word *blockP;
double real;
double power;
long number;
int places;
int count;

    if( toLong(value, &number) )
    {
        *realP = SINGLE(number);
        return( 1 );
    }
    blockP = BLOCK(value);
    if( (*blockP >= OTHER) && (blockP[OTHER_TYPE] == REAL) )
    {
        *realP = LOAD(blockP + LARGE_NUMBER);
        return( 1 );
    }
    if( !textOf(value, &text) || (parseNumber(&text, &number, &places) == 0) )
    {
        return( 0 );
    }

    // One division by an exact power rounds less than a division for each place.
    // It allows 76 places, since the power must also be a real.
    power = 1;
    for( count = (places < 0)? -places: places; count > 0; count-- )
    {
        power = TIMES(power, 10);
    }
    real = (double)number;
    real = (places < 0)? TIMES(real, power): OVER(real, power);
    *realP = SINGLE(real);
    return( !isBeyond(power) && !isBeyond(real) );
}

// Returns the value for a number, or ARITHMETIC_ERROR when it is too large to be a real.
// It allocates.
static word
newReal(double number)
{
word block;
word *blockP;

    if( isBeyond(number) )
    {
        return( ARITHMETIC_ERROR );
    }
    block = allocate(OTHER | LARGE_LENGTH);
    blockP = BLOCK(block);
    blockP[OTHER_TYPE] = REAL;
    KEEP(blockP + LARGE_NUMBER, number);
    return( block );
}

// Returns the real that a value stands for, or FAILURE when it is not a number.
// It allocates.
word
realOf(word value)
{
double real;

    return( toReal(value, &real)? newReal(real): FAILURE );
}

// Returns the integer part of the real that a value stands for, or FAILURE when it is not a number or
// is past LARGEST.
// It allocates.
word
integerOf(word value)
{
double real;
long number;

    if( !toReal(value, &real) )
    {
        return( FAILURE );
    }
    number = WHOLE(real);
    // LARGEST has more bits than a real, so it is only what stands for a number past it.
    return( ((number == LARGEST) || (number == -LARGEST))? FAILURE: newInteger(number) );
}

// Puts a character before those of a real.
static void
putFirst(word character)
{
    putBefore(chars, --charsAt, character);
}

// Finds the characters of a real, which are good until the next call.
// They are at most 7 digits, without zeros at the end, and always have a point.
// Returns 1, or 0 when the value is not a real.
int
realText(word value, struct text *textP)
{
static struct text digits;
const word *blockP;
double real;
int whole;                      // the digits before the point, or below 0 the zeros after it
int first;
int at;

    if( !IS_BLOCK(value) )
    {
        return( 0 );
    }
    blockP = BLOCK(value);
    if( (*blockP < OTHER) || (blockP[OTHER_TYPE] != REAL) )
    {
        return( 0 );
    }
    real = LOAD(blockP + LARGE_NUMBER);
    if( real < 0 )
    {
        real = -real;
    }
    whole = 0;
    if( real != 0 )
    {
        while( !IS_LESS(real, DIGITS_LIMIT) )
        {
            real = OVER(real, 10);
            whole++;
        }
        while( IS_LESS(real, DIGITS_LEAST) )
        {
            real = TIMES(real, 10);
            whole--;
        }
    }
    numberText(WHOLE(PLUS(real, 0.5)), &digits);
    whole += digits.length;
    at = digits.length;
    while( (at > whole) && (textCharacter(&digits, at - 1) == '0') )
    {
        at--;
    }
    if( at < whole )
    {
        at = whole;
    }
    first = (whole > 0)? 0: (whole - 1);

    // The characters come last first.
    charsAt = LONGEST_REAL;
    for( ;; )
    {
        if( at == whole )
        {
            putFirst('.');
        }
        if( at == first )
        {
            break;
        }
        at--;
        putFirst(((at < 0) || (at >= digits.length))? '0': (word)textCharacter(&digits, at));
    }
    if( (blockP[LARGE_NUMBER] & INTEGER) != 0 )
    {
        putFirst('-');
    }
    textP->length = LONGEST_REAL - charsAt;
    textP->charsP = chars;
    copyText(chars, 0, chars, charsAt, textP->length);
    return( 1 );
}

// Changes a real to the string of its characters, where it is.
// Returns 1, or 0 when the value is not a real.
// It allocates.
int
realToString(word *valueP)
{
static struct text text;
word block;

    if( !realText(*valueP, &text) )
    {
        return( 0 );
    }
    block = allocate(STRING | (word)text.length);
    copyText(BLOCK(block) + STRING_TEXT, 0, text.charsP, 0, text.length);
    *valueP = block;
    return( 1 );
}

// Raises a number to a power, and returns BEYOND when there is no result.
// Zero has no power of 0 or below, and a number below zero has only integer powers.
static double
raiseReal(double base, double power)
{
static word kept[LARGE_LENGTH - 1];
double result;
double factor;
double square;
int whole;
int left;
int exponent;
int count;

    if( base == 0 )
    {
        return( (power > 0)? 0: BEYOND );
    }
    // A power that is past an int gives another number here, and so is worked out by the logarithm.
    whole = SHORT_WHOLE(power);
    if( MINUS(power, whole) == 0 )
    {
        result = 1;
        factor = base;
        left = (whole < 0)? -whole: whole;
        while( left != 0 )
        {
            if( (left & 1) != 0 )
            {
                result = TIMES(result, factor);
            }
            left >>= 1;
            if( left != 0 )
            {
                factor = TIMES(factor, factor);
            }
        }
        if( whole < 0 )
        {
            result = isBeyond(result)? 0: OVER(1, result);
        }
        return( result );
    }
    if( base < 0 )
    {
        return( BEYOND );
    }

    // The base is a fraction of at least one half and a power of 2.
    // The logarithm of the fraction is a series in (fraction - root) / (fraction + root).
    KEEP(kept, base);
    exponent = (int)(kept[0] >> 8) - EXPONENT_BIAS;
    kept[0] = (kept[0] & (EXPONENT_UNIT - 1)) | (EXPONENT_BIAS * EXPONENT_UNIT);
    factor = LOAD(kept);
    factor = OVER(MINUS(factor, HALF_ROOT), PLUS(factor, HALF_ROOT));
    square = TIMES(factor, factor);
    result = 0;
    for( count = 11; count > 0; count -= 2 )
    {
        result = PLUS(TIMES(result, square), OVER(1, count));
    }
    result = PLUS(TIMES(TIMES(result, factor), LOG_SCALE), exponent - 0.5);

    // This is the logarithm of the result.
    // Its integer part goes into the exponent, and a series gives the rest.
    result = TIMES(result, power);
    if( !IS_LESS(result, 255) )
    {
        return( BEYOND );
    }
    if( IS_LESS(result, -255) )
    {
        return( 0 );
    }
    exponent = SHORT_WHOLE(result);
    factor = TIMES(MINUS(result, exponent), LOG_TWO);
    result = 1;
    for( count = 11; count > 0; count-- )
    {
        result = PLUS(OVER(TIMES(result, factor), count), 1);
    }
    KEEP(kept, result);
    kept[0] = (word)((int)kept[0] + (exponent * EXPONENT_UNIT));
    return( LOAD(kept) );
}

// Does one operation of arithmetic on two values that are not both integers, and returns as
// arithmetic does.
// It allocates, and needs neither value after that.
word
realArithmetic(int operation, word left, word right)
{
double number;
double other;
double result;

    if( (operation == REMAINDER) || !toReal(left, &number) || !toReal(right, &other) )
    {
        return( ILLEGAL_TYPE );
    }
    switch( operation )
    {
    case ADD:
        result = PLUS(number, other);
        break;
    case SUBTRACT:
        result = MINUS(number, other);
        break;
    case MULTIPLY:
        result = TIMES(number, other);
        break;
    case DIVIDE:
        result = (other == 0)? BEYOND: OVER(number, other);
        break;
    default:
        result = raiseReal(number, other);
        break;
    }
    return( newReal(result) );
}

// Compares two values that are not both integers, and returns as compareNumbers does.
int
compareReals(word left, word right, int *orderP)
{
double number;
double other;

    if( !toReal(left, &number) || !toReal(right, &other) )
    {
        return( 0 );
    }
    *orderP = IS_LESS(number, other)? -1: IS_LESS(other, number);
    return( 1 );
}
