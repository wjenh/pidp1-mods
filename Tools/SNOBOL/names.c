// names.c - the table of names.
//
// A name is a block with the characters of a variable, a label or a function, and is kept once.
// Each is in one of the bins, by its characters.
// The collector takes a name out of its bin when nothing needs it.
#include "snobol.h"

// The most characters in a name of the system's.
#define KNOWN 16

// Tells whether a half of a word may be a lower case letter, by two bits that each of them has.
#define MAY_BE_LOWER(pair) ((((pair) << 1) & (pair) & 0100100u) != 0)

// Changes a word's lower case letters to upper case.
static word
foldWord(word pair)
{
word half;

    half = pair & 0777;
    if( (half >= 'a') && (half <= 'z') )
    {
        pair -= 'a' - 'A';
    }
    half = pair >> 9;
    if( (half >= 'a') && (half <= 'z') )
    {
        pair -= (word)('a' - 'A') << 9;
    }
    return( pair );
}

// Finds the name with some characters, or makes it.
// needRoom must have made room for NAME_WORDS(length) words, so this never collects.
word
findName(const word *charsP, int start, int length)
{
word *newP;
word *wordP;
word *endP;
word *binP;
word *nameP;
word name;
word hash;

    // The characters are put where a new name would have them, and the block is taken only when
    // there is no such name.
    newP = BLOCK(machine.nextFree);
    copyText(newP + NAME_TEXT, 0, charsP, start, length);
    hash = 0;
    wordP = newP + NAME_TEXT;
    endP = wordP + TEXT_WORDS(length);
    while( wordP != endP )
    {
        if( MAY_BE_LOWER(*wordP) && machine.folding )
        {
            *wordP = foldWord(*wordP);
        }
        hash = (hash >> 1) ^ *wordP;
        wordP++;
    }
    binP = &machine.bin[(hash ^ (hash >> 7)) & (BINS - 1)];

    for( name = *binP; name != 0; name = nameP[NAME_NEXT] )
    {
        nameP = BLOCK(name);
        if( ((int)(nameP[BLOCK_HEAD] & LENGTH) == length)
            && sameWords(nameP + NAME_TEXT, newP + NAME_TEXT, TEXT_WORDS(length)) )
        {
            return( name );
        }
    }

    name = takeBlock(NAME | (word)length);
    newP[NAME_VALUE] = 0;
    newP[NAME_CODE] = 0;
    newP[NAME_OFFSET] = 0;
    newP[NAME_FUNCTION] = 0;
    newP[NAME_NEXT] = *binP;
    *binP = name;
    return( name );
}

// Finds or makes the name a value gives, as the operator $ does.
// Returns the name, ILLEGAL_TYPE when the value is not a string, name or integer, or NULL_NAME when it is null.
// It allocates.
word
nameOf(const word *valueP)
{
static struct text text;
word value;

    value = *valueP;
    if( IS_BLOCK(value) && (*BLOCK(value) < STRING) )
    {
        return( value );
    }
    if( !textOf(value, &text) )
    {
        return( ILLEGAL_TYPE );
    }
    if( text.length == 0 )
    {
        return( NULL_NAME );
    }
    needRoom(NAME_WORDS(text.length));
    // The string may have moved.
    textOf(*valueP, &text);
    return( findName(text.charsP, 0, text.length) );
}

// Finds or makes the name with the characters of a C string, no longer than KNOWN.
// It allocates.
word
knownName(const char *textP)
{
static word chars[KNOWN / 2];
int length;

    length = packText(chars, textP);
    needRoom(NAME_WORDS(length));
    return( findName(chars, 0, length) );
}
