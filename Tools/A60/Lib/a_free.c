// a_free.c - READ and WRITE in free fields with a "/" for the format.
//
// A value ends with blanks, a comma, or both, and a line's end is a blank.
// With nothing between two commas an element keeps the value it has.
// A "/" skips over the rest of its line, and a "*" ends the READ.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "algol.h"

// The most characters of a value.
#define MAX_FIELD 47

// Returns true for a character that goes between values.
static int
isBlank(int c)
{
    return( (c == ' ') || (c == '\n') || (c == '\t') || (c == '\r') );
}

// Skips over the blanks after a value and the comma after them.
// The value belongs to the line it is on, the next line is left.
static void
endField(int c)
{
    while( (c == ' ') || (c == '\t') || (c == '\r') )
    {
        c = a_getCharacter();
    }
    if( (c != ',') && (c != '\n') && (c != EOF) )
    {
        a_now.a_held = c;
    }
}

// Reports a value that an element cannot have.
static int
badValue(void)
{
    return( a_fail(A_ATERROR, "bad data in ") );
}

// Fills an element with the next two characters of a string.
// Returns 0 if it can't be filled, or -1 if the string was empty.
static int
readText(int *atP, int type)
{
int first;
int second;
    first = a_getCharacter();
    if( first == '"' )
    {
        a_now.a_inText = 0;
        endField(a_getCharacter());
        return( -1 );
    }

    second = (first == '\n')?'\n':a_getCharacter();
    if( second == '"' )
    {
        a_now.a_inText = 0;
        endField(a_getCharacter());
        second = ' ';
    }

    if( (first == EOF) || (second == EOF) || (second == '\n') || (type & (A_REAL | A_BOOLEAN)) )
    {
        return( badValue() );
    }

    return( a_setInteger(atP, type, (first * 512) + second) );
}

// Gives an element the value of an octal number, all the bits of a full word.
static int
setOctal(int *atP, int type, const char *textP)
{
int value;
int digits;

    value = 0;
    digits = 0;
    for( ; *textP; textP++ )
    {
        if( (*textP < '0') || (*textP > '7') || (digits == 6) )
        {
            return( badValue() );
        }
        value = (value << 3) | (*textP - '0');
        digits++;
    }
    if( !digits || (type & (A_REAL | A_BOOLEAN)) )
    {
        return( badValue() );
    }
    return( a_setInteger(atP, type, value) );
}

// Returns true if a word is the lower case one given in either case, else false.
static int
isWord(const char *textP, const char *wordP)
{
    while( *textP && ((*textP == *wordP) || (*textP == (*wordP - ' '))) )
    {
        textP++;
        wordP++;
    }
    return( *textP == *wordP );
}

// Gives a Boolean element its value.
static int
setBoolean(int *atP, int type, const char *textP)
{
int isTrue;

    isTrue = isWord(textP, "true") || !strcmp(textP, "1");
    if( !isTrue && !isWord(textP, "false") && strcmp(textP, "0") )
    {
        return( badValue() );
    }
    return( a_setInteger(atP, type, isTrue) );
}

// Moves one element of a READ.
// Returns 0 if the list has to end.
int
a_readFree(int *atP, int type)
{
char field[MAX_FIELD + 1];
int length;
int value;
int c;
#ifdef A_REALS
double realValue;
#endif

    if( a_now.a_inText && ((value = readText(atP, type)) >= 0) )
    {
        return( value );
    }
    do
    {
        c = a_getCharacter();
        if( c == '/' )
        {
            a_skipLine();
            c = '\n';
        }
        if( c == '\n' )
        {
            // The file's end here is where a line would begin.
            a_now.a_last = 0;
        }
    } while( isBlank(c) );
    if( c == EOF )
    {
        return( a_fail(A_ATEND, "no more data in ") );
    }
    if( c == ',' )
    {
        return( 1 );
    }
    if( c == '*' )
    {
        return( a_fail(A_ENOUGH, 0) );
    }
    if( c == '"' )
    {
        a_now.a_inText = 1;
        value = readText(atP, type);
        // Nothing is in the string, so the element keeps its value.
        return( (value < 0)?1:value );
    }
    length = 0;
    while( !isBlank(c) && (c != ',') && (c != '/') && (c != '*') && (c != EOF) )
    {
        if( length == MAX_FIELD )
        {
            return( badValue() );
        }
        field[length++] = c;
        c = a_getCharacter();
    }
    field[length] = 0;
    endField(c);
    if( field[0] == '%' )
    {
        return( setOctal(atP, type, field + 1) );
    }
    if( type & A_BOOLEAN )
    {
        return( setBoolean(atP, type, field) );
    }
#ifdef A_REALS
    if( (type & A_REAL) && !(type & A_ROUNDED) )
    {
        if( !a_realValue(field, &realValue) )
        {
            return( badValue() );
        }
        a_storeReal(atP, type, realValue, a_now.a_line);
        return( 1 );
    }
#endif
    return( a_integerValue(field, &value)?a_setInteger(atP, type, value):badValue() );
}

// Moves one element of a WRITE.
// Returns 1.
// Notes:
// - A float has at least 7 digits that are always correct and a double 10, so
//   no more than that are written.
int
a_writeFree(int *atP, int type)
{
#ifdef A_REALS
char text[24];
#endif

    if( type & A_BOOLEAN )
    {
        a_putText(*atP?"true":"false");
    }
#ifdef A_REALS
    else if( (type & A_REAL) && !(type & A_ROUNDED) )
    {
        sprintf(text, "%.*g", (type & A_LONG)?10:7, A_LOADREAL(atP, type, a_now.a_line));
        a_putText(text);
    }
#endif
    else
    {
        a_putText(a_integerText(a_getInteger(atP, type)));
    }
    a_putText(", ");
    return( 1 );
}
