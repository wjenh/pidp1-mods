// function.c - the functions that are there at the start, but for DEFINE.
#include <string.h>
#include <time.h>
#include "snobol.h"

#define CHARACTERS 256
#define DESCRIPTION 30          // the characters that describe a value which is not a string
#define LONGEST_PROTOTYPE 20    // that is shown when an array is written

// The types that CONVERT knows, each ended by a 0.
enum type
{
    TO_STRING, TO_INTEGER, TO_ARRAY, TO_TABLE, TO_CODE, TO_EXPRESSION, TO_PATTERN, TO_NAME, TO_REAL,
    KNOWN_TYPES
};
static const char knownTypes[] = "STRING\0INTEGER\0ARRAY\0TABLE\0CODE\0EXPRESSION\0PATTERN\0NAME\0REAL";

// Returns 1 when two values have the same type and the same characters or number, or 0.
int
identical(word left, word right)
{
static struct text one;
static struct text other;
const word *leftP;
const word *rightP;
int length;

    if( left == right )
    {
        return( 1 );
    }
    if( !IS_BLOCK(left) || !IS_BLOCK(right) )
    {
        return( 0 );
    }
    leftP = BLOCK(left);
    rightP = BLOCK(right);
    if( (*leftP < ARRAY) && (*rightP < ARRAY) )
    {
        // A name is also a string.
        textOf(left, &one);
        textOf(right, &other);
        return( (one.length == other.length) && sameWords(one.charsP, other.charsP, TEXT_WORDS(one.length)) );
    }
    if( (*leftP != *rightP) || (*leftP < OTHER) || (leftP[OTHER_TYPE] != rightP[OTHER_TYPE])
        || !IS_INTEGER(leftP[OTHER_TYPE]) )
    {
        return( 0 );
    }
    length = (int)(*leftP & LENGTH);
    return( sameWords(leftP + BLOCK_DATA, rightP + BLOCK_DATA, length) );
}

// Returns the name of a value's type, unless DATA made it.
static const char *
typeName(word value)
{
const word *blockP;

    if( IS_INTEGER(value) )
    {
        return( "INTEGER" );
    }
    if( value == NULL_STRING )
    {
        return( "STRING" );
    }
    blockP = BLOCK(value);
    switch( *blockP & KIND )
    {
    case ARRAY:
        return( "ARRAY" );
    case TABLE:
        return( "TABLE" );
    case PATTERN:
        return( "PATTERN" );
    case CODE:
        return( (blockP[CODE_TYPE] == PROGRAM_CODE)? "CODE": "EXPRESSION" );
    case OTHER:
        return( (blockP[OTHER_TYPE] == LARGE_INTEGER)? "INTEGER"
                : ((blockP[OTHER_TYPE] == REAL)? "REAL": "NAME") );
    default:
        return( "STRING" );
    }
}

// Returns the name of a value's type.
// It allocates.
static word
typeOf(word value)
{
    if( IS_OBJECT(value) )
    {
        return( BLOCK(BLOCK(value)[OTHER_TYPE])[TYPE_NAME] );
    }
    return( knownName(typeName(value)) );
}

// Adds characters to those of a description.
static void
addText(struct text *textP, word *charsP, const struct text *moreP)
{
    copyText(charsP, textP->length, moreP->charsP, 0, moreP->length);
    textP->length += moreP->length;
}

// Adds the characters of a C string, no more than two, to those of a description.
static void
addChars(struct text *textP, word *charsP, const char *moreP)
{
static struct text more;

    more.charsP = more.digits;
    more.length = packText(more.digits, moreP);
    addText(textP, charsP, &more);
}

// Gives the characters that stand for a value which is not a string or an integer.
// They are good until the next call, or until something allocates.
void
describe(word value, struct text *textP)
{
static word chars[DESCRIPTION / 2];
static struct text part;
const word *blockP;
word kind;
word block;
int pairs;

    if( realText(value, textP) )
    {
        return;
    }
    if( IS_OBJECT(value) )
    {
        textOf(BLOCK(BLOCK(value)[OTHER_TYPE])[TYPE_NAME], textP);
        return;
    }
    textP->charsP = chars;
    textP->length = packText(chars, typeName(value));
    if( !IS_BLOCK(value) )
    {
        return;
    }
    blockP = BLOCK(value);
    kind = *blockP & KIND;
    if( kind == ARRAY )
    {
        textOf(blockP[ARRAY_PROTOTYPE], &part);
        if( part.length <= LONGEST_PROTOTYPE )
        {
            addChars(textP, chars, "('");
            addText(textP, chars, &part);
            addChars(textP, chars, "')");
        }
    }
    if( kind == TABLE )
    {
        pairs = 0;
        for( block = value; block != 0; block = blockP[TABLE_NEXT] )
        {
            blockP = BLOCK(block);
            pairs += (BLOCK_END(blockP) - FIRST_PAIR(blockP)) / PAIR;
        }
        addChars(textP, chars, "(");
        textOf(SMALL(pairs), &part);
        addText(textP, chars, &part);
        addChars(textP, chars, ",");
        pairs = PLAIN(BLOCK(value)[TABLE_EXTENSION]);
        textOf(SMALL((pairs == 0)? PAIRS: pairs), &part);
        addText(textP, chars, &part);
        addChars(textP, chars, ")");
    }
}

// Returns a value as a string without the blanks at its end, or ILLEGAL_TYPE.
// It allocates.
word
trimText(const word *valueP)
{
static struct text text;
int length;

    if( !textOf(*valueP, &text) )
    {
        return( ILLEGAL_TYPE );
    }
    length = text.length;
    while( (length > 0) && (textCharacter(&text, length - 1) == ' ') )
    {
        length--;
    }
    // An integer becomes a string.
    return( ((length == text.length) && IS_BLOCK(*valueP) && ((*BLOCK(*valueP) & KIND) == STRING))? *valueP: cutText(valueP, 0, length) );
}

// Repeats the characters at a place in a string being made, until so many are there.
// The number there already is given, and what is done is copied, twice as much each time.
static void
repeatText(word *charsP, int at, int done, int wanted)
{
int more;

    while( done < wanted )
    {
        more = (done < (wanted - done))? done: (wanted - done);
        copyText(charsP, at + done, charsP, at, more);
        done += more;
    }
}

// Returns a string repeated, FAILURE when the number is negative, or an error.
// It allocates.
static word
duplicate(const word *valueP)
{
static struct text text;
long times;
word block;
word *charsP;
int size;
int length;

    if( !textOf(valueP[0], &text) || !toLong(valueP[1], &times) )
    {
        return( ILLEGAL_TYPE );
    }
    if( times < 0 )
    {
        return( FAILURE );
    }
    if( (times == 0) || (text.length == 0) )
    {
        return( NULL_STRING );
    }
    if( times > (machine.maxLength / text.length) )
    {
        return( TOO_LONG );
    }
    size = text.length;
    length = size * (int)times;
    block = allocate(STRING | (word)length);
    // The string may have moved.
    textOf(valueP[0], &text);
    charsP = BLOCK(block) + STRING_TEXT;
    copyText(charsP, 0, text.charsP, 0, size);
    repeatText(charsP, 0, size, length);
    return( block );
}

// Returns a string filled to a length by a character, or an error.
// Notes:
// - LPAD puts the character before the string and RPAD after it.
// - The string, the length and one that starts with the character are three values on the stack.
// - It allocates.
static word
padText(int operation, const word *valueP)
{
static struct text text;
static struct text filler;
long wanted;
word block;
word fill;
word *charsP;
int count;
int at;

    if( !textOf(valueP[0], &text) || !toLong(valueP[1], &wanted) || !textOf(valueP[2], &filler) )
    {
        return( ILLEGAL_TYPE );
    }
    if( wanted < 0 )
    {
        return( NEGATIVE_NUMBER );
    }
    if( wanted > machine.maxLength )
    {
        return( TOO_LONG );
    }
    count = (int)wanted - text.length;
    if( count <= 0 )
    {
        return( cutText(valueP, 0, text.length) );
    }
    fill = (filler.length == 0)? ((word)' ' << 9): *filler.charsP;
    block = allocate(STRING | (word)wanted);
    // The string may have moved.
    textOf(valueP[0], &text);
    charsP = BLOCK(block) + STRING_TEXT;
    at = 0;
    if( operation == OP_RPAD )
    {
        at = text.length;
        copyText(charsP, 0, text.charsP, 0, at);
    }
    copyText(charsP, at, &fill, 0, 1);
    repeatText(charsP, at, 1, count);
    if( operation == OP_LPAD )
    {
        copyText(charsP, count, text.charsP, 0, text.length);
    }
    return( block );
}

// Returns so many characters of a string from a place on, counted from 1, or all of them when the number is 0.
// Returns FAILURE when the string has not so many, or an error.
// It allocates.
static word
partOf(const word *valueP)
{
static struct text text;
long first;
long count;
int left;

    if( !textOf(valueP[0], &text) || !toLong(valueP[1], &first) || !toLong(valueP[2], &count) )
    {
        return( ILLEGAL_TYPE );
    }
    // One place past the end has the null string.
    left = text.length + 1;
    if( (first < 1) || (first > left) )
    {
        return( FAILURE );
    }
    left -= (int)first;
    if( (count < 0) || (count > left) )
    {
        return( FAILURE );
    }
    return( cutText(valueP, (int)first - 1, (count == 0)? left: (int)count) );
}

// Returns a string with its characters in the opposite order, or an error.
// It allocates.
static word
reverse(const word *valueP)
{
static struct text text;
word block;
word *wordP;
int at;

    if( !textOf(*valueP, &text) )
    {
        return( ILLEGAL_TYPE );
    }
    if( text.length == 0 )
    {
        return( NULL_STRING );
    }
    block = allocate(STRING | (word)text.length);
    // The string may have moved.
    textOf(*valueP, &text);
    wordP = BLOCK(block) + STRING_TEXT;
    for( at = text.length - 1; at >= 0; at -= 2 )
    {
        *wordP = (word)textCharacter(&text, at) << 9;
        if( at > 0 )
        {
            *wordP |= (word)textCharacter(&text, at - 1);
        }
        wordP++;
    }
    return( block );
}

// Returns the character with a number, or an error.
// It allocates.
static word
characterOf(word value)
{
long number;
word block;

    if( !toLong(value, &number) )
    {
        return( ILLEGAL_TYPE );
    }
    if( number < 0 )
    {
        return( NEGATIVE_NUMBER );
    }
    if( number >= CHARACTERS )
    {
        return( BAD_ARGUMENT );
    }
    block = allocate(STRING | 1);
    BLOCK(block)[STRING_TEXT] = (word)number << 9;
    return( block );
}

// Returns a string with some characters replaced by others.
// Returns FAILURE when the two sets do not have the same length, or are null.
// It allocates.
static word
replace(const word *valueP)
{
static unsigned char changed[CHARACTERS];
static struct text text;
static struct text from;
static struct text to;
word block;
word *wordP;
word pair;
int at;

    if( !textOf(valueP[0], &text) || !textOf(valueP[1], &from) || !textOf(valueP[2], &to) )
    {
        return( ILLEGAL_TYPE );
    }
    if( text.length == 0 )
    {
        return( NULL_STRING );
    }
    if( (from.length != to.length) || (from.length == 0) )
    {
        return( FAILURE );
    }
    for( at = 0; at < CHARACTERS; at++ )
    {
        changed[at] = (unsigned char)at;
    }
    for( at = 0; at < from.length; at++ )
    {
        changed[textCharacter(&from, at) & 0377] = (unsigned char)textCharacter(&to, at);
    }
    block = allocate(STRING | (word)text.length);
    // The string may have moved.
    textOf(valueP[0], &text);
    wordP = BLOCK(block) + STRING_TEXT;
    for( at = 0; at < text.length; at += 2 )
    {
        pair = text.charsP[at >> 1];
        *wordP = (word)changed[(pair >> 9) & 0377] << 9;
        if( (at + 1) < text.length )
        {
            *wordP |= (word)changed[pair & 0377];
        }
        wordP++;
    }
    return( block );
}

// Puts a number of two digits in some characters.
static void
twoDigits(char *toP, int number)
{
    toP[0] = (char)('0' + (number / 10));
    toP[1] = (char)('0' + (number % 10));
}

// Returns the date as month, day and year.
// It allocates.
static word
date(void)
{
static char chars[] = "00/00/00";
static word packed[4];
const struct tm *tmP;
time_t now;
word block;

    now = time(NULL);
    tmP = localtime(&now);
    twoDigits(chars, tmP->tm_mon + 1);
    twoDigits(chars + 3, tmP->tm_mday);
    twoDigits(chars + 6, tmP->tm_year % 100);
    packText(packed, chars);
    block = allocate(STRING | 8);
    copyText(BLOCK(block) + STRING_TEXT, 0, packed, 0, 8);
    return( block );
}

// Changes a value on the stack to what EVAL is to run or to give.
// Returns it, FAILURE when the string is not a good expression, or an error.
// Notes:
// - An expression stays, and a string becomes one unless it is a number.
// - It allocates.
word
toExpression(word *valueP)
{
word value;
long number;

    value = *valueP;
    if( !IS_BLOCK(value) || IS_EXPRESSION(value) )
    {
        return( value );
    }
    if( toLong(value, &number) )
    {
        return( newInteger(number) );
    }
    value = realOf(value);
    if( IS_VALUE(value) )
    {
        return( value );
    }
    value = *valueP;
    return( (*BLOCK(value) < ARRAY)? compileText(valueP, 1): ILLEGAL_TYPE );
}

// Returns a value changed to the type named by the word after it, FAILURE when it cannot be, or an
// error when there is no such type.
// It allocates.
static word
convert(word *argumentP)
{
static struct text text;
word value;
word kind;
word type;
long number;

    value = nameOf(argumentP + 1);
    if( !IS_VALUE(value) )
    {
        return( ILLEGAL_TYPE );
    }
    argumentP[1] = value;
    if( typeOf(argumentP[0]) == argumentP[1] )
    {
        return( argumentP[0] );
    }
    value = argumentP[0];
    kind = IS_BLOCK(value)? (*BLOCK(value) & KIND): (IS_INTEGER(value)? OTHER: STRING);
    switch( findWord(knownTypes, KNOWN_TYPES, argumentP[1]) )
    {
    case TO_STRING:
        if( textOf(value, &text) )
        {
            return( cutText(argumentP, 0, text.length) );
        }
        // The characters of an object's type can move, and are those of its name.
        if( IS_OBJECT(value) )
        {
            argumentP[0] = typeOf(value);
            textOf(argumentP[0], &text);
            return( cutText(argumentP, 0, text.length) );
        }
        describe(value, &text);
        value = allocate(STRING | (word)text.length);
        copyText(BLOCK(value) + STRING_TEXT, 0, text.charsP, 0, text.length);
        return( value );
    case TO_INTEGER:
        return( ((kind < ARRAY) && toLong(value, &number))? newInteger(number): integerOf(value) );
    case TO_REAL:
        return( realOf(value) );
    case TO_ARRAY:
        return( (kind == TABLE)? arrayOf(argumentP): FAILURE );
    case TO_TABLE:
        return( (kind == ARRAY)? tableOf(argumentP): FAILURE );
    case TO_CODE:
        return( (kind < ARRAY)? compileText(argumentP, 0): FAILURE );
    case TO_EXPRESSION:
        return( (kind < ARRAY)? compileText(argumentP, 1): FAILURE );
    case KNOWN_TYPES:
        for( type = machine.root[TYPES]; type != 0; type = BLOCK(type)[TYPE_NEXT] )
        {
            if( BLOCK(type)[TYPE_NAME] == argumentP[1] )
            {
                return( FAILURE );
            }
        }
        return( ILLEGAL_TYPE );
    default:
        return( FAILURE );
    }
}

// Returns a copy of an array, a pattern, code or an object, or ILLEGAL_TYPE.
// It allocates.
static word
copy(const word *valueP)
{
word block;
word head;

    if( !IS_BLOCK(*valueP) )
    {
        return( ILLEGAL_TYPE );
    }
    head = *BLOCK(*valueP);
    if( (head < ARRAY) || ((head & KIND) == TABLE) || ((head >= OTHER) && !IS_OBJECT(*valueP))
        || IS_EXPRESSION(*valueP) )
    {
        return( ILLEGAL_TYPE );
    }
    block = allocate(head);
    memcpy(BLOCK(block) + BLOCK_DATA, BLOCK(*valueP) + BLOCK_DATA, (size_t)(head & LENGTH) * sizeof(word));
    return( block );
}

// Makes the value of every variable null.
static void
clearNames(void)
{
word *nameP;
word name;
int bin;

    for( bin = 0; bin < BINS; bin++ )
    {
        for( name = machine.bin[bin]; name != 0; name = nameP[NAME_NEXT] )
        {
            nameP = BLOCK(name);
            nameP[NAME_VALUE] = NULL_STRING;
        }
    }
}

// Collects unused storage.
// Returns the words then free, FAILURE when they are fewer than the value given, or an error.
// It allocates.
static word
collectNow(word value)
{
long wanted;
int left;

    if( !toLong(value, &wanted) )
    {
        return( ILLEGAL_TYPE );
    }
    if( wanted < 0 )
    {
        return( NEGATIVE_NUMBER );
    }
    left = collectAll();
    return( (wanted > left)? FAILURE: newInteger((long)left) );
}

// Returns how many operands an operator has, given its operation or its entry, or 0 for a function.
static int
operandsOf(int operation)
{
    if( (operation < FIRST_BINARY) || (operation >= FIRST_FUNCTION) )
    {
        return( 0 );
    }
    return( (operation < FIRST_UNARY)? 2: 1 );
}

// Returns the entry of the operator or function that an argument of OPSYN names, or -1 for an operator
// whose meaning is fixed.
// It allocates.
static int
operationNamed(const word *valueP, int operands)
{
static struct text text;
word name;
int entry;

    textOf(*valueP, &text);
    entry = (operands == 0)? 0: findOperation(&text, operands);
    if( entry != 0 )
    {
        return( entry );
    }
    // The null string names a function that is never defined.
    name = (text.length == 0)? knownName(""): nameOf(valueP);
    return( entryOf(name) );
}

// Gives a function or an operator the meaning of another.
// Returns NULL_STRING or an error.
// Notes:
// - The new one, the old one and how many operands both have are three values on the stack.
// - It allocates.
static word
synonym(const word *argumentP)
{
static struct text text;
long operands;
word definition;
int entry;
int from;
int operation;

    if( !textOf(argumentP[1], &text) || !textOf(argumentP[0], &text) || !toLong(argumentP[2], &operands) )
    {
        return( ILLEGAL_TYPE );
    }
    if( text.length == 0 )
    {
        return( NULL_NAME );
    }
    if( (operands < 0) || (operands > 2) )
    {
        return( BAD_ARGUMENT );
    }
    entry = operationNamed(argumentP, (int)operands);
    from = operationNamed(argumentP + 1, (int)operands);
    if( (entry < 0) || (from < 0) )
    {
        // The compiler has fixed what these operators mean.
        return( BAD_ARGUMENT );
    }
    if( machine.operation[from] == OP_RENAMED )
    {
        from = PLAIN(machine.definition[from]);
    }
    operation = machine.operation[from];
    definition = machine.definition[from];
    if( TAKES_NAME(operation) && !TAKES_NAME(entry) )
    {
        // Its operand would be compiled as a value.
        return( BAD_ARGUMENT );
    }
    if( (TAKES_NAME(entry) && !TAKES_NAME(operation))
        || ((operandsOf(operation) != 0) && (operandsOf(operation) != operandsOf(entry))) )
    {
        // run() must first look at the operands, so the meaning goes to an entry behind this one.
        from = (machine.operation[entry] == OP_RENAMED)? PLAIN(machine.definition[entry]): newEntry();
        machine.operation[from] = operation;
        setDefinition(from, definition);
        operation = OP_RENAMED;
        definition = SMALL(from);
    }
    machine.operation[entry] = operation;
    setDefinition(entry, definition);
    return( NULL_STRING );
}

// Takes away a function, or does nothing for the null string.
// Returns NULL_STRING or an error.
// It allocates.
static word
unload(const word *valueP)
{
word name;
int entry;

    name = nameOf(valueP);
    if( !IS_VALUE(name) )
    {
        return( (name == NULL_NAME)? NULL_STRING: name );
    }
    entry = entryOf(name);
    machine.operation[entry] = OP_UNDEFINED;
    machine.definition[entry] = 0;
    return( NULL_STRING );
}

// Returns the time since the run began.
long
milliseconds(void)
{
    return( (long)(clock() / (CLOCKS_PER_SEC / 1000)) );
}

// Returns NULL_STRING when something holds, or FAILURE.
static word
predicate(int holds)
{
    return( holds? NULL_STRING: FAILURE );
}

// Calls a function that is there at the start, with its arguments on the stack.
// Returns its value, FAILURE or an error.
// It allocates.
word
callFunction(int operation, word *argumentP)
{
static struct text text;
static struct text other;
long number;
int order;

    if( (operation >= OP_EQ) && (operation <= OP_GE) )
    {
        if( !compareNumbers(argumentP[0], argumentP[1], &order) )
        {
            return( ILLEGAL_TYPE );
        }
        switch( operation )
        {
        case OP_EQ:
            return( predicate(order == 0) );
        case OP_NE:
            return( predicate(order != 0) );
        case OP_LT:
            return( predicate(order < 0) );
        case OP_LE:
            return( predicate(order <= 0) );
        case OP_GT:
            return( predicate(order > 0) );
        default:
            return( predicate(order >= 0) );
        }
    }
    if( operation >= FIRST_PATTERN )
    {
        return( makePattern(operation, argumentP) );
    }
    switch( operation )
    {
    case OP_ARG:
    case OP_FIELDNAME:
    case OP_LOCAL:
        return( partName(operation, argumentP) );
    case OP_ARRAY:
        return( makeArray(argumentP) );
    case OP_CHAR:
        return( characterOf(argumentP[0]) );
    case OP_CLEAR:
        clearNames();
        return( NULL_STRING );
    case OP_CODE:
        return( textOf(argumentP[0], &text)? compileText(argumentP, 0): ILLEGAL_TYPE );
    case OP_COLLECT:
        return( collectNow(argumentP[0]) );
    case OP_CONVERT:
        return( convert(argumentP) );
    case OP_COPY:
        return( copy(argumentP) );
    case OP_DATA:
        return( defineType(argumentP) );
    case OP_DATATYPE:
        return( typeOf(argumentP[0]) );
    case OP_DATE:
        return( date() );
    case OP_DEFINE:
        return( define(argumentP) );
    case OP_DETACH:
    case OP_ENDFILE:
    case OP_INPUT:
    case OP_OUTPUT:
    case OP_REWIND:
        return( callUnits(operation, argumentP) );
    case OP_DIFFER:
        return( predicate(!identical(argumentP[0], argumentP[1])) );
    case OP_DUMP:
        return( dumpNames(argumentP[0]) );
    case OP_DUPL:
        return( duplicate(argumentP) );
    case OP_IDENT:
        return( predicate(identical(argumentP[0], argumentP[1])) );
    case OP_INTEGER:
        return( predicate(toLong(argumentP[0], &number)) );
    case OP_LGT:
        if( !textOf(argumentP[0], &text) || !textOf(argumentP[1], &other) )
        {
            return( ILLEGAL_TYPE );
        }
        return( predicate(compareText(&text, &other) > 0) );
    case OP_LPAD:
    case OP_RPAD:
        return( padText(operation, argumentP) );
    case OP_OPSYN:
        return( synonym(argumentP) );
    case OP_ORD:
        if( !textOf(argumentP[0], &text) )
        {
            return( ILLEGAL_TYPE );
        }
        return( (text.length == 0)? FAILURE: SMALL(textCharacter(&text, 0)) );
    case OP_PROTOTYPE:
        if( !IS_BLOCK(argumentP[0]) || ((*BLOCK(argumentP[0]) & KIND) != ARRAY) )
        {
            return( BAD_REFERENCE );
        }
        return( BLOCK(argumentP[0])[ARRAY_PROTOTYPE] );
    case OP_REMDR:
        return( arithmetic(REMAINDER, argumentP[0], argumentP[1]) );
    case OP_REPLACE:
        return( replace(argumentP) );
    case OP_REVERSE:
        return( reverse(argumentP) );
    case OP_SIZE:
        return( textOf(argumentP[0], &text)? SMALL(text.length): ILLEGAL_TYPE );
    case OP_STOPTR:
        return( stopTrace(argumentP) );
    case OP_SUBSTR:
        return( partOf(argumentP) );
    case OP_TABLE:
        return( makeTable(argumentP) );
    case OP_TIME:
        return( newInteger(milliseconds()) );
    case OP_TRACE:
        return( startTrace(argumentP) );
    case OP_TRIM:
        return( trimText(argumentP) );
    case OP_UNLOAD:
        return( unload(argumentP) );
    default:
        return( UNDEFINED_FUNCTION );
    }
}
