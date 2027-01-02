// tree.c - making and printing the nodes of a tree.
// An expression of constants becomes a constant as it is made.
// An address with a constant added is one node with an offset, so that every
// constant address has the same form.

#include <string.h>

#include "bliss.h"
#include "constant.h"

// The operators as -dump-tree prints them.
static const char *const gOperators[] =
{
    "+", "-", "*", "/", "MOD", "^", "EQL", "NEQ", "LSS", "LEQ", "GTR", "GEQ",
    "LSSU", "LEQU", "GTRU", "GEQU", "AND", "OR", "XOR", "EQV", "+U", "-U"
};

// The nodes as -dump-tree prints them.
static const char *const gNodes[] =
{
    "constant", "name", "linked", "fetch", "assign", "field", "negate", "not", "binary", "abs", "sign",
    "extreme", "ref", "call", "block", "if", "case", "select", "loop", "leave", "exitloop", "return",
    "comment", "initialize", "pointer", "signal", "enable", "instructions", "condition"
};

// Returns a new node with nothing in it but its kind and place.
Node *
newNode(Compiler *compP, NodeKind kind, SourcePos pos)
{
Node *nodeP;

    nodeP = arenaAlloc(&compP->arena, sizeof(Node));
    nodeP->kind = kind;
    nodeP->pos = pos;
    return( nodeP );
}

// Makes a list empty.
void
startList(NodeList *listP)
{
    listP->firstP = NULL;
    listP->lastPP = &listP->firstP;
}

// Adds a node at the end of a list.
void
appendNode(NodeList *listP, Node *nodeP)
{
    *listP->lastPP = nodeP;
    listP->lastPP = &nodeP->nextP;
}

// Returns true if the compiler knows the value.
bool
isConstant(const Node *nodeP)
{
    return( nodeP->kind == NODE_CONSTANT );
}

// Returns true if a segment lasts only as long as a call of its routine.
bool
isLocalStorage(const Object *objectP)
{
    return( objectP->storage >= STORE_LOCAL );
}

// Returns how many addresses are in a value that is known when the program is linked, which
// is 0 for a number and 1 for a place.
// It is -1 for any other value.
static int
linkAddresses(const Node *nodeP)
{
int left;
int right;

    switch( nodeP->kind )
    {
    case NODE_CONSTANT:
    case NODE_LINKED:
        return( 0 );
    case NODE_NAME:
        return( isLocalStorage(nodeP->objectP)?-1:1 );
    case NODE_POINTER:
        return( linkAddresses(nodeP->leftP) );
    case NODE_BINARY:
        left = linkAddresses(nodeP->leftP);
        right = linkAddresses(nodeP->rightP);
        if( (left < 0) || (right < 0) )
        {
            return( -1 );
        }
        if( ((nodeP->op == OP_ADD) && ((left + right) <= 1)) || ((nodeP->op == OP_SUB) && (right == 0)) )
        {
            return( left + right );
        }
        return( -1 );
    default:
        return( -1 );
    }
}

// Returns true if the value is known when the program is linked.
bool
isLinkTime(const Node *nodeP)
{
    return( linkAddresses(nodeP) >= 0 );
}

// Returns true if two trees surely have the same value.
bool
isSameTree(const Node *leftP, const Node *rightP)
{
    if( (leftP->kind != rightP->kind) || leftP->hasEffects || rightP->hasEffects )
    {
        return( false );
    }
    switch( leftP->kind )
    {
    case NODE_CONSTANT:
        return( leftP->value == rightP->value );
    case NODE_NAME:
        return( (leftP->objectP == rightP->objectP) && (leftP->offset == rightP->offset) );
    case NODE_FETCH:
        return( !leftP->positionP && !rightP->positionP && (leftP->isChar == rightP->isChar)
            && isSameTree(leftP->leftP, rightP->leftP) );
    case NODE_POINTER:
        return( (leftP->offset == rightP->offset) && isSameTree(leftP->leftP, rightP->leftP) );
    case NODE_BINARY:
        return( (leftP->op == rightP->op) && isSameTree(leftP->leftP, rightP->leftP)
            && isSameTree(leftP->rightP, rightP->rightP) );
    default:
        return( false );
    }
}

// Returns true if evaluating an expression fetches a volatile segment.
static bool
fetchesVolatile(const Node *nodeP)
{
const Node *nameP;

    if( !nodeP )
    {
        return( false );
    }
    if( (nodeP->kind == NODE_FETCH) && (nameP = nameInValue(nodeP->leftP)) && nameP->objectP->isVolatile )
    {
        return( true );
    }
    return( fetchesVolatile(nodeP->leftP) || fetchesVolatile(nodeP->rightP) );
}

// Returns true if an assignment adds 1 to the word that it stores in.
// The address is then evaluated once in place of twice, so both times must give the same address.
bool
isIncrement(const Node *nodeP)
{
const Node *sumP;
const Node *fetchP;

    sumP = nodeP->rightP;
    if( (nodeP->kind != NODE_ASSIGN) || nodeP->positionP || nodeP->isChar || (sumP->kind != NODE_BINARY)
        || (sumP->op != OP_ADD) )
    {
        return( false );
    }
    fetchP = isConstant(sumP->rightP)?sumP->leftP:sumP->rightP;
    sumP = isConstant(sumP->rightP)?sumP->rightP:sumP->leftP;
    return( isConstant(sumP) && (sumP->value == 1) && (fetchP->kind == NODE_FETCH) && !fetchP->positionP
        && !fetchP->isChar && isSameTree(nodeP->leftP, fetchP->leftP) && !fetchesVolatile(nodeP->leftP) );
}

// Returns what a table with this initial value must be in C.
TableKind
wordKind(const Node *nodeP)
{
    if( nodeP->kind == NODE_POINTER )
    {
        return( TABLE_POINTERS );
    }
    if( nodeP->kind != NODE_NAME )
    {
        return( TABLE_WORDS );
    }
    return( nodeP->objectP->isRoutine?TABLE_ROUTINES:TABLE_ADDRESSES );
}

// Returns the name in a value that is known at link time, or NULL if it has none.
Node *
nameInValue(Node *nodeP)
{
Node *nameP;

    switch( nodeP->kind )
    {
    case NODE_NAME:
        return( nodeP );
    case NODE_POINTER:
        return( nameInValue(nodeP->leftP) );
    case NODE_BINARY:
        nameP = nameInValue(nodeP->leftP);
        return( nameP?nameP:nameInValue(nodeP->rightP) );
    default:
        return( NULL );
    }
}

// Notes from one operand how its node must be ordered.
static void
markFrom(Node *nodeP, const Node *operandP)
{
    if( operandP )
    {
        nodeP->isOrdered = nodeP->isOrdered || operandP->isOrdered;
        nodeP->hasEffects = nodeP->hasEffects || operandP->hasEffects;
    }
}

// Sets isOrdered and hasEffects once all of a node is made.
// Only assignments, calls and control expressions have an order.
void
markNode(Node *nodeP)
{
Node *itemP;
Arm *armP;
Range *rangeP;
Loop *loopP;

    markFrom(nodeP, nodeP->leftP);
    markFrom(nodeP, nodeP->rightP);
    markFrom(nodeP, nodeP->testP);
    markFrom(nodeP, nodeP->positionP);
    markFrom(nodeP, nodeP->sizeP);
    for( itemP = nodeP->listP; itemP; itemP = itemP->nextP )
    {
        markFrom(nodeP, itemP);
    }
    for( armP = nodeP->armsP; armP; armP = armP->nextP )
    {
        markFrom(nodeP, armP->actionP);
        for( rangeP = armP->rangesP; rangeP; rangeP = rangeP->nextP )
        {
            markFrom(nodeP, rangeP->lowP);
            markFrom(nodeP, rangeP->highP);
        }
    }
    switch( nodeP->kind )
    {
    case NODE_LOOP:
        loopP = nodeP->loopP;
        markFrom(nodeP, loopP->fromP);
        markFrom(nodeP, loopP->toP);
        markFrom(nodeP, loopP->byP);
        markFrom(nodeP, loopP->testP);
        markFrom(nodeP, loopP->bodyP);
        nodeP->isOrdered = true;
        // A loop can wait for a break or for time to pass.
        nodeP->hasEffects = true;
        break;
    case NODE_BLOCK:
    case NODE_IF:
    case NODE_CASE:
    case NODE_SELECT:
        nodeP->isOrdered = true;
        break;
    case NODE_ASSIGN:
    case NODE_CALL:
    case NODE_LEAVE:
    case NODE_EXITLOOP:
    case NODE_RETURN:
    case NODE_COMMENT:
    case NODE_INITIALIZE:
    case NODE_SIGNAL:
    case NODE_ENABLE:
    case NODE_INSTRUCTIONS:
        nodeP->isOrdered = true;
        nodeP->hasEffects = true;
        break;
    default:
        break;
    }
}

// Returns a constant of 18 bits.
Node *
makeConstant(Compiler *compP, SourcePos pos, int value)
{
Node *nodeP;

    nodeP = newNode(compP, NODE_CONSTANT, pos);
    nodeP->value = value & WORD_MASK;
    return( nodeP );
}

// Returns the constant for a number from -131071 to 131071.
// A negative number is marked as negative.
Node *
makeNumber(Compiler *compP, SourcePos pos, int number)
{
Node *nodeP;

    nodeP = makeConstant(compP, pos, signedBits(number));
    nodeP->isNegative = (number < 0);
    return( nodeP );
}

// Returns an object's address.
Node *
makeName(Compiler *compP, SourcePos pos, Object *objectP)
{
Node *nodeP;

    nodeP = newNode(compP, NODE_NAME, pos);
    nodeP->objectP = objectP;
    return( nodeP );
}

// Returns a node of one operand, NODE_NEGATE, NODE_NOT, NODE_ABS, NODE_SIGN or NODE_REF.
Node *
makeUnary(Compiler *compP, SourcePos pos, NodeKind kind, Node *operandP)
{
Node *nodeP;
int number;

    if( isConstant(operandP) && (kind != NODE_REF) )
    {
        number = signedValue(operandP->value);
        switch( kind )
        {
        case NODE_NEGATE:
            return( makeNumber(compP, pos, -number) );
        case NODE_ABS:
            return( makeNumber(compP, pos, (number < 0)?-number:number) );
        case NODE_SIGN:
            return( makeNumber(compP, pos, (number > 0) - (number < 0)) );
        default:
            return( makeConstant(compP, pos, ~operandP->value) );
        }
    }
    nodeP = newNode(compP, kind, pos);
    nodeP->leftP = operandP;
    markNode(nodeP);
    return( nodeP );
}

// Warns about an expression that gives the intended value only in 2's complement.
static void
checkComplement(Compiler *compP, SourcePos pos, Operator op, const Node *leftP, const Node *rightP)
{
const Node *negativeP;

    if( op == OP_ADD )
    {
        if( ((leftP->kind == NODE_NOT) && isConstant(rightP) && (rightP->value == 1))
            || ((rightP->kind == NODE_NOT) && isConstant(leftP) && (leftP->value == 1)) )
        {
            reportWarning(compP, pos, "NOT and adding 1 does not negate in 1's complement, NOT alone does");
        }
        return;
    }
    negativeP = (isConstant(leftP) && leftP->isNegative)?leftP:
        ((isConstant(rightP) && rightP->isNegative)?rightP:NULL);
    if( negativeP )
    {
        reportWarning(compP, pos, "%d is %%O'%o' in 1's complement here, NOT 0 is all ones",
            signedValue(negativeP->value), negativeP->value);
    }
    if( (op == OP_AND) && (((leftP->kind == NODE_NEGATE) && isSameTree(leftP->leftP, rightP))
        || ((rightP->kind == NODE_NEGATE) && isSameTree(rightP->leftP, leftP))) )
    {
        reportWarning(compP, pos, "a value AND its negative is always 0 in 1's complement");
    }
}

// Returns a constant made of two constants and an operator.
static Node *
foldConstants(Compiler *compP, SourcePos pos, Operator op, const Node *leftP, const Node *rightP)
{
FoldStatus status;
Node *nodeP;

    nodeP = makeConstant(compP, pos, foldBinary(op, leftP->value, rightP->value, &status));
    if( status == FOLD_OVERFLOW )
    {
        reportWarning(compP, pos, "the result of %d %s %d does not fit in 18 bits", signedValue(leftP->value),
            gOperators[op], signedValue(rightP->value));
    }
    else if( status == FOLD_ZERO_DIVIDE )
    {
        reportError(compP, pos, "division by 0");
    }
    nodeP->isNegative = (op <= OP_MOD) && (nodeP->value & SIGN_BIT);
    return( nodeP );
}

// Returns an address with words added.
static Node *
moveName(Compiler *compP, SourcePos pos, const Node *nameP, int words)
{
Node *nodeP;

    nodeP = makeName(compP, pos, nameP->objectP);
    nodeP->offset = nameP->offset + words;
    return( nodeP );
}

// Returns the character pointer to the first character of the word at an address.
Node *
makePointer(Compiler *compP, SourcePos pos, Node *addressP)
{
Node *nodeP;

    if( isConstant(addressP) )
    {
        return( makeConstant(compP, pos, addressP->value * 2) );
    }
    nodeP = newNode(compP, NODE_POINTER, pos);
    nodeP->leftP = addressP;
    markNode(nodeP);
    return( nodeP );
}

// Returns a character pointer moved by a number of characters.
// A pointer to a named place then points to the first or second character of a word.
static Node *
movePointer(Compiler *compP, SourcePos pos, const Node *pointerP, int chars)
{
Node *nodeP;
int offset;

    nodeP = copyNode(compP, pos, pointerP);
    nodeP->offset += chars;
    if( nodeP->leftP->kind == NODE_NAME )
    {
        offset = nodeP->offset & 1;
        nodeP->leftP = moveName(compP, pos, nodeP->leftP, (nodeP->offset - offset) / 2);
        nodeP->offset = offset;
    }
    return( nodeP );
}

// Returns true if two nodes are character pointers into one object.
static bool
isSameObject(const Node *leftP, const Node *rightP)
{
    return( (leftP->kind == NODE_POINTER) && (rightP->kind == NODE_POINTER) && (leftP->leftP->kind == NODE_NAME)
        && (rightP->leftP->kind == NODE_NAME) && (leftP->leftP->objectP == rightP->leftP->objectP) );
}

// Returns an operator with its operands, or what they fold to.
Node *
makeBinary(Compiler *compP, SourcePos pos, Operator op, Node *leftP, Node *rightP)
{
Node *nodeP;

    if( (op == OP_ADD) || (op == OP_AND) || (op == OP_OR) || (op == OP_XOR) || (op == OP_EQV) )
    {
        checkComplement(compP, pos, op, leftP, rightP);
    }
    if( isConstant(leftP) && isConstant(rightP) )
    {
        return( foldConstants(compP, pos, op, leftP, rightP) );
    }
    if( (leftP->kind == NODE_NAME) && isConstant(rightP) && ((op == OP_ADD) || (op == OP_SUB)) )
    {
        return( moveName(compP, pos, leftP,
            (op == OP_ADD)?signedValue(rightP->value):-signedValue(rightP->value)) );
    }
    if( (rightP->kind == NODE_NAME) && isConstant(leftP) && (op == OP_ADD) )
    {
        return( moveName(compP, pos, rightP, signedValue(leftP->value)) );
    }
    if( (leftP->kind == NODE_POINTER) && isConstant(rightP) && ((op == OP_ADD) || (op == OP_SUB)) )
    {
        return( movePointer(compP, pos, leftP,
            (op == OP_ADD)?signedValue(rightP->value):-signedValue(rightP->value)) );
    }
    if( (op == OP_SUB) && isSameObject(leftP, rightP) )
    {
        return( makeNumber(compP, pos, (2 * (leftP->leftP->offset - rightP->leftP->offset))
            + (leftP->offset - rightP->offset)) );
    }
    if( (leftP->kind == NODE_NAME) && (rightP->kind == NODE_NAME) && (leftP->objectP == rightP->objectP)
        && ((op == OP_SUB) || ((op >= OP_EQL) && (op <= OP_GEQU))) )
    {
        // The object's address does not matter to the difference.
        return( foldConstants(compP, pos, op, makeNumber(compP, pos, leftP->offset),
            makeNumber(compP, pos, rightP->offset)) );
    }
    nodeP = newNode(compP, NODE_BINARY, pos);
    nodeP->op = op;
    nodeP->leftP = leftP;
    nodeP->rightP = rightP;
    markNode(nodeP);
    return( nodeP );
}

// Returns the one of two operands for which the operator holds.
Node *
makeExtreme(Compiler *compP, SourcePos pos, Operator op, Node *leftP, Node *rightP)
{
Node *nodeP;
FoldStatus status;

    if( isConstant(leftP) && isConstant(rightP) )
    {
        return( foldBinary(op, leftP->value, rightP->value, &status)?leftP:rightP );
    }
    nodeP = newNode(compP, NODE_EXTREME, pos);
    nodeP->op = op;
    nodeP->leftP = leftP;
    nodeP->rightP = rightP;
    markNode(nodeP);
    return( nodeP );
}

// Returns an address with an index added, which changes nothing if it is 0.
Node *
makeIndex(Compiler *compP, SourcePos pos, Node *addressP, Node *indexP)
{
    if( isConstant(indexP) && (signedValue(indexP->value) == 0) )
    {
        return( addressP );
    }
    return( makeBinary(compP, pos, OP_ADD, addressP, indexP) );
}

// Returns an address with a field.
// A field that does not fit in a word is reported and becomes the entire word.
Node *
makeField(Compiler *compP, SourcePos pos, Node *addressP, Node *positionP, Node *sizeP, bool isSigned)
{
Node *nodeP;
int position;
int size;

    position = isConstant(positionP)?signedValue(positionP->value):0;
    size = isConstant(sizeP)?signedValue(sizeP->value):0;
    if( (position < 0) || (size < 0) || ((position + size) > BITS_PER_VALUE) )
    {
        reportError(compP, pos, "the field <%d,%d> is not in the word's %d bits", position, size, BITS_PER_VALUE);
        positionP = makeConstant(compP, pos, 0);
        sizeP = makeConstant(compP, pos, BITS_PER_VALUE);
    }
    nodeP = newNode(compP, NODE_FIELD, pos);
    nodeP->leftP = addressP;
    nodeP->positionP = positionP;
    nodeP->sizeP = sizeP;
    nodeP->isSigned = isSigned;
    markNode(nodeP);
    return( nodeP );
}

// Moves an address and its field, if it has one, into the node that uses it.
static void
takeAddress(Node *nodeP, Node *addressP)
{
    nodeP->leftP = addressP;
    if( addressP->kind != NODE_FIELD )
    {
        return;
    }
    nodeP->leftP = addressP->leftP;
    if( !isConstant(addressP->sizeP) || (addressP->sizeP->value != BITS_PER_VALUE) )
    {
        nodeP->positionP = addressP->positionP;
        nodeP->sizeP = addressP->sizeP;
        nodeP->isSigned = addressP->isSigned;
    }
}

// Returns the contents of an address, or of a field there.
Node *
makeFetch(Compiler *compP, SourcePos pos, Node *addressP)
{
Node *nodeP;

    nodeP = newNode(compP, NODE_FETCH, pos);
    takeAddress(nodeP, addressP);
    markNode(nodeP);
    return( nodeP );
}

// Returns an assignment to an address, or to a field there.
Node *
makeAssign(Compiler *compP, SourcePos pos, Node *addressP, Node *valueP)
{
Node *nodeP;

    nodeP = newNode(compP, NODE_ASSIGN, pos);
    takeAddress(nodeP, addressP);
    nodeP->rightP = valueP;
    if( nodeP->positionP && !nodeP->isSigned && isConstant(valueP) && valueP->isNegative && isConstant(nodeP->sizeP) )
    {
        reportWarning(compP, pos, "%d in this field is %%O'%o' in 1's complement, and it is fetched as that",
            signedValue(valueP->value), foldField(valueP->value, 0, nodeP->sizeP->value, false));
    }
    markNode(nodeP);
    return( nodeP );
}

// Returns the character that a character pointer points to.
Node *
makeCharFetch(Compiler *compP, SourcePos pos, Node *pointerP)
{
Node *nodeP;

    nodeP = newNode(compP, NODE_FETCH, pos);
    nodeP->leftP = pointerP;
    nodeP->isChar = true;
    markNode(nodeP);
    return( nodeP );
}

// Returns an assignment to the character that a character pointer points to.
// The assignment has no value.
Node *
makeCharAssign(Compiler *compP, SourcePos pos, Node *pointerP, Node *valueP)
{
Node *nodeP;

    nodeP = newNode(compP, NODE_ASSIGN, pos);
    nodeP->leftP = pointerP;
    nodeP->rightP = valueP;
    nodeP->isChar = true;
    nodeP->isNoValue = true;
    markNode(nodeP);
    return( nodeP );
}

// Returns a copy of a node at another place in the source.
// Its operands are shared.
Node *
copyNode(Compiler *compP, SourcePos pos, const Node *nodeP)
{
Node *copyP;

    copyP = newNode(compP, nodeP->kind, pos);
    *copyP = *nodeP;
    copyP->pos = pos;
    copyP->nextP = NULL;
    return( copyP );
}

// Prints an indented line's start.
static void
indent(FILE *outP, int depth)
{
    fprintf(outP, "%*s", depth * 2, "");
}

// Prints a tree after the text that gives its role in the node above it.
static void
dumpNamed(FILE *outP, const char *textP, const Node *nodeP, int depth)
{
    if( nodeP )
    {
        indent(outP, depth);
        fprintf(outP, "%s\n", textP);
        dumpTree(outP, nodeP, depth + 1);
    }
}

// Prints the actions of a CASE or a SELECT.
static void
dumpArms(FILE *outP, const Arm *armP, int depth)
{
const Range *rangeP;

    for( ; armP; armP = armP->nextP )
    {
        indent(outP, depth);
        fprintf(outP, "arm%s%s%s%s\n", armP->isInrange?" inrange":"", armP->isOutrange?" outrange":"",
            armP->isOtherwise?" otherwise":"", armP->isAlways?" always":"");
        for( rangeP = armP->rangesP; rangeP; rangeP = rangeP->nextP )
        {
            dumpNamed(outP, "from", rangeP->lowP, depth + 1);
            dumpNamed(outP, "to", rangeP->highP, depth + 1);
        }
        dumpNamed(outP, "action", armP->actionP, depth + 1);
    }
}

// Prints a tree, a node on each line and its operands below it.
void
dumpTree(FILE *outP, const Node *nodeP, int depth)
{
const Node *itemP;

    indent(outP, depth);
    fprintf(outP, "%s", gNodes[nodeP->kind]);
    switch( nodeP->kind )
    {
    case NODE_CONSTANT:
        fprintf(outP, " %d", signedValue(nodeP->value));
        break;
    case NODE_NAME:
        fprintf(outP, " %s", nodeP->objectP->nameP);
        if( nodeP->offset )
        {
            fprintf(outP, " %+d", nodeP->offset);
        }
        break;
    case NODE_LINKED:
    case NODE_SIGNAL:
        fprintf(outP, " %s", nodeP->textP);
        break;
    case NODE_INITIALIZE:
        fprintf(outP, " %s", nodeP->objectP->nameP);
        break;
    case NODE_POINTER:
        fprintf(outP, " %+d", nodeP->offset);
        break;
    case NODE_BINARY:
    case NODE_EXTREME:
        fprintf(outP, " %s", gOperators[nodeP->op]);
        break;
    case NODE_CASE:
        fprintf(outP, " %d to %d", nodeP->low, nodeP->high);
        break;
    case NODE_SELECT:
        fprintf(outP, "%s%s", nodeP->isOne?" one":"", nodeP->isUnsigned?" unsigned":"");
        break;
    case NODE_LEAVE:
        fprintf(outP, " %s", nodeP->labelP->nameP);
        break;
    default:
        break;
    }
    if( nodeP->isSigned )
    {
        fprintf(outP, " signed");
    }
    if( nodeP->isChar )
    {
        fprintf(outP, " char");
    }
    if( nodeP->kind == NODE_BLOCK && nodeP->labelP )
    {
        fprintf(outP, " %s", nodeP->labelP->nameP);
    }
    fprintf(outP, "\n");
    dumpNamed(outP, "test", nodeP->testP, depth + 1);
    if( nodeP->leftP )
    {
        dumpTree(outP, nodeP->leftP, depth + 1);
    }
    if( nodeP->rightP )
    {
        dumpTree(outP, nodeP->rightP, depth + 1);
    }
    dumpNamed(outP, "position", nodeP->positionP, depth + 1);
    dumpNamed(outP, "size", nodeP->sizeP, depth + 1);
    for( itemP = nodeP->listP; itemP; itemP = itemP->nextP )
    {
        dumpTree(outP, itemP, depth + 1);
    }
    dumpArms(outP, nodeP->armsP, depth + 1);
    if( nodeP->kind == NODE_LOOP )
    {
        dumpNamed(outP, "from", nodeP->loopP->fromP, depth + 1);
        dumpNamed(outP, "to", nodeP->loopP->toP, depth + 1);
        dumpNamed(outP, "by", nodeP->loopP->byP, depth + 1);
        dumpNamed(outP, nodeP->loopP->isUntil?"until":"while", nodeP->loopP->testP, depth + 1);
        dumpNamed(outP, "do", nodeP->loopP->bodyP, depth + 1);
    }
}
