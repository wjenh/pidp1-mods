// bliss18.c - what a BLISS-18 program needs at run time.
// The compiler writes most operations in place.
// These are for shifts and fields that only the running program knows the size of, for the
// CH$ functions that go through a sequence of characters, and for the calls of tutio.req.
// Their names have capitals, and no name from a BLISS program does.
// The compiler declares those that return a char * to return an int, which is the same word.

#include <stdio.h>
#include <string.h>
#include <pdp1/rotate.h>

#define WORD_BITS 18

// Returns the value shifted left, or right if the count is negative.
// A left shift brings in zeros and a right shift copies the sign.
int
BlShift(int value, int count)
{
    if( count >= 0 )
    {
        return( (count >= 18)?0:(int)((__word)value << count) );
    }
    return( (count <= -18)?(value >> 17):(value >> -count) );
}

// Returns the value shifted left, or right if the count is negative, with zeros brought in.
int
BlLogicalShift(int value, int count)
{
    if( (count >= 18) || (count <= -18) )
    {
        return( 0 );
    }
    return( (int)((count >= 0)?((__word)value << count):((__word)value >> -count)) );
}

// Returns the value's 18 bits rotated left, or right if the count is negative.
int
BlRotate(int value, int count)
{
    return( (int)__ral((__word)value, count) );
}

// Returns a mask of the low bits that a field of this size has.
static __word
fieldMask(int size)
{
    return( (size >= 18)?(__word)0777777:~((__word)0777777 << size) );
}

// Returns a field of a word, with zeros above it.
int
BlField(int value, int position, int size)
{
    return( (int)(((__word)value >> position) & fieldMask(size)) );
}

// Returns a field of a word, with its top bit copied above it.
int
BlSignedField(int value, int position, int size)
{
    if( size <= 0 )
    {
        return( 0 );
    }
    return( (int)((__word)value << ((18 - position) - size)) >> (18 - size) );
}

// Stores a value in a field of the word at an address.
void
BlStore(int *addressP, int position, int size, int value)
{
__word mask;

    mask = fieldMask(size);
    *addressP = (int)(((__word)*addressP & ~(mask << position)) | (((__word)value & mask) << position));
}

// Copies n characters, and returns a pointer to the place after the last one stored.
char *
BlMove(unsigned n, const char *fromP, char *toP)
{
    memcpy(toP, fromP, n);
    return( toP + n );
}

// Stores a character n times, and returns a pointer to the place after the last one.
char *
BlFill(int fill, unsigned n, char *toP)
{
    memset(toP, fill, n);
    return( toP + n );
}

// Copies n characters, or as many as there is room for before the end.
// Returns a pointer to the place after the last one stored.
char *
BlCopy(unsigned n, const char *fromP, char *toP, const char *endP)
{
unsigned room;

    room = endP - toP;
    return( BlMove((n < room)?n:room, fromP, toP) );
}

// Compares two sequences, the shorter one with the fill character after it.
// Returns -1, 0 or 1 if the first is less, equal or greater.
int
BlCompare(unsigned n1, const char *firstP, unsigned n2, const char *secondP, int fill)
{
int first;
int second;

    while( n1 || n2 )
    {
        first = fill;
        second = fill;
        if( n1 )
        {
            first = *firstP++;
            n1--;
        }
        if( n2 )
        {
            second = *secondP++;
            n2--;
        }
        if( first != second )
        {
            return( (first < second)?-1:1 );
        }
    }
    return( 0 );
}

// Returns a pointer to the first place that has a character, or the null pointer.
char *
BlFind(unsigned n, char *atP, int wanted)
{
    for( ; n; n-- )
    {
        if( *atP == wanted )
        {
            return( atP );
        }
        atP++;
    }
    return( 0 );
}

// Returns a pointer to the first place that has any other character, or the null pointer.
char *
BlFindNot(unsigned n, char *atP, int unwanted)
{
    for( ; n; n-- )
    {
        if( *atP != unwanted )
        {
            return( atP );
        }
        atP++;
    }
    return( 0 );
}

// Returns a pointer to the first place where a pattern begins, or the null pointer.
// A pattern of no characters is at the first place.
char *
BlFindSub(unsigned n, char *atP, unsigned size, const char *patternP)
{
    for( ; n >= size; n-- )
    {
        if( BlCompare(size, atP, size, patternP, 0) == 0 )
        {
            return( atP );
        }
        atP++;
    }
    return( 0 );
}

// Stores what a table has for each character of a sequence, and then the fill character up to
// the destination's length.
// Returns a pointer to the place after the destination.
char *
BlTranslate(const int *tableP, unsigned n, const char *fromP, int fill, unsigned size, char *toP)
{
    for( ; n && size; n-- )
    {
        *toP++ = ((const char *)tableP)[*fromP++];
        size--;
    }
    return( BlFill(fill, size, toP) );
}

// Writes a character on the console.
void
BlTtyPutChar(int character)
{
    putchar(character);
}

// Ends the line on the console, which makes the new line a carriage return and a line feed.
void
BlTtyPutCrlf(void)
{
    putchar('\n');
}

// Writes the characters at a word's address, up to one that is 0.
void
BlTtyPutAsciz(int address)
{
const char *textP;

    for( textP = (const char *)(int *)address; *textP; textP++ )
    {
        putchar(*textP);
    }
}

// Writes length characters, starting at a word's address.
void
BlTtyPutMsg(int address, int length)
{
const char *textP;

    for( textP = (const char *)(int *)address; length > 0; length-- )
    {
        putchar(*textP++);
    }
}

// Writes a number in at least length characters, with spaces before it.
// Radix 10 has a sign, and any other from 2 to 16 shows the 18 bits.
// A radix that is none of these is taken as 10.
void
BlTtyPutInteger(int value, int radix, int length)
{
char digits[WORD_BITS];
unsigned rest;
int isNegative;
int count;

    if( (radix < 2) || (radix > 16) )
    {
        radix = 10;
    }
    isNegative = (radix == 10) && (value < 0);
    if( (radix == 10) && (value <= 0) )
    {
        // This also changes minus zero to 0.
        value = -value;
    }
    rest = (unsigned)(__word)value;
    count = 0;
    do
    {
        digits[count++] = "0123456789ABCDEF"[rest % (unsigned)radix];
        rest /= (unsigned)radix;
    } while( rest );
    for( length -= count + isNegative; length > 0; length-- )
    {
        putchar(' ');
    }
    if( isNegative )
    {
        putchar('-');
    }
    while( count > 0 )
    {
        putchar(digits[--count]);
    }
}

// Reads a character from the console.
// Returns the character, 10 at the end of a line, or -1 at the end of the input.
int
BlTtyGetChar(void)
{
    return( getchar() );
}

// Reads a line from the console, and stores at most length of its characters at a word's address.
// Returns the number of characters stored, or -1 if the input ended before the line began.
// Notes:
// - The rest of a longer line is dropped, so it is not read as the next line.
// - A 0 is stored after the characters if there is room.
int
BlTtyGetLine(int address, int length)
{
char *toP;
int character;
int count;

    toP = (char *)(int *)address;
    count = 0;
    character = getchar();
    if( character == EOF )
    {
        return( -1 );
    }
    while( (character != '\n') && (character != EOF) )
    {
        if( count < length )
        {
            toP[count++] = character;
        }
        character = getchar();
    }
    if( count < length )
    {
        toP[count] = 0;
    }
    return( count );
}
