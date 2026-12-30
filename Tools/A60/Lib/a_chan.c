// a_chan.c - the Modified Report's input and output procedures, Appendix 2.
// Channels 0 and 1 are both the console, both for reading and writing, unless
// the program gives one of them to a file by "channel", or a60's -channel does.
//
// A number is followed by a blank when written.
// When read it ends with a blank, a tab, a line's end or a semicolon, which is skipped.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "algol.h"

// The most characters of a real number, past any that can matter.
#define MAX_NUMBER 48

// A character, or text, of the channel in use.
// A program that gives no file a channel number must not bring in the
// routines for files.
#ifdef A_CHANNELS
static FILE *gStreamP;

#define NEXT_CHARACTER() fgetc(gStreamP)
#define WRITE_CHARACTER(c) fputc(c, gStreamP)
#define WRITE_TEXT(textP) fputs(textP, gStreamP)
#else
#define NEXT_CHARACTER() getchar()
#define WRITE_CHARACTER(c) putchar(c)
#define WRITE_TEXT(textP) fputs(textP, stdout)
#endif

static const char *gSetP;           // the string outchar used last
static int gSetLength;              // its length

// Reports a channel that there is not, and gets its file ready if it has one.
static void
useChannel(int channel, int direction, int line)
{
#ifdef A_CHANNELS
a_file *fileP;
const char *whyP;

    gStreamP = (direction == A_IN)?stdin:stdout;
    if( (fileP = a_findChannel(channel)) )
    {
        if( (whyP = a_openText(fileP, direction)) )
        {
            fputs("fault: ", stdout);
            fputs(whyP, stdout);
            fputs(fileP->a_nameP?fileP->a_nameP:"a file with no name", stdout);
            a_endFault(line);
        }
        gStreamP = (fileP == &a_console)?gStreamP:fileP->a_streamP;
        return;
    }
#else
    (void)direction;
#endif
    if( (channel != 0) && (channel != 1) )
    {
        fputs("fault: no channel ", stdout);
        a_putInteger(channel);
        a_endFault(line);
    }
}

// Reads one character.
// Reports the end of the input, which no program can test for.
static int
readCharacter(int line)
{
int c;

    c = NEXT_CHARACTER();
    if( c == EOF )
    {
        fputs("fault: the input has ended", stdout);
        a_endFault(line);
    }
    return( c );
}

// Returns true for a character that goes between numbers.
static int
isBlank(int c)
{
    return( (c == ' ') || (c == '\n') || (c == '\t') );
}

// Returns true for a character that ends a number.
// The input's end does too, so a last number needs nothing after it.
static int
isTerminator(int c)
{
    return( isBlank(c) || (c == ';') || (c == EOF) );
}

// Reports a character that no number has where it was read.
static void
badCharacter(int c, int line)
{
    fputs("fault: ", stdout);
    if( isTerminator(c) )
    {
        fputs("a number ended too soon", stdout);
    }
    else
    {
        fputs("invalid character ", stdout);
        putchar(c);
    }
    a_endFault(line);
}

// Reports a number that its variable cannot hold.
static void
tooLarge(int line)
{
    fputs("fault: a number is too large", stdout);
    a_endFault(line);
}

// Returns the first character of a number, passing over the blanks before it.
static int
firstCharacter(int line)
{
int c;

    do
    {
        c = readCharacter(line);
    } while( isBlank(c) );
    return( c );
}

// Returns true for a decimal digit.
static int
isDigit(int c)
{
    return( (c >= '0') && (c <= '9') );
}

// Reads a character and returns its place in the string, counted from 1, or
// 0 if it is not there.
int
a_inchar(int channel, const char *setP, int line)
{
int c;
int i;

    useChannel(channel, A_IN, line);
    c = readCharacter(line);
    for( i = 0; setP[i]; i++ )
    {
        if( setP[i] == c )
        {
            return( i + 1 );
        }
    }
    return( 0 );
}

// Writes the character at a place in the string, counted from 1.
void
a_outchar(int channel, const char *setP, int index, int line)
{
    useChannel(channel, A_OUT, line);
    // Measuring a long string takes far longer than writing a character.
    // Every string is a constant, so an address always has the same one.
    if( setP != gSetP )
    {
        gSetP = setP;
        gSetLength = a_length(setP);
    }
    if( (index < 1) || (index > gSetLength) )
    {
        fputs("fault: outchar has no character ", stdout);
        a_putInteger(index);
        a_endFault(line);
    }
    WRITE_CHARACTER(setP[index - 1]);
}

// Writes a string.
void
a_outstring(int channel, const char *textP, int line)
{
    useChannel(channel, A_OUT, line);
    WRITE_TEXT(textP);
}

// Writes what goes after a number.
void
a_outterminator(int channel, int line)
{
    useChannel(channel, A_OUT, line);
    WRITE_CHARACTER(' ');
}

// Reads an integer.
int
a_ininteger(int channel, int line)
{
int c;
int digit;
int value;
int isNegative;

    useChannel(channel, A_IN, line);
    c = firstCharacter(line);
    isNegative = (c == '-');
    if( (c == '-') || (c == '+') )
    {
        c = NEXT_CHARACTER();
    }
    if( !isDigit(c) )
    {
        badCharacter(c, line);
    }
    value = 0;
    while( isDigit(c) )
    {
        digit = c - '0';
        if( value > ((A_MAXINT - digit) / 10) )
        {
            tooLarge(line);
        }
        value = (value * 10) + digit;
        c = NEXT_CHARACTER();
    }
    if( !isTerminator(c) )
    {
        badCharacter(c, line);
    }
    return( isNegative?-value:value );
}

// Writes an integer.
void
a_outinteger(int channel, int value, int line)
{
    useChannel(channel, A_OUT, line);
    WRITE_TEXT(a_integerText(value));
    WRITE_CHARACTER(' ');
}

// The text of a real number being read.
typedef struct Number
{
    char text[MAX_NUMBER];
    int length;
    int digits;
} Number;

// Adds a character to a number.
static void
addCharacter(Number *numberP, int c, int line)
{
    if( numberP->length == (MAX_NUMBER - 1) )
    {
        fputs("fault: a number is too long", stdout);
        a_endFault(line);
    }
    numberP->text[numberP->length++] = c;
}

// Adds a row of digits, of which c is the first, and returns the character
// after it.
static int
addDigits(Number *numberP, int c, int line)
{
    while( isDigit(c) )
    {
        addCharacter(numberP, c, line);
        numberP->digits++;
        c = NEXT_CHARACTER();
    }
    return( c );
}

// Adds a sign if c is one, and returns the character after it.
static int
addSign(Number *numberP, int c, int line)
{
    if( (c == '-') || (c == '+') )
    {
        addCharacter(numberP, c, line);
        c = NEXT_CHARACTER();
    }
    return( c );
}

// Reads a real number, as the Modified Report, 2.5.1, has it, the ten written
// as e or E.
// An exponent alone is a power of ten, and blanks can follow the ten.
double
a_inreal(int channel, int line)
{
Number number;
double value;
int c;

    useChannel(channel, A_IN, line);
    number.length = 0;
    number.digits = 0;
    c = addSign(&number, firstCharacter(line), line);
    c = addDigits(&number, c, line);
    if( c == '.' )
    {
        addCharacter(&number, c, line);
        c = NEXT_CHARACTER();
        if( !isDigit(c) )
        {
            badCharacter(c, line);
        }
        c = addDigits(&number, c, line);
    }
    if( (c == 'e') || (c == 'E') )
    {
        if( !number.digits )
        {
            addCharacter(&number, '1', line);
        }
        addCharacter(&number, 'e', line);
        c = addSign(&number, firstCharacter(line), line);
        number.digits = 0;
        c = addDigits(&number, c, line);
    }
    if( !number.digits || !isTerminator(c) )
    {
        badCharacter(c, line);
    }
    number.text[number.length] = 0;
    value = strtod(number.text, NULL);
    if( a_abs(value) > FLT_MAX )
    {
        tooLarge(line);
    }
    return( value );
}

// Writes a real number with so many digits.
static void
putReal(int channel, double value, int digits, int line)
{
    useChannel(channel, A_OUT, line);
#ifdef A_CHANNELS
    fprintf(gStreamP, "%.*g ", digits, value);
#else
    printf("%.*g ", digits, value);
#endif
}

// Writes a real number.
// Notes:
// - A float has at least 7 digits that are always right, FLT_DIG, so no more
//   are written.
void
a_outreal(int channel, double value, int line)
{
    putReal(channel, value, 7, line);
}

// Writes a long real number, whose double has at least 10.
void
a_outlong(int channel, double value, int line)
{
    putReal(channel, value, 10, line);
}
