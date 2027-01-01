// text.c - strings and integers.
// It copies, joins, compares and searches text, does arithmetic, and changes one to the other.
// real.c has the same for reals, and arithmetic goes there when an operand is not an integer.
//
// Characters are packed two to a word, so the two halves of a word are a string's even and odd
// characters.
// Text is copied and compared a word at a time, even where one string starts in a word's low half.
// The loops here end at an address and move their pointers in separate statements, since that is the
// form c1 makes the shortest code of.
// Those that run most test at their end, after the pointer they test is moved last.
#include "snobol.h"

// The largest int on the PDP-1.
#define LARGEST_INT 131071

// Copies whole words.
static void
copyWords(word *toP, const word *fromP, int words)
{
const word *endP;

    endP = toP + words;
    if( toP != endP )
    {
        do
        {
            *toP = *fromP;
            fromP++;
            toP++;
        } while( toP != endP );
    }
}

// Copies characters to a place counted in characters from the start of a word.
// The rest of the last word is set to 0, so text must be put together from left to right.
void
copyText(word *toP, int to, const word *fromP, int from, int length)
{
const word *endP;
word high;
word pair;

    if( length == 0 )
    {
        return;
    }
    toP += to >> 1;
    fromP += from >> 1;
    from &= 1;
    if( (to & 1) != 0 )
    {
        pair = (from != 0)? (*fromP++ & LOW): (*fromP >> 9);
        *toP = (*toP & HIGH) | pair;
        toP++;
        from ^= 1;
        length--;
    }

    endP = toP + (length >> 1);
    if( from == 0 )
    {
        if( toP != endP )
        {
            do
            {
                *toP = *fromP;
                fromP++;
                toP++;
            } while( toP != endP );
        }
        if( (length & 1) != 0 )
        {
            *toP = *fromP & HIGH;
        }
        return;
    }
    // Each word is made from the halves of two.
#ifdef IN_AM1
    // IO has the word before, turned so that the half still to go comes first.
    __asm("       lac i %fromP\n"
          "       ral 9s\n"
          "       lia\n"
          "       lac %toP\n"
          "       sad %endP\n"
          "       jmp last\n"
          "more,  idx %fromP\n"
          "       lai\n"
          "       rar 9s\n"
          "       lio i %fromP\n"
          "       rcl 9s\n"
          "       dac i %toP\n"
          "       idx %toP\n"
          "       sas %endP\n"
          "       jmp more\n"
          "last,  lai\n"
          "       and [0777000]\n"
          "       dac %high");
#else
    high = (*fromP++ & LOW) << 9;
    while( toP != endP )
    {
        pair = *fromP;
        fromP++;
        *toP = high | (pair >> 9);
        toP++;
        high = (pair & LOW) << 9;
    }
#endif
    if( (length & 1) != 0 )
    {
        *toP = high;
    }
}

// Packs a C string, and returns its length.
int
packText(word *toP, const char *fromP)
{
word high;
int length;

    length = 0;
    while( *fromP != 0 )
    {
        high = (word)*fromP++ << 9;
        length++;
        if( *fromP != 0 )
        {
            high |= (word)*fromP++;
            length++;
        }
        *toP++ = high;
    }
    return( length );
}

// Returns the number in a large integer's block.
// Its two words are its 36 bits in 1's complement, the high ones first.
static long
largeNumber(const word *blockP)
{
#ifdef __c1__
    return( *(const long *)(blockP + LARGE_NUMBER) );
#else
long number;

    number = ((long)blockP[LARGE_NUMBER] << 18) | (long)blockP[LARGE_NUMBER + 1];
    if( number > LARGEST )
    {
        number -= (LARGEST * 2) + 1;
    }
    return( number );
#endif
}

// Returns the value for an integer no larger than LARGEST.
// It allocates.
word
newInteger(long number)
{
word block;
word *blockP;

    if( (number >= -LARGEST_SMALL) && (number <= LARGEST_SMALL) )
    {
        return( SMALL((int)number) );
    }
    block = allocate(OTHER | LARGE_LENGTH);
    blockP = BLOCK(block);
    blockP[OTHER_TYPE] = LARGE_INTEGER;
#ifdef __c1__
    *(long *)(blockP + LARGE_NUMBER) = number;
#else
    if( number < 0 )
    {
        number += (LARGEST * 2) + 1;
    }
    blockP[LARGE_NUMBER] = (word)(number >> 18);
    blockP[LARGE_NUMBER + 1] = (word)number & WORD;
#endif
    return( block );
}

// Returns a character of a text.
int
textCharacter(const struct text *textP, int at)
{
word pair;

    pair = textP->charsP[at >> 1];
    return( (int)(((at & 1) != 0)? (pair & 0777): (pair >> 9)) );
}

// Bank 0 has room for these along with the run-time, and what is there takes none from the heap.
// When none is named, c1 can leave that room empty.
#ifdef IN_AM1
#pragma bank(0)
#endif

// Puts a character before the others in a buffer that is filled from its end.
void
putBefore(word *wordsP, int at, word character)
{
    wordsP += at >> 1;
    if( (at & 1) != 0 )
    {
        *wordsP = character;
    }
    else
    {
        *wordsP |= character << 9;
    }
}

// Puts an integer's characters in a text.
void
numberText(long number, struct text *textP)
{
static word reversed[DIGITS / 2];
int at;
int rest;
int negative;

    negative = (number < 0);
    if( negative )
    {
        number = -number;
    }
    // The digits come last first.
    at = DIGITS;
    while( number > LARGEST_SMALL )
    {
        putBefore(reversed, --at, (word)(number % 10) + '0');
        number /= 10;
    }
    rest = (int)number;
    do
    {
        putBefore(reversed, --at, (word)(rest % 10) + '0');
        rest /= 10;
    } while( rest != 0 );
    if( negative )
    {
        putBefore(reversed, --at, '-');
    }
    textP->length = DIGITS - at;
    textP->charsP = textP->digits;
    copyText(textP->digits, 0, reversed, at, textP->length);
}
#ifdef IN_AM1
#pragma bank(auto)
#endif

// Finds the characters of a value.
// Returns 1, or 0 when it is not a string, a name or an integer.
int
textOf(word value, struct text *textP)
{
const word *blockP;
word head;

    if( IS_INTEGER(value) )
    {
        numberText((long)NUMBER(value), textP);
        return( 1 );
    }
    if( value == NULL_STRING )
    {
        textP->length = 0;
        textP->charsP = textP->digits;
        return( 1 );
    }
    blockP = BLOCK(value);
    head = blockP[BLOCK_HEAD];
    if( head < ARRAY )
    {
        textP->length = (int)(head & LENGTH);
        textP->charsP = blockP + ((head < STRING)? NAME_TEXT: STRING_TEXT);
        return( 1 );
    }
    if( (head >= OTHER) && (blockP[OTHER_TYPE] == LARGE_INTEGER) )
    {
        numberText(largeNumber(blockP), textP);
        return( 1 );
    }
    return( 0 );
}

// Returns 1 when some words are the same, or 0.
int
sameWords(const word *leftP, const word *rightP, int words)
{
const word *endP;

    endP = leftP + words;
    if( leftP != endP )
    {
        do
        {
            if( *leftP != *rightP )
            {
                return( 0 );
            }
            rightP++;
            leftP++;
        } while( leftP != endP );
    }
    return( 1 );
}

// Compares two texts by their characters.
// Returns -1, 0 or 1 as the first comes before, is the same as, or comes after the second.
int
compareText(const struct text *leftP, const struct text *rightP)
{
const word *leftWordP;
const word *rightWordP;
int count;

    count = (leftP->length < rightP->length)? leftP->length: rightP->length;
    leftWordP = leftP->charsP;
    rightWordP = rightP->charsP;
    for( count = TEXT_WORDS(count); count > 0; count-- )
    {
        if( *leftWordP != *rightWordP )
        {
            return( (*leftWordP < *rightWordP)? -1: 1 );
        }
        leftWordP++;
        rightWordP++;
    }
    if( leftP->length == rightP->length )
    {
        return( 0 );
    }
    return( (leftP->length < rightP->length)? -1: 1 );
}

// Returns 1 when an object is in a subject at a place, or 0.
// The subject must have that many characters from there.
int
hasText(const struct text *subjectP, int at, const struct text *objectP)
{
const word *fromP;
const word *objectWordP;
const word *endP;
word high;
word pair;
int count;

    count = objectP->length >> 1;
    fromP = subjectP->charsP + (at >> 1);
    objectWordP = objectP->charsP;
    if( (at & 1) == 0 )
    {
        if( !sameWords(fromP, objectWordP, count) )
        {
            return( 0 );
        }
        return( ((objectP->length & 1) == 0)
                || ((fromP[count] & HIGH) == objectWordP[count]) );
    }
    high = 0;
    if( objectP->length != 0 )
    {
        high = (*fromP++ & LOW) << 9;
    }
    endP = objectWordP + count;
    while( objectWordP != endP )
    {
        pair = *fromP;
        fromP++;
        if( (high | (pair >> 9)) != *objectWordP )
        {
            return( 0 );
        }
        objectWordP++;
        high = (pair & LOW) << 9;
    }
    return( ((objectP->length & 1) == 0) || (high == *objectWordP) );
}

// Finds the first place where an object is in a subject.
// Returns it, or -1 when there is none.
int
findText(const struct text *subjectP, const struct text *objectP)
{
const word *wordP;
const word *endP;
word first;
word firstHigh;
int last;
int at;

    last = subjectP->length - objectP->length;
    if( last < 0 )
    {
        return( -1 );
    }
    if( objectP->length == 0 )
    {
        return( 0 );
    }
    firstHigh = *objectP->charsP & HIGH;
    first = firstHigh >> 9;
    wordP = subjectP->charsP;
    endP = wordP + (last >> 1) + 1;
    while( wordP != endP )
    {
        if( (*wordP & HIGH) == firstHigh )
        {
            at = (int)(wordP - subjectP->charsP) << 1;
            if( hasText(subjectP, at, objectP) )
            {
                return( at );
            }
        }
        if( (*wordP & LOW) == first )
        {
            at = ((int)(wordP - subjectP->charsP) << 1) + 1;
            if( (at <= last) && hasText(subjectP, at, objectP) )
            {
                return( at );
            }
        }
        wordP++;
    }
    return( -1 );
}

// Joins two values, the second of which is in the word after the first.
// Returns the new string, or the other value as it is when one is null.
// Returns ILLEGAL_TYPE when one has no characters, or TOO_LONG.
// Notes:
// - It allocates.
word
joinText(const word *pairP)
{
static struct text left;
static struct text right;
const word *fromP;
word *toP;
word first;
word second;
word block;
int length;
int count;

    first = pairP[0];
    second = pairP[1];
    if( second == NULL_STRING )
    {
        return( first );
    }
    if( first == NULL_STRING )
    {
        return( second );
    }

    if( IS_BLOCK(first) && IS_BLOCK(second) )
    {
        first = *BLOCK(first);
        second = *BLOCK(second);
        if( ((first & KIND) == STRING) && ((second & KIND) == STRING) )
        {
            // Two strings are the common case.
            length = (int)(first & LENGTH);
            count = (int)(second & LENGTH);
            if( length > (machine.maxLength - count) )
            {
                return( TOO_LONG );
            }
            block = allocate(STRING | (word)(length + count));
            toP = BLOCK(block) + STRING_TEXT;
            // The strings may have moved.
            copyWords(toP, BLOCK(pairP[0]) + STRING_TEXT, TEXT_WORDS(length));
            fromP = BLOCK(pairP[1]) + STRING_TEXT;
            if( (length & 1) != 0 )
            {
                copyText(toP, length, fromP, 0, count);
            }
            else
            {
                copyWords(toP + (length >> 1), fromP, TEXT_WORDS(count));
            }
            return( block );
        }
    }

    if( !textOf(pairP[0], &left) || !textOf(pairP[1], &right) )
    {
        return( ILLEGAL_TYPE );
    }
    if( left.length > (machine.maxLength - right.length) )
    {
        return( TOO_LONG );
    }
    block = allocate(STRING | (word)(left.length + right.length));
    // The strings may have moved.
    textOf(pairP[0], &left);
    textOf(pairP[1], &right);
    toP = BLOCK(block) + STRING_TEXT;
    copyText(toP, 0, left.charsP, 0, left.length);
    copyText(toP, left.length, right.charsP, 0, right.length);
    return( block );
}

// Makes a string from a part of a value that textOf takes.
// It allocates.
word
cutText(const word *valueP, int start, int length)
{
static struct text text;
word block;

    if( length == 0 )
    {
        return( NULL_STRING );
    }
    block = allocate(STRING | (word)length);
    textOf(*valueP, &text);
    copyText(BLOCK(block) + STRING_TEXT, 0, text.charsP, start, length);
    return( block );
}

#ifdef IN_AM1
#pragma bank(0)
#endif

// Changes digits to a number.
// Returns 1 for an integer, or 2 when there is a point.
// Returns 0 when the text is anything else, or an integer past LARGEST.
// Notes:
// - There can be a sign before the digits, and a point after the first or a later one.
// - For 2 it also gives how many of the digits given are after the point.
// - When that is below 0, it is how many digits were left out before the point.
int
parseNumber(const struct text *textP, long *numberP, int *placesP)
{
const word *wordP;
long number;
int small;
int at;
int digit;
int negative;
int places;
int point;                      // where the first digit after the point is, or 0
int past;                       // 1 when a digit was left out

    wordP = textP->charsP;
    negative = 0;
    number = 0;
    small = 0;
    places = 0;
    point = 0;
    past = 0;
    for( at = 0; at < textP->length; at++ )
    {
        digit = (int)(((at & 1) != 0)? (*wordP++ & LOW): (*wordP >> 9));
        if( (at == 0) && ((digit == '-') || (digit == '+')) && (textP->length > 1) )
        {
            negative = 1 + (digit == '-');
            continue;
        }
        digit -= '0';
        if( (digit < 0) || (digit > 9) )
        {
            if( (digit != ('.' - '0')) || (point != 0) || (at == (negative != 0)) )
            {
                return( 0 );
            }
            point = at + 1;
            continue;
        }
        // An int holds the number for as long as it can, since a long is slow.
        if( (number == 0) && (small < (LARGEST_SMALL / 10)) )
        {
            small = (small * 10) + digit;
        }
        else
        {
            if( number == 0 )
            {
                number = small;
            }
            if( past || (number > ((LARGEST - digit) / 10)) )
            {
                // These are more digits than a real has, so this one only counts before the point.
                past = 1;
                places -= (point == 0);
                continue;
            }
            number = (number * 10) + digit;
        }
        places += (point != 0);
    }
    if( number == 0 )
    {
        number = small;
    }
    *numberP = (negative == 2)? -number: number;
    *placesP = places;
    return( (point != 0)? 2: !past );
}
#ifdef IN_AM1
#pragma bank(auto)
#endif

// Finds the number a value stands for.
// Returns 1, or 0 when it is not an integer, null, or a string that is one.
int
toLong(word value, long *numberP)
{
static struct text text;
const word *blockP;
int places;

    if( IS_INTEGER(value) )
    {
        *numberP = NUMBER(value);
        return( 1 );
    }
    if( value == NULL_STRING )
    {
        *numberP = 0;
        return( 1 );
    }
    blockP = BLOCK(value);
    if( blockP[BLOCK_HEAD] >= OTHER )
    {
        if( blockP[OTHER_TYPE] != LARGE_INTEGER )
        {
            return( 0 );
        }
        *numberP = largeNumber(blockP);
        return( 1 );
    }
    return( textOf(value, &text) && (parseNumber(&text, numberP, &places) == 1) );
}

// Multiplies, and returns 1, or 0 when the product is past LARGEST.
static int
multiply(long left, long right, long *productP)
{
long less;
long more;
long other;

    less = (left < 0)? -left: left;
    more = (right < 0)? -right: right;
    if( less > more )
    {
        other = less;
        less = more;
        more = other;
    }
    // A division of longs is slow, so one of ints first finds most products that are within the limit.
    // The greater factor is below (its high bits + 1) * 2^18, and LARGEST is 2^35 - 1.
    if( (less > LARGEST_INT) || ((less != 0) && ((int)(more >> 18) >= (LARGEST_INT / (int)less))) )
    {
        if( more > (LARGEST / less) )
        {
            return( 0 );
        }
    }
    *productP = left * right;
    return( 1 );
}

// Raises a number to a power, and returns 1, or 0 when it has no result or one past LARGEST.
// Zero has no power of 0 or below, as in version 3.11.
static int
raise(long base, long power, long *resultP)
{
long result;

    if( base == 0 )
    {
        *resultP = 0;
        return( power > 0 );
    }
    if( power < 0 )
    {
        // The result is a fraction, whose integer part is 0, except for 1 and -1.
        if( (base != 1) && (base != -1) )
        {
            *resultP = 0;
            return( 1 );
        }
        power = -power;
    }
    result = 1;
    while( power != 0 )
    {
        if( ((power & 1) != 0) && !multiply(result, base, &result) )
        {
            return( 0 );
        }
        power >>= 1;
        if( (power != 0) && !multiply(base, base, &base) )
        {
            return( 0 );
        }
    }
    *resultP = result;
    return( 1 );
}

// Compares two values as numbers.
// Returns 1 and gives -1, 0 or 1 as the first is less than, equal to or more than the second.
// Returns 0 when one is not a number.
int
compareNumbers(word left, word right, int *orderP)
{
long number;
long other;

    if( !toLong(left, &number) || !toLong(right, &other) )
    {
        return( compareReals(left, right, orderP) );
    }
    *orderP = (number > other)? 1: ((number < other)? -1: 0);
    return( 1 );
}

// Does one operation of arithmetic on two values, and returns as arithmetic does.
// It allocates, and needs neither value after that.
static word
operate(int operation, word left, word right)
{
long number;
long other;
int low;
int otherLow;

    // Small integers need no long but for the product.
    if( ((left & right & INTEGER) != 0) && (operation < POWER) )
    {
        low = NUMBER(left);
        otherLow = NUMBER(right);
        switch( operation )
        {
        case ADD:
            low += otherLow;
            break;
        case SUBTRACT:
            low -= otherLow;
            break;
        case MULTIPLY:
            return( newInteger((long)low * otherLow) );
        default:
            if( otherLow == 0 )
            {
                return( ARITHMETIC_ERROR );
            }
            if( operation == DIVIDE )
            {
                low /= otherLow;
            }
            else
            {
                low %= otherLow;
            }
            break;
        }
        return( newInteger((long)low) );
    }

    if( !toLong(left, &number) || !toLong(right, &other) )
    {
        return( realArithmetic(operation, left, right) );
    }
    if( operation == SUBTRACT )
    {
        other = -other;
        operation = ADD;
    }
    switch( operation )
    {
    case ADD:
        if( (other > 0)? (number > (LARGEST - other)): (number < (-LARGEST - other)) )
        {
            return( ARITHMETIC_ERROR );
        }
        number += other;
        break;
    case MULTIPLY:
        if( !multiply(number, other, &number) )
        {
            return( ARITHMETIC_ERROR );
        }
        break;
    case POWER:
        if( !raise(number, other, &number) )
        {
            return( ARITHMETIC_ERROR );
        }
        break;
    default:
        if( other == 0 )
        {
            return( ARITHMETIC_ERROR );
        }
        if( operation == DIVIDE )
        {
            number /= other;
        }
        else
        {
            number %= other;
        }
        break;
    }
    return( newInteger(number) );
}

// Does one operation of arithmetic on two values, and counts it when it has a value.
// Returns an integer or a real, ILLEGAL_TYPE when one is not a number, or ARITHMETIC_ERROR.
// It allocates, and needs neither value after that.
word
arithmetic(int operation, word left, word right)
{
word value;

    value = operate(operation, left, right);
    if( IS_VALUE(value) )
    {
        machine.arithmetic++;
    }
    return( value );
}
