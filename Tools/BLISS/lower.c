// lower.c - converts a routine's tree into statements.
// In BLISS a block, an IF or a loop can be an operand, and in C it cannot.
// Each expression becomes statements that are done first, and an expression with no block,
// IF or loop in it.
//
// Assignments, calls and control expressions are done from left to right, and
// fetches in any order.
// An operand that has such an order is kept in a temporary if something after it has an
// effect.
// An operand that has an effect is kept in one if something after it has such an order.

#include <string.h>

#include "bliss.h"
#include "condition.h"
#include "constant.h"
#include "direct.h"
#include "lower.h"
#include "machine.h"
#include "symbols.h"

#define MAX_CASES 512               // values in a switch, and a CASE with more becomes tests
#define MAX_REST 32                 // values listed for INRANGE when OUTRANGE is the default
#define SHORT_RUN 4                 // equal initial values that are stored without a loop

typedef enum DestinationKind
{
    TO_NOWHERE,                     // the value is not used
    TO_TEMPORARY,
    TO_RETURN                       // the value is the routine's
} DestinationKind;

// Where the value of an expression goes.
typedef struct Destination
{
    DestinationKind kind;
    Object *objectP;
} Destination;

// A labeled block or a loop that a LEAVE or EXITLOOP can end.
typedef struct Target
{
    Destination to;
    int number;                     // of the label after it, or 0 if none is needed
    bool isLeft;                    // a LEAVE or EXITLOOP goes to its end
} Target;

typedef struct Lowerer
{
    Compiler *compP;
    Routine *routineP;
    Stmt **lastPP;                  // where the next statement goes
    bool isReachable;               // the program can get to the next statement
    const Target *breakP;           // what a C break would end, or NULL for a switch
} Lowerer;

// A list of statements that is filled while another one waits.
typedef struct StmtList
{
    Stmt *firstP;
    Stmt **lastPP;
    Stmt **outerPP;
} StmtList;

static const Destination gNowhere = { TO_NOWHERE, NULL };
static const Destination gReturn = { TO_RETURN, NULL };

static Node *lowerValue(Lowerer *lowP, Node *nodeP);
static void lowerEffect(Lowerer *lowP, Node *nodeP);
static Node *lowerTest(Lowerer *lowP, Node *nodeP);
static void lowerTo(Lowerer *lowP, Node *nodeP, Destination to);
static void storeWord(Lowerer *lowP, SourcePos pos, Object *objectP, Node *indexP, Node *valueP);

// Adds a statement, unless the program cannot get to it.
// Returns the statement in either case.
static Stmt *
emit(Lowerer *lowP, StmtKind kind, Node *nodeP)
{
Stmt *stmtP;

    stmtP = arenaAlloc(&lowP->compP->arena, sizeof(Stmt));
    stmtP->kind = kind;
    stmtP->nodeP = nodeP;
    if( lowP->isReachable )
    {
        *lowP->lastPP = stmtP;
        lowP->lastPP = &stmtP->nextP;
    }
    return( stmtP );
}

// Makes a new list the one that statements go to.
static void
openList(Lowerer *lowP, StmtList *listP)
{
    listP->firstP = NULL;
    listP->outerPP = lowP->lastPP;
    lowP->lastPP = &listP->firstP;
}

// Makes a list that was closed current again, to add to its end.
static void
reopenList(Lowerer *lowP, StmtList *listP)
{
    listP->outerPP = lowP->lastPP;
    lowP->lastPP = listP->lastPP;
}

// Makes the list before this one current again.
static void
closeList(Lowerer *lowP, StmtList *listP)
{
    listP->lastPP = lowP->lastPP;
    lowP->lastPP = listP->outerPP;
}

// Adds a list's statements to the current one.
static void
joinList(Lowerer *lowP, const StmtList *listP)
{
    if( listP->firstP )
    {
        *lowP->lastPP = listP->firstP;
        lowP->lastPP = listP->lastPP;
    }
}

// Returns a new temporary of the routine.
static Object *
newTemporary(Lowerer *lowP)
{
Object *objectP;
SourcePos pos = { 0 };

    objectP = newLocal(lowP->compP, lowP->routineP, "T", pos, STORE_TEMPORARY, 1);
    objectP->cNameP = arenaPrint(&lowP->compP->arena, "T%d", ++lowP->routineP->temporaries);
    return( objectP );
}

// Returns the value of a scalar segment.
static Node *
fetchObject(Lowerer *lowP, SourcePos pos, Object *objectP)
{
    return( makeFetch(lowP->compP, pos, makeName(lowP->compP, pos, objectP)) );
}

// Adds a statement that stores a value in a scalar segment.
static void
storeObject(Lowerer *lowP, SourcePos pos, Object *objectP, Node *valueP)
{
    emit(lowP, STMT_ASSIGN, makeAssign(lowP->compP, pos, makeName(lowP->compP, pos, objectP), valueP));
}

// Reports the address of a routine in an am1 file where it is used as a value.
// C has no name for such a routine.
static void
checkName(Compiler *compP, const Node *nodeP)
{
    if( nodeP && isAm1Linkage(nodeP->objectP->linkageP) )
    {
        reportError(compP, nodeP->pos, "'%s' is in an am1 file, and its address can only be called", nodeP->objectP->nameP);
    }
}

// Returns true if nothing that the program does later changes the value of an expression.
static bool
isStable(const Node *nodeP)
{
    return( isConstant(nodeP) || (nodeP->kind == NODE_NAME)
        || ((nodeP->kind == NODE_POINTER) && (nodeP->leftP->kind == NODE_NAME))
        || ((nodeP->kind == NODE_FETCH) && !nodeP->positionP && !nodeP->isChar && (nodeP->leftP->kind == NODE_NAME)
        && (nodeP->leftP->objectP->storage == STORE_TEMPORARY)) );
}

// Returns true if an expression can be written twice at no cost.
static bool
isSimple(const Node *nodeP)
{
    return( isStable(nodeP) || ((nodeP->kind == NODE_FETCH) && !nodeP->positionP && !nodeP->isChar
        && (nodeP->leftP->kind == NODE_NAME) && !nodeP->leftP->objectP->isVolatile) );
}

// Stores an expression's value in a temporary now, and returns a fetch of the temporary.
static Node *
hold(Lowerer *lowP, Node *nodeP)
{
Object *objectP;

    objectP = newTemporary(lowP);
    storeObject(lowP, nodeP->pos, objectP, nodeP);
    return( fetchObject(lowP, nodeP->pos, objectP) );
}

// Returns an expression, or a fetch of a temporary with its value if something later can
// change the value.
static Node *
capture(Lowerer *lowP, Node *nodeP)
{
    return( isStable(nodeP)?nodeP:hold(lowP, nodeP) );
}

// Returns an expression's value as the operand of an instruction.
static Node *
asAm1Operand(Lowerer *lowP, Node *nodeP)
{
    return( isAm1Operand(nodeP)?nodeP:hold(lowP, nodeP) );
}

// Returns an expression that can be written twice.
static Node *
simplify(Lowerer *lowP, Node *nodeP)
{
    return( isSimple(nodeP)?nodeP:capture(lowP, nodeP) );
}

// Lowers operands from left to right, and replaces each by its lowered form.
// An operand can be NULL.
static void
lowerOperands(Lowerer *lowP, Node **operandsPP, int count)
{
int i;
int j;
bool isOrdered;
bool hasEffects;
bool keepsOrder;

    for( i = 0; i < count; i++ )
    {
        if( !operandsPP[i] )
        {
            continue;
        }
        isOrdered = operandsPP[i]->isOrdered;
        hasEffects = operandsPP[i]->hasEffects;
        keepsOrder = false;
        for( j = i + 1; j < count; j++ )
        {
            keepsOrder = keepsOrder || (operandsPP[j]
                && ((isOrdered && operandsPP[j]->hasEffects) || (hasEffects && operandsPP[j]->isOrdered)));
        }
        operandsPP[i] = lowerValue(lowP, operandsPP[i]);
        if( keepsOrder )
        {
            operandsPP[i] = capture(lowP, operandsPP[i]);
        }
    }
}

// Returns a copy of a node with other operands.
static Node *
withOperands(Lowerer *lowP, const Node *nodeP, Node *leftP, Node *rightP)
{
Node *copyP;

    copyP = copyNode(lowP->compP, nodeP->pos, nodeP);
    copyP->leftP = leftP;
    copyP->rightP = rightP;
    return( copyP );
}

// Returns true if a field is known to have no bits.
static bool
isEmptyField(const Node *nodeP)
{
    return( nodeP->sizeP && isConstant(nodeP->sizeP) && (signedValue(nodeP->sizeP->value) == 0) );
}

// Returns true if an address can be written twice at little cost.
static bool
isSimpleAddress(const Node *nodeP)
{
    return( isSimple(nodeP) || ((nodeP->kind == NODE_BINARY) && (nodeP->op == OP_ADD)
        && (nodeP->leftP->kind == NODE_NAME) && isSimple(nodeP->rightP)) );
}

// Adds the instructions of a node to the current list.
static void
emitInstructions(Lowerer *lowP, Node *nodeP, Am1Part *partsP)
{
    emit(lowP, STMT_INSTRUCTIONS, nodeP)->partsP = partsP;
}

// Lowers an assignment.
// Returns its value if that is used, else NULL.
static Node *
lowerAssign(Lowerer *lowP, const Node *nodeP, bool isUsed)
{
Node *partsPP[4];
Node *assignP;
bool isField;
bool isEffect;

    partsPP[0] = nodeP->leftP;
    partsPP[1] = nodeP->positionP;
    partsPP[2] = nodeP->sizeP;
    partsPP[3] = nodeP->rightP;
    isField = (nodeP->positionP != NULL);
    isEffect = nodeP->rightP->hasEffects;
    if( isEmptyField(nodeP) )
    {
        // Nothing is stored, but the effects of the parts must still happen.
        lowerEffect(lowP, nodeP->leftP);
        lowerEffect(lowP, nodeP->positionP);
        return( capture(lowP, lowerValue(lowP, nodeP->rightP)) );
    }
    lowerOperands(lowP, partsPP, 4);
    assignP = withOperands(lowP, nodeP, partsPP[0], partsPP[3]);
    if( isUsed && isIncrement(assignP) )
    {
        // The value is the result of the addition, with no second fetch.
        return( hold(lowP, assignP) );
    }
    assignP->positionP = partsPP[1];
    assignP->sizeP = partsPP[2];
    if( isUsed || (isField && (isEffect || !isSimple(partsPP[3]))) )
    {
        partsPP[3] = capture(lowP, partsPP[3]);
    }
    if( isField && !isSimpleAddress(partsPP[0]) )
    {
        // The word at the address is both fetched and stored.
        partsPP[0] = capture(lowP, partsPP[0]);
    }
    assignP->leftP = partsPP[0];
    assignP->rightP = partsPP[3];
    emit(lowP, STMT_ASSIGN, assignP);
    return( isUsed?partsPP[3]:NULL );
}

// Warns at a call with a different number of actuals than the routine has formals.
static void
checkActuals(Lowerer *lowP, const Node *nodeP, int count)
{
const Object *objectP;

    if( nodeP->leftP->kind != NODE_NAME )
    {
        return;
    }
    objectP = nodeP->leftP->objectP;
    if( objectP->isRoutine && (objectP->formals >= 0) && (objectP->formals != count) )
    {
        reportWarning(lowP->compP, nodeP->pos, "'%s' has %d formals, and this call has %d actuals", objectP->nameP,
            objectP->formals, count);
    }
}

// Returns 0 for the value of something that is NOVALUE, with a warning.
static Node *
missingValue(Lowerer *lowP, SourcePos pos)
{
    if( lowP->isReachable )
    {
        reportWarning(lowP->compP, pos, "the routine called here is NOVALUE, and its value is used, which is 0");
    }
    return( makeConstant(lowP->compP, pos, 0) );
}

// Lowers a call.
// Returns it as an expression if its value is used, else NULL.
static Node *
lowerCall(Lowerer *lowP, const Node *nodeP, bool isUsed)
{
Node **operandsPP;
Node *callP;
Node *actualP;
NodeList actuals;
int count;
int i;

    count = 1;
    for( actualP = nodeP->listP; actualP; actualP = actualP->nextP )
    {
        count++;
    }
    checkActuals(lowP, nodeP, count - 1);
    operandsPP = arenaAlloc(&lowP->compP->arena, (size_t)count * sizeof(Node *));
    operandsPP[0] = nodeP->leftP;
    for( actualP = nodeP->listP, i = 1; actualP; actualP = actualP->nextP, i++ )
    {
        operandsPP[i] = actualP;
    }
    lowerOperands(lowP, operandsPP, count);
    startList(&actuals);
    for( i = 1; i < count; i++ )
    {
        // One node can be in the lists of two calls.
        appendNode(&actuals, copyNode(lowP->compP, operandsPP[i]->pos, operandsPP[i]));
    }
    callP = withOperands(lowP, nodeP, operandsPP[0], NULL);
    callP->listP = actuals.firstP;
    if( (operandsPP[0]->kind == NODE_NAME) && operandsPP[0]->objectP->isRoutine )
    {
        callP->isNoValue = operandsPP[0]->objectP->isNoValue;
    }
    if( isUsed && !callP->isNoValue )
    {
        return( callP );
    }
    emit(lowP, STMT_EVALUATE, callP);
    return( isUsed?missingValue(lowP, nodeP->pos):NULL );
}

// Returns a routine's vector for the actuals of its signals, with room for at least this many words.
// Each signal fills the vector just before its call, so one vector is enough.
static Object *
signalVector(Lowerer *lowP, int words)
{
Object *objectP;
SourcePos pos = { 0 };

    if( !(objectP = lowP->routineP->signalP) )
    {
        objectP = newLocal(lowP->compP, lowP->routineP, "SIGNAL", pos, STORE_TEMPORARY, words);
        objectP->cNameP = "SIGNAL";
        lowP->routineP->signalP = objectP;
    }
    objectP->words = (words > objectP->words)?words:objectP->words;
    return( objectP );
}

// Lowers a SIGNAL, a SIGNAL_STOP or a SETUNWIND.
// Returns its value if that is used, else NULL.
static Node *
lowerSignal(Lowerer *lowP, const Node *nodeP, bool isUsed)
{
Compiler *compP;
Node **operandsPP;
Node *actualP;
Node *callP;
Object *vectorP;
int count;
int i;

    compP = lowP->compP;
    count = 0;
    for( actualP = nodeP->listP; actualP; actualP = actualP->nextP )
    {
        count++;
    }
    callP = newNode(compP, NODE_CALL, nodeP->pos);
    callP->leftP = makeName(compP, nodeP->pos, nodeP->objectP);
    callP->isNoValue = nodeP->isNoValue;
    if( count )
    {
        operandsPP = arenaAlloc(&compP->arena, (size_t)count * sizeof(Node *));
        for( actualP = nodeP->listP, i = 0; actualP; actualP = actualP->nextP, i++ )
        {
            operandsPP[i] = actualP;
        }
        lowerOperands(lowP, operandsPP, count);
        for( actualP = nodeP->listP, i = 0; actualP; actualP = actualP->nextP, i++ )
        {
            if( actualP->hasEffects )
            {
                // A signal in an actual uses the same vector.
                operandsPP[i] = capture(lowP, operandsPP[i]);
            }
        }
        vectorP = signalVector(lowP, count + 1);
        storeWord(lowP, nodeP->pos, vectorP, makeConstant(compP, nodeP->pos, 0), makeConstant(compP, nodeP->pos, count));
        for( i = 0; i < count; i++ )
        {
            storeWord(lowP, nodeP->pos, vectorP, makeConstant(compP, nodeP->pos, i + 1), operandsPP[i]);
        }
        callP->listP = makeName(compP, nodeP->pos, vectorP);
    }
    if( isUsed && !nodeP->isNoValue )
    {
        return( callP );
    }
    emit(lowP, STMT_EVALUATE, callP);
    if( !isUsed )
    {
        return( NULL );
    }
    if( lowP->isReachable )
    {
        reportWarning(compP, nodeP->pos, "'%s' has no value, and it is used as 0", nodeP->textP);
    }
    return( makeConstant(compP, nodeP->pos, 0) );
}

// Lowers the instructions of a machine function.
// Returns their value if it is used, else NULL.
static Node *
lowerInstructions(Lowerer *lowP, const Node *nodeP, bool isUsed)
{
Node *partsPP[REGISTER_COUNT] = { NULL };
Node *copyP;
Node *operandP;
NodeList operands;
Object *valueP;
MachineCode code;
int count;
int i;

    code = nodeP->machineP->code;
    count = 0;
    for( i = 0, operandP = nodeP->listP; i < REGISTER_COUNT; i++ )
    {
        if( nodeP->machineP->inputs & (1u << i) )
        {
            partsPP[count++] = operandP;
            operandP = operandP->nextP;
        }
    }
    lowerOperands(lowP, partsPP, count);
    startList(&operands);
    for( i = 0; i < count; i++ )
    {
        appendNode(&operands, copyNode(lowP->compP, nodeP->pos, asAm1Operand(lowP, partsPP[i])));
    }
    // The segments for the outputs follow the operands.
    for( ; operandP; operandP = operandP->nextP )
    {
        appendNode(&operands, copyNode(lowP->compP, nodeP->pos, operandP));
    }
    copyP = copyNode(lowP->compP, nodeP->pos, nodeP);
    copyP->listP = operands.firstP;
    valueP = NULL;
    if( (isUsed && !nodeP->isNoValue) || (code == MACHINE_IOTSKIP) || (code == MACHINE_MACHSKIP) )
    {
        valueP = newTemporary(lowP);
    }
    emitInstructions(lowP, copyP, makeMachineText(lowP->compP, lowP->routineP, copyP, valueP));
    if( !isUsed )
    {
        return( NULL );
    }
    return( nodeP->isNoValue?missingValue(lowP, nodeP->pos):fetchObject(lowP, nodeP->pos, valueP) );
}

// Lowers an expression whose value is not used, for its effects.
static void
lowerEffect(Lowerer *lowP, Node *nodeP)
{
    if( !nodeP || !nodeP->hasEffects )
    {
        return;
    }
    switch( nodeP->kind )
    {
    case NODE_ASSIGN:
        lowerAssign(lowP, nodeP, false);
        break;
    case NODE_CALL:
        lowerCall(lowP, nodeP, false);
        break;
    case NODE_INSTRUCTIONS:
        lowerInstructions(lowP, nodeP, false);
        break;
    case NODE_SIGNAL:
        lowerSignal(lowP, nodeP, false);
        break;
    case NODE_ENABLE:
        // The handler was established before the routine's actions.
        break;
    case NODE_FETCH:
    case NODE_NEGATE:
    case NODE_NOT:
    case NODE_BINARY:
    case NODE_ABS:
    case NODE_SIGN:
    case NODE_EXTREME:
    case NODE_REF:
    case NODE_POINTER:
        lowerEffect(lowP, nodeP->leftP);
        lowerEffect(lowP, nodeP->positionP);
        lowerEffect(lowP, nodeP->sizeP);
        lowerEffect(lowP, nodeP->rightP);
        break;
    default:
        lowerTo(lowP, nodeP, gNowhere);
        break;
    }
}

// Ends the routine's ENABLE, if it has one, before the routine returns.
// Returns the value to return, which is evaluated first since its expression can still signal.
static Node *
disable(Lowerer *lowP, Node *valueP)
{
    if( !lowP->routineP->enableP )
    {
        return( valueP );
    }
    if( valueP && !isSimple(valueP) )
    {
        valueP = hold(lowP, valueP);
    }
    emit(lowP, STMT_DISABLE, NULL);
    return( valueP );
}

// Sends a value to its destination.
static void
deliver(Lowerer *lowP, SourcePos pos, Node *valueP, Destination to)
{
    if( to.kind == TO_TEMPORARY )
    {
        storeObject(lowP, pos, to.objectP, valueP);
    }
    else if( to.kind == TO_RETURN )
    {
        valueP = disable(lowP, valueP);
        emit(lowP, STMT_RETURN, valueP);
        lowP->isReachable = false;
    }
}

// Gives 0 where a value is used and there is none, with a warning.
static void
deliverMissing(Lowerer *lowP, SourcePos pos, const char *whatP, Destination to)
{
    if( (to.kind != TO_NOWHERE) && lowP->isReachable )
    {
        reportWarning(lowP->compP, pos, "%s has no value, and it is used as 0", whatP);
        deliver(lowP, pos, makeConstant(lowP->compP, pos, 0), to);
    }
}

// Lowers the end of a block or a loop that a LEAVE or EXITLOOP can end from inside.
static void
closeTarget(Lowerer *lowP, const Target *targetP)
{
    if( targetP->isLeft )
    {
        lowP->isReachable = true;
        if( targetP->number )
        {
            emit(lowP, STMT_LABEL, NULL)->number = targetP->number;
        }
    }
}

// Lowers a LEAVE or EXITLOOP.
static void
lowerLeave(Lowerer *lowP, const Node *nodeP, Target *targetP, const char *whatP)
{
    if( nodeP->leftP )
    {
        lowerTo(lowP, nodeP->leftP, targetP->to);
    }
    else
    {
        deliverMissing(lowP, nodeP->pos, whatP, targetP->to);
    }
    if( !lowP->isReachable )
    {
        return;
    }
    targetP->isLeft = true;
    if( lowP->breakP == targetP )
    {
        emit(lowP, STMT_BREAK, NULL);
    }
    else
    {
        if( !targetP->number )
        {
            targetP->number = ++lowP->routineP->targets;
        }
        emit(lowP, STMT_GOTO, NULL)->number = targetP->number;
    }
    lowP->isReachable = false;
}

// Lowers a RETURN.
static void
lowerReturn(Lowerer *lowP, const Node *nodeP)
{
    if( lowP->routineP->objectP->isNoValue )
    {
        lowerEffect(lowP, nodeP->leftP);
        disable(lowP, NULL);
        emit(lowP, STMT_RETURN, NULL);
        lowP->isReachable = false;
    }
    else if( nodeP->leftP )
    {
        lowerTo(lowP, nodeP->leftP, gReturn);
    }
    else
    {
        deliverMissing(lowP, nodeP->pos, "this RETURN", gReturn);
    }
}

// Lowers a block's actions, except the last if that is the block's value.
// Returns the value's node, or NULL if the block has none.
static Node *
lowerActions(Lowerer *lowP, const Node *blockP)
{
Node *itemP;

    for( itemP = blockP->listP; itemP; itemP = itemP->nextP )
    {
        if( !itemP->nextP && blockP->hasValue )
        {
            return( itemP );
        }
        lowerTo(lowP, itemP, gNowhere);
    }
    return( NULL );
}

// Lowers a block.
static void
lowerBlock(Lowerer *lowP, const Node *nodeP, Destination to)
{
Target target = { 0 };
Node *valueP;

    target.to = to;
    if( nodeP->labelP )
    {
        nodeP->labelP->targetP = &target;
    }
    if( (valueP = lowerActions(lowP, nodeP)) )
    {
        lowerTo(lowP, valueP, to);
    }
    else
    {
        deliverMissing(lowP, nodeP->pos, (nodeP == lowP->routineP->bodyP)?
            "the routine is not NOVALUE, and its block":"the block", to);
    }
    closeTarget(lowP, &target);
}

// Returns the opposite of a test.
static Node *
negateTest(Lowerer *lowP, Node *testP)
{
    return( (testP->kind == NODE_NOT)?testP->leftP:makeUnary(lowP->compP, testP->pos, NODE_NOT, testP) );
}

// Adds an IF whose test and parts are lowered.
// If the program never gets past the THEN part, the ELSE part follows the IF with no else.
static void
emitIf(Lowerer *lowP, Node *testP, const StmtList *thenP, bool endsThen, const StmtList *elseP, bool endsElse)
{
Stmt *stmtP;

    if( !thenP->firstP && elseP->firstP )
    {
        stmtP = emit(lowP, STMT_IF, negateTest(lowP, testP));
        stmtP->bodyP = elseP->firstP;
    }
    else
    {
        stmtP = emit(lowP, STMT_IF, testP);
        stmtP->bodyP = thenP->firstP;
        if( endsThen )
        {
            stmtP->elseP = elseP->firstP;
        }
        else
        {
            joinList(lowP, elseP);
        }
    }
    lowP->isReachable = endsThen || endsElse;
}

// Lowers an IF.
static void
lowerIf(Lowerer *lowP, const Node *nodeP, Destination to)
{
Node *testP;
StmtList thenList;
StmtList elseList;
bool isReachable;
bool endsThen;
bool endsElse;

    testP = lowerTest(lowP, nodeP->testP);
    isReachable = lowP->isReachable;
    if( isConstant(testP) )
    {
        // Errors in the part that is never done are still reported.
        lowP->isReachable = isReachable && (testP->value & 1);
    }
    openList(lowP, &thenList);
    lowerTo(lowP, nodeP->leftP, to);
    closeList(lowP, &thenList);
    endsThen = lowP->isReachable;
    lowP->isReachable = isReachable && (!isConstant(testP) || !(testP->value & 1));
    openList(lowP, &elseList);
    if( nodeP->rightP )
    {
        lowerTo(lowP, nodeP->rightP, to);
    }
    else
    {
        deliverMissing(lowP, nodeP->pos, "an IF with no ELSE", to);
    }
    closeList(lowP, &elseList);
    endsElse = lowP->isReachable;
    lowP->isReachable = isReachable;
    if( isConstant(testP) )
    {
        joinList(lowP, &thenList);
        joinList(lowP, &elseList);
        lowP->isReachable = endsThen || endsElse;
        return;
    }
    if( thenList.firstP || elseList.firstP || nodeP->testP->hasEffects )
    {
        emitIf(lowP, testP, &thenList, endsThen, &elseList, endsElse);
    }
}

// Lowers an IF that is an operand.
// It stays an expression if its parts need no statements.
static Node *
lowerIfValue(Lowerer *lowP, const Node *nodeP)
{
Node *testP;
Node *thenP;
Node *elseP;
Node *resultP;
Object *objectP;
StmtList thenList;
StmtList elseList;
bool isReachable;
bool endsThen;
bool endsElse;

    testP = lowerTest(lowP, nodeP->testP);
    isReachable = lowP->isReachable;
    openList(lowP, &thenList);
    thenP = lowerValue(lowP, nodeP->leftP);
    closeList(lowP, &thenList);
    endsThen = lowP->isReachable;
    lowP->isReachable = isReachable;
    openList(lowP, &elseList);
    if( nodeP->rightP )
    {
        elseP = lowerValue(lowP, nodeP->rightP);
    }
    else
    {
        elseP = makeConstant(lowP->compP, nodeP->pos, 0);
        reportWarning(lowP->compP, nodeP->pos, "an IF with no ELSE has no value, and it is used as 0");
    }
    closeList(lowP, &elseList);
    endsElse = lowP->isReachable;
    lowP->isReachable = isReachable;
    if( !thenList.firstP && !elseList.firstP )
    {
        if( isConstant(testP) )
        {
            return( (testP->value & 1)?thenP:elseP );
        }
        resultP = newNode(lowP->compP, NODE_CONDITION, nodeP->pos);
        resultP->testP = testP;
        resultP->leftP = thenP;
        resultP->rightP = elseP;
        return( resultP );
    }
    objectP = newTemporary(lowP);
    lowP->isReachable = endsThen;
    reopenList(lowP, &thenList);
    storeObject(lowP, nodeP->pos, objectP, thenP);
    closeList(lowP, &thenList);
    lowP->isReachable = endsElse;
    reopenList(lowP, &elseList);
    storeObject(lowP, nodeP->pos, objectP, elseP);
    closeList(lowP, &elseList);
    lowP->isReachable = isReachable;
    emitIf(lowP, testP, &thenList, endsThen, &elseList, endsElse);
    return( fetchObject(lowP, nodeP->pos, objectP) );
}

// Returns a test's value as 1 or 0.
static Node *
flagValue(Lowerer *lowP, Node *testP)
{
Node *nodeP;

    if( isConstant(testP) )
    {
        return( makeConstant(lowP->compP, testP->pos, testP->value & 1) );
    }
    nodeP = newNode(lowP->compP, NODE_CONDITION, testP->pos);
    nodeP->testP = testP;
    nodeP->leftP = makeConstant(lowP->compP, testP->pos, 1);
    nodeP->rightP = makeConstant(lowP->compP, testP->pos, 0);
    return( nodeP );
}

// Lowers an expression whose low bit is a test.
// The right operand of AND and OR is not evaluated if the left one decides.
static Node *
lowerTest(Lowerer *lowP, Node *nodeP)
{
Node *leftP;
Node *rightP;
Object *objectP;
StmtList list;
Stmt *stmtP;
bool isReachable;

    if( (nodeP->kind != NODE_BINARY) || ((nodeP->op != OP_AND) && (nodeP->op != OP_OR)) )
    {
        return( lowerValue(lowP, nodeP) );
    }
    leftP = lowerTest(lowP, nodeP->leftP);
    isReachable = lowP->isReachable;
    openList(lowP, &list);
    rightP = lowerTest(lowP, nodeP->rightP);
    closeList(lowP, &list);
    if( !list.firstP )
    {
        return( withOperands(lowP, nodeP, leftP, rightP) );
    }
    objectP = newTemporary(lowP);
    reopenList(lowP, &list);
    storeObject(lowP, nodeP->pos, objectP, flagValue(lowP, rightP));
    closeList(lowP, &list);
    lowP->isReachable = isReachable;
    storeObject(lowP, nodeP->pos, objectP, flagValue(lowP, leftP));
    leftP = fetchObject(lowP, nodeP->pos, objectP);
    stmtP = emit(lowP, STMT_IF, (nodeP->op == OP_AND)?leftP:negateTest(lowP, leftP));
    stmtP->bodyP = list.firstP;
    return( fetchObject(lowP, nodeP->pos, objectP) );
}

// Returns an IF made from an action of a SELECT or CASE.
static Node *
makeIf(Lowerer *lowP, SourcePos pos, Node *testP, Node *thenP, Node *elseP)
{
Node *nodeP;

    nodeP = newNode(lowP->compP, NODE_IF, pos);
    nodeP->testP = testP;
    nodeP->leftP = thenP;
    nodeP->rightP = elseP;
    markNode(nodeP);
    return( nodeP );
}

// Returns the test for one of an action's labels, or NULL if it has none.
static Node *
rangesTest(Lowerer *lowP, const Range *rangeP, Node *selectorP, bool isUnsigned)
{
Compiler *compP;
Node *testP;
Node *nodeP;
SourcePos pos;

    compP = lowP->compP;
    testP = NULL;
    for( ; rangeP; rangeP = rangeP->nextP )
    {
        pos = rangeP->lowP->pos;
        if( rangeP->highP )
        {
            nodeP = makeBinary(compP, pos, OP_AND,
                makeBinary(compP, pos, isUnsigned?OP_GEQU:OP_GEQ, selectorP, rangeP->lowP),
                makeBinary(compP, pos, isUnsigned?OP_LEQU:OP_LEQ, selectorP, rangeP->highP));
        }
        else
        {
            nodeP = makeBinary(compP, pos, OP_EQL, selectorP, rangeP->lowP);
        }
        testP = testP?makeBinary(compP, pos, OP_OR, testP, nodeP):nodeP;
    }
    return( testP );
}

// Returns a SELECTONE as nested IFs.
// The value is -1 if no label matches.
static Node *
selectOneTree(Lowerer *lowP, const Node *nodeP, const Arm *armP, Node *selectorP)
{
Node *testP;

    if( !armP )
    {
        return( makeNumber(lowP->compP, nodeP->pos, -1) );
    }
    testP = rangesTest(lowP, armP->rangesP, selectorP, nodeP->isUnsigned);
    if( armP->isOtherwise || !testP )
    {
        return( armP->actionP );
    }
    return( makeIf(lowP, armP->pos, testP, armP->actionP, selectOneTree(lowP, nodeP, armP->nextP, selectorP)) );
}

// Lowers the actions of a SELECT that is not a SELECTONE, where each match is done.
static void
lowerSelectAll(Lowerer *lowP, const Node *nodeP, Node *selectorP, Destination to)
{
const Arm *armP;
Object *matchedP;
Node *testP;
Node *leftP;
StmtList list;
Stmt *stmtP;
bool isReachable;

    matchedP = NULL;
    for( armP = nodeP->armsP; armP; armP = armP->nextP )
    {
        // Only an OTHERWISE that is not the first action needs to know whether something matched.
        if( armP->isOtherwise && (armP != nodeP->armsP) )
        {
            matchedP = newTemporary(lowP);
        }
    }
    if( matchedP )
    {
        storeObject(lowP, nodeP->pos, matchedP, makeConstant(lowP->compP, nodeP->pos, 0));
    }
    for( armP = nodeP->armsP; armP; armP = armP->nextP )
    {
        testP = rangesTest(lowP, armP->rangesP, selectorP, nodeP->isUnsigned);
        if( armP->isOtherwise && matchedP )
        {
            leftP = makeUnary(lowP->compP, armP->pos, NODE_NOT, fetchObject(lowP, armP->pos, matchedP));
            testP = testP?makeBinary(lowP->compP, armP->pos, OP_OR, leftP, testP):leftP;
        }
        if( armP->isAlways || (armP->isOtherwise && !matchedP) )
        {
            testP = makeConstant(lowP->compP, armP->pos, 1);
        }
        testP = lowerTest(lowP, testP);
        if( isConstant(testP) && !(testP->value & 1) )
        {
            continue;
        }
        isReachable = lowP->isReachable;
        openList(lowP, &list);
        if( matchedP && armP->nextP )
        {
            storeObject(lowP, armP->pos, matchedP, makeConstant(lowP->compP, armP->pos, 1));
        }
        lowerTo(lowP, armP->actionP, to);
        closeList(lowP, &list);
        if( isConstant(testP) )
        {
            joinList(lowP, &list);
            continue;
        }
        lowP->isReachable = isReachable;
        stmtP = emit(lowP, STMT_IF, testP);
        stmtP->bodyP = list.firstP;
    }
}

// Lowers a SELECT of any form.
static void
lowerSelect(Lowerer *lowP, const Node *nodeP, Destination to)
{
Node *selectorP;
Destination valueTo;

    selectorP = capture(lowP, lowerValue(lowP, nodeP->testP));
    if( nodeP->isOne )
    {
        lowerTo(lowP, selectOneTree(lowP, nodeP, nodeP->armsP, selectorP), to);
        return;
    }
    if( to.kind == TO_NOWHERE )
    {
        lowerSelectAll(lowP, nodeP, selectorP, to);
        return;
    }
    // Later actions can replace the value, so it is not returned before the last.
    valueTo.kind = TO_TEMPORARY;
    valueTo.objectP = (to.kind == TO_TEMPORARY)?to.objectP:newTemporary(lowP);
    storeObject(lowP, nodeP->pos, valueTo.objectP, makeNumber(lowP->compP, nodeP->pos, -1));
    lowerSelectAll(lowP, nodeP, selectorP, valueTo);
    if( to.kind == TO_RETURN )
    {
        deliver(lowP, nodeP->pos, fetchObject(lowP, nodeP->pos, valueTo.objectP), to);
    }
}

// Returns a CASE as nested IFs, for a range too long for a switch.
// The actions with only values are first, then OUTRANGE, and INRANGE is what is left.
static Node *
caseTree(Lowerer *lowP, const Node *nodeP, Node *selectorP)
{
const Arm *armP;
const Arm *inrangeP;
const Arm *outrangeP;
Compiler *compP;
Node *resultP;
Node *testP;
Node *outP;

    compP = lowP->compP;
    inrangeP = NULL;
    outrangeP = NULL;
    for( armP = nodeP->armsP; armP; armP = armP->nextP )
    {
        inrangeP = armP->isInrange?armP:inrangeP;
        outrangeP = armP->isOutrange?armP:outrangeP;
    }
    resultP = inrangeP?inrangeP->actionP:(outrangeP?outrangeP->actionP:NULL);
    if( inrangeP && outrangeP && (inrangeP != outrangeP) )
    {
        outP = makeBinary(compP, outrangeP->pos, OP_OR,
            makeBinary(compP, outrangeP->pos, OP_LSS, selectorP, makeNumber(compP, outrangeP->pos, nodeP->low)),
            makeBinary(compP, outrangeP->pos, OP_GTR, selectorP, makeNumber(compP, outrangeP->pos, nodeP->high)));
        testP = rangesTest(lowP, outrangeP->rangesP, selectorP, false);
        resultP = makeIf(lowP, outrangeP->pos, testP?makeBinary(compP, outrangeP->pos, OP_OR, testP, outP):outP,
            outrangeP->actionP, resultP);
    }
    for( armP = nodeP->armsP; armP; armP = armP->nextP )
    {
        if( armP->isInrange || armP->isOutrange )
        {
            continue;
        }
        // With no other action left, the selector must match this one.
        resultP = !resultP?armP->actionP:
            makeIf(lowP, armP->pos, rangesTest(lowP, armP->rangesP, selectorP, false), armP->actionP, resultP);
    }
    return( resultP );
}

// Adds the values of an action's labels to a switch case.
// coveredP has a byte for each value of the CASE.
static void
listValues(const Node *nodeP, const Arm *armP, char *coveredP, SwitchCase *caseP)
{
const Range *rangeP;
int value;
int last;

    for( rangeP = armP->rangesP; rangeP; rangeP = rangeP->nextP )
    {
        value = signedValue(rangeP->lowP->value);
        last = rangeP->highP?signedValue(rangeP->highP->value):value;
        for( ; value <= last; value++ )
        {
            coveredP[value - nodeP->low] = 1;
            caseP->valuesP[caseP->count++] = value;
        }
    }
}

// Returns how many values the labels of a CASE list, or more than MAX_CASES if it needs tests.
static int
countValues(const Node *nodeP)
{
const Arm *armP;
const Range *rangeP;
long count;
long rest;
bool hasInrange;
bool hasOutrange;

    count = 0;
    hasInrange = false;
    hasOutrange = false;
    for( armP = nodeP->armsP; armP; armP = armP->nextP )
    {
        hasInrange = hasInrange || armP->isInrange;
        hasOutrange = hasOutrange || armP->isOutrange;
        for( rangeP = armP->rangesP; rangeP; rangeP = rangeP->nextP )
        {
            count += rangeP->highP?((signedValue(rangeP->highP->value) - signedValue(rangeP->lowP->value)) + 1):1;
        }
    }
    rest = ((nodeP->high - nodeP->low) + 1) - count;
    if( hasInrange && hasOutrange )
    {
        return( (int)((rest > MAX_REST)?(MAX_CASES + 1):(count + rest)) );
    }
    return( (int)count );
}

// Lowers a CASE to a switch.
static void
lowerSwitch(Lowerer *lowP, const Node *nodeP, Node *selectorP, int count, Destination to)
{
const Arm *armP;
const Target *breakP;
SwitchCase *caseP;
SwitchCase **lastPP;
Stmt *stmtP;
StmtList list;
char *coveredP;
int value;
bool isReachable;
bool isEnded;
bool hasOutrange;

    stmtP = emit(lowP, STMT_SWITCH, selectorP);
    lastPP = &stmtP->casesP;
    coveredP = arenaAlloc(&lowP->compP->arena, (size_t)((nodeP->high - nodeP->low) + 1));
    breakP = lowP->breakP;
    lowP->breakP = NULL;
    isReachable = lowP->isReachable;
    isEnded = false;
    hasOutrange = false;
    for( armP = nodeP->armsP; armP; armP = armP->nextP )
    {
        hasOutrange = hasOutrange || armP->isOutrange;
    }
    for( armP = nodeP->armsP; armP; armP = armP->nextP )
    {
        caseP = arenaAlloc(&lowP->compP->arena, sizeof(SwitchCase));
        caseP->valuesP = arenaAlloc(&lowP->compP->arena, ((size_t)count + 1) * sizeof(int));
        listValues(nodeP, armP, coveredP, caseP);
        for( value = nodeP->low; armP->isInrange && hasOutrange && (value <= nodeP->high); value++ )
        {
            // INRANGE is after every action that has values.
            if( !coveredP[value - nodeP->low] )
            {
                caseP->valuesP[caseP->count++] = value;
            }
        }
        caseP->isDefault = armP->isOutrange || (armP->isInrange && !hasOutrange)
            || (!armP->nextP && !hasOutrange && (to.kind != TO_NOWHERE));
        lowP->isReachable = isReachable;
        openList(lowP, &list);
        lowerTo(lowP, armP->actionP, to);
        isEnded = isEnded || lowP->isReachable;
        emit(lowP, STMT_BREAK, NULL);
        closeList(lowP, &list);
        caseP->bodyP = list.firstP;
        *lastPP = caseP;
        lastPP = &caseP->nextP;
    }
    lowP->breakP = breakP;
    lowP->isReachable = isEnded || (isReachable && !hasOutrange && (to.kind == TO_NOWHERE));
}

// Lowers a CASE.
static void
lowerCase(Lowerer *lowP, const Node *nodeP, Destination to)
{
Node *selectorP;
int count;

    selectorP = lowerValue(lowP, nodeP->testP);
    count = countValues(nodeP);
    if( count > MAX_CASES )
    {
        lowerTo(lowP, caseTree(lowP, nodeP, capture(lowP, selectorP)), to);
    }
    else
    {
        lowerSwitch(lowP, nodeP, selectorP, count, to);
    }
}

// Returns an assignment to a loop's index as a node, for a part of a C for.
static Node *
assignIndex(Lowerer *lowP, SourcePos pos, const Loop *loopP, Node *valueP)
{
    return( makeAssign(lowP->compP, pos, makeName(lowP->compP, pos, loopP->indexP), valueP) );
}

// Returns true if a loop's index can pass its last value without overflowing.
static bool
canPass(const Loop *loopP, const Node *toP, const Node *byP)
{
int last;

    if( !toP || !isConstant(toP) || !isConstant(byP) )
    {
        // A signed loop that ends near the largest number is rare, but an unsigned loop that
        // ends near 0 is common.
        return( !toP || !loopP->isUnsigned );
    }
    if( loopP->isUnsigned )
    {
        return( loopP->isDown?(toP->value >= byP->value):((toP->value + byP->value) < WORD_MASK) );
    }
    last = signedValue(toP->value) + (loopP->isDown?-signedValue(byP->value):signedValue(byP->value));
    return( (last <= MAX_SIGNED) && (last >= -MAX_SIGNED) );
}

// Lowers the body of an indexed loop that stops before its index passes the last value.
static void
lowerBounded(Lowerer *lowP, const Node *nodeP, Node *testP, Node *toP, Node *byP)
{
Compiler *compP;
const Loop *loopP;
Node *indexP;
Node *lastP;
Stmt *stmtP;
StmtList list;
SourcePos pos;

    compP = lowP->compP;
    loopP = nodeP->loopP;
    pos = nodeP->pos;
    indexP = fetchObject(lowP, pos, loopP->indexP);
    stmtP = emit(lowP, STMT_IF, negateTest(lowP, testP));
    openList(lowP, &list);
    emit(lowP, STMT_BREAK, NULL);
    closeList(lowP, &list);
    stmtP->bodyP = list.firstP;
    lowerTo(lowP, loopP->bodyP, gNowhere);
    // The index is less than a step from the last value.
    if( loopP->isUnsigned )
    {
        lastP = makeBinary(compP, pos, OP_LSSU, makeBinary(compP, pos, OP_SUBU, loopP->isDown?indexP:toP,
            loopP->isDown?toP:indexP), byP);
    }
    else
    {
        lastP = makeBinary(compP, pos, loopP->isDown?OP_LSS:OP_GTR, indexP,
            makeBinary(compP, pos, loopP->isDown?OP_ADD:OP_SUB, toP, byP));
    }
    stmtP = emit(lowP, STMT_IF, lastP);
    openList(lowP, &list);
    emit(lowP, STMT_BREAK, NULL);
    closeList(lowP, &list);
    stmtP->bodyP = list.firstP;
    emit(lowP, STMT_ASSIGN, assignIndex(lowP, pos, loopP, makeBinary(compP, pos,
        loopP->isUnsigned?(loopP->isDown?OP_SUBU:OP_ADDU):(loopP->isDown?OP_SUB:OP_ADD), indexP, byP)));
}

// Lowers INCR and DECR.
static void
lowerIndexed(Lowerer *lowP, const Node *nodeP)
{
Compiler *compP;
const Loop *loopP;
Node *partsPP[3];
Node *indexP;
Node *testP;
Stmt *stmtP;
StmtList list;
SourcePos pos;
Operator op;
bool isBefore;

    compP = lowP->compP;
    loopP = nodeP->loopP;
    pos = nodeP->pos;
    partsPP[0] = loopP->fromP;
    partsPP[1] = loopP->toP;
    partsPP[2] = loopP->byP;
    isBefore = loopP->fromP->hasEffects;
    if( isBefore )
    {
        emit(lowP, STMT_ASSIGN, assignIndex(lowP, pos, loopP, lowerValue(lowP, partsPP[0])));
        lowerOperands(lowP, partsPP + 1, 2);
    }
    else
    {
        lowerOperands(lowP, partsPP, 3);
    }
    // The body can change what the last value and the step were computed from.
    partsPP[1] = partsPP[1]?capture(lowP, partsPP[1]):NULL;
    partsPP[2] = capture(lowP, partsPP[2]);
    indexP = fetchObject(lowP, pos, loopP->indexP);
    op = loopP->isUnsigned?(loopP->isDown?OP_GEQU:OP_LEQU):(loopP->isDown?OP_GEQ:OP_LEQ);
    testP = partsPP[1]?makeBinary(compP, pos, op, indexP, partsPP[1]):NULL;
    if( !isBefore && !canPass(loopP, partsPP[1], partsPP[2]) )
    {
        emit(lowP, STMT_ASSIGN, assignIndex(lowP, pos, loopP, partsPP[0]));
        isBefore = true;
    }
    lowP->breakP = loopP->targetP;
    if( canPass(loopP, partsPP[1], partsPP[2]) )
    {
        stmtP = emit(lowP, STMT_FOR, testP);
        stmtP->startP = isBefore?NULL:assignIndex(lowP, pos, loopP, partsPP[0]);
        stmtP->stepP = assignIndex(lowP, pos, loopP, makeBinary(compP, pos,
            loopP->isUnsigned?(loopP->isDown?OP_SUBU:OP_ADDU):(loopP->isDown?OP_SUB:OP_ADD), indexP, partsPP[2]));
        openList(lowP, &list);
        lowerTo(lowP, loopP->bodyP, gNowhere);
        closeList(lowP, &list);
        stmtP->bodyP = list.firstP;
        lowP->isReachable = (testP != NULL);
        return;
    }
    stmtP = emit(lowP, STMT_LOOP, NULL);
    openList(lowP, &list);
    lowerBounded(lowP, nodeP, testP, partsPP[1], partsPP[2]);
    closeList(lowP, &list);
    stmtP->bodyP = list.firstP;
    lowP->isReachable = true;
}

// Lowers the test of a loop, which is true while it goes on.
// Returns NULL if statements in the loop make the test.
static Node *
lowerLoopTest(Lowerer *lowP, const Loop *loopP)
{
Node *testP;
Stmt *stmtP;
StmtList testList;
StmtList breakList;

    openList(lowP, &testList);
    testP = lowerTest(lowP, loopP->testP);
    closeList(lowP, &testList);
    if( !testList.firstP )
    {
        return( loopP->isUntil?negateTest(lowP, testP):testP );
    }
    joinList(lowP, &testList);
    stmtP = emit(lowP, STMT_IF, loopP->isUntil?testP:negateTest(lowP, testP));
    openList(lowP, &breakList);
    emit(lowP, STMT_BREAK, NULL);
    closeList(lowP, &breakList);
    stmtP->bodyP = breakList.firstP;
    return( NULL );
}

// Lowers WHILE and UNTIL, before the body or after it.
static void
lowerTested(Lowerer *lowP, const Node *nodeP)
{
const Loop *loopP;
Node *testP;
Stmt *stmtP;
StmtList list;
bool isReachable;

    loopP = nodeP->loopP;
    stmtP = emit(lowP, STMT_LOOP, NULL);
    stmtP->testsLast = loopP->testsLast;
    lowP->breakP = loopP->targetP;
    openList(lowP, &list);
    if( loopP->testsLast )
    {
        lowerTo(lowP, loopP->bodyP, gNowhere);
        // A body that never gets to its end does not get to the test.
        isReachable = lowP->isReachable;
        testP = isReachable?lowerLoopTest(lowP, loopP):makeConstant(lowP->compP, nodeP->pos, 1);
    }
    else
    {
        isReachable = lowP->isReachable;
        testP = lowerLoopTest(lowP, loopP);
        lowerTo(lowP, loopP->bodyP, gNowhere);
    }
    closeList(lowP, &list);
    stmtP->bodyP = list.firstP;
    if( testP && isConstant(testP) && (testP->value & 1) )
    {
        testP = NULL;
        isReachable = false;
    }
    stmtP->nodeP = testP;
    lowP->isReachable = isReachable;
}

// Lowers a loop.
// Its value is -1 unless an EXITLOOP gives another.
static void
lowerLoop(Lowerer *lowP, const Node *nodeP, Destination to)
{
Target target = { 0 };
const Target *breakP;
bool isReachable;

    target.to = to;
    nodeP->loopP->targetP = &target;
    breakP = lowP->breakP;
    isReachable = lowP->isReachable;
    if( to.kind == TO_TEMPORARY )
    {
        storeObject(lowP, nodeP->pos, to.objectP, makeNumber(lowP->compP, nodeP->pos, -1));
    }
    if( nodeP->loopP->indexP )
    {
        lowerIndexed(lowP, nodeP);
    }
    else
    {
        lowerTested(lowP, nodeP);
    }
    lowP->breakP = breakP;
    lowP->isReachable = lowP->isReachable && isReachable;
    closeTarget(lowP, &target);
    if( to.kind == TO_RETURN )
    {
        deliver(lowP, nodeP->pos, makeNumber(lowP->compP, nodeP->pos, -1), to);
    }
}

// Adds an assignment to one word of a segment.
static void
storeWord(Lowerer *lowP, SourcePos pos, Object *objectP, Node *indexP, Node *valueP)
{
    emit(lowP, STMT_ASSIGN, makeAssign(lowP->compP, pos,
        makeIndex(lowP->compP, pos, makeName(lowP->compP, pos, objectP), indexP), valueP));
}

// Adds a loop that stores one value in words of a segment.
static void
storeRun(Lowerer *lowP, SourcePos pos, Object *objectP, int first, int count, Node *valueP)
{
Compiler *compP;
Object *indexP;
Stmt *stmtP;
StmtList list;
Node *fetchP;

    compP = lowP->compP;
    indexP = newTemporary(lowP);
    fetchP = fetchObject(lowP, pos, indexP);
    stmtP = emit(lowP, STMT_FOR, makeBinary(compP, pos, OP_LSS, fetchP, makeNumber(compP, pos, first + count)));
    stmtP->startP = makeAssign(compP, pos, makeName(compP, pos, indexP), makeNumber(compP, pos, first));
    stmtP->stepP = makeAssign(compP, pos, makeName(compP, pos, indexP),
        makeBinary(compP, pos, OP_ADD, fetchP, makeConstant(compP, pos, 1)));
    openList(lowP, &list);
    storeWord(lowP, pos, objectP, fetchP, valueP);
    closeList(lowP, &list);
    stmtP->bodyP = list.firstP;
}

// Lowers each initial value once, and stores the words that the values make.
// Returns the index of the word after them.
static int
expandItems(Lowerer *lowP, InitItem *itemP, Node **wordsPP, int at, int limit)
{
int i;
int start;
int j;

    for( ; itemP; itemP = itemP->nextP )
    {
        if( itemP->groupP )
        {
            start = at;
            at = itemP->count?expandItems(lowP, itemP->groupP, wordsPP, at, limit):at;
            for( i = 1, j = at - start; i < itemP->count; i++ )
            {
                memcpy(wordsPP + at, wordsPP + start, (size_t)j * sizeof(Node *));
                at += j;
            }
            continue;
        }
        wordsPP[at++] = simplify(lowP, lowerValue(lowP, itemP->valueP));
    }
    return( at );
}

// Lowers the INITIAL of a local segment.
// The words with no value are 0.
static void
lowerInitial(Lowerer *lowP, const Node *nodeP)
{
Object *objectP;
Node **wordsPP;
int i;
int run;

    objectP = nodeP->objectP;
    wordsPP = arenaAlloc(&lowP->compP->arena, ((size_t)objectP->words + 1) * sizeof(Node *));
    for( i = expandItems(lowP, objectP->initP, wordsPP, 0, objectP->words); i < objectP->words; i++ )
    {
        wordsPP[i] = makeConstant(lowP->compP, nodeP->pos, 0);
    }
    for( i = 0; i < objectP->words; i += run )
    {
        run = 1;
        while( isConstant(wordsPP[i]) && ((i + run) < objectP->words) && isConstant(wordsPP[i + run])
            && (wordsPP[i + run]->value == wordsPP[i]->value) )
        {
            run++;
        }
        if( run > SHORT_RUN )
        {
            storeRun(lowP, nodeP->pos, objectP, i, run, wordsPP[i]);
        }
        else
        {
            run = 1;
            storeWord(lowP, nodeP->pos, objectP, makeConstant(lowP->compP, nodeP->pos, i), wordsPP[i]);
        }
    }
}

// Lowers an expression and sends its value to its destination.
static void
lowerTo(Lowerer *lowP, Node *nodeP, Destination to)
{
Stmt *stmtP;

    switch( nodeP->kind )
    {
    case NODE_BLOCK:
        lowerBlock(lowP, nodeP, to);
        break;
    case NODE_IF:
        lowerIf(lowP, nodeP, to);
        break;
    case NODE_CASE:
        lowerCase(lowP, nodeP, to);
        break;
    case NODE_SELECT:
        lowerSelect(lowP, nodeP, to);
        break;
    case NODE_LOOP:
        lowerLoop(lowP, nodeP, to);
        break;
    case NODE_LEAVE:
        lowerLeave(lowP, nodeP, nodeP->labelP->targetP, "this LEAVE");
        break;
    case NODE_EXITLOOP:
        lowerLeave(lowP, nodeP, nodeP->loopP->targetP, "this EXITLOOP");
        break;
    case NODE_RETURN:
        lowerReturn(lowP, nodeP);
        break;
    case NODE_COMMENT:
        stmtP = emit(lowP, STMT_COMMENT, NULL);
        stmtP->textP = nodeP->textP;
        break;
    case NODE_INITIALIZE:
        lowerInitial(lowP, nodeP);
        break;
    default:
        if( to.kind == TO_NOWHERE )
        {
            lowerEffect(lowP, nodeP);
        }
        else
        {
            deliver(lowP, nodeP->pos, lowerValue(lowP, nodeP), to);
        }
        break;
    }
}

// Lowers a control expression that is an operand, through a temporary.
static Node *
lowerControl(Lowerer *lowP, Node *nodeP)
{
Destination to;

    to.kind = TO_TEMPORARY;
    to.objectP = newTemporary(lowP);
    lowerTo(lowP, nodeP, to);
    return( lowP->isReachable?fetchObject(lowP, nodeP->pos, to.objectP):makeConstant(lowP->compP, nodeP->pos, 0) );
}

// Lowers a fetch.
static Node *
lowerFetch(Lowerer *lowP, const Node *nodeP)
{
Node *partsPP[3];
Node *resultP;

    if( isEmptyField(nodeP) )
    {
        lowerEffect(lowP, nodeP->leftP);
        lowerEffect(lowP, nodeP->positionP);
        return( makeConstant(lowP->compP, nodeP->pos, 0) );
    }
    partsPP[0] = nodeP->leftP;
    partsPP[1] = nodeP->positionP;
    partsPP[2] = nodeP->sizeP;
    lowerOperands(lowP, partsPP, 3);
    resultP = withOperands(lowP, nodeP, partsPP[0], NULL);
    resultP->positionP = partsPP[1];
    resultP->sizeP = partsPP[2];
    return( resultP );
}

// Lowers an expression whose value is used.
// Returns the lowered expression, which has no block, IF or loop in it.
static Node *
lowerValue(Lowerer *lowP, Node *nodeP)
{
Node *partsPP[2];
Object *objectP;
Node *valueP;

    switch( nodeP->kind )
    {
    case NODE_CONSTANT:
        return( nodeP );
    case NODE_NAME:
        checkName(lowP->compP, nodeP);
        return( resolveValue(lowP->compP, nodeP) );
    case NODE_LINKED:
        return( resolveValue(lowP->compP, nodeP) );
    case NODE_FETCH:
        return( lowerFetch(lowP, nodeP) );
    case NODE_POINTER:
        valueP = makePointer(lowP->compP, nodeP->pos, lowerValue(lowP, nodeP->leftP));
        return( makeIndex(lowP->compP, nodeP->pos, valueP, makeNumber(lowP->compP, nodeP->pos, nodeP->offset)) );
    case NODE_ASSIGN:
        if( nodeP->isNoValue )
        {
            lowerAssign(lowP, nodeP, false);
            reportWarning(lowP->compP, nodeP->pos, "this call has no value, and it is used as 0");
            return( makeConstant(lowP->compP, nodeP->pos, 0) );
        }
        return( lowerAssign(lowP, nodeP, true) );
    case NODE_NEGATE:
    case NODE_NOT:
        return( withOperands(lowP, nodeP, lowerValue(lowP, nodeP->leftP), NULL) );
    case NODE_ABS:
    case NODE_SIGN:
        return( withOperands(lowP, nodeP, simplify(lowP, lowerValue(lowP, nodeP->leftP)), NULL) );
    case NODE_BINARY:
    case NODE_EXTREME:
        partsPP[0] = nodeP->leftP;
        partsPP[1] = nodeP->rightP;
        lowerOperands(lowP, partsPP, 2);
        if( nodeP->kind == NODE_EXTREME )
        {
            // Each operand is compared and then used.
            // The right operand is first, since a call in the left one is already in a temporary.
            partsPP[1] = simplify(lowP, partsPP[1]);
            partsPP[0] = simplify(lowP, partsPP[0]);
        }
        return( withOperands(lowP, nodeP, partsPP[0], partsPP[1]) );
    case NODE_REF:
        valueP = lowerValue(lowP, nodeP->leftP);
        objectP = newTemporary(lowP);
        storeObject(lowP, nodeP->pos, objectP, valueP);
        return( makeName(lowP->compP, nodeP->pos, objectP) );
    case NODE_CALL:
        return( lowerCall(lowP, nodeP, true) );
    case NODE_INSTRUCTIONS:
        return( lowerInstructions(lowP, nodeP, true) );
    case NODE_SIGNAL:
        return( lowerSignal(lowP, nodeP, true) );
    case NODE_IF:
        return( lowerIfValue(lowP, nodeP) );
    case NODE_BLOCK:
        if( !nodeP->labelP && nodeP->hasValue )
        {
            valueP = lowerActions(lowP, nodeP);
            return( lowerValue(lowP, valueP) );
        }
        return( lowerControl(lowP, nodeP) );
    case NODE_SELECT:
        if( nodeP->isOne )
        {
            valueP = capture(lowP, lowerValue(lowP, nodeP->testP));
            return( lowerValue(lowP, selectOneTree(lowP, nodeP, nodeP->armsP, valueP)) );
        }
        return( lowerControl(lowP, nodeP) );
    default:
        return( lowerControl(lowP, nodeP) );
    }
}

// Resolves the initial values of a permanent segment, and finds the kind of C table they need.
static void
resolveItems(Compiler *compP, Object *objectP, InitItem *itemP)
{
TableKind kind;

    for( ; itemP; itemP = itemP->nextP )
    {
        if( itemP->groupP )
        {
            resolveItems(compP, objectP, itemP->groupP);
            continue;
        }
        itemP->valueP = resolveValue(compP, itemP->valueP);
        checkName(compP, nameInValue(itemP->valueP));
        kind = wordKind(itemP->valueP);
        if( kind != TABLE_WORDS )
        {
            objectP->tableKind = ((objectP->tableKind == TABLE_WORDS) || (objectP->tableKind == kind))?kind:TABLE_MIXED;
        }
    }
}

// Establishes a routine's handler, before what its block does.
static void
lowerEnable(Lowerer *lowP, Node *enableP)
{
Compiler *compP;
Object *vectorP;
Object *objectP;
Node *actualP;
SourcePos pos;
int count;
int i;

    compP = lowP->compP;
    pos = enableP->pos;
    linkEnable(compP, enableP);
    vectorP = newLocal(compP, lowP->routineP, "ENABLE", pos, STORE_TEMPORARY, 1);
    vectorP->cNameP = "ENABLE";
    count = 0;
    for( actualP = enableP->listP; actualP; actualP = actualP->nextP )
    {
        count++;
    }
    vectorP->words = count + 1;
    storeWord(lowP, pos, vectorP, makeConstant(compP, pos, 0), makeConstant(compP, pos, count));
    for( actualP = enableP->listP, count = 1; actualP; actualP = actualP->nextP, count++ )
    {
        objectP = actualP->objectP;
        if( (objectP->storage == STORE_LOCAL) && (objectP->words > SHORT_RUN) )
        {
            storeRun(lowP, pos, objectP, 0, objectP->words, makeConstant(compP, pos, 0));
        }
        else if( objectP->storage == STORE_LOCAL )
        {
            for( i = 0; i < objectP->words; i++ )
            {
                storeWord(lowP, pos, objectP, makeConstant(compP, pos, i), makeConstant(compP, pos, 0));
            }
        }
        storeWord(lowP, pos, vectorP, makeConstant(compP, pos, count), lowerValue(lowP, actualP));
    }
    emit(lowP, STMT_ENABLE, enableP)->objectP = vectorP;
}

// Lowers one routine.
static void
lowerRoutine(Compiler *compP, Routine *routineP)
{
Lowerer lowerer = { 0 };

    lowerer.compP = compP;
    lowerer.routineP = routineP;
    lowerer.lastPP = &routineP->stmtsP;
    lowerer.isReachable = true;
    if( routineP->enableP )
    {
        lowerEnable(&lowerer, routineP->enableP);
    }
    lowerTo(&lowerer, routineP->bodyP, routineP->objectP->isNoValue?gNowhere:gReturn);
    disable(&lowerer, NULL);
}

// Lowers every routine and resolves all the data.
void
lowerProgram(Compiler *compP)
{
Module *moduleP;
Routine *routineP;
Object *objectP;

    for( moduleP = compP->modulesP; moduleP; moduleP = moduleP->nextP )
    {
        compP->moduleP = moduleP;
        for( objectP = moduleP->dataP; objectP; objectP = objectP->nextP )
        {
            resolveItems(compP, objectP, objectP->initP);
        }
        for( routineP = moduleP->routinesP; routineP; routineP = routineP->nextP )
        {
            lowerRoutine(compP, routineP);
        }
    }
}
