// cwrite.c - writing a module as C.
// This is the only part of the compiler that knows C.
//
// A BLISS value is an int, and operations on its bits are done on c1's __word.
// A cast between the two keeps the bits.
// A cast between int and unsigned converts the number, which changes the bits of a negative
// one.
// Such a cast therefore always goes through __word.

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "bliss.h"
#include "constant.h"
#include "cwrite.h"
#include "lower.h"
#include "machine.h"

#define MAX_TERMS 16                // operands added to one address
#define LINE_WIDTH 100

// The C types an expression can have.
typedef enum CType
{
    C_INT,
    C_WORD,
    C_UNSIGNED,
    C_ANY                           // any type, where C keeps the bits when it converts
} CType;

// How tightly C's operators bind, from the lowest.
typedef enum Level
{
    LEVEL_ANY,
    LEVEL_CONDITION,
    LEVEL_OR_ELSE,
    LEVEL_AND_THEN,
    LEVEL_OR,
    LEVEL_XOR,
    LEVEL_AND,
    LEVEL_EQUAL,
    LEVEL_RELATION,
    LEVEL_SHIFT,
    LEVEL_ADD,
    LEVEL_MULTIPLY,
    LEVEL_UNARY,
    LEVEL_POSTFIX
} Level;

typedef enum Helper
{
    HELPER_SHIFT = 1,
    HELPER_FIELD = 2,
    HELPER_SIGNED_FIELD = 4,
    HELPER_STORE = 8
} Helper;

typedef struct Writer
{
    Compiler *compP;
    Module *moduleP;
    const Routine *routineP;        // the one whose body is written
    FILE *outP;
    int depth;                      // of indentation
    int helpers;                    // the library routines that are called
    int bank;                       // where c1 puts what is written now
    Object **earlyPP;               // data used in an initializer before its definition
    size_t earlyCount;
    size_t earlyCapacity;
} Writer;

// An address taken apart into a segment and what is added to it.
typedef struct Place
{
    Object *objectP;                // or NULL if no segment is named
    int offset;
    const Node *termsPP[MAX_TERMS];
    bool isMinus[MAX_TERMS];
    int count;
} Place;

static void writeValue(Writer *writerP, const Node *nodeP, CType want, Level level);
static void writeTest(Writer *writerP, const Node *nodeP, bool isNegated, Level level);
static void writeAssignment(Writer *writerP, const Node *nodeP);

// Returns true if an operator compares.
static bool
isRelation(Operator op)
{
    return( (op >= OP_EQL) && (op <= OP_GEQU) );
}

// Returns true if an expression's value can only be 0 or 1.
static bool
isFlag(const Node *nodeP)
{
    switch( nodeP->kind )
    {
    case NODE_CONSTANT:
        return( nodeP->value <= 1 );
    case NODE_CONDITION:
        return( isFlag(nodeP->leftP) && isFlag(nodeP->rightP) );
    case NODE_BINARY:
        return( isRelation(nodeP->op) || (((nodeP->op == OP_AND) || (nodeP->op == OP_OR) || (nodeP->op == OP_XOR))
            && isFlag(nodeP->leftP) && isFlag(nodeP->rightP)) );
    default:
        return( false );
    }
}

// Returns the type that an expression has in C before any cast.
static CType
naturalType(const Node *nodeP)
{
    switch( nodeP->kind )
    {
    case NODE_NOT:
        return( naturalType(nodeP->leftP) );
    case NODE_FETCH:
        return( (nodeP->positionP && isConstant(nodeP->positionP) && isConstant(nodeP->sizeP) && !nodeP->isSigned)?
            C_WORD:C_INT );
    case NODE_BINARY:
        switch( nodeP->op )
        {
        case OP_AND:
        case OP_OR:
        case OP_XOR:
            return( isFlag(nodeP)?C_INT:C_WORD );
        case OP_EQV:
            return( C_WORD );
        case OP_SHIFT:
            return( (isConstant(nodeP->rightP) && (signedValue(nodeP->rightP->value) >= 0))?C_WORD:C_INT );
        case OP_ADDU:
        case OP_SUBU:
            return( C_UNSIGNED );
        default:
            return( C_INT );
        }
    default:
        return( C_INT );
    }
}

// Writes a constant of 18 bits in a type.
static void
writeConstant(Writer *writerP, const Node *nodeP, CType want, Level level)
{
int number;

    number = signedValue(nodeP->value);
    if( want == C_WORD )
    {
        fprintf(writerP->outP, (nodeP->value <= 7)?"(__word)%o":"(__word)0%o", nodeP->value);
    }
    else if( want == C_UNSIGNED )
    {
        fprintf(writerP->outP, (nodeP->value <= MAX_SIGNED)?"%uu":"0%o", nodeP->value);
    }
    else if( (nodeP->value & SIGN_BIT) && (!nodeP->isNegative || (number == 0)) )
    {
        // The constant was made as bits, or is minus zero, which has no other form.
        fprintf(writerP->outP, "(int)0%o", nodeP->value);
    }
    else
    {
        fprintf(writerP->outP, ((number < 0) && (level > LEVEL_ADD))?"(%d)":"%d", number);
    }
}

// Adds the terms of an expression to a place, or subtracts them if isMinus is set.
// Returns false if the place has no room for a term.
static bool
addTerms(Place *placeP, const Node *nodeP, bool isMinus)
{
    if( (nodeP->kind == NODE_NAME) && !isMinus && !placeP->objectP )
    {
        placeP->objectP = nodeP->objectP;
        placeP->offset += nodeP->offset;
        return( true );
    }
    if( (nodeP->kind == NODE_BINARY) && ((nodeP->op == OP_ADD) || (nodeP->op == OP_SUB)) )
    {
        return( addTerms(placeP, nodeP->leftP, isMinus)
            && addTerms(placeP, nodeP->rightP, isMinus != (nodeP->op == OP_SUB)) );
    }
    if( isConstant(nodeP) )
    {
        placeP->offset += isMinus?-signedValue(nodeP->value):signedValue(nodeP->value);
        return( true );
    }
    if( placeP->count == MAX_TERMS )
    {
        return( false );
    }
    placeP->termsPP[placeP->count] = nodeP;
    placeP->isMinus[placeP->count++] = isMinus;
    return( true );
}

// Takes an address apart.
// Returns false if no data segment is named in it.
static bool
findPlace(const Node *nodeP, Place *placeP)
{
    memset(placeP, 0, sizeof(Place));
    return( addTerms(placeP, nodeP, false) && placeP->objectP && !placeP->objectP->isRoutine );
}

// Returns true if a segment is a plain variable in C.
static bool
isScalar(const Object *objectP)
{
    return( isLocalStorage(objectP) && (objectP->words == 1) );
}

// Writes an object's name, and notes that it is used.
static void
writeName(Writer *writerP, Object *objectP)
{
    objectP->isUsed = true;
    fprintf(writerP->outP, "%s", objectP->cNameP);
}

// Writes the index of a place, its terms and its offset.
static void
writeIndex(Writer *writerP, const Place *placeP)
{
int i;
bool isFirst;

    isFirst = true;
    // A term that is subtracted cannot be the first.
    for( i = 0; i < placeP->count; i++ )
    {
        if( !placeP->isMinus[i] )
        {
            fprintf(writerP->outP, "%s", isFirst?"":" + ");
            writeValue(writerP, placeP->termsPP[i], C_INT, isFirst?LEVEL_ADD:LEVEL_MULTIPLY);
            isFirst = false;
        }
    }
    if( isFirst )
    {
        fprintf(writerP->outP, "%d", placeP->offset);
    }
    else if( placeP->offset )
    {
        fprintf(writerP->outP, (placeP->offset < 0)?" - %d":" + %d", abs(placeP->offset));
    }
    for( i = 0; i < placeP->count; i++ )
    {
        if( placeP->isMinus[i] )
        {
            fprintf(writerP->outP, " - ");
            writeValue(writerP, placeP->termsPP[i], C_INT, LEVEL_MULTIPLY);
        }
    }
}

// Writes the word at a place in a segment.
static void
writeElement(Writer *writerP, const Place *placeP)
{
Object *objectP;

    objectP = placeP->objectP;
    if( isScalar(objectP) && !placeP->count && !placeP->offset )
    {
        writeName(writerP, objectP);
        return;
    }
    if( isScalar(objectP) )
    {
        fprintf(writerP->outP, "(&");
        writeName(writerP, objectP);
        fprintf(writerP->outP, ")");
    }
    else if( (objectP->tableKind != TABLE_WORDS) && (objectP->moduleP == writerP->moduleP) )
    {
        fprintf(writerP->outP, (objectP->tableKind == TABLE_MIXED)?"((int *)&":"((int *)");
        writeName(writerP, objectP);
        fprintf(writerP->outP, ")");
    }
    else
    {
        writeName(writerP, objectP);
    }
    fprintf(writerP->outP, "[");
    writeIndex(writerP, placeP);
    fprintf(writerP->outP, "]");
}

// Writes the word at an address.
// An address that names no segment is made a pointer.
static void
writeWord(Writer *writerP, const Node *addressP)
{
Place place;

    if( findPlace(addressP, &place) )
    {
        writeElement(writerP, &place);
        return;
    }
    if( (addressP->kind == NODE_BINARY) && (addressP->op == OP_ADD) )
    {
        fprintf(writerP->outP, "((int *)");
        writeValue(writerP, addressP->leftP, C_INT, LEVEL_UNARY);
        fprintf(writerP->outP, ")[");
        writeValue(writerP, addressP->rightP, C_INT, LEVEL_ANY);
        fprintf(writerP->outP, "]");
        return;
    }
    fprintf(writerP->outP, "*(int *)");
    writeValue(writerP, addressP, C_INT, LEVEL_UNARY);
}

// Writes a character pointer as a char *, without its offset in characters.
static void
writePointer(Writer *writerP, const Node *nodeP)
{
Place place;

    if( findPlace(nodeP->leftP, &place) )
    {
        fprintf(writerP->outP, "(char *)&");
        writeElement(writerP, &place);
        return;
    }
    fprintf(writerP->outP, "(char *)(int *)");
    writeValue(writerP, nodeP->leftP, C_INT, LEVEL_UNARY);
}

// Returns true if the character at a pointer is written with an index.
static bool
hasCharIndex(const Node *pointerP)
{
    return( ((pointerP->kind == NODE_POINTER) && pointerP->offset)
        || ((pointerP->kind == NODE_BINARY) && (pointerP->op == OP_ADD)) );
}

// Writes the character that a character pointer points to.
static void
writeChar(Writer *writerP, const Node *pointerP)
{
const Node *baseP;

    baseP = (pointerP->kind == NODE_BINARY)?pointerP->leftP:pointerP;
    fprintf(writerP->outP, hasCharIndex(pointerP)?"(":"*");
    if( (baseP->kind == NODE_POINTER) && ((baseP == pointerP) || (hasCharIndex(pointerP) && !baseP->offset)) )
    {
        writePointer(writerP, baseP);
    }
    else
    {
        fprintf(writerP->outP, "(char *)");
        writeValue(writerP, hasCharIndex(pointerP)?baseP:pointerP, C_INT, LEVEL_UNARY);
    }
    if( !hasCharIndex(pointerP) )
    {
        return;
    }
    fprintf(writerP->outP, ")[");
    if( baseP == pointerP )
    {
        fprintf(writerP->outP, "%d", pointerP->offset);
    }
    else
    {
        writeValue(writerP, pointerP->rightP, C_INT, LEVEL_ANY);
    }
    fprintf(writerP->outP, "]");
}

// Writes the word or the character that a fetch reads or an assignment stores.
static void
writeTarget(Writer *writerP, const Node *nodeP)
{
    if( nodeP->isChar )
    {
        writeChar(writerP, nodeP->leftP);
    }
    else
    {
        writeWord(writerP, nodeP->leftP);
    }
}

// Returns the operator that holds when this comparison does not.
static Operator
oppositeOperator(Operator op)
{
static const Operator opposites[] =
{
    OP_NEQ, OP_EQL, OP_GEQ, OP_GTR, OP_LEQ, OP_LSS, OP_GEQU, OP_GTRU, OP_LEQU, OP_LSSU
};

    return( opposites[op - OP_EQL] );
}

// Writes a comparison.
static void
writeRelation(Writer *writerP, const Node *nodeP, Operator op)
{
static const char *const texts[] = { "==", "!=", "<", "<=", ">", ">=", "<", "<=", ">", ">=" };
CType type;

    type = (op >= OP_LSSU)?C_UNSIGNED:C_INT;
    if( (op == OP_EQL) || (op == OP_NEQ) )
    {
        // Two ints are also equal if one is 0 and the other is minus zero.
        type = C_WORD;
        if( ((isConstant(nodeP->rightP) && signedValue(nodeP->rightP->value))
            || (isConstant(nodeP->leftP) && signedValue(nodeP->leftP->value)))
            && (naturalType(nodeP->leftP) != C_WORD) && (naturalType(nodeP->rightP) != C_WORD) )
        {
            type = C_INT;
        }
    }
    writeValue(writerP, nodeP->leftP, type, LEVEL_SHIFT);
    fprintf(writerP->outP, " %s ", texts[op - OP_EQL]);
    if( (type == C_WORD) && isConstant(nodeP->rightP) && (nodeP->rightP->value == 0) )
    {
        fprintf(writerP->outP, "0");
        return;
    }
    writeValue(writerP, nodeP->rightP, type, LEVEL_SHIFT);
}

// Writes an operand of an operator on bits.
// The operand is in parentheses unless its operator is the same.
static void
writeBits(Writer *writerP, const Node *nodeP, Operator op, CType type)
{
bool isSame;

    isSame = (nodeP->kind == NODE_BINARY) && (nodeP->op == op) && (op != OP_EQV) && (naturalType(nodeP) == type);
    writeValue(writerP, nodeP, type, isSame?LEVEL_ANY:LEVEL_UNARY);
}

// Writes a shift.
static void
writeShift(Writer *writerP, const Node *nodeP)
{
int count;

    if( !isConstant(nodeP->rightP) )
    {
        writerP->helpers |= HELPER_SHIFT;
        fprintf(writerP->outP, "BlShift(");
        writeValue(writerP, nodeP->leftP, C_INT, LEVEL_ANY);
        fprintf(writerP->outP, ", ");
        writeValue(writerP, nodeP->rightP, C_INT, LEVEL_ANY);
        fprintf(writerP->outP, ")");
        return;
    }
    count = signedValue(nodeP->rightP->value);
    writeValue(writerP, nodeP->leftP, (count >= 0)?C_WORD:C_INT, LEVEL_UNARY);
    if( count < -(BITS_PER_VALUE - 1) )
    {
        count = -(BITS_PER_VALUE - 1);
    }
    fprintf(writerP->outP, (count >= 0)?" << %d":" >> %d", (count >= BITS_PER_VALUE)?BITS_PER_VALUE:abs(count));
}

// Writes an operator with two operands.
static void
writeBinary(Writer *writerP, const Node *nodeP)
{
CType type;

    switch( nodeP->op )
    {
    case OP_ADD:
    case OP_SUB:
        writeValue(writerP, nodeP->leftP, C_INT, LEVEL_ADD);
        fprintf(writerP->outP, (nodeP->op == OP_ADD)?" + ":" - ");
        writeValue(writerP, nodeP->rightP, C_INT, LEVEL_MULTIPLY);
        break;
    case OP_ADDU:
    case OP_SUBU:
        writeValue(writerP, nodeP->leftP, C_UNSIGNED, LEVEL_ADD);
        fprintf(writerP->outP, (nodeP->op == OP_ADDU)?" + ":" - ");
        writeValue(writerP, nodeP->rightP, C_UNSIGNED, LEVEL_MULTIPLY);
        break;
    case OP_MUL:
    case OP_DIV:
    case OP_MOD:
        writeValue(writerP, nodeP->leftP, C_INT, LEVEL_UNARY);
        fprintf(writerP->outP, (nodeP->op == OP_MUL)?" * ":((nodeP->op == OP_DIV)?" / ":" %% "));
        writeValue(writerP, nodeP->rightP, C_INT, LEVEL_UNARY);
        break;
    case OP_SHIFT:
        writeShift(writerP, nodeP);
        break;
    case OP_AND:
    case OP_OR:
    case OP_XOR:
        type = isFlag(nodeP)?C_INT:C_WORD;
        writeBits(writerP, nodeP->leftP, nodeP->op, type);
        fprintf(writerP->outP, (nodeP->op == OP_AND)?" & ":((nodeP->op == OP_OR)?" | ":" ^ "));
        writeBits(writerP, nodeP->rightP, nodeP->op, type);
        break;
    case OP_EQV:
        fprintf(writerP->outP, "~(");
        writeBits(writerP, nodeP->leftP, nodeP->op, C_WORD);
        fprintf(writerP->outP, " ^ ");
        writeBits(writerP, nodeP->rightP, nodeP->op, C_WORD);
        fprintf(writerP->outP, ")");
        break;
    default:
        writeRelation(writerP, nodeP, nodeP->op);
        break;
    }
}

// Returns how tightly an operator binds as it is written.
static Level
binaryLevel(const Node *nodeP)
{
    switch( nodeP->op )
    {
    case OP_ADD:
    case OP_SUB:
    case OP_ADDU:
    case OP_SUBU:
        return( LEVEL_ADD );
    case OP_MUL:
    case OP_DIV:
    case OP_MOD:
        return( LEVEL_MULTIPLY );
    case OP_SHIFT:
        return( isConstant(nodeP->rightP)?LEVEL_SHIFT:LEVEL_POSTFIX );
    case OP_AND:
        return( LEVEL_AND );
    case OP_OR:
        return( LEVEL_OR );
    case OP_XOR:
        return( LEVEL_XOR );
    case OP_EQV:
        return( LEVEL_UNARY );
    case OP_EQL:
    case OP_NEQ:
        return( LEVEL_EQUAL );
    default:
        return( LEVEL_RELATION );
    }
}

// Writes a call.
static void
writeCall(Writer *writerP, const Node *nodeP)
{
const Node *actualP;

    if( (nodeP->leftP->kind == NODE_NAME) && nodeP->leftP->objectP->isRoutine && !nodeP->leftP->offset )
    {
        writeName(writerP, nodeP->leftP->objectP);
    }
    else
    {
        fprintf(writerP->outP, nodeP->isNoValue?"((void (*)())":"((int (*)())");
        writeValue(writerP, nodeP->leftP, C_INT, LEVEL_UNARY);
        fprintf(writerP->outP, ")");
    }
    fprintf(writerP->outP, "(");
    for( actualP = nodeP->listP; actualP; actualP = actualP->nextP )
    {
        writeValue(writerP, actualP, C_INT, LEVEL_CONDITION);
        fprintf(writerP->outP, "%s", actualP->nextP?", ":"");
    }
    fprintf(writerP->outP, ")");
}

// Returns the mask of the low bits that a field of this size has.
static int
lowMask(int size)
{
    return( (1 << size) - 1 );
}

// Writes the fetch of a field.
static void
writeField(Writer *writerP, const Node *nodeP)
{
int position;
int size;

    if( !isConstant(nodeP->positionP) || !isConstant(nodeP->sizeP) )
    {
        writerP->helpers |= nodeP->isSigned?HELPER_SIGNED_FIELD:HELPER_FIELD;
        fprintf(writerP->outP, nodeP->isSigned?"BlSignedField(":"BlField(");
        writeWord(writerP, nodeP->leftP);
        fprintf(writerP->outP, ", ");
        writeValue(writerP, nodeP->positionP, C_INT, LEVEL_CONDITION);
        fprintf(writerP->outP, ", ");
        writeValue(writerP, nodeP->sizeP, C_INT, LEVEL_CONDITION);
        fprintf(writerP->outP, ")");
        return;
    }
    position = nodeP->positionP->value;
    size = nodeP->sizeP->value;
    if( nodeP->isSigned )
    {
        if( (position + size) == BITS_PER_VALUE )
        {
            // The field's sign is the word's sign.
            writeWord(writerP, nodeP->leftP);
            fprintf(writerP->outP, " >> %d", position);
            return;
        }
        fprintf(writerP->outP, "(int)((__word)");
        writeWord(writerP, nodeP->leftP);
        fprintf(writerP->outP, " << %d) >> %d", (BITS_PER_VALUE - position) - size, BITS_PER_VALUE - size);
        return;
    }
    if( (position + size) == BITS_PER_VALUE )
    {
        fprintf(writerP->outP, "(__word)");
        writeWord(writerP, nodeP->leftP);
        fprintf(writerP->outP, " >> %d", position);
        return;
    }
    fprintf(writerP->outP, position?"((__word)":"(__word)");
    writeWord(writerP, nodeP->leftP);
    if( position )
    {
        fprintf(writerP->outP, " >> %d)", position);
    }
    fprintf(writerP->outP, " & (__word)0%o", lowMask(size));
}

// Returns how tightly the fetch of a word or field binds as it is written.
static Level
fetchLevel(const Node *nodeP)
{
Place place;

    if( nodeP->isChar )
    {
        return( hasCharIndex(nodeP->leftP)?LEVEL_POSTFIX:LEVEL_UNARY );
    }
    if( !nodeP->positionP )
    {
        return( (findPlace(nodeP->leftP, &place) || ((nodeP->leftP->kind == NODE_BINARY)
            && (nodeP->leftP->op == OP_ADD)))?LEVEL_POSTFIX:LEVEL_UNARY );
    }
    if( !isConstant(nodeP->positionP) || !isConstant(nodeP->sizeP) )
    {
        return( LEVEL_POSTFIX );
    }
    return( (nodeP->isSigned || ((nodeP->positionP->value + nodeP->sizeP->value) == BITS_PER_VALUE))?LEVEL_SHIFT:
        LEVEL_AND );
}

// Returns how tightly an expression binds as it is written.
static Level
valueLevel(const Node *nodeP)
{
Place place;

    switch( nodeP->kind )
    {
    case NODE_FETCH:
        return( fetchLevel(nodeP) );
    case NODE_NAME:
    case NODE_POINTER:
        return( LEVEL_UNARY );
    case NODE_NEGATE:
    case NODE_NOT:
    case NODE_ASSIGN:
        return( LEVEL_UNARY );
    case NODE_SIGN:
        return( LEVEL_ADD );
    case NODE_ABS:
    case NODE_EXTREME:
        return( LEVEL_CONDITION );
    case NODE_CONDITION:
        return( LEVEL_CONDITION );
    case NODE_BINARY:
        if( ((nodeP->op == OP_ADD) || (nodeP->op == OP_SUB)) && findPlace(nodeP, &place) )
        {
            return( LEVEL_UNARY );
        }
        return( binaryLevel(nodeP) );
    default:
        return( LEVEL_POSTFIX );
    }
}

// Writes an expression in its natural type, with no cast and no parentheses.
static void
writePlain(Writer *writerP, const Node *nodeP)
{
Place place;

    switch( nodeP->kind )
    {
    case NODE_NAME:
        if( nodeP->objectP->isRoutine )
        {
            fprintf(writerP->outP, "(int)");
            writeName(writerP, nodeP->objectP);
            break;
        }
        findPlace(nodeP, &place);
        fprintf(writerP->outP, "(int)&");
        writeElement(writerP, &place);
        break;
    case NODE_FETCH:
        if( nodeP->positionP )
        {
            writeField(writerP, nodeP);
        }
        else
        {
            writeTarget(writerP, nodeP);
        }
        break;
    case NODE_POINTER:
        fprintf(writerP->outP, nodeP->offset?"(int)(":"(int)");
        writePointer(writerP, nodeP);
        if( nodeP->offset )
        {
            fprintf(writerP->outP, (nodeP->offset < 0)?" - %d)":" + %d)", abs(nodeP->offset));
        }
        break;
    case NODE_NEGATE:
        fprintf(writerP->outP, "-");
        writeValue(writerP, nodeP->leftP, C_INT, LEVEL_POSTFIX);
        break;
    case NODE_NOT:
        fprintf(writerP->outP, "~");
        writeValue(writerP, nodeP->leftP, naturalType(nodeP->leftP), LEVEL_UNARY);
        break;
    case NODE_ABS:
        writeValue(writerP, nodeP->leftP, C_INT, LEVEL_SHIFT);
        fprintf(writerP->outP, " < 0 ? -");
        writeValue(writerP, nodeP->leftP, C_INT, LEVEL_POSTFIX);
        fprintf(writerP->outP, " : ");
        writeValue(writerP, nodeP->leftP, C_INT, LEVEL_CONDITION);
        break;
    case NODE_SIGN:
        fprintf(writerP->outP, "(");
        writeValue(writerP, nodeP->leftP, C_INT, LEVEL_SHIFT);
        fprintf(writerP->outP, " > 0) - (");
        writeValue(writerP, nodeP->leftP, C_INT, LEVEL_SHIFT);
        fprintf(writerP->outP, " < 0)");
        break;
    case NODE_EXTREME:
        writeRelation(writerP, nodeP, nodeP->op);
        fprintf(writerP->outP, " ? ");
        writeValue(writerP, nodeP->leftP, C_INT, LEVEL_OR_ELSE);
        fprintf(writerP->outP, " : ");
        writeValue(writerP, nodeP->rightP, C_INT, LEVEL_CONDITION);
        break;
    case NODE_CONDITION:
        writeTest(writerP, nodeP->testP, false, LEVEL_OR_ELSE);
        fprintf(writerP->outP, " ? ");
        writeValue(writerP, nodeP->leftP, C_INT, LEVEL_OR_ELSE);
        fprintf(writerP->outP, " : ");
        writeValue(writerP, nodeP->rightP, C_INT, LEVEL_CONDITION);
        break;
    case NODE_BINARY:
        if( ((nodeP->op == OP_ADD) || (nodeP->op == OP_SUB)) && findPlace(nodeP, &place) )
        {
            fprintf(writerP->outP, "(int)&");
            writeElement(writerP, &place);
            break;
        }
        writeBinary(writerP, nodeP);
        break;
    case NODE_CALL:
        writeCall(writerP, nodeP);
        break;
    case NODE_ASSIGN:
        // Only an assignment that adds 1 is left in an expression.
        writeAssignment(writerP, nodeP);
        break;
    default:
        break;
    }
}

// Writes an expression in the type and at the level that its context needs.
static void
writeValue(Writer *writerP, const Node *nodeP, CType want, Level level)
{
CType type;
Level itsLevel;
const char *castP;

    if( isConstant(nodeP) )
    {
        writeConstant(writerP, nodeP, want, level);
        return;
    }
    type = naturalType(nodeP);
    castP = "";
    if( (want == C_INT) && (type != C_INT) )
    {
        castP = (type == C_UNSIGNED)?"(int)(__word)":"(int)";
    }
    else if( (want == C_WORD) && (type != C_WORD) )
    {
        castP = "(__word)";
    }
    else if( (want == C_UNSIGNED) && (type != C_UNSIGNED) )
    {
        castP = (type == C_INT)?"(unsigned)(__word)":"(unsigned)";
    }
    fprintf(writerP->outP, "%s", castP);
    level = *castP?LEVEL_UNARY:level;
    itsLevel = valueLevel(nodeP);
    if( itsLevel < level )
    {
        fprintf(writerP->outP, "(");
    }
    writePlain(writerP, nodeP);
    if( itsLevel < level )
    {
        fprintf(writerP->outP, ")");
    }
}

// Writes the test of an expression's low bit.
static void
writeLowBit(Writer *writerP, const Node *nodeP, bool isNegated, Level level)
{
const Node *positionP;
CType type;
int bit;
bool hasParentheses;

    hasParentheses = isNegated || (level > LEVEL_AND_THEN);
    fprintf(writerP->outP, "%s%s", isNegated?"!":"", hasParentheses?"(":"");
    positionP = nodeP->positionP;
    bit = 1;
    if( (nodeP->kind == NODE_FETCH) && positionP && isConstant(positionP) && isConstant(nodeP->sizeP) )
    {
        // The word's bit is tested where it is.
        bit = 1 << positionP->value;
        fprintf(writerP->outP, "(__word)");
        writeWord(writerP, nodeP->leftP);
        type = C_WORD;
    }
    else
    {
        type = naturalType(nodeP);
        writeValue(writerP, nodeP, type, LEVEL_UNARY);
    }
    fprintf(writerP->outP, (type == C_WORD)?" & (__word)%s%o":" & %s%o", (bit > 7)?"0":"", bit);
    fprintf(writerP->outP, "%s", hasParentheses?")":"");
}

// Writes a test of an expression, or of its opposite.
static void
writeTest(Writer *writerP, const Node *nodeP, bool isNegated, Level level)
{
Level itsLevel;
Operator op;

    if( isConstant(nodeP) )
    {
        fprintf(writerP->outP, "%d", (nodeP->value & 1) != isNegated);
        return;
    }
    if( nodeP->kind == NODE_NOT )
    {
        writeTest(writerP, nodeP->leftP, !isNegated, level);
        return;
    }
    if( (nodeP->kind == NODE_CONDITION) && isConstant(nodeP->leftP) && isConstant(nodeP->rightP)
        && (nodeP->leftP->value == 1) && (nodeP->rightP->value == 0) )
    {
        writeTest(writerP, nodeP->testP, isNegated, level);
        return;
    }
    if( (nodeP->kind != NODE_BINARY)
        || ((nodeP->op != OP_AND) && (nodeP->op != OP_OR) && !isRelation(nodeP->op)) )
    {
        writeLowBit(writerP, nodeP, isNegated, level);
        return;
    }
    op = nodeP->op;
    if( isRelation(op) )
    {
        op = isNegated?oppositeOperator(op):op;
        itsLevel = ((op == OP_EQL) || (op == OP_NEQ))?LEVEL_EQUAL:LEVEL_RELATION;
        fprintf(writerP->outP, "%s", (itsLevel < level)?"(":"");
        writeRelation(writerP, nodeP, op);
        fprintf(writerP->outP, "%s", (itsLevel < level)?")":"");
        return;
    }
    // The opposite of AND is OR of the opposites.
    op = isNegated?((op == OP_AND)?OP_OR:OP_AND):op;
    itsLevel = (op == OP_AND)?LEVEL_AND_THEN:LEVEL_OR_ELSE;
    // The parentheses around an AND in an OR are only for clarity.
    if( (itsLevel < level) || ((itsLevel == LEVEL_AND_THEN) && (level == LEVEL_AND_THEN)) )
    {
        fprintf(writerP->outP, "(");
        writeTest(writerP, nodeP, isNegated, LEVEL_ANY);
        fprintf(writerP->outP, ")");
        return;
    }
    writeTest(writerP, nodeP->leftP, isNegated, LEVEL_AND_THEN);
    fprintf(writerP->outP, (op == OP_AND)?" && ":" || ");
    writeTest(writerP, nodeP->rightP, isNegated, LEVEL_AND_THEN);
}

// Writes the start of a line.
static void
startLine(Writer *writerP)
{
    fprintf(writerP->outP, "%*s", writerP->depth * 4, "");
}

// Writes a comment of one line.
// A backslash at the end of the text would continue the C comment on the next line, so a
// period follows it.
static void
writeComment(Writer *writerP, const char *textP)
{
size_t length;

    fprintf(writerP->outP, "// ");
    length = strlen(textP);
    for( ; *textP; textP++ )
    {
        fputc(isprint((unsigned char)*textP)?*textP:'?', writerP->outP);
    }
    fprintf(writerP->outP, "%s\n", (length && (textP[-1] == '\\'))?".":"");
}

// Writes the word that an assignment to one of its fields leaves.
static void
writeStored(Writer *writerP, const Node *nodeP, int position, int size)
{
int mask;
int bits;

    mask = lowMask(size) << position;
    fprintf(writerP->outP, "((__word)");
    writeWord(writerP, nodeP->leftP);
    fprintf(writerP->outP, " & (__word)0%o)", WORD_MASK & ~mask);
    if( isConstant(nodeP->rightP) )
    {
        bits = (int)((unsigned int)nodeP->rightP->value << position) & mask;
        if( bits )
        {
            fprintf(writerP->outP, " | (__word)0%o", bits);
        }
        return;
    }
    fprintf(writerP->outP, " | (");
    if( (position + size) < BITS_PER_VALUE )
    {
        fprintf(writerP->outP, position?"(":"");
        writeValue(writerP, nodeP->rightP, C_WORD, LEVEL_UNARY);
        fprintf(writerP->outP, " & (__word)0%o", lowMask(size));
        fprintf(writerP->outP, position?")":"");
    }
    else
    {
        writeValue(writerP, nodeP->rightP, C_WORD, LEVEL_UNARY);
    }
    if( position )
    {
        fprintf(writerP->outP, " << %d", position);
    }
    fprintf(writerP->outP, ")");
}

// Writes an assignment with no semicolon.
// c1 writes idx for ++, and four words for the addition of 1.
static void
writeAssignment(Writer *writerP, const Node *nodeP)
{
CType type;

    if( isIncrement(nodeP) )
    {
        fprintf(writerP->outP, "++");
        writeTarget(writerP, nodeP);
        return;
    }
    if( nodeP->positionP && (!isConstant(nodeP->positionP) || !isConstant(nodeP->sizeP)) )
    {
        writerP->helpers |= HELPER_STORE;
        fprintf(writerP->outP, "BlStore(&");
        writeWord(writerP, nodeP->leftP);
        fprintf(writerP->outP, ", ");
        writeValue(writerP, nodeP->positionP, C_INT, LEVEL_CONDITION);
        fprintf(writerP->outP, ", ");
        writeValue(writerP, nodeP->sizeP, C_INT, LEVEL_CONDITION);
        fprintf(writerP->outP, ", ");
        writeValue(writerP, nodeP->rightP, C_INT, LEVEL_CONDITION);
        fprintf(writerP->outP, ")");
        return;
    }
    writeTarget(writerP, nodeP);
    fprintf(writerP->outP, " = ");
    if( nodeP->positionP )
    {
        writeStored(writerP, nodeP, nodeP->positionP->value, nodeP->sizeP->value);
        return;
    }
    type = naturalType(nodeP->rightP);
    writeValue(writerP, nodeP->rightP, (type == C_UNSIGNED)?C_INT:C_ANY, LEVEL_ANY);
}

static void writeStatements(Writer *writerP, const Stmt *stmtP);

// Writes statements between braces.
static void
writeBody(Writer *writerP, const Stmt *stmtP)
{
    startLine(writerP);
    fprintf(writerP->outP, "{\n");
    writerP->depth++;
    writeStatements(writerP, stmtP);
    writerP->depth--;
    startLine(writerP);
    fprintf(writerP->outP, "}\n");
}

// Writes an IF.
// An IF that is alone in the ELSE of another is written as an else if.
static void
writeIf(Writer *writerP, const Stmt *stmtP)
{
    startLine(writerP);
    fprintf(writerP->outP, "if( ");
    writeTest(writerP, stmtP->nodeP, false, LEVEL_ANY);
    fprintf(writerP->outP, " )\n");
    writeBody(writerP, stmtP->bodyP);
    while( (stmtP = stmtP->elseP) )
    {
        startLine(writerP);
        if( (stmtP->kind != STMT_IF) || stmtP->nextP )
        {
            fprintf(writerP->outP, "else\n");
            writeBody(writerP, stmtP);
            break;
        }
        fprintf(writerP->outP, "else if( ");
        writeTest(writerP, stmtP->nodeP, false, LEVEL_ANY);
        fprintf(writerP->outP, " )\n");
        writeBody(writerP, stmtP->bodyP);
    }
}

// Writes a loop.
static void
writeLoop(Writer *writerP, const Stmt *stmtP)
{
    startLine(writerP);
    if( stmtP->kind == STMT_FOR )
    {
        fprintf(writerP->outP, "for( ");
        if( stmtP->startP )
        {
            writeAssignment(writerP, stmtP->startP);
        }
        fprintf(writerP->outP, "; ");
        if( stmtP->nodeP )
        {
            writeTest(writerP, stmtP->nodeP, false, LEVEL_ANY);
        }
        fprintf(writerP->outP, "; ");
        writeAssignment(writerP, stmtP->stepP);
        fprintf(writerP->outP, " )\n");
        writeBody(writerP, stmtP->bodyP);
        return;
    }
    if( !stmtP->nodeP )
    {
        fprintf(writerP->outP, "for( ;; )\n");
        writeBody(writerP, stmtP->bodyP);
        return;
    }
    if( stmtP->testsLast )
    {
        fprintf(writerP->outP, "do\n");
        writeBody(writerP, stmtP->bodyP);
        startLine(writerP);
    }
    fprintf(writerP->outP, "while( ");
    writeTest(writerP, stmtP->nodeP, false, LEVEL_ANY);
    if( stmtP->testsLast )
    {
        fprintf(writerP->outP, " );\n");
        return;
    }
    fprintf(writerP->outP, " )\n");
    writeBody(writerP, stmtP->bodyP);
}

// Writes a switch.
static void
writeSwitch(Writer *writerP, const Stmt *stmtP)
{
const SwitchCase *caseP;
int i;

    startLine(writerP);
    fprintf(writerP->outP, "switch( ");
    writeValue(writerP, stmtP->nodeP, C_INT, LEVEL_ANY);
    fprintf(writerP->outP, " )\n");
    startLine(writerP);
    fprintf(writerP->outP, "{\n");
    for( caseP = stmtP->casesP; caseP; caseP = caseP->nextP )
    {
        if( !caseP->count && !caseP->isDefault )
        {
            continue;
        }
        for( i = 0; i < caseP->count; i++ )
        {
            startLine(writerP);
            fprintf(writerP->outP, "case %d:\n", caseP->valuesP[i]);
        }
        if( caseP->isDefault )
        {
            startLine(writerP);
            fprintf(writerP->outP, "default:\n");
        }
        writerP->depth++;
        writeStatements(writerP, caseP->bodyP);
        writerP->depth--;
    }
    startLine(writerP);
    fprintf(writerP->outP, "}\n");
}

// Writes a return, with the value of nodeP unless that is NULL.
static void
writeReturn(Writer *writerP, const Node *nodeP)
{
    startLine(writerP);
    fprintf(writerP->outP, nodeP?"return ":"return");
    if( nodeP )
    {
        writeValue(writerP, nodeP, (naturalType(nodeP) == C_INT)?C_ANY:C_INT, LEVEL_ANY);
    }
    fprintf(writerP->outP, ";\n");
}

// Writes am1 in place, and a comment with the BLISS line that it comes from.
// A percent sign in the text is written twice, since c1 takes one for the start of a name.
static void
writeInstructions(Writer *writerP, const Stmt *stmtP)
{
const Am1Part *partP;
const char *textP;
const SourcePos *posP;
bool isHere;

    startLine(writerP);
    fprintf(writerP->outP, "__asm(\"");
    for( partP = stmtP->partsP; partP; partP = partP->nextP )
    {
        for( textP = partP->textP; *textP; textP++ )
        {
            fprintf(writerP->outP, "%s%c", (*textP == '%')?"%":(((*textP == '"') || (*textP == '\\'))?"\\":""), *textP);
        }
        if( partP->nameP )
        {
            fprintf(writerP->outP, "%%");
            writeName(writerP, partP->nameP->objectP);
            if( partP->nameP->offset )
            {
                // Numbers are octal in am1.
                fprintf(writerP->outP, (partP->nameP->offset < 0)?"-%o":"+%o", (unsigned int)abs(partP->nameP->offset));
            }
        }
    }
    fprintf(writerP->outP, "\");    ");
    posP = &stmtP->nodeP->pos;
    isHere = (posP->fileP == writerP->moduleP->pos.fileP) || !posP->fileP;
    writeComment(writerP, arenaPrint(&writerP->compP->arena, "%s%sline %d", isHere?"":posP->fileP->nameP, isHere?"":" ",
        posP->line));
}

// Returns true if the handler of an ENABLE gives no value, so that another function is written
// for the library to call.
static bool
needsHandler(const Node *enableP)
{
    return( enableP->leftP->objectP->isNoValue );
}

// Writes the statements that establish a handler.
// The setjmp is in the routine itself, since an unwind returns to it.
static void
writeEnable(Writer *writerP, const Stmt *stmtP)
{
const Object *routineP;
FILE *outP;

    outP = writerP->outP;
    routineP = writerP->routineP->objectP;
    startLine(writerP);
    fprintf(outP, "FRAME.outerP = gBlFrameP;\n");
    startLine(writerP);
    fprintf(outP, "FRAME.handlerP = ");
    if( needsHandler(stmtP->nodeP) )
    {
        fprintf(outP, "H_%s", routineP->cNameP);
    }
    else
    {
        writeName(writerP, stmtP->nodeP->leftP->objectP);
    }
    fprintf(outP, ";\n");
    startLine(writerP);
    fprintf(outP, (stmtP->objectP->words == 1)?"FRAME.enableP = &":"FRAME.enableP = ");
    writeName(writerP, stmtP->objectP);
    fprintf(outP, ";\n");
    startLine(writerP);
    fprintf(outP, "if( setjmp(FRAME.back) )\n");
    startLine(writerP);
    fprintf(outP, "{\n");
    writerP->depth++;
    startLine(writerP);
    fprintf(outP, routineP->isNoValue?"return;\n":"return gBlValue;\n");
    writerP->depth--;
    startLine(writerP);
    fprintf(outP, "}\n");
    startLine(writerP);
    fprintf(outP, "gBlFrameP = &FRAME;\n");
}

// Writes the function that the library calls in place of a handler that gives no value.
// c1 matches a call to what it can reach by the type, so this must be an int function.
static void
writeHandler(Writer *writerP, const Routine *routineP)
{
    fprintf(writerP->outP, "\nstatic int\nH_%s(signal, mechanism, enable)\nint signal;\nint mechanism;\nint enable;\n{\n    ",
        routineP->objectP->cNameP);
    writeName(writerP, routineP->enableP->leftP->objectP);
    fprintf(writerP->outP, "(signal, mechanism, enable);\n    return 0;\n}\n");
}

// Writes a list of statements.
static void
writeStatements(Writer *writerP, const Stmt *stmtP)
{
    for( ; stmtP; stmtP = stmtP->nextP )
    {
        switch( stmtP->kind )
        {
        case STMT_EVALUATE:
            startLine(writerP);
            writeCall(writerP, stmtP->nodeP);
            fprintf(writerP->outP, ";\n");
            break;
        case STMT_ASSIGN:
            startLine(writerP);
            writeAssignment(writerP, stmtP->nodeP);
            fprintf(writerP->outP, ";\n");
            break;
        case STMT_IF:
            writeIf(writerP, stmtP);
            break;
        case STMT_FOR:
        case STMT_LOOP:
            writeLoop(writerP, stmtP);
            break;
        case STMT_SWITCH:
            writeSwitch(writerP, stmtP);
            break;
        case STMT_BREAK:
            startLine(writerP);
            fprintf(writerP->outP, "break;\n");
            break;
        case STMT_GOTO:
            startLine(writerP);
            fprintf(writerP->outP, "goto L%d;\n", stmtP->number);
            break;
        case STMT_LABEL:
            startLine(writerP);
            fprintf(writerP->outP, "L%d: ;\n", stmtP->number);
            break;
        case STMT_RETURN:
            writeReturn(writerP, stmtP->nodeP);
            break;
        case STMT_COMMENT:
            startLine(writerP);
            writeComment(writerP, stmtP->textP);
            break;
        case STMT_ENABLE:
            writeEnable(writerP, stmtP);
            break;
        case STMT_DISABLE:
            startLine(writerP);
            fprintf(writerP->outP, "gBlFrameP = FRAME.outerP;\n");
            break;
        case STMT_INSTRUCTIONS:
            writeInstructions(writerP, stmtP);
            break;
        }
    }
}

// Begins writing to memory instead of the file.
static FILE *
holdOutput(Writer *writerP, char **textPP, size_t *lengthP)
{
FILE *outerP;

    outerP = writerP->outP;
    if( !(writerP->outP = open_memstream(textPP, lengthP)) )
    {
        fprintf(stderr, "bliss: fatal: out of memory\n");
        exit(2);
    }
    return( outerP );
}

// Writes to the file again.
static void
resumeOutput(Writer *writerP, FILE *outerP)
{
    fclose(writerP->outP);
    writerP->outP = outerP;
}

// Writes a routine's locals that its body uses.
static void
writeLocals(Writer *writerP, const Routine *routineP)
{
const Object *objectP;
bool isAny;

    isAny = (routineP->enableP != NULL);
    fprintf(writerP->outP, "%s", isAny?"BlFrame FRAME;\n":"");
    for( objectP = routineP->localsP; objectP; objectP = objectP->nextP )
    {
        if( !objectP->isUsed )
        {
            continue;
        }
        isAny = true;
        fprintf(writerP->outP, "%sint %s", objectP->isVolatile?"volatile ":"", objectP->cNameP);
        if( objectP->words != 1 )
        {
            fprintf(writerP->outP, "[%d]", objectP->words);
        }
        fprintf(writerP->outP, ";\n");
    }
    fprintf(writerP->outP, "%s", isAny?"\n":"");
}

// Writes the type and storage of a routine or of data.
static void
writeStorage(Writer *writerP, const Object *objectP)
{
    if( (objectP->storage != STORE_GLOBAL) && !objectP->isExposed )
    {
        fprintf(writerP->outP, "static ");
    }
    if( objectP->isRoutine )
    {
        fprintf(writerP->outP, objectP->isNoValue?"void":"int");
    }
    else if( objectP->isVolatile )
    {
        fprintf(writerP->outP, "volatile ");
    }
}

// Writes the pragma that puts what follows in a program section's bank, if c1 would put it in
// another.
static void
writeBank(Writer *writerP, const Psect *psectP)
{
int bank;

    bank = psectP?psectP->bank:ANY_BANK;
    if( bank == writerP->bank )
    {
        return;
    }
    writerP->bank = bank;
    if( bank == ANY_BANK )
    {
        fprintf(writerP->outP, "\n#pragma bank(auto)\n");
    }
    else
    {
        fprintf(writerP->outP, "\n#pragma bank(%d)\n", bank);
    }
}

// Writes a routine.
static void
writeRoutine(Writer *writerP, const Routine *routineP)
{
Object *objectP;
FILE *outerP;
char *textP;
size_t length;
int i;

    outerP = holdOutput(writerP, &textP, &length);
    writerP->depth = 1;
    writerP->routineP = routineP;
    writeStatements(writerP, routineP->stmtsP);
    writerP->depth = 0;
    resumeOutput(writerP, outerP);
    objectP = routineP->objectP;
    writeBank(writerP, objectP->psectP);
    if( routineP->enableP && needsHandler(routineP->enableP) )
    {
        writeHandler(writerP, routineP);
    }
    fprintf(writerP->outP, "\n// %s, %s line %d\n", objectP->nameP, objectP->pos.fileP->nameP, objectP->pos.line);
    writeStorage(writerP, objectP);
    fprintf(writerP->outP, "\n%s(", objectP->cNameP);
    for( i = 0; i < routineP->formalCount; i++ )
    {
        fprintf(writerP->outP, "%s%s", i?", ":"", routineP->formalsPP[i]->cNameP);
    }
    fprintf(writerP->outP, ")\n");
    for( i = 0; i < routineP->formalCount; i++ )
    {
        fprintf(writerP->outP, "%sint %s;\n", routineP->formalsPP[i]->isVolatile?"volatile ":"",
            routineP->formalsPP[i]->cNameP);
    }
    fprintf(writerP->outP, "{\n");
    writeLocals(writerP, routineP);
    fprintf(writerP->outP, "%s}\n", textP);
    free(textP);
}

// Notes data whose address an initializer needs before its definition.
static void
noteEarly(Writer *writerP, Object *objectP)
{
size_t i;

    if( objectP->isWritten || objectP->isRoutine || (objectP->storage == STORE_EXTERNAL)
        || (objectP->moduleP != writerP->moduleP) )
    {
        return;
    }
    for( i = 0; i < writerP->earlyCount; i++ )
    {
        if( writerP->earlyPP[i] == objectP )
        {
            return;
        }
    }
    writerP->earlyPP = growArray(writerP->earlyPP, &writerP->earlyCapacity, writerP->earlyCount + 1, sizeof(Object *));
    writerP->earlyPP[writerP->earlyCount++] = objectP;
}

// Fills an array with the node of each word of some items.
// Returns the index of the word after them.
static int
flattenItems(const InitItem *itemP, const Node **wordsPP, int at)
{
int i;

    for( ; itemP; itemP = itemP->nextP )
    {
        for( i = 0; i < itemP->count; i++ )
        {
            if( itemP->groupP )
            {
                at = flattenItems(itemP->groupP, wordsPP, at);
            }
            else
            {
                wordsPP[at++] = itemP->valueP;
            }
        }
    }
    return( at );
}

// Returns the kind of table that this word needs, where NULL is a word with no value.
static TableKind
tableKind(const Node *nodeP)
{
    return( nodeP?wordKind(nodeP):TABLE_WORDS );
}

// Writes one word of an initializer in the type that its table has.
static void
writeInitWord(Writer *writerP, const Node *nodeP, TableKind kind)
{
static const char *const casts[] = { "", "(int *)", "(int (*)())", "(char *)" };
Node zero = { 0 };
Place place;

    switch( tableKind(nodeP) )
    {
    case TABLE_ROUTINES:
        fprintf(writerP->outP, "%s", casts[kind]);
        writeName(writerP, nodeP->objectP);
        break;
    case TABLE_ADDRESSES:
        noteEarly(writerP, nodeP->objectP);
        findPlace(nodeP, &place);
        fprintf(writerP->outP, "&");
        writeElement(writerP, &place);
        break;
    case TABLE_POINTERS:
        noteEarly(writerP, nodeP->leftP->objectP);
        writePointer(writerP, nodeP);
        if( nodeP->offset )
        {
            fprintf(writerP->outP, " + %d", nodeP->offset);
        }
        break;
    default:
        fprintf(writerP->outP, "%s", casts[kind]);
        writeConstant(writerP, nodeP?nodeP:&zero, C_INT, (kind == TABLE_WORDS)?LEVEL_ANY:LEVEL_UNARY);
        break;
    }
}

// Writes some words of an initializer between braces, on as many lines as they need.
static void
writeWords(Writer *writerP, const Node **wordsPP, int count, TableKind kind)
{
FILE *outerP;
char *textP;
size_t length;
size_t column;
int i;

    fprintf(writerP->outP, "{\n   ");
    column = 0;
    for( i = 0; i < count; i++ )
    {
        outerP = holdOutput(writerP, &textP, &length);
        writeInitWord(writerP, wordsPP[i], kind);
        resumeOutput(writerP, outerP);
        if( column && ((column + length) > LINE_WIDTH) )
        {
            fprintf(writerP->outP, "\n   ");
            column = 0;
        }
        fprintf(writerP->outP, " %s%s", textP, (i < (count - 1))?",":"");
        column += length + 2;
        free(textP);
    }
    fprintf(writerP->outP, "\n}");
}

// Returns how many words from an index on can be in one array of a structure.
static int
countSame(const Node **wordsPP, int count, int at, TableKind *kindP)
{
TableKind kind;
int i;

    *kindP = TABLE_WORDS;
    for( i = at; i < count; i++ )
    {
        kind = tableKind(wordsPP[i]);
        if( (kind != TABLE_WORDS) && (*kindP != TABLE_WORDS) && (kind != *kindP) )
        {
            break;
        }
        *kindP = (kind == TABLE_WORDS)?*kindP:kind;
    }
    *kindP = (*kindP == TABLE_WORDS)?TABLE_ADDRESSES:*kindP;
    return( i - at );
}

// Writes a structure for a segment that has more than one kind of address.
static void
writeMixed(Writer *writerP, const Object *objectP, const Node **wordsPP)
{
static const char *const members[] =
{
    "", "    int *w%d[%d];\n", "    int (*w%d[%d])();\n", "    char *w%d[%d];\n"
};
TableKind kind;
int at;
int same;

    fprintf(writerP->outP, "struct T_%s\n{\n", objectP->cNameP);
    for( at = 0; at < objectP->words; at += same )
    {
        same = countSame(wordsPP, objectP->words, at, &kind);
        fprintf(writerP->outP, members[kind], at, same);
    }
    fprintf(writerP->outP, "} %s =\n{\n", objectP->cNameP);
    for( at = 0; at < objectP->words; at += same )
    {
        same = countSame(wordsPP, objectP->words, at, &kind);
        writeWords(writerP, wordsPP + at, same, kind);
        fprintf(writerP->outP, "%s\n", ((at + same) < objectP->words)?",":"");
    }
    fprintf(writerP->outP, "};\n");
}

// Writes the type and name of a data segment.
static void
writeDeclarator(Writer *writerP, const Object *objectP)
{
    switch( objectP->tableKind )
    {
    case TABLE_WORDS:
        fprintf(writerP->outP, "int %s[%d]", objectP->cNameP, objectP->words);
        break;
    case TABLE_ADDRESSES:
        fprintf(writerP->outP, "int *%s[%d]", objectP->cNameP, objectP->words);
        break;
    case TABLE_ROUTINES:
        fprintf(writerP->outP, "int (*%s[%d])()", objectP->cNameP, objectP->words);
        break;
    case TABLE_POINTERS:
        fprintf(writerP->outP, "char *%s[%d]", objectP->cNameP, objectP->words);
        break;
    case TABLE_MIXED:
        fprintf(writerP->outP, "struct T_%s %s", objectP->cNameP, objectP->cNameP);
        break;
    }
}

// Writes the definition of a data segment.
static void
writeData(Writer *writerP, Object *objectP)
{
const Node **wordsPP;
int count;

    objectP->isWritten = true;
    wordsPP = arenaAlloc(&writerP->compP->arena, ((size_t)objectP->words + 1) * sizeof(Node *));
    count = flattenItems(objectP->initP, wordsPP, 0);
    while( (count > 0) && isConstant(wordsPP[count - 1]) && (wordsPP[count - 1]->value == 0) )
    {
        count--;
    }
    writeBank(writerP, objectP->psectP);
    writeStorage(writerP, objectP);
    if( objectP->tableKind == TABLE_MIXED )
    {
        writeMixed(writerP, objectP, wordsPP);
        return;
    }
    writeDeclarator(writerP, objectP);
    if( count )
    {
        fprintf(writerP->outP, " =\n");
        writeWords(writerP, wordsPP, count, objectP->tableKind);
    }
    fprintf(writerP->outP, ";\n");
}

// Writes the declaration of data or a routine that another file has.
static void
writeExtern(Writer *writerP, const Object *objectP)
{
    if( objectP->isRoutine )
    {
        fprintf(writerP->outP, "extern %s %s();\n", objectP->isNoValue?"void":"int", objectP->cNameP);
    }
    else
    {
        fprintf(writerP->outP, "extern %sint %s[];\n", objectP->isVolatile?"volatile ":"", objectP->cNameP);
    }
}

// Returns the object that an external name is in C, or NULL if it is a number.
static const Object *
externBase(const Object *objectP)
{
const Node *nameP;

    if( !objectP->aliasP )
    {
        return( objectP );
    }
    nameP = nameInValue(objectP->aliasP);
    return( nameP?nameP->objectP:NULL );
}

// Returns true if a module has a C function with a code from first to last.
static bool
hasMachine(const Module *moduleP, MachineCode first, MachineCode last)
{
const Machine *machineP;

    for( machineP = moduleP->machinesP; machineP; machineP = machineP->nextP )
    {
        if( (machineP->code >= first) && (machineP->code <= last) )
        {
            return( true );
        }
    }
    return( false );
}

// Returns true if a routine of a module has an ENABLE.
static bool
hasEnable(const Module *moduleP)
{
const Routine *routineP;

    for( routineP = moduleP->routinesP; routineP && !routineP->enableP; routineP = routineP->nextP )
    {
    }
    return( routineP != NULL );
}

// Writes the declarations of what other files have.
static void
writeExterns(Writer *writerP)
{
const Object *objectP;
const Object *otherP;
const Object *baseP;
const Object *otherBaseP;

    for( objectP = writerP->moduleP->externalsP; objectP; objectP = objectP->nextExternalP )
    {
        if( objectP->isDefined || isAm1Linkage(objectP->linkageP) )
        {
            continue;
        }
        baseP = externBase(objectP);
        if( !baseP || (objectP->aliasP && (baseP->moduleP == writerP->moduleP)) )
        {
            continue;
        }
        // Two names can be bound to one segment.
        for( otherP = writerP->moduleP->externalsP; otherP != objectP; otherP = otherP->nextExternalP )
        {
            otherBaseP = externBase(otherP);
            if( otherBaseP && (otherBaseP->cNameP == baseP->cNameP) )
            {
                break;
            }
        }
        if( otherP == objectP )
        {
            writeExtern(writerP, baseP);
        }
    }
    fprintf(writerP->outP, "%s%s%s%s", (writerP->helpers & HELPER_SHIFT)?"extern int BlShift();\n":"",
        (writerP->helpers & HELPER_FIELD)?"extern int BlField();\n":"",
        (writerP->helpers & HELPER_SIGNED_FIELD)?"extern int BlSignedField();\n":"",
        (writerP->helpers & HELPER_STORE)?"extern void BlStore();\n":"");
}

// Writes the declarations of the module's routines, so that their order does not matter.
static void
writePrototypes(Writer *writerP)
{
const Routine *routineP;

    for( routineP = writerP->moduleP->routinesP; routineP; routineP = routineP->nextP )
    {
        writeStorage(writerP, routineP->objectP);
        fprintf(writerP->outP, " %s();\n", routineP->objectP->cNameP);
    }
}

// Writes the pragmas that name the module's break handlers.
static void
writeHandlers(Writer *writerP)
{
const Routine *routineP;
const Object *objectP;
bool isNamed;

    isNamed = false;
    for( routineP = writerP->moduleP->routinesP; routineP; routineP = routineP->nextP )
    {
        objectP = routineP->objectP;
        if( !objectP->linkageP || (objectP->linkageP->type != LINKAGE_INTERRUPT) )
        {
            continue;
        }
        if( objectP->linkageP->channel < 0 )
        {
            fprintf(writerP->outP, "#pragma interrupt(%s)\n", objectP->cNameP);
            continue;
        }
        fprintf(writerP->outP, "%s#pragma interrupt(%s, %d)\n", isNamed?"":"#pragma sbs16\n", objectP->cNameP,
            objectP->linkageP->channel);
        isNamed = true;
    }
}

// Writes the am1 in a C function.
// The operands are in ac and io, and the results go to acResult, ioResult or didSkip.
static void
writeAm1(Writer *writerP, const Machine *machineP)
{
bool isSkip;
bool isIot;

    isSkip = (machineP->code == MACHINE_IOTSKIP);
    isIot = isSkip || (machineP->code == MACHINE_IOT);
    fprintf(writerP->outP, "    __asm(\"%s%s%s", isSkip?"law 1; dac %didSkip; ":"",
        (machineP->inputs & (1u << REGISTER_IO))?"lio %io; ":"",
        ((machineP->inputs & (1u << REGISTER_AC)) && (machineP->routineP || isIot))?"lac %ac; ":"");
    if( isIot )
    {
        // The skip passes over the dzm, which records that there was no skip.
        fprintf(writerP->outP, "0%06o%s", 0720000 | machineP->number, isSkip?"; dzm %didSkip":"");
    }
    else if( machineP->routineP )
    {
        fprintf(writerP->outP, "%s %s", (machineP->code == MACHINE_JSP)?"jsp":"jda", machineP->routineP->cNameP);
    }
    else
    {
        fprintf(writerP->outP, "jsp i %%address");
    }
    fprintf(writerP->outP, "%s%s%s\");\n",
        ((machineP->outputs & (1u << REGISTER_AC)) || (!isIot && !machineP->objectP->isNoValue))?"; dac %acResult":"",
        ((machineP->outputs & (1u << REGISTER_IO)) || (machineP->code == MACHINE_IOT))?"; dio %ioResult":"",
        isIot?"":"; szo i spa sma");
}

// Writes a C function that runs an IOT or calls a routine in an am1 file.
// The overflow flag is clear when it returns, which c1 needs.
static void
writeAm1Function(Writer *writerP, const Machine *machineP)
{
static const char *const names[] = { "address", "ac", "io", "acTo", "ioTo" };
bool isUsed[5];
const char *resultP;
bool isCall;
int count;
int i;

    isCall = (machineP->code == MACHINE_JSP) || (machineP->code == MACHINE_JDA);
    isUsed[0] = isCall && !machineP->routineP;
    isUsed[1] = (machineP->inputs & (1u << REGISTER_AC)) != 0;
    isUsed[2] = (machineP->inputs & (1u << REGISTER_IO)) != 0;
    isUsed[3] = (machineP->outputs & (1u << REGISTER_AC)) != 0;
    isUsed[4] = (machineP->outputs & (1u << REGISTER_IO)) != 0;
    resultP = isCall?"acResult":((machineP->code == MACHINE_IOT)?"ioResult":"didSkip");
    count = 0;
    fprintf(writerP->outP, "\nstatic %s\n%s(", machineP->objectP->isNoValue?"void":"int", machineP->objectP->cNameP);
    for( i = 0; i < 5; i++ )
    {
        if( isUsed[i] )
        {
            fprintf(writerP->outP, "%s%s", count?", ":"", names[i]);
            count++;
        }
    }
    fprintf(writerP->outP, ")\n");
    for( i = 0; i < 5; i++ )
    {
        if( isUsed[i] )
        {
            fprintf(writerP->outP, "int %s;\n", names[i]);
        }
    }
    fprintf(writerP->outP, "{\n");
    if( !machineP->objectP->isNoValue )
    {
        fprintf(writerP->outP, "int %s;\n", resultP);
    }
    fprintf(writerP->outP, "%s%s", isUsed[3]?"int acResult;\n":"", isUsed[4]?"int ioResult;\n":"");
    if( (machineP->code == MACHINE_JDA) && isUsed[0] )
    {
        // jda cannot be indirect, so this stores AC and steps the address as jda would.
        fprintf(writerP->outP, "\n%s    address++;", isUsed[1]?"    *(int *)address = ac;\n":"");
    }
    fprintf(writerP->outP, "\n");
    writeAm1(writerP, machineP);
    fprintf(writerP->outP, "%s%s", isUsed[3]?"    *(int *)acTo = acResult;\n":"",
        isUsed[4]?"    *(int *)ioTo = ioResult;\n":"");
    if( !machineP->objectP->isNoValue )
    {
        fprintf(writerP->outP, "    return %s;\n", resultP);
    }
    fprintf(writerP->outP, "}\n");
}

// Writes the C functions that stand for what the machine does.
static void
writeMachines(Writer *writerP)
{
static const struct
{
    MachineCode code;
    const char *formalsP;
    const char *declarationsP;
    const char *bodyP;              // %d in it is the function's number
} forms[] =
{
    { MACHINE_ROTATE, "value", "int value;\n", "return (int)__ral((__word)value, %d);" },
    { MACHINE_TEST_WORD, "", "", "return (int)(__word)getTestSwitches();" },
    { MACHINE_SENSE, "number", "int number;\n", "return getSenseSwitch(number);" },
    { MACHINE_FLAG, "number", "int number;\n", "return getProgramFlag(number);" },
    { MACHINE_SET_FLAG, "number", "int number;\n", "setProgramFlag(number);" },
    { MACHINE_CLEAR_FLAG, "number", "int number;\n", "clearProgramFlag(number);" },
    { MACHINE_SBS_ON, "", "", "__sbs(0);" },
    { MACHINE_SBS_OFF, "", "", "__sbs(1);" },
    { MACHINE_SBS_CLEAR, "", "", "__sbs(2);" },
    { MACHINE_SBS_REQUEST, "", "", "__sbs(3, %d);" },
    { MACHINE_SBS_ENABLE, "", "", "__sbs(4, %d);" },
    { MACHINE_SBS_DISABLE, "", "", "__sbs(5, %d);" },
    { MACHINE_DPY, "x, y", "int x;\nint y;\n", "return __dpy(x, y, %d);" },
    { MACHINE_DPYI, "x, y", "int x;\nint y;\n", "__dpyi(x, y, %d);" }
};
const Machine *machineP;
int i;

    for( machineP = writerP->moduleP->machinesP; machineP; machineP = machineP->nextP )
    {
        if( !machineP->objectP->isUsed )
        {
            continue;
        }
        if( machineP->code < MACHINE_ROTATE )
        {
            writeAm1Function(writerP, machineP);
            continue;
        }
        for( i = 0; forms[i].code != machineP->code; i++ )
        {
        }
        fprintf(writerP->outP, "\nstatic %s\n%s(%s)\n%s{\n    ", machineP->objectP->isNoValue?"void":"int",
            machineP->objectP->cNameP, forms[i].formalsP, forms[i].declarationsP);
        if( (machineP->code == MACHINE_SBS_REQUEST) && (machineP->number < 0) )
        {
            fprintf(writerP->outP, "__sbs(3);");
        }
        else
        {
            fprintf(writerP->outP, forms[i].bodyP, machineP->number);
        }
        fprintf(writerP->outP, "\n}\n");
    }
}

// Writes C's main, which calls the routine that MAIN names.
static void
writeMain(Writer *writerP)
{
const Object *mainP;

    if( !(mainP = writerP->moduleP->mainP) )
    {
        return;
    }
    fprintf(writerP->outP, "\nint\nmain(void)\n{\n");
    if( mainP->isNoValue )
    {
        fprintf(writerP->outP, "    %s();\n    return 0;\n}\n", mainP->cNameP);
    }
    else
    {
        fprintf(writerP->outP, "    return %s();\n}\n", mainP->cNameP);
    }
}

// Writes a module as a C file.
// The routines and the data are written to memory first, since they show which functions and
// declarations the file needs before them.
void
writeModule(Compiler *compP, Module *moduleP, FILE *outP)
{
Writer writer = { 0 };
Object *objectP;
const Routine *routineP;
const Pragma *pragmaP;
char *routinesTextP;
char *machinesTextP;
char *dataTextP;
size_t length;
size_t i;

    writer.compP = compP;
    writer.moduleP = moduleP;
    writer.outP = outP;
    writer.bank = ANY_BANK;
    holdOutput(&writer, &routinesTextP, &length);
    for( routineP = moduleP->routinesP; routineP; routineP = routineP->nextP )
    {
        writeRoutine(&writer, routineP);
    }
    writeBank(&writer, NULL);
    writeMain(&writer);
    resumeOutput(&writer, outP);
    holdOutput(&writer, &dataTextP, &length);
    for( objectP = moduleP->dataP; objectP; objectP = objectP->nextP )
    {
        writeData(&writer, objectP);
    }
    writeBank(&writer, NULL);
    resumeOutput(&writer, outP);
    holdOutput(&writer, &machinesTextP, &length);
    writeMachines(&writer);
    resumeOutput(&writer, outP);

    fprintf(outP, "%s%s.\n// MODULE %s\n\n", WRITTEN_MARK, moduleP->pos.fileP->nameP, moduleP->nameP);
    for( pragmaP = moduleP->pragmasP; pragmaP; pragmaP = pragmaP->nextP )
    {
        fprintf(outP, "#pragma %s\n", pragmaP->textP);
    }
    fprintf(outP, "%s%s%s", hasEnable(moduleP)?"#include <condition.h>\n":"",
        hasMachine(moduleP, MACHINE_ROTATE, MACHINE_ROTATE)?"#include <pdp1/rotate.h>\n":"",
        hasMachine(moduleP, MACHINE_TEST_WORD, MACHINE_CLEAR_FLAG)?"#include <pdp1/switches.h>\n":"");
    writeExterns(&writer);
    writePrototypes(&writer);
    writeHandlers(&writer);
    for( i = 0; i < writer.earlyCount; i++ )
    {
        objectP = writer.earlyPP[i];
        writeStorage(&writer, objectP);
        writeDeclarator(&writer, objectP);
        fprintf(outP, ";\n");
    }
    if( moduleP->dataP )
    {
        fprintf(outP, "\n%s", dataTextP);
    }
    fprintf(outP, "%s", machinesTextP);
    fprintf(outP, "%s", routinesTextP);
    free(machinesTextP);
    free(routinesTextP);
    free(dataTextP);
    free(writer.earlyPP);
}
