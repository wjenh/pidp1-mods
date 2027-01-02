// chars.c - the character functions, whose names begin with CH$.
// A character has 9 bits, two to a word with the first in the high half.
// A character pointer is c1's char * as a value, twice the word's address plus 1 for the
// low half.
// Adding 1 moves the pointer to the next character.
// The null pointer is 0.
//
// A function that moves a pointer or has many operands becomes a block of simpler ones,
// with locals for what must be kept.
// The longer ones are calls of the run-time library.

#include "bliss.h"
#include "chars.h"
#include "constant.h"
#include "parse.h"
#include "sequence.h"
#include "symbols.h"

#define BITS_PER_CHAR 9
#define CHARS_PER_WORD 2
#define MAX_CHAR ((1 << BITS_PER_CHAR) - 1)

typedef enum CharCode
{
    CHAR_ALLOCATION,
    CHAR_SIZE,
    CHAR_PTR,
    CHAR_PLUS,
    CHAR_DIFF,
    CHAR_READ,
    CHAR_MOVE_READ,                 // the pointer is moved first
    CHAR_READ_MOVE,
    CHAR_WRITE,
    CHAR_MOVE_WRITE,
    CHAR_WRITE_MOVE,
    CHAR_COPY,
    CHAR_COMPARE,                   // all seven comparisons, where op compares the result with 0
    CHAR_FAIL,
    CHAR_TRANSTABLE,
    CHAR_LIBRARY                    // the library routine with the same operands
} CharCode;

typedef struct CharFunction
{
    const char *nameP;
    CharCode code;
    int least;                      // operands
    int most;
    Operator op;                    // OP_ADD for CH$COMPARE, which gives the result itself
    const char *libraryP;
} CharFunction;

static const CharFunction gCharFunctions[] =
{
    { "CH$ALLOCATION", CHAR_ALLOCATION, 1, 2, OP_ADD, NULL },
    { "CH$SIZE", CHAR_SIZE, 0, 1, OP_ADD, NULL },
    { "CH$PTR", CHAR_PTR, 1, 3, OP_ADD, NULL },
    { "CH$PLUS", CHAR_PLUS, 2, 2, OP_ADD, NULL },
    { "CH$DIFF", CHAR_DIFF, 2, 2, OP_ADD, NULL },
    { "CH$RCHAR", CHAR_READ, 1, 1, OP_ADD, NULL },
    { "CH$A_RCHAR", CHAR_MOVE_READ, 1, 1, OP_ADD, NULL },
    { "CH$RCHAR_A", CHAR_READ_MOVE, 1, 1, OP_ADD, NULL },
    { "CH$WCHAR", CHAR_WRITE, 2, 2, OP_ADD, NULL },
    { "CH$A_WCHAR", CHAR_MOVE_WRITE, 2, 2, OP_ADD, NULL },
    { "CH$WCHAR_A", CHAR_WRITE_MOVE, 2, 2, OP_ADD, NULL },
    { "CH$MOVE", CHAR_LIBRARY, 3, 3, OP_ADD, "BlMove" },
    { "CH$FILL", CHAR_LIBRARY, 3, 3, OP_ADD, "BlFill" },
    { "CH$COPY", CHAR_COPY, 5, 0, OP_ADD, NULL },
    { "CH$EQL", CHAR_COMPARE, 4, 5, OP_EQL, NULL },
    { "CH$NEQ", CHAR_COMPARE, 4, 5, OP_NEQ, NULL },
    { "CH$LSS", CHAR_COMPARE, 4, 5, OP_LSS, NULL },
    { "CH$LEQ", CHAR_COMPARE, 4, 5, OP_LEQ, NULL },
    { "CH$GTR", CHAR_COMPARE, 4, 5, OP_GTR, NULL },
    { "CH$GEQ", CHAR_COMPARE, 4, 5, OP_GEQ, NULL },
    { "CH$COMPARE", CHAR_COMPARE, 4, 5, OP_ADD, NULL },
    { "CH$FIND_CH", CHAR_LIBRARY, 3, 3, OP_ADD, "BlFind" },
    { "CH$FIND_NOT_CH", CHAR_LIBRARY, 3, 3, OP_ADD, "BlFindNot" },
    { "CH$FIND_SUB", CHAR_LIBRARY, 4, 4, OP_ADD, "BlFindSub" },
    { "CH$FAIL", CHAR_FAIL, 1, 1, OP_ADD, NULL },
    { "CH$TRANSTABLE", CHAR_TRANSTABLE, 0, 0, OP_ADD, NULL },
    { "CH$TRANSLATE", CHAR_LIBRARY, 6, 6, OP_ADD, "BlTranslate" }
};

// The codes of a translation table.
// A REP 0 can leave codes in the places from count on, and every other code there is 0.
typedef struct CodeTable
{
    int codes[MAX_CHAR + 1];
    int count;
} CodeTable;

// Declares the character functions in the outermost scope.
void
declareCharFunctions(Compiler *compP)
{
Symbol *symbolP;
SourcePos pos = { 0 };
size_t i;

    for( i = 0; i < (sizeof(gCharFunctions) / sizeof(gCharFunctions[0])); i++ )
    {
        symbolP = addSymbol(compP, lexIntern(compP, gCharFunctions[i].nameP), pos, SYM_FUNCTION);
        symbolP->function = FUNCTION_CHARS;
        symbolP->charFunctionP = &gCharFunctions[i];
    }
}

// Adds the action that moves the pointer at an address to the next character.
static void
movePointer(Sequence *sequenceP, Node *addressP)
{
Compiler *compP;
SourcePos pos;

    compP = sequenceP->compP;
    pos = sequenceP->pos;
    appendNode(&sequenceP->actions, makeAssign(compP, pos, addressP,
        makeBinary(compP, pos, OP_ADD, makeFetch(compP, pos, addressP), makeConstant(compP, pos, 1))));
}

// Checks an operand that gives the size of a character, if there is one.
static void
checkSize(Compiler *compP, const Node *nodeP)
{
    if( !nodeP )
    {
        return;
    }
    if( !isConstant(nodeP) )
    {
        reportError(compP, nodeP->pos, "the size of a character must be a compile-time constant");
    }
    else if( nodeP->value != BITS_PER_CHAR )
    {
        reportError(compP, nodeP->pos, "a character has %d bits here, not %d", BITS_PER_CHAR, signedValue(nodeP->value));
    }
}

// Returns how many words hold a number of characters.
static Node *
makeAllocation(Compiler *compP, SourcePos pos, Node *countP)
{
    if( isConstant(countP) )
    {
        return( makeConstant(compP, pos, (countP->value + (CHARS_PER_WORD - 1)) / CHARS_PER_WORD) );
    }
    return( makeBinary(compP, pos, OP_SHIFT, makeBinary(compP, pos, OP_ADD, countP, makeConstant(compP, pos, 1)),
        makeNumber(compP, pos, -1)) );
}

// Returns a function that reads or writes one character and moves the pointer at an address.
// The address is evaluated once.
// valueP is what is written, or NULL to read.
static Node *
makeMoving(Compiler *compP, SourcePos pos, Node *addressP, Node *valueP, bool isBefore)
{
Sequence sequence;
Node *pointerP;

    openSequence(&sequence, compP, pos);
    if( valueP && !isConstant(valueP) && (isBefore || valueP->hasEffects) )
    {
        // The value can change the pointer, or be computed from the pointer.
        valueP = keepValue(&sequence, valueP);
    }
    addressP = keepValue(&sequence, addressP);
    if( isBefore )
    {
        movePointer(&sequence, addressP);
        pointerP = makeFetch(compP, pos, addressP);
        return( closeSequence(&sequence, valueP?makeCharAssign(compP, pos, pointerP, valueP):
            makeCharFetch(compP, pos, pointerP)) );
    }
    if( valueP )
    {
        appendNode(&sequence.actions, makeCharAssign(compP, pos, makeFetch(compP, pos, addressP), valueP));
        pointerP = makeFetch(compP, pos, addressP);
        pointerP = makeBinary(compP, pos, OP_ADD, pointerP, makeConstant(compP, pos, 1));
        pointerP = makeAssign(compP, pos, addressP, pointerP);
        pointerP->isNoValue = true;
        return( closeSequence(&sequence, pointerP) );
    }
    pointerP = keepValue(&sequence, makeFetch(compP, pos, addressP));
    movePointer(&sequence, addressP);
    return( closeSequence(&sequence, makeCharFetch(compP, pos, pointerP)) );
}

// Returns the sum of the lengths of a CH$COPY's sources, or -1 if it is not constant.
static long
sumLengths(const Node *operandsP, int sources)
{
long sum;

    for( sum = 0; sources; sources-- )
    {
        if( !isConstant(operandsP) )
        {
            return( -1 );
        }
        sum += operandsP->value;
        operandsP = operandsP->nextP->nextP;
    }
    return( sum );
}

// Returns a CH$COPY, which is one call for each source and one that fills what is left.
static Node *
makeCopy(Compiler *compP, SourcePos pos, Node *operandsP, int count)
{
Sequence sequence;
NodeList kept;
Node *nodeP;
Node *nextP;
Node *fillP;
Node *lengthP;
Node *toP;
Node *endP;
Object *toObjectP;
int sources;
int i;

    sources = (count - 3) / 2;
    for( nodeP = operandsP, i = 0; i < (2 * sources) + 1; i++ )
    {
        nodeP = nodeP->nextP;
    }
    if( isConstant(nodeP) && (sumLengths(operandsP, sources) > nodeP->value) )
    {
        reportError(compP, pos, "the sources of this CH$COPY have %ld characters, and its destination %d",
            sumLengths(operandsP, sources), nodeP->value);
    }
    openSequence(&sequence, compP, pos);
    startList(&kept);
    for( nodeP = operandsP; nodeP; nodeP = nextP )
    {
        nextP = nodeP->nextP;
        // A node that two operands share cannot be in the list twice.
        appendNode(&kept, copyNode(compP, nodeP->pos, keepValue(&sequence, nodeP)));
    }
    for( fillP = kept.firstP, i = 0; i < (2 * sources); i++ )
    {
        fillP = fillP->nextP;
    }
    lengthP = fillP->nextP;
    toP = lengthP->nextP;
    endP = keepValue(&sequence, makeBinary(compP, pos, OP_ADD, toP, lengthP));
    toObjectP = newLocal(compP, compP->routineP, "TO", pos, STORE_LOCAL, 1);
    appendNode(&sequence.actions, makeAssign(compP, pos, makeName(compP, pos, toObjectP), toP));
    for( nodeP = kept.firstP; nodeP != fillP; nodeP = nextP )
    {
        nextP = nodeP->nextP->nextP;
        nodeP->nextP->nextP = makeFetch(compP, pos, makeName(compP, pos, toObjectP));
        nodeP->nextP->nextP->nextP = copyNode(compP, pos, endP);
        appendNode(&sequence.actions, makeAssign(compP, pos, makeName(compP, pos, toObjectP),
            makeLibraryCall(compP, pos, "BlCopy", nodeP)));
    }
    fillP->nextP = makeBinary(compP, pos, OP_SUB, endP, makeFetch(compP, pos, makeName(compP, pos, toObjectP)));
    fillP->nextP->nextP = makeFetch(compP, pos, makeName(compP, pos, toObjectP));
    return( closeSequence(&sequence, makeLibraryCall(compP, pos, "BlFill", fillP)) );
}

// Returns a function that compares two sequences.
static Node *
makeComparison(Compiler *compP, SourcePos pos, Operator op, Node *operandsP, int count)
{
Node *nodeP;

    if( count == 4 )
    {
        for( nodeP = operandsP; nodeP->nextP; nodeP = nodeP->nextP )
        {
        }
        nodeP->nextP = makeConstant(compP, pos, 0);
    }
    nodeP = makeLibraryCall(compP, pos, "BlCompare", operandsP);
    return( (op == OP_ADD)?nodeP:makeBinary(compP, pos, op, nodeP, makeConstant(compP, pos, 0)) );
}

static void parseCodes(Compiler *compP, CodeTable *tableP);

// Adds a code to a translation table.
// Returns false after reporting an error if the table is full.
static bool
addCode(Compiler *compP, CodeTable *tableP, int code)
{
    if( tableP->count > MAX_CHAR )
    {
        reportError(compP, compP->lexer.lastPos, "a translation table can have only %d codes", MAX_CHAR + 1);
        compP->isRecovering = true;
        return( false );
    }
    tableP->codes[tableP->count++] = code;
    return( true );
}

// Parses what is after REP, and adds its codes as often as the REP says.
static void
parseRepeated(Compiler *compP, CodeTable *tableP)
{
int first;
int added;
int repeats;
int i;

    if( parseNumber(compP, &repeats) && (repeats < 0) )
    {
        reportError(compP, compP->lexer.lastPos, "REP cannot repeat %d times", repeats);
        repeats = 0;
    }
    expectToken(compP, KW_OF);
    first = tableP->count;
    parseCodes(compP, tableP);
    added = tableP->count - first;
    if( repeats == 0 )
    {
        tableP->count = first;
    }
    for( i = 0; (i < (added * (repeats - 1))) && addCode(compP, tableP, tableP->codes[first + i]); i++ )
    {
    }
}

// Parses the codes of a translation table between parentheses, and adds them to the table.
static void
parseCodes(Compiler *compP, CodeTable *tableP)
{
int code;

    expectToken(compP, '(');
    do
    {
        if( acceptToken(compP, KW_REP) )
        {
            parseRepeated(compP, tableP);
            continue;
        }
        if( parseNumber(compP, &code) && ((code < 0) || (code > MAX_CHAR)) )
        {
            reportError(compP, compP->lexer.lastPos, "the code of a character is from 0 to %d, not %d", MAX_CHAR, code);
            code = 0;
        }
        addCode(compP, tableP, code);
    } while( !compP->isRecovering && acceptToken(compP, ',') );
    expectToken(compP, ')');
}

// Parses CH$TRANSTABLE after its name.
// Returns the address of the table, which is made as an UPLIT is.
static Node *
parseTable(Compiler *compP, SourcePos pos)
{
CodeTable table = { 0 };
Object *objectP;
InitItem **lastPP;
int i;

    parseCodes(compP, &table);
    if( compP->isRecovering )
    {
        return( makeConstant(compP, pos, 0) );
    }
    if( table.count == 0 )
    {
        reportError(compP, pos, "the translation table has no codes");
        return( makeConstant(compP, pos, 0) );
    }
    objectP = newObject(compP, "TABLE", pos, STORE_PLIT);
    objectP->isDefined = true;
    objectP->psectP = compP->scopeP->psectsPP[CLASS_PLIT];
    objectP->words = (table.count + (CHARS_PER_WORD - 1)) / CHARS_PER_WORD;
    lastPP = &objectP->initP;
    for( i = 0; i < table.count; i += CHARS_PER_WORD )
    {
        // An odd last code shares its word with the unused code after it.
        *lastPP = newItem(compP, makeConstant(compP, pos, (table.codes[i] << BITS_PER_CHAR) | table.codes[i + 1]), NULL, 1);
        lastPP = &(*lastPP)->nextP;
    }
    keepData(compP, objectP);
    return( makeName(compP, pos, objectP) );
}

// Returns true if a function needs locals, which only a routine has.
static bool
needsRoutine(CharCode code)
{
    return( (code == CHAR_MOVE_READ) || (code == CHAR_READ_MOVE) || (code == CHAR_MOVE_WRITE)
        || (code == CHAR_WRITE_MOVE) || (code == CHAR_COPY) );
}

// Returns the tree of a function with the right number of operands.
static Node *
makeFunction(Compiler *compP, SourcePos pos, const CharFunction *functionP, Node *operandsP, int count)
{
Node *secondP;
Node *thirdP;
Sequence sequence;

    secondP = (count > 1)?operandsP->nextP:NULL;
    thirdP = (count > 2)?secondP->nextP:NULL;
    switch( functionP->code )
    {
    case CHAR_ALLOCATION:
        checkSize(compP, secondP);
        operandsP->nextP = NULL;
        return( makeAllocation(compP, pos, operandsP) );
    case CHAR_SIZE:
        openSequence(&sequence, compP, pos);
        if( operandsP && operandsP->hasEffects )
        {
            appendNode(&sequence.actions, operandsP);
        }
        return( closeSequence(&sequence, makeConstant(compP, pos, BITS_PER_CHAR)) );
    case CHAR_PTR:
        checkSize(compP, thirdP);
        operandsP->nextP = NULL;
        operandsP = makePointer(compP, pos, operandsP);
        if( secondP )
        {
            secondP->nextP = NULL;
            operandsP = makeIndex(compP, pos, operandsP, secondP);
        }
        return( operandsP );
    case CHAR_PLUS:
        operandsP->nextP = NULL;
        return( makeIndex(compP, pos, operandsP, secondP) );
    case CHAR_DIFF:
        operandsP->nextP = NULL;
        return( makeBinary(compP, pos, OP_SUB, operandsP, secondP) );
    case CHAR_READ:
        return( makeCharFetch(compP, pos, operandsP) );
    case CHAR_WRITE:
        operandsP->nextP = NULL;
        return( makeCharAssign(compP, pos, secondP, operandsP) );
    case CHAR_MOVE_READ:
    case CHAR_READ_MOVE:
        return( makeMoving(compP, pos, operandsP, NULL, functionP->code == CHAR_MOVE_READ) );
    case CHAR_MOVE_WRITE:
    case CHAR_WRITE_MOVE:
        operandsP->nextP = NULL;
        return( makeMoving(compP, pos, secondP, operandsP, functionP->code == CHAR_MOVE_WRITE) );
    case CHAR_COPY:
        return( makeCopy(compP, pos, operandsP, count) );
    case CHAR_COMPARE:
        return( makeComparison(compP, pos, functionP->op, operandsP, count) );
    case CHAR_FAIL:
        return( makeBinary(compP, pos, OP_EQL, operandsP, makeConstant(compP, pos, 0)) );
    default:
        return( makeLibraryCall(compP, pos, functionP->libraryP, operandsP) );
    }
}

// Parses a character function after its name.
Node *
parseCharFunction(Compiler *compP, const Symbol *symbolP, SourcePos pos)
{
const CharFunction *functionP;
Node *operandsP;
int count;
bool isGood;

    functionP = symbolP->charFunctionP;
    if( functionP->code == CHAR_TRANSTABLE )
    {
        return( parseTable(compP, pos) );
    }
    operandsP = parseOperands(compP, &count);
    if( compP->isRecovering )
    {
        return( makeConstant(compP, pos, 0) );
    }
    isGood = (count >= functionP->least) && (!functionP->most || (count <= functionP->most));
    if( !isGood || ((functionP->code == CHAR_COPY) && !(count & 1)) )
    {
        reportError(compP, pos, "'%s' cannot have %d operand%s", symbolP->nameP, count, (count == 1)?"":"s");
        return( makeConstant(compP, pos, 0) );
    }
    if( needsRoutine(functionP->code) && !compP->routineP )
    {
        reportError(compP, pos, "'%s' must be in a routine", symbolP->nameP);
        return( makeConstant(compP, pos, 0) );
    }
    return( makeFunction(compP, pos, functionP, operandsP, count) );
}
