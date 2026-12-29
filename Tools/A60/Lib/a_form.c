// a_form.c - READ and WRITE by a format.
//
// The format's table is followed one operation at a time as far as an operation
// needs an element of the list.
// What is left when the list ends is followed up to the next
// operation so the text after the last value is there.
// A list longer than its format goes through it again on a new line.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "algol.h"

#define MAX_WIDTH 63
#define WORD_CHARACTERS 2

// What the format needs next.
enum
{
    NEEDS_NOTHING,                  // it is at its end
    NEEDS_NUMBER,                   // a repeat, a width or decimal places
    NEEDS_ELEMENT,                  // a value to move
    NEEDS_STOP                      // the READ or WRITE has failed
};

// Begins the format.
void
a_startForm(const int *formP)
{
    a_now.a_formP = formP;
    a_now.a_phraseP = formP;
    a_now.a_known = 0;
    a_now.a_hasMoved = 0;
    a_now.a_idle = 0;
    a_now.a_level = 0;
}

// Reads the next character of the line.
// After its end there are only blanks.
static int
getColumn(void)
{
int c;

    if( (a_now.a_last == '\n') || (a_now.a_last == EOF) )
    {
        return( ' ' );
    }
    c = a_getCharacter();
    return( ((c == '\n') || (c == EOF))?' ':c );
}

// Writes blanks, or passes over as many characters.
static void
moveBlanks(int count)
{
    while( (count > 0) && !a_now.a_reason )
    {
        if( a_now.a_isWriting )
        {
            a_putCharacter(' ');
        }
        else
        {
            getColumn();
        }
        count--;
    }
}

// Writes the text of a format, or passes over as many characters.
static void
moveText(const int *textP)
{
int count;
int isSecond;

    count = *textP++;
    if( !a_now.a_isWriting )
    {
        moveBlanks(count);
        return;
    }
    isSecond = 0;
    while( count )
    {
        a_putCharacter(isSecond?(*textP & 511):(*textP / 512));
        textP += isSecond;
        isSecond = !isSecond;
        count--;
    }
}

// Goes on to the next line.
static void
moveLine(void)
{
    if( a_now.a_isWriting )
    {
        a_putCharacter('\n');
        return;
    }
    a_skipLine();
    if( !a_now.a_reason )
    {
        a_now.a_last = 0;
    }
}

// Begins or passes over a group whose repeat is known.
// None or less passes over it and 0 repeats it for as long as the list lasts.
static void
openGroup(void)
{
    a_now.a_phraseP += 3;
    if( a_now.a_numbers[0] < 0 )
    {
        a_now.a_phraseP += a_now.a_phraseP[-1];
        return;
    }
    a_now.a_groupsP[a_now.a_level] = a_now.a_phraseP;
    a_now.a_rounds[a_now.a_level] = a_now.a_numbers[0];
    a_now.a_level++;
}

// Goes back to the start of a group or on past its end.
static void
closeGroup(void)
{
int level;

    level = a_now.a_level - 1;
    if( a_now.a_rounds[level] != 1 )
    {
        a_now.a_phraseP = a_now.a_groupsP[level];
        if( a_now.a_rounds[level] )
        {
            a_now.a_rounds[level]--;
        }
        else if( a_now.a_idle++ )
        {
            a_fail(A_ATERROR, "the format never ends for ");
        }
        return;
    }
    a_now.a_level = level;
    a_now.a_phraseP++;
}

// Follows the format to where it needs an element.
// Returns what it needs.
static int
advance(void)
{
int operation;
int count;

    while( !a_now.a_reason )
    {
        operation = *a_now.a_phraseP;
        switch( operation )
        {
        case A_FEND:
            return( NEEDS_NOTHING );
        case A_FTEXT:
            moveText(a_now.a_phraseP + 1);
            a_now.a_phraseP += 2 + ((a_now.a_phraseP[1] + (WORD_CHARACTERS - 1)) / WORD_CHARACTERS);
            continue;
        case A_FLINE:
            moveLine();
            a_now.a_phraseP++;
            continue;
        case A_FCLOSE:
            closeGroup();
            continue;
        default:
            break;
        }
        count = (operation == A_FOPEN)?1:((operation >= A_FF)?3:2);
        while( a_now.a_known < count )
        {
            if( a_now.a_phraseP[a_now.a_known + 1] < 0 )
            {
                return( NEEDS_NUMBER );
            }
            a_now.a_numbers[a_now.a_known] = a_now.a_phraseP[a_now.a_known + 1];
            a_now.a_known++;
        }
        if( operation == A_FOPEN )
        {
            a_now.a_known = 0;
            openGroup();
            continue;
        }
        if( (a_now.a_numbers[0] > 0) && (operation != A_FX) )
        {
            return( NEEDS_ELEMENT );
        }
        while( a_now.a_numbers[0] > 0 )
        {
            moveBlanks(a_now.a_numbers[1]);
            a_now.a_numbers[0]--;
        }
        a_now.a_known = 0;
        a_now.a_phraseP += count + 1;
    }
    return( NEEDS_STOP );
}

// Ends the format with what comes before its next value.
void
a_endForm(void)
{
    advance();
}

// Fills a field that is too narrow.
static void
putAsterisks(int width)
{
    while( width )
    {
        a_putCharacter('*');
        width--;
    }
}

// Writes text at the right of its field or a field of asterisks if it is
// too long.
static void
putField(const char *textP, int width)
{
int length;

    length = strlen(textP);
    if( length > width )
    {
        putAsterisks(width);
        return;
    }
    moveBlanks(width - length);
    a_putText(textP);
}

// Writes the packed characters in a word, the last ones if the field has no room
// for both.
static void
putCharacters(int value, int width)
{
int first;
int second;

    moveBlanks(width - WORD_CHARACTERS);
    first = (value >> 9) & 511;
    second = value & 511;
    if( width >= WORD_CHARACTERS )
    {
        a_putCharacter(first?first:' ');
    }
    a_putCharacter(second?second:' ');
}

// Writes the last octal digits of a word.
static void
putOctal(int value, int width)
{
int shift;

    moveBlanks(width - 6);
    shift = (((width > 6)?6:width) - 1) * 3;
    while( shift >= 0 )
    {
        a_putCharacter('0' + ((value >> shift) & 7));
        shift -= 3;
    }
}

// Writes a Boolean up to as much of its value as the field has room for.
static void
putBoolean(int value, int width)
{
const char *textP;

    textP = value?"TRUE":"FALSE";
    moveBlanks(width - (int)strlen(textP));
    while( *textP && width )
    {
        a_putCharacter(*textP++);
        width--;
    }
}

#ifdef A_REALS

// Returns the phrase that fits a value best, for R.
// Returns 0 if the field has no room for any of the phrase.
// This is a Burroughs extension.
static int
chooseReal(double value, int width, int decimals)
{
int hasSign;
int digits;
int tens;
double left;

    hasSign = (value < 0);
    left = a_abs(value);
    if( (left >= 1) && (left <= A_MAXINT) )
    {
        digits = 0;
        while( left >= 1 )
        {
            left = left / 10;
            digits++;
        }
        if( width > (digits + decimals + 1 + hasSign) )
        {
            return( A_FF );
        }
    }
    else if( left < 1 )
    {
        // The power of ten the value would have in an E field.
        tens = 0;
        while( left && (left < 1) )
        {
            left = left * 10;
            tens++;
        }
        if( (width > (decimals + 1 + hasSign)) && ((tens < decimals) || (width < (decimals + 6 + hasSign))
            || !left) )
        {
            return( A_FF );
        }
    }
    return( (width > (decimals + 6 + hasSign))?A_FE:0 );
}

// Writes a value for F, E, or R.
static void
putReal(int operation, double value, int width, int decimals)
{
char text[MAX_WIDTH + 2];

    if( operation == A_FR )
    {
        operation = chooseReal(value, width, decimals);
    }
    if( !operation || (snprintf(text, sizeof(text), (operation == A_FF)?"%.*f":"%.*e", decimals, value) > width) )
    {
        putAsterisks(width);
        return;
    }
    putField(text, width);
}

// Reads a value for F, E, or R.
// Returns 0 if the field has none.
// With no decimal point in it, it is decimals digits from its right.
static int
getReal(int *atP, int type, const char *textP, int decimals)
{
double value;
double power;

    if( !*textP )
    {
        textP = "0";
    }
    if( !a_realValue(textP, &value) )
    {
        return( 0 );
    }
    if( !strchr(textP, '.') )
    {
        power = 1;
        while( decimals )
        {
            power = power * 10;
            decimals--;
        }
        value = value / power;
    }
    a_storeReal(atP, type, value, a_now.a_line);
    return( 1 );
}

#endif

// Returns an octal field's value in *valueP or 0 if it has none.
static int
getOctal(const char *textP, int *valueP)
{
int digits;

    *valueP = 0;
    digits = 0;
    for( ; *textP; textP++ )
    {
        if( (*textP < '0') || (*textP > '7') || (digits == 6) )
        {
            return( 0 );
        }
        *valueP = (*valueP << 3) | (*textP - '0');
        digits += (digits || *valueP);
    }
    return( 1 );
}

// Reads a field into an element.
// Returns 0 if it is not what the phrase says it should be.
static int
getField(int operation, int *atP, int type, int width, int decimals)
{
char field[MAX_WIDTH + 1];
char *textP;
int value;
int i;

    for( i = 0; i < width; i++ )
    {
        field[i] = getColumn();
    }
    if( a_now.a_reason )
    {
        return( 0 );
    }
    if( operation == A_FA )
    {
        // Only the last characters fit.
        value = field[width - 1] + ((width > 1)?(field[width - 2] * 512):0);
        return( (type & (A_REAL | A_BOOLEAN))?0:a_setInteger(atP, type, value) );
    }
    while( width && (field[width - 1] == ' ') )
    {
        width--;
    }
    field[width] = 0;
    textP = field;
    while( *textP == ' ' )
    {
        textP++;
    }
    switch( operation )
    {
    case A_FL:
        if( (*textP != 'T') && (*textP != 't') && (*textP != 'F') && (*textP != 'f') )
        {
            return( 0 );
        }
        return( a_setInteger(atP, type, (*textP == 'T') || (*textP == 't')) );
    case A_FO:
        return( (!(type & A_REAL) && getOctal(textP, &value))?a_setInteger(atP, type, value):0 );
    case A_FI:
        return( a_integerValue(*textP?textP:"0", &value)?a_setInteger(atP, type, value):0 );
    default:
        break;
    }
#ifdef A_REALS
    return( getReal(atP, type, textP, decimals) );
#else
    (void)decimals;
    return( 0 );
#endif
}

// Writes an element's field.
static void
putElement(int operation, int *atP, int type, int width, int decimals)
{
    switch( operation )
    {
    case A_FI:
        putField(a_integerText(a_getInteger(atP, type)), width);
        return;
    case A_FL:
        putBoolean(a_getInteger(atP, type), width);
        return;
    case A_FA:
        putCharacters(a_getInteger(atP, type), width);
        return;
    case A_FO:
        putOctal(a_getInteger(atP, type), width);
        return;
    default:
        break;
    }
#ifdef A_REALS
    putReal(operation, A_LOADREAL(atP, type, a_now.a_line), width, decimals);
#else
    (void)decimals;
#endif
}

// Moves one element or takes from it a number the format needs.
// Returns 0 if the list must end.
static int
moveElement(int *atP, int type)
{
int needed;
int operation;
int width;
int decimals;

    needed = advance();
    if( needed == NEEDS_NOTHING )
    {
        if( !a_now.a_hasMoved )
        {
            return( a_fail(A_ATERROR, "the format has no phrase for a value of ") );
        }
        a_startForm(a_now.a_formP);
        moveLine();
        needed = advance();
    }
    if( a_now.a_reason )
    {
        return( 0 );
    }
    a_now.a_hasMoved = 1;
    a_now.a_idle = 0;
    if( needed == NEEDS_NUMBER )
    {
        a_now.a_numbers[a_now.a_known] = a_getInteger(atP, type);
        a_now.a_known++;
        return( 1 );
    }
    operation = *a_now.a_phraseP;
    width = a_now.a_numbers[1];
    decimals = (operation >= A_FF)?a_now.a_numbers[2]:0;
    if( (width < 1) || (width > MAX_WIDTH) || (decimals < 0) || (decimals > MAX_WIDTH) )
    {
        return( a_fail(A_ATERROR, "a wrong field width for ") );
    }
    if( a_now.a_isWriting )
    {
        putElement(operation, atP, type, width, decimals);
    }
    else if( !getField(operation, atP, type, width, decimals) )
    {
        return( a_fail(A_ATERROR, "bad data in ") );
    }
    if( !--a_now.a_numbers[0] )
    {
        a_now.a_phraseP += (operation >= A_FF)?4:3;
        a_now.a_known = 0;
    }
    return( 1 );
}

// Moves one element of a READ.
// Returns 0 if the list must end.
int
a_readForm(int *atP, int type)
{
    return( moveElement(atP, type) );
}

// Moves one element of a WRITE.
// Returns 0 if the list must end.
int
a_writeForm(int *atP, int type)
{
    return( moveElement(atP, type) );
}
