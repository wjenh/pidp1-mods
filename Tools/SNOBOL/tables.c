// tables.c - what is there before a program starts.
// This is the functions, the keywords, and the labels that end a function.
#include <string.h>
#include "snobol.h"

// The names of the functions in the order of their operations, each ended by a 0.
static const char functionNames[] =
    "EQ\0NE\0LT\0LE\0GT\0GE\0APPLY\0ARG\0ARRAY\0CHAR\0CLEAR\0CODE\0COLLECT\0CONVERT\0COPY\0DATA\0DATATYPE\0DATE\0"
    "DEFINE\0DETACH\0DIFFER\0DUMP\0DUPL\0ENDFILE\0EVAL\0FIELD\0IDENT\0INPUT\0INTEGER\0LGT\0LOCAL\0LPAD\0OPSYN\0ORD\0OUTPUT\0"
    "PROTOTYPE\0REMDR\0REPLACE\0REVERSE\0REWIND\0RPAD\0SIZE\0STOPTR\0SUBSTR\0TABLE\0"
    "TIME\0TRACE\0TRIM\0UNLOAD\0ANY\0BREAK\0BREAKX\0NOTANY\0SPAN\0LEN\0POS\0RPOS\0RTAB\0TAB\0ARBNO";

const unsigned char argumentCount[] =
{
    2, 2, 2, 2, 2, 2, ANY_COUNT, 2, 2, 1, 1, 1, 1, 2, 1, 1, 1, 1,
    2, 1, 2, 1, 2, 1, 1, 2, 2, 4, 1, 2, 2, 3, 3, 1, 4,
    1, 2, 3, 1, 1, 3, 1, 2, 3, 2,
    1, 4, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1
};

// The names of the keywords in the order of their numbers.
const char keywordNames[] =
    "ABEND\0ANCHOR\0CODE\0DUMP\0ERRLIMIT\0FTRACE\0FULLSCAN\0INPUT\0MAXLNGTH\0OUTPUT\0STLIMIT\0TRACE\0"
    "TRIM\0ABORT\0ARB\0BAL\0FAIL\0FENCE\0SUCCEED\0REM\0ALPHABET\0DIGITS\0ERRTYPE\0FNCLEVEL\0LASTNO\0LCASE\0MAXINT\0"
    "RTNTYPE\0STCOUNT\0STFCOUNT\0STNO\0UCASE";

static const char returnNames[] = "RETURN\0FRETURN\0NRETURN";

#define CHARACTERS 256          // in &ALPHABET
#define LONGEST_WORD 10         // in a list that findWord searches

// Makes the names of the functions, the labels RETURN, FRETURN and NRETURN, and the primitive patterns.
// Sets the keywords.
// It allocates.
void
startTables(void)
{
const char *nameP;
word *blockP;
word name;
int entry;

    machine.folding = 1;
    for( entry = 0; entry < OPERATIONS; entry++ )
    {
        machine.operation[entry] = entry;
    }
    machine.functions = OPERATIONS;
    nameP = functionNames;
    for( entry = FIRST_FUNCTION; entry < OPERATIONS; entry++ )
    {
        name = knownName(nameP);
        BLOCK(name)[NAME_FUNCTION] = SMALL(entry);
        nameP += strlen(nameP) + 1;
    }
    // ITEM is what the compiler calls for A<I>, and VALUE is a field that strings have.
    name = knownName("ITEM");
    BLOCK(name)[NAME_FUNCTION] = SMALL(OP_ITEM);
    name = knownName("VALUE");
    machine.root[VALUE_NAME] = name;
    entry = entryOf(name);
    machine.operation[entry] = OP_FIELD;
    setDefinition(entry, name);

    // Each of these labels is in a block of code that only returns.
    machine.root[RETURN_LABELS] = allocate(CODE | 7);
    memset(BLOCK(machine.root[RETURN_LABELS]) + BLOCK_DATA, 0, 7 * sizeof(word));
    BLOCK(machine.root[RETURN_LABELS])[CODE_TYPE] = PROGRAM_CODE;
    nameP = returnNames;
    for( entry = 0; entry < 3; entry++ )
    {
        name = knownName(nameP);
        store(machine.root[RETURN_LABELS], CODE_START + (entry * 2), DO(OP_RETURN + entry));
        store(machine.root[RETURN_LABELS], CODE_START + (entry * 2) + 1, name);
        blockP = BLOCK(name);
        store(name, NAME_CODE, machine.root[RETURN_LABELS]);
        blockP[NAME_OFFSET] = SMALL(CODE_START + (entry * 2));
        nameP += strlen(nameP) + 1;
    }

    // A variable with the name of each primitive pattern's keyword starts with that pattern.
    nameP = keywordNames;
    for( entry = 0; entry <= KEY_REM; entry++ )
    {
        if( entry >= KEY_ABORT )
        {
            machine.root[(PRIMITIVES + entry) - KEY_ABORT] = primitivePattern(entry - KEY_ABORT);
            name = knownName(nameP);
            store(name, NAME_VALUE, machine.root[(PRIMITIVES + entry) - KEY_ABORT]);
        }
        nameP += strlen(nameP) + 1;
    }

    machine.keyword[KEY_INPUT] = 1;
    machine.keyword[KEY_OUTPUT] = 1;
    machine.keyword[KEY_STLIMIT] = 50000;
    machine.maxLength = 5000;
    machine.keyword[KEY_MAXLNGTH] = machine.maxLength;
}

// Returns an entry of the table of functions that is not in use, with no function in it yet.
int
newEntry(void)
{
int entry;

    entry = machine.functions;
    if( entry == FUNCTIONS )
    {
        stopRun(TOO_LARGE);
    }
    machine.functions++;
    machine.definition[entry] = 0;
    machine.operation[entry] = OP_UNDEFINED;
    return( entry );
}

// Returns the entry of a function, a new one when the name has none.
int
entryOf(word name)
{
word *nameP;
int entry;

    nameP = BLOCK(name);
    if( nameP[NAME_FUNCTION] != 0 )
    {
        return( NUMBER(nameP[NAME_FUNCTION]) );
    }
    entry = newEntry();
    nameP[NAME_FUNCTION] = SMALL(entry);
    return( entry );
}

// Returns how many arguments a function must have, or ANY_COUNT when it can have any number.
int
fixedCount(int entry)
{
int operation;

    operation = machine.operation[entry];
    if( operation == OP_RENAMED )
    {
        operation = machine.operation[NUMBER(machine.definition[entry])];
    }
    if( operation >= FIRST_FUNCTION )
    {
        return( (int)argumentCount[operation - FIRST_FUNCTION] );
    }
    if( operation >= FIRST_BINARY )
    {
        return( (operation < FIRST_UNARY)? 2: 1 );
    }
    return( (operation == OP_FIELD)? 1: ANY_COUNT );
}

// Returns the place of a name in a list of words, each ended by a 0, or how many there are when it
// is not one of them.
int
findWord(const char *listP, int words, word name)
{
static word chars[LONGEST_WORD / 2];
const word *blockP;
int at;
int length;

    blockP = BLOCK(name);
    for( at = 0; at < words; at++ )
    {
        length = packText(chars, listP);
        if( ((int)(*blockP & LENGTH) == length)
            && sameWords(blockP + NAME_TEXT, chars, TEXT_WORDS(length)) )
        {
            break;
        }
        listP += length + 1;
    }
    return( at );
}

// Returns the number of a keyword, or KEYWORDS when there is none with that name.
int
findKeyword(word name)
{
    return( findWord(keywordNames, KEYWORDS, name) );
}

// Returns the string of so many characters in order, which must be an even number.
// It allocates.
static word
charactersFrom(int first, int count)
{
word *wordP;
word block;

    block = allocate(STRING | (word)count);
    wordP = BLOCK(block) + STRING_TEXT;
    for( count += first; first < count; first += 2 )
    {
        *wordP++ = ((word)first << 9) | (word)(first + 1);
    }
    return( block );
}

// Returns the string of characters that a root keeps, which is made when it is first asked for.
// A pattern used again then has the same string, by which match.c knows a set that it has ready.
// It allocates.
static word
keptCharacters(int root, int first, int count)
{
    if( machine.root[root] == 0 )
    {
        machine.root[root] = charactersFrom(first, count);
    }
    return( machine.root[root] );
}

// Returns the value of a keyword, or UNKNOWN_KEYWORD.
// It allocates.
word
keywordValue(int keyword)
{
    if( keyword < FIRST_PROTECTED )
    {
        return( newInteger(machine.keyword[keyword]) );
    }
    if( keyword <= KEY_REM )
    {
        return( machine.root[(PRIMITIVES + keyword) - KEY_ABORT] );
    }
    switch( keyword )
    {
    case KEY_ALPHABET:
        return( keptCharacters(ALPHABET, 0, CHARACTERS) );
    case KEY_DIGITS:
        return( keptCharacters(DIGITS_KEPT, '0', 10) );
    case KEY_LCASE:
        return( keptCharacters(LCASE_KEPT, 'a', 26) );
    case KEY_UCASE:
        return( keptCharacters(UCASE_KEPT, 'A', 26) );
    case KEY_MAXINT:
        return( newInteger(LARGEST) );
    case KEY_ERRTYPE:
        return( SMALL(machine.errorType) );
    case KEY_FNCLEVEL:
        return( SMALL(machine.level) );
    case KEY_LASTNO:
        return( machine.lastStatement );
    case KEY_RTNTYPE:
        return( machine.root[RETURN_TYPE] );
    case KEY_STCOUNT:
        return( newInteger(statementCount()) );
    case KEY_STFCOUNT:
        return( newInteger(failureCount()) );
    case KEY_STNO:
        return( machine.statement );
    default:
        return( UNKNOWN_KEYWORD );
    }
}

// Gives a keyword before FIRST_PROTECTED a value.
// Returns NULL_STRING, or an error when the value is not an integer.
word
setKeyword(int keyword, word value)
{
long number;

    if( !toLong(value, &number) )
    {
        return( ILLEGAL_TYPE );
    }
    machine.keyword[keyword] = number;
    if( keyword == KEY_MAXLNGTH )
    {
        // A block's length has 15 bits.
        // A number below 0 must not be made an int, since one past an int's range can become a large limit.
        machine.maxLength = (number > (long)LENGTH)? (int)LENGTH: (number < 0)? 0: (int)number;
    }
    if( keyword == KEY_STLIMIT )
    {
        restartCount();
    }
    if( (keyword == KEY_TRACE) || (keyword == KEY_FTRACE) )
    {
        setTracing();
    }
    return( NULL_STRING );
}
