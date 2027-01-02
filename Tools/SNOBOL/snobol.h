// snobol.h - what the parts of SNOBOL4 share.
// This is the word, the blocks of the heap and their fields, and the state several files need.
//
// A value is one word of 18 bits, on every machine:
//     1 first     an integer of 17 bits, 1's complement, never minus zero
//     00 first    the address of a block, or the null string when the entire word is 0
//     01 first    an operation in compiled code, or a function's answer when it has no value
// Every word a collection can meet has one of these forms.
// A number the system keeps for itself, such as an offset, is also stored as an integer.
//
// A pointer into the heap is good only until something allocates.
// needRoom and allocate can move every block, and so can any function whose comment says it allocates.
// A value that must live through one is kept on the stack or in machine.root, and such a function
// is given the address of that place.
#ifndef SNOBOL_H
#define SNOBOL_H

typedef unsigned word;

// The loops that take the most time are in am1 on the PDP-1, each next to its C.
// Defining ALL_C when compiling leaves the am1 out, to compare the two.
#if defined(__c1__) && !defined(ALL_C)
#define IN_AM1
#endif

// The first bits of a word.
#define WORD 0777777u
#define FORM 0600000u
#define INTEGER 0400000u
#define OPERATION 0200000u

#define NULL_STRING 0u

// A function that has no value to give answers with one of these.
// FAILURE is SNOBOL4's failure, and the others are the numbers of its errors.
#define FAILURE OPERATION
#define ERROR(number) (OPERATION | (word)(number))
#define IS_VALUE(value) (((value) & FORM) != OPERATION)

#define ILLEGAL_TYPE ERROR(1)
#define ARITHMETIC_ERROR ERROR(2)
#define BAD_REFERENCE ERROR(3)
#define NULL_NAME ERROR(4)
#define UNDEFINED_FUNCTION ERROR(5)
#define BAD_PROTOTYPE ERROR(6)
#define UNKNOWN_KEYWORD ERROR(7)
#define NOT_A_NAME ERROR(8)
#define NO_ENTRY_LABEL ERROR(9)
#define TRANSFER_ERROR ERROR(11)
#define BAD_ARGUMENT ERROR(10)
#define BAD_UNIT ERROR(12)
#define NEGATIVE_NUMBER ERROR(14)
#define TOO_LONG ERROR(15)

// The errors after LAST_ORDINARY always end the run.
#define LAST_ORDINARY 16
#define READING_ERROR 11
#define RETURN_FROM_ZERO 18
#define FAILURE_IN_GOTO 19
#define NO_STORAGE 20
#define STACK_OVERFLOW 21
#define STATEMENT_LIMIT 22
#define TOO_LARGE 23
#define BAD_GOTO 24
#define WRONG_COUNT 25
#define COMPILE_LIMIT 26
#define BAD_END 27
#define BAD_STATEMENT 28
// These two errors are from CSNOBOL4.
#define BAD_INCLUDE 29
#define NO_INCLUDE 30

#define FULL_HISTORY 16

// match answers with one of these when run() must first evaluate an expression in the pattern.
// The expression is then the last value on the stack.
#define WANT_VALUE (OPERATION | 01000u)
#define WANT_NAME (OPERATION | 01001u)

// Something traced has happened, and run() must first run the code in machine.root[TRACE_CALL_CODE].
#define WANT_TRACE (OPERATION | 01002u)

#define IS_INTEGER(value) (((value) & INTEGER) != 0)
#define IS_BLOCK(value) ((((value) & FORM) == 0) && ((value) != 0))

// The integers a value can hold, and the largest of all, which takes a block.
#define LARGEST_SMALL 65535
#define LARGEST 34359738367L

// PLAIN gives the integer of a value that is never negative, with less work than NUMBER.
#define PLAIN(value) ((int)((value) ^ INTEGER))

// NUMBER gives a value's integer and SMALL makes the value of one that is no larger than LARGEST_SMALL.
// BLOCK gives a pointer to the block at an address and ADDRESS the address of a word in the heap.
// VALUE gives the address as a value.
// On the PDP-1 a negative int already has the bits of its value.
#ifdef __c1__
#define NUMBER(value) ((int)((value) << 1) >> 1)
#define SMALL(number) ((word)((__word)(number) | (__word)INTEGER))
#define BLOCK(address) ((word *)(address))
#define ADDRESS(wordP) ((int)(wordP))
#define VALUE(wordP) ((word)(wordP))
#else
#define NUMBER(value) numberOf(value)
#define SMALL(number) (((word)(((number) < 0)? ((number) + 0377777): (number))) | INTEGER)
#define BLOCK(address) (space + (address))
#define ADDRESS(wordP) ((int)((wordP) - space))
#define VALUE(wordP) ((word)((wordP) - space))
extern word *space;

// Returns a value's integer.
// It is a function because an argument of NUMBER can have a side effect.
static inline int
numberOf(word value)
{
    value &= 0377777u;
    return( (value > 0177777u)? ((int)value - 0377777): (int)value );
}
#endif

// The first word of a block has its kind and its length.
// The length is in characters for the kinds below ARRAY and in words of data for the others.
#define KIND 0700000u
#define LENGTH 0077777u
#define NAME 0u
#define FLAGGED 0100000u        // a name with input, output or tracing
#define STRING 0200000u
#define ARRAY 0300000u
#define TABLE 0400000u
#define PATTERN 0500000u
#define CODE 0600000u
#define OTHER 0700000u

// The fields of blocks.
// BLOCK_MARK is the collector's.
// Between collections it is 0, or links the blocks that have been given a pointer since the last one.
#define BLOCK_HEAD 0
#define BLOCK_MARK 1
#define BLOCK_DATA 2

#define NAME_VALUE 2
#define NAME_CODE 3             // the code block a label is in, or 0
#define NAME_OFFSET 4           // where in the block, an integer
#define NAME_FUNCTION 5         // the function's entry, an integer, or 0
#define NAME_NEXT 6             // the next name in the bin
#define NAME_TEXT 7

// Gives a name with no flag a value, as store does with less work.
// The first pointer a name is given after a collection is noted, whether the block is new or not.
#define GIVE_NAME(name, nameP, value) \
    do \
    { \
        (nameP)[NAME_VALUE] = (value); \
        if( (((value) & FORM) == 0) && ((nameP)[BLOCK_MARK] == 0) ) \
        { \
            noteChange(name); \
        } \
    } while( 0 )

#define STRING_TEXT 2

// An array has a low bound and an extent for each dimension, and then its items.
// The items are in the order in which the first subscript changes fastest.
#define ARRAY_PROTOTYPE 2
#define ARRAY_DIMENSIONS 3      // how many there are
#define ARRAY_BOUNDS 4
#define ARRAY_HEADING (ARRAY_BOUNDS - BLOCK_DATA)

// A table is a block of pairs, a key and its value, in the order they were made.
// Each pair is also in one of the block's bins, by its key, so that few are looked at to find one.
// When a block is full another is linked to it, so a pair never moves to another block.
// A pair is named by its offset in the block, an integer, and a bin or its last pair has 0 for no pair.
#define TABLE_FREE 2            // where the next pair goes
#define TABLE_EXTENSION 3       // the pairs in the next block, or 0 when the program did not say
#define TABLE_NEXT 4            // the next block, or 0
#define TABLE_MASK 5            // how many bins there are, less 1
#define TABLE_BINS 6
#define TABLE_HEADING (TABLE_BINS - BLOCK_DATA)
#define FIRST_PAIR(blockP) (TABLE_BINS + 1 + PLAIN((blockP)[TABLE_MASK]))
#define BLOCK_END(blockP) (BLOCK_DATA + (int)(*(blockP) & LENGTH))      // for a kind with its length in words
#define PAIRS 10                // of a table, when the program does not say
#define PAIR_VALUE 1
#define PAIR_NEXT 2
#define PAIR 3

// The first word of data of an OTHER block tells which it is.
// The types below OTHER_POINTERS hold bits in any form, which the collector must not look into.
#define OTHER_TYPE 2
#define LARGE_INTEGER INTEGER
#define REAL (INTEGER | 1u)
#define OTHER_POINTERS (INTEGER | 2u)
#define PLACE_NAME (INTEGER | 2u)       // the name of a keyword, or of an item or field
#define DEFINITION (INTEGER | 3u)       // a function of the program's
#define TYPE_DEFINITION (INTEGER | 4u)  // a type made by DATA
#define INCLUDED_FILE (INTEGER | 5u)    // a file the program has included, while it is compiled
#define TRACED (INTEGER | 6u)           // something that is traced
// An object of a type made by DATA has the address of its TYPE_DEFINITION there, and then its fields.
#define OBJECT_FIELDS 3

#define LARGE_NUMBER 3          // the number, in two words, of a large integer or a real
#define LARGE_LENGTH 3

// A place is two words, a block and an offset in it, or a keyword's number and 0.
// Both words are values, so a place can be on the stack.
#define PLACE_BLOCK 3
#define PLACE_OFFSET 4
#define PLACE_LENGTH 3

#define DEFINITION_LABEL 3      // the name of the label it starts at
#define DEFINITION_FORMALS 4    // how many there are
#define DEFINITION_LOCALS 5
#define DEFINITION_NAME 6       // the function's name, then those of the formals and the locals
#define DEFINITION_NAMES 7

#define INCLUDED_NAME 3
#define INCLUDED_NEXT 4         // the one included before it, or 0
#define INCLUDED_LENGTH 3

#define TRACED_TYPE 3           // of enum trace
#define TRACED_BLOCK 4          // the name of a variable, a label, a function or a keyword, or an item's block
#define TRACED_OFFSET 5         // of the value in that block, or -1 less a keyword's number
#define TRACED_TAG 6
#define TRACED_CODE 7           // the code that calls the program's function, or 0
#define TRACED_NEXT 8           // the trace made before it, or 0
#define TRACED_LENGTH 7

#define TYPE_NEXT 3             // the type made before this one, or 0
#define TYPE_NAME 4
#define TYPE_FIELDS 5           // the names of the fields
#define TYPE_HEADING (TYPE_FIELDS - BLOCK_DATA)

// The first word of data of a CODE block, and where its code starts.
#define PROGRAM_CODE INTEGER
#define EXPRESSION_CODE (INTEGER | 1u)
#define CODE_TYPE 2
#define CODE_START 3

// Whether a block, by its first word, may have a place with input, output or a trace of its value.
#define MAY_CONNECT(head) ((((head) & KIND) == FLAGGED) || ((machine.placed != 0) && ((head) >= ARRAY)))

#define IS_OBJECT(value) (IS_BLOCK(value) && (*BLOCK(value) >= OTHER) && !IS_INTEGER(BLOCK(value)[OTHER_TYPE]))
#define IS_EXPRESSION(value) (IS_BLOCK(value) && ((*BLOCK(value) & KIND) == CODE) \
                              && (BLOCK(value)[CODE_TYPE] == EXPRESSION_CODE))

// The data of a PATTERN block is its nodes, and all but an argument is an integer that is not negative.
// A node is named by its offset in the block, so a pattern can be moved.
#define NODE_KIND 0
#define NODE_NEXT 1             // the node to match after this one, or 0 at the end
#define NODE_OTHER 2            // the node to try when this one fails, or 0
#define NODE_LEAST 3            // the fewest characters from here to the end, this node's included
#define NODE_REST 4             // the fewest that what follows this node takes
#define NODE_ARGUMENT 5
#define SHORT_NODE 5            // the words of a node with no argument, and of one with an argument
#define LONG_NODE 6
#define FIRST_NODE BLOCK_DATA

// What a node matches.
// The first seven are the primitive patterns, in the order of their keywords, but for REM.
// ARBNO is made of itself, TRY, the pattern it repeats, REPEATED and AGAIN.
// BREAKX has SEARCH before it, which takes any alternative.
enum node
{
    NODE_ABORT, NODE_ARB, NODE_BAL, NODE_FAIL, NODE_FENCE, NODE_SUCCEED,
    NODE_NAME,                  // the start of what . or $ names
    NODE_ARBNO, NODE_TRY, NODE_REPEATED, NODE_AGAIN,
    NODE_SEARCH,

    // Those from here on have an argument.
    FIRST_LONG,
    NODE_TEXT = FIRST_LONG,

    // The argument of these can be an expression.
    // Those of the functions are in the order of the functions.
    FIRST_EVALUATED,
    NODE_ANY = FIRST_EVALUATED, NODE_BREAK, NODE_BREAKX, NODE_NOTANY, NODE_SPAN,
    NODE_LEN, NODE_POS, NODE_RPOS, NODE_RTAB, NODE_TAB,
    NODE_EXPRESSION,

    // These need the name an expression gives.
    // The one of NODE_NAMING is evaluated after the match.
    FIRST_NAMING,
    NODE_NAMENOW = FIRST_NAMING, NODE_CURSOR, NODE_NAMING
};

// The words that a number of characters takes, and the two characters of a word.
#define TEXT_WORDS(length) (((length) + 1) >> 1)
#define HIGH 0777000u
#define LOW 0777u
#define NAME_WORDS(length) (NAME_TEXT + TEXT_WORDS(length))

// Sizes.
#define STACK 3000              // values from one end and a match's history from the other
#define BINS 128                // a power of two
#define FUNCTIONS 256           // the entries of the table of functions
#define CODE_BUFFER 512         // the words of the longest statement
#define CONSTANTS 64            // the strings the compiler looks among before it makes another
#define DEPTH 100               // the values one statement can have on the stack
#define SAVED_BY_TRACE 3        // the words suspendTraces puts on the stack
#define SETS 8                  // the sets of characters of patterns that are kept ready
#define UNITS 12                // the units that have a file, or the console, at one time
#define ASSOCIATIONS 24         // the names, items and fields with input or output

// What each word of machine.root is for.
// The first ROOM are for a routine's use while it allocates, and nothing keeps a value there.
enum root
{
    ROOM = 4,
    RUNNING = ROOM,             // the code block being run
    SOURCE,                     // the line being compiled
    PREVIOUS,                   // the line before it
    SUBJECT,                    // the variable a statement assigns to
    INCLUDED,                   // the files included so far, linked by INCLUDED_NEXT
    FIRST_CODE,                 // the program's first code block
    LAST_CODE,                  // the last one made
    LABELS,                     // the labels in the code buffer, linked by NAME_CODE
    RETURN_LABELS,              // the code block of RETURN, FRETURN and NRETURN
    END_LABEL,
    RETURN_TYPE,                // &RTNTYPE
    ALPHABET,                   // &ALPHABET, once it has been asked for
    DIGITS_KEPT,                // &DIGITS, &LCASE and &UCASE in the same way
    LCASE_KEPT,
    UCASE_KEPT,
    CHARACTER_SET,              // the strings whose characters match.c has in its table
    LAST_SET = CHARACTER_SET + SETS - 1,
    TYPES,                      // the types made by DATA, linked by TYPE_NEXT
    VALUE_NAME,                 // the name VALUE, a field that a string also has
    PRIMITIVES,                 // the seven primitive patterns
    LAST_PRIMITIVE = PRIMITIVES + 6,
    TRACES,                     // the traces, linked by TRACED_NEXT
    TRACE_CALL_CODE,            // the code of the one that run() is to do
    ROOTS
};

// An operation in code has a count of arguments, a bit that asks for a place in place of a value, and
// its entry in the table of functions.
// A count of MANY means that the count is in the next word.
// The compiler puts NOPLACE after an operation that is asked for a place.
// One that can give a place skips it, and one that cannot goes on to it, which is an error.
#define COUNT_FIELD 0170000u
#define COUNT_SHIFT 12
#define MANY 15
#define PLACE_WANTED 04000u
#define ENTRY 03777u
#define CALL(entry, count) (OPERATION | ((word)(count) << COUNT_SHIFT) | (word)(entry))
#define DO(entry) CALL(entry, 0)

// A distance in code is counted from the word that holds it, and is never negative.
#define DISTANCE(value) PLAIN(value)

// What run() does for an operation.
// These are also the entries that the table of functions starts with.
// A program can give another meaning to those from FIRST_BINARY on.
enum operation
{
    OP_START, OP_NAME, OP_PLACE, OP_ASSIGN, OP_STORE, OP_STOREKEEP, OP_VALUEOF, OP_MAKENAME, OP_NOPLACE,
    OP_MATCH, OP_MATCHKEEP, OP_REPLACEMENT, OP_REPLACEKEEP, OP_JUMP, OP_GOTO, OP_GOING, OP_GOTONAME, OP_GOTOCODE,
    OP_CATCH, OP_NEGATE, OP_CAUGHT, OP_CHOSEN, OP_PASSED, OP_ENDEXPRESSION, OP_NEXT, OP_ERROR, OP_END,
    OP_RETURN, OP_FRETURN, OP_NRETURN,

    // These are what a function of the program's can be.
    OP_UNDEFINED, OP_DEFINED, OP_FIELD, OP_OBJECT, OP_RENAMED,

    // Those from here on can be asked for a place.
    FIRST_PLACE,
    OP_KEYWORD = FIRST_PLACE, OP_KEYNAMED, OP_ITEM,

    // The binary operators, in the order of the compiler's table.
    FIRST_BINARY,
    OP_ADD = FIRST_BINARY, OP_SUBTRACT, OP_MULTIPLY, OP_DIVIDE, OP_POWER, OP_NAMING, OP_NAMENOW,
    OP_OR, OP_BINARY_AND, OP_BINARY_AT, OP_BINARY_NOT, OP_BINARY_NUMBER, OP_BINARY_PERCENT,
    OP_SCAN, OP_JOIN,

    // The unary operators, in the order of the compiler's table.
    FIRST_UNARY,
    OP_PLUS = FIRST_UNARY, OP_MINUS, OP_INDIRECT, OP_QUERY, OP_CURSOR, OP_UNARY_POWER,
    OP_UNARY_SLASH, OP_UNARY_NUMBER, OP_UNARY_PERCENT, OP_UNARY_OR,

    // The functions, in the order of tables.c.
    FIRST_FUNCTION,
    OP_EQ = FIRST_FUNCTION, OP_NE, OP_LT, OP_LE, OP_GT, OP_GE,
    OP_APPLY,
    OP_ARG, OP_ARRAY, OP_CHAR, OP_CLEAR, OP_CODE, OP_COLLECT, OP_CONVERT, OP_COPY, OP_DATA,
    OP_DATATYPE, OP_DATE, OP_DEFINE, OP_DETACH, OP_DIFFER, OP_DUMP, OP_DUPL, OP_ENDFILE, OP_EVAL, OP_FIELDNAME,
    OP_IDENT, OP_INPUT, OP_INTEGER, OP_LGT, OP_LOCAL, OP_LPAD, OP_OPSYN, OP_ORD, OP_OUTPUT, OP_PROTOTYPE,
    OP_REMDR, OP_REPLACE, OP_REVERSE, OP_REWIND, OP_RPAD,
    OP_SIZE, OP_STOPTR, OP_SUBSTR, OP_TABLE, OP_TIME, OP_TRACE, OP_TRIM, OP_UNLOAD,

    // Those that make a pattern, in the order of enum node but for the last.
    FIRST_PATTERN,
    OP_ANY = FIRST_PATTERN, OP_BREAK, OP_BREAKX, OP_NOTANY, OP_SPAN, OP_LEN, OP_POS, OP_RPOS, OP_RTAB, OP_TAB,
    OP_ARBNO,
    OPERATIONS
};

// The operators whose last operand is compiled as a name.
#define TAKES_NAME(operation) (((operation) == OP_NAMING) || ((operation) == OP_NAMENOW) || ((operation) == OP_CURSOR))

// The keywords, in the order of tables.c.
// A program can change those before FIRST_PROTECTED.
enum keyword
{
    KEY_ABEND, KEY_ANCHOR, KEY_CODE, KEY_DUMP, KEY_ERRLIMIT, KEY_FTRACE, KEY_FULLSCAN, KEY_INPUT,
    KEY_MAXLNGTH, KEY_OUTPUT, KEY_STLIMIT, KEY_TRACE, KEY_TRIM,
    FIRST_PROTECTED,
    KEY_ABORT = FIRST_PROTECTED, KEY_ARB, KEY_BAL, KEY_FAIL, KEY_FENCE, KEY_SUCCEED, KEY_REM,
    KEY_ALPHABET, KEY_DIGITS, KEY_ERRTYPE, KEY_FNCLEVEL, KEY_LASTNO, KEY_LCASE, KEY_MAXINT, KEY_RTNTYPE,
    KEY_STCOUNT, KEY_STFCOUNT, KEY_STNO, KEY_UCASE,
    KEYWORDS
};

// What can be traced, in the order of the names in trace.c.
enum trace
{
    TRACE_VALUE, TRACE_LABEL, TRACE_KEYWORD, TRACE_CALL, TRACE_RETURN,
    TRACE_FUNCTION,             // both of the two before it
    TRACE_TYPES
};

struct machine
{
    word root[ROOTS];           // values that must live while something allocates
    word bin[BINS];             // the first name in each bin
    // What the function is, which depends on its operation.
    // One with an address is set by setDefinition.
    //     OP_DEFINED    its DEFINITION block
    //     OP_FIELD      the field's name
    //     OP_OBJECT     its TYPE_DEFINITION block
    //     OP_RENAMED    another entry, an integer
    word definition[FUNCTIONS];
    int operation[FUNCTIONS];   // the number run() switches on
    word code[CODE_BUFFER];     // the code being compiled
    word constant[CONSTANTS];
    word association[ASSOCIATIONS * 2]; // the places with input or output, a block and an offset each
    word fileName[UNITS];       // of each unit's file, the null string for the console
    int functions;              // how much of each table is used
    int codeLength;
    int constants;              // CONSTANTS while some may be in use, or 0
    int associations;
    int placed;                 // how many items and fields have input, output or a trace, each counted for both
    long keyword[FIRST_PROTECTED];      // the values of the keywords a program can change
    word *stackP;               // the stack, its next free word, its end, and the last word of history
    word *topP;
    word *stackEndP;
    word *historyP;
    word statement;             // the number of the statement being run, and of the one before it
    word lastStatement;
    int left;                   // the statements to run before countMore is called
    int level;                  // the calls of the program's functions now active
    int errorType;              // &ERRTYPE
    int tracing;                // 1 when a trace or &FTRACE may have something to do
    int start;                  // where in root[RUNNING] the program starts
    int nextFree;               // the address of the heap's next free word
    int maxLength;              // &MAXLNGTH
    int folding;                // 1 when a name's lower case is made upper
    int youngCollections;
    int fullCollections;
    // What the statistics of a run count.
    // gatherCounts adds the first two to the next two, so that the frequent ones are a short count.
    int arithmetic;             // operations that gave a value
    int matches;
    long arithmeticBefore;
    long matchesBefore;
    long reads;                 // by the program, with those that found the end
    long writes;
    long started;               // the time when the start line was read
    long compiled;              // the time when the program was compiled, below 0 until then
    int statistics;             // 1 when the start line asks for them
};

extern struct machine machine;

// A string, name or integer as characters, two to a word with the first in the high half.
// An unused last half is 0.
// The characters of an integer are in digits, so a copy of the structure is no use.
#define DIGITS 12
struct text
{
    const word *charsP;
    int length;
    word digits[DIGITS / 2];
};

// heap.c
void startHeap(int words);
void needRoom(int words);
word takeBlock(word head);
word allocate(word head);
void noteChange(word block);
void store(word block, int offset, word value);
void setDefinition(int entry, word value);
int collectAll(void);

// names.c
word findName(const word *charsP, int start, int length);
word nameOf(const word *valueP);
word knownName(const char *textP);

// text.c
void copyText(word *toP, int to, const word *fromP, int from, int length);
int packText(word *toP, const char *fromP);
int textCharacter(const struct text *textP, int at);
void putBefore(word *wordsP, int at, word character);
void numberText(long number, struct text *textP);
int textOf(word value, struct text *textP);
int sameWords(const word *leftP, const word *rightP, int words);
int compareText(const struct text *leftP, const struct text *rightP);
int hasText(const struct text *subjectP, int at, const struct text *objectP);
int findText(const struct text *subjectP, const struct text *objectP);
word joinText(const word *pairP);
word cutText(const word *valueP, int start, int length);
int parseNumber(const struct text *textP, long *numberP, int *placesP);
int toLong(word value, long *numberP);
word newInteger(long number);

enum arithmetic
{
    ADD, SUBTRACT, MULTIPLY, DIVIDE, REMAINDER, POWER
};
word arithmetic(int operation, word left, word right);
int compareNumbers(word left, word right, int *orderP);

// real.c
word realOf(word value);
word integerOf(word value);
int realText(word value, struct text *textP);
int realToString(word *valueP);
word realArithmetic(int operation, word left, word right);
int compareReals(word left, word right, int *orderP);

// tables.c
#define ANY_COUNT 255
extern const unsigned char argumentCount[];     // of each function from FIRST_FUNCTION on
extern const char keywordNames[];               // in the order of enum keyword, each ended by a 0
void startTables(void);
int newEntry(void);
int entryOf(word name);
int fixedCount(int entry);
int findWord(const char *listP, int words, word name);
int findKeyword(word name);
word keywordValue(int keyword);
word setKeyword(int keyword, word value);

// compile.c
void compileProgram(void);
word compileText(const word *valueP, int asExpression);
int findOperation(const struct text *textP, int operands);

// run.c
void run(void);
long statementCount(void);
long failureCount(void);
void restartCount(void);
void gatherCounts(void);
word toPlace(word *valueP);
word storePlace(const word *placeP);

// pattern.c
int leastLength(word value);
word primitivePattern(int which);
word expressionPattern(const word *valueP);
word makePattern(int operation, word *argumentP);
word joinValues(word *pairP);

// match.c
word startMatch(void);
word match(word result);
word replaceMatched(word *valueP);

// define.c
word define(const word *argumentP);
word makeArray(word *argumentP);
word makeTable(const word *argumentP);
word defineType(const word *argumentP);
word makeObject(const word *argumentP, int count, int entry);
word itemPlace(word *argumentP, int count);
word fieldPlace(word *argumentP, int count, int entry);
word partName(int operation, const word *argumentP);
word arrayOf(const word *tableP);
word tableOf(const word *arrayP);

// function.c
word callFunction(int operation, word *argumentP);
int identical(word left, word right);
void describe(word value, struct text *textP);
word toExpression(word *valueP);
word trimText(const word *valueP);
long milliseconds(void);

// trace.c
void setTracing(void);
word findTrace(int type, word block, word offset);
word startTrace(word *argumentP);
word stopTrace(word *argumentP);
word traceValue(word block, word offset);
word traceKeyword(int keyword);
word traceLabel(word name);
word traceFunction(int type, word definition);
void suspendTraces(void);
void resumeTraces(const word *keptP);
void tellValue(word value, int quoted);
void tellLong(long number);

// dump.c
word dumpNames(word value);
void reportEnd(void);

// units.c
#ifndef __c1__
extern int typewriterConsole;   // 1 when the console is to act as the typewriter
#endif
void startConsole(void);
int startUnits(int count, char **wordPP);
word readLine(void);
int includeFile(const word *nameP);
void endProgram(void);
word readPlace(word block, word offset);
word writePlace(word block, word offset, word value);
word callUnits(int operation, word *argumentP);
void connectPlace(word block);
void freePlace(word block, word offset);
void tellListing(int listing);
void tell(const char *textP);
void tellNumber(int number);
void tellText(const struct text *textP);
void tellLine(void);

// error.c
// stopRun ends the run with an error that is always fatal.
// It does not return, and nothing it does allocates.
#ifdef __c1__
#define NEVER_RETURNS
#else
#define NEVER_RETURNS __attribute__((noreturn))
#endif
void stopRun(int error) NEVER_RETURNS;
word raiseError(int error);
void endRun(void);
#ifdef __c1__
void cutRun(void);
#endif

#ifndef __c1__
// listing.c
extern int listingNodes;        // 1 when a pattern written by OUTPUT is to show its nodes
void listProgram(void);
void listPattern(word pattern);
#endif

#endif
