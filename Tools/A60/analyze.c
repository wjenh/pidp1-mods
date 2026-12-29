// analyze.c - decides how each part of a checked program is written.
//
// It finds how each formal parameter by name is passed, the call graph, the
// recursive procedures, whose variables are on the stack when they cannot be C
// locals, where every other variable and array is, and the labels that need
// longjmp.
// The decisions are kept in the symbols and units, where cwrite.c reads them.
//
// The order matters, since each step needs the one before:
//   the declarations, and every call with the procedure it is in
//   which switches must be C functions
//   which procedures can be passed for each formal one, with an adapter for
//     each, which is a procedure that takes every parameter by name
//   the classes of formal parameters passed on to each other
//   the form of each class, and a thunk for each actual that needs one
//   the uses of every name, each in the C function it will be in, which gives
//     the call graph
//   recursion, and from it the places

#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "analyze.h"
#include "symbols.h"

#define MAX_INTEGER 131071
#define MAX_ELEMENTS 65535          // no PDP-1 has more words
#define LONG_WORDS 3                // of a long real
#define BANK_WORDS 4096

// The limits with -native, in the ints that gcc has.
#define MAX_NATIVE_WORDS (INT_MAX - 1L) // of an array, MAX_WORDS in Lib/a_core.c
#define MAX_FIXED_WORDS 1000000     // of a C array that is not own
#define MAX_OWN_WORDS 268435456L    // of every own array together, 1 GB

// A call, and the procedure it is written in, NULL for the program.
typedef struct Call
{
    Node *callP;
    Symbol *homeP;
} Call;

// A growing list of nodes.
typedef struct NodeList
{
    Node **nodesPP;
    size_t count;
    size_t capacity;
} NodeList;

typedef struct Analyzer
{
    Compiler *compP;
    Symbol *procedureP;             // the procedure being walked, NULL for the program
    Unit **lastUnitPP;
    Call *callsP;
    size_t callCount;
    size_t callCapacity;
    NodeList switches;
    NodeList segments;
    NodeList asms;
    NodeList lists;                 // what each READ or WRITE and each declared list moves
    UnitList *adaptersP;            // the adapters of every class
    // The formal parameters made for classes and adapters.
    Symbol **madePP;
    size_t madeCount;
    size_t madeCapacity;
    int madeNumber;                 // the last one's place in its list
    int classCount;
    int thunkCount;
    int adapterCount;
} Analyzer;

static const char leavesP[] = "a go to that leaves its procedure";

static void walk(Analyzer *analyzerP, Unit *unitP, Node *nodeP);

// Returns a real value as an integer, rounded as an assignment rounds it.
long
roundReal(double value)
{
    return( (long)floor(value + 0.5) );
}

// Returns a constant of no value.
static Constant
notConstant(void)
{
Constant result;

    result.type = TYPE_ERROR;
    result.intValue = 0;
    result.realValue = 0.0;
    return( result );
}

// Returns the constant for an arithmetic value, which is not constant if it
// is out of an integer's range.
static Constant
makeConstant(Type type, long intValue, double realValue)
{
Constant result;

    if( (type == TYPE_INTEGER) && (labs(intValue) > MAX_INTEGER) )
    {
        return( notConstant() );
    }
    result.type = type;
    result.intValue = intValue;
    result.realValue = (type == TYPE_INTEGER)?(double)intValue:realValue;
    return( result );
}

// Returns the value of an operation on two constants.
static Constant
constantBinary(TokenKind operator, Constant left, Constant right)
{
Type type;

    if( !isArithmetic(left.type) || !isArithmetic(right.type) )
    {
        return( notConstant() );
    }
    type = widerType(left.type, right.type);
    switch( operator )
    {
    case TK_PLUS:
        return( makeConstant(type, left.intValue + right.intValue, left.realValue + right.realValue) );
    case TK_MINUS:
        return( makeConstant(type, left.intValue - right.intValue, left.realValue - right.realValue) );
    case TK_TIMES:
        return( makeConstant(type, left.intValue * right.intValue, left.realValue * right.realValue) );
    case TK_SLASH:
        if( right.realValue != 0.0 )
        {
            return( makeConstant(widerType(TYPE_REAL, type), 0, left.realValue / right.realValue) );
        }
        break;
    case TK_DIV:
        if( right.intValue != 0 )
        {
            return( makeConstant(TYPE_INTEGER, left.intValue / right.intValue, 0.0) );
        }
        break;
    case TK_MOD:
        if( right.intValue != 0 )
        {
            return( makeConstant(TYPE_INTEGER, left.intValue % right.intValue, 0.0) );
        }
        break;
    default:
        break;
    }
    return( notConstant() );
}

// Returns the value of an expression made only of constants, signs and the
// operators of constantBinary().
Constant
constantValue(const Node *nodeP)
{
Constant value;

    switch( nodeP->kind )
    {
    case NODE_INTEGER:
        return( makeConstant(TYPE_INTEGER, nodeP->intValue, 0.0) );
    case NODE_REAL:
        return( makeConstant(isRealType(nodeP->type)?nodeP->type:TYPE_REAL, 0, nodeP->realValue) );
    case NODE_BOOLEAN:
        return( makeConstant(TYPE_BOOLEAN, nodeP->intValue, 0.0) );
    case NODE_UNARY:
        value = constantValue(nodeP->kidP);
        if( value.type == TYPE_ERROR )
        {
            return( value );
        }
        if( nodeP->operator == TK_NOT )
        {
            value.intValue = !value.intValue;
        }
        else if( nodeP->operator == TK_MINUS )
        {
            value.intValue = -value.intValue;
            value.realValue = -value.realValue;
        }
        return( value );
    case NODE_BINARY:
        value = constantValue(nodeP->kidP);
        if( value.type == TYPE_ERROR )
        {
            return( value );
        }
        return( constantBinary(nodeP->operator, value, constantValue(nodeP->lastKidP)) );
    default:
        return( notConstant() );
    }
}

// Returns the procedure a symbol is local to, or NULL for the program itself.
// A formal parameter is local to its procedure.
Symbol *
ownerOf(const Symbol *symbolP)
{
const Scope *scopeP;

    for( scopeP = symbolP->scopeP; scopeP; scopeP = scopeP->outerP )
    {
        if( scopeP->kind == SCOPE_FORMALS )
        {
            return( scopeP->procedureP );
        }
    }
    return( NULL );
}

// Returns true if the node is a variable, with or without subscripts, and so
// can be assigned to.
bool
isVariableNode(const Node *nodeP)
{
    return( !nodeP->inParens && ((nodeP->kind == NODE_SUBSCRIPT)
        || ((nodeP->kind == NODE_NAME) && (nodeP->symbolP->kind == SYM_VARIABLE))) );
}

// Returns true if a symbol is a formal parameter by name.
bool
isByName(const Symbol *symbolP)
{
    return( symbolP->isFormal && !symbolP->byValue );
}

// Returns the class a formal parameter is in, or NULL if it has none.
NameClass *
classOf(const Symbol *formalP)
{
NameClass *classP;

    for( classP = formalP->classP; classP && classP->parentP; classP = classP->parentP )
    {
    }
    return( classP );
}

// Returns the first formal parameter of a procedure.
// A formal procedure has those of its class, or NULL if they are not known.
Symbol *
firstFormal(const Symbol *procedureP)
{
const NameClass *classP;

    if( procedureP->isFormal )
    {
        classP = classOf(procedureP);
        return( (classP && classP->prototypeP)?classP->prototypeP->symbolsP:NULL );
    }
    return( procedureP->formalsP->symbolsP );
}

// Returns true if an actual parameter is a formal one that is passed on as it
// is, since both have the same class.
bool
isPassedOn(const Node *actualP, const Symbol *formalP)
{
    return( (actualP->kind == NODE_NAME) && !actualP->inParens && isByName(actualP->symbolP) && isByName(formalP)
        && classOf(formalP) && (classOf(actualP->symbolP) == classOf(formalP)) );
}

// Returns the nearest procedure with an activation, looking outward from this
// one, or NULL.
Symbol *
activationOf(Symbol *procedureP)
{
    while( procedureP && !(procedureP->unitP && procedureP->unitP->hasActivation) )
    {
        procedureP = ownerOf(procedureP);
    }
    return( procedureP );
}

// Returns true if using a variable calls a function that can change something.
static bool
useHasEffects(const Symbol *symbolP)
{
const NameClass *classP;

    classP = isByName(symbolP)?classOf(symbolP):NULL;
    return( classP && classP->hasSideEffects );
}

// Returns true if a call can change something.
static bool
callHasEffects(const Symbol *procedureP)
{
    if( procedureP->cNameP )
    {
        return( true );
    }
    if( procedureP->isStandard )
    {
        // The standard procedures with no type are those that read, write or stop.
        return( procedureP->type == TYPE_NONE );
    }
    return( procedureP->isFormal?useHasEffects(procedureP):procedureP->unitP->hasSideEffects );
}

// Returns true if evaluating anything under the node can change something.
bool
hasEffects(const Node *nodeP)
{
const Node *kidP;

    if( (nodeP->kind == NODE_SETTING) || ((nodeP->kind == NODE_CALL) && callHasEffects(nodeP->symbolP))
        || ((nodeP->kind == NODE_NAME) && useHasEffects(nodeP->symbolP)) )
    {
        return( true );
    }
    for( kidP = nodeP->kidP; kidP; kidP = kidP->nextP )
    {
        if( hasEffects(kidP) )
        {
            return( true );
        }
    }
    return( false );
}

// Adds a label to a list.
static LabelList *
addLabel(Compiler *compP, Symbol *labelP, LabelList *listP)
{
LabelList *itemP;

    itemP = arenaAlloc(&compP->arena, sizeof(LabelList));
    itemP->labelP = labelP;
    itemP->nextP = listP;
    return( itemP );
}

// Adds to the list each label a designational expression can give.
// Notes:
// - A switch can name itself, so each is searched once.
static LabelList *
addLabels(Compiler *compP, const Node *nodeP, LabelList *listP)
{
Symbol *symbolP;
const Node *kidP;

    if( nodeP->kind == NODE_CONDITIONAL )
    {
        listP = addLabels(compP, nodeP->kidP->nextP, listP);
        return( addLabels(compP, nodeP->lastKidP, listP) );
    }
    symbolP = nodeP->symbolP;
    if( !symbolP || (symbolP->mark == compP->searchCount) )
    {
        return( listP );
    }
    symbolP->mark = compP->searchCount;
    if( symbolP->kind == SYM_LABEL )
    {
        return( addLabel(compP, symbolP, listP) );
    }
    if( (symbolP->kind == SYM_SWITCH) && symbolP->nodeP )
    {
        for( kidP = symbolP->nodeP->kidP; kidP; kidP = kidP->nextP )
        {
            listP = addLabels(compP, kidP, listP);
        }
    }
    return( listP );
}

// Returns the labels a designational expression can give, each once.
LabelList *
reachableLabels(Compiler *compP, const Node *nodeP)
{
    compP->searchCount++;
    return( addLabels(compP, nodeP, NULL) );
}

// Adds a node to a list.
static void
addNode(NodeList *listP, Node *nodeP)
{
    listP->nodesPP = growArray(listP->nodesPP, &listP->capacity, listP->count + 1, sizeof(Node *));
    listP->nodesPP[listP->count++] = nodeP;
}

// Returns the ints gcc has in an array's element where every real is a double.
static int
nativeWords(Type type)
{
    return( isRealType(type)?2:1 );
}

// Returns the most elements an array can have.
// The words of an array are an integer on the stack and in c1.
static long
mostElements(const Compiler *compP, Type type)
{
    if( compP->isNative )
    {
        return( MAX_NATIVE_WORDS / nativeWords(type) );
    }
    return( (type == TYPE_LONG)?(MAX_INTEGER / LONG_WORDS):MAX_ELEMENTS );
}

// Works out an array segment's shape.
// Returns NULL if the bounds are not constant.
static ArrayShape *
makeShape(Compiler *compP, const Node *segmentP)
{
ArrayShape *shapeP;
const Node *kidP;
Constant lower;
Constant upper;
long reach;
long most;
int i;

    shapeP = arenaAlloc(&compP->arena, sizeof(ArrayShape));
    shapeP->dimensions = segmentP->kidP->symbolP->dimensions;
    shapeP->lowersP = arenaAlloc(&compP->arena, (size_t)shapeP->dimensions * sizeof(long));
    shapeP->uppersP = arenaAlloc(&compP->arena, (size_t)shapeP->dimensions * sizeof(long));
    shapeP->stridesP = arenaAlloc(&compP->arena, (size_t)shapeP->dimensions * sizeof(long));
    i = 0;
    for( kidP = segmentP->kidP; kidP; kidP = kidP->nextP )
    {
        if( kidP->kind != NODE_BOUNDS )
        {
            continue;
        }
        lower = constantValue(kidP->kidP);
        upper = constantValue(kidP->lastKidP);
        if( (lower.type == TYPE_ERROR) || (upper.type == TYPE_ERROR) )
        {
            return( NULL );
        }
        shapeP->lowersP[i] = roundReal(lower.realValue);
        shapeP->uppersP[i] = roundReal(upper.realValue);
        if( shapeP->uppersP[i] < shapeP->lowersP[i] )
        {
            reportWarning(compP, kidP->pos, "'%s' has no elements, since its bounds are %ld and %ld",
                segmentP->kidP->symbolP->nameP, shapeP->lowersP[i], shapeP->uppersP[i]);
            shapeP->uppersP[i] = shapeP->lowersP[i];
        }
        i++;
    }
    most = mostElements(compP, segmentP->kidP->symbolP->type);
    shapeP->elements = 1;
    reach = 0;
    for( i = shapeP->dimensions - 1; i >= 0; i-- )
    {
        shapeP->stridesP[i] = shapeP->elements;
        shapeP->elements *= (shapeP->uppersP[i] - shapeP->lowersP[i]) + 1;
        shapeP->origin += shapeP->lowersP[i] * shapeP->stridesP[i];
        reach += ((labs(shapeP->lowersP[i]) > labs(shapeP->uppersP[i]))?labs(shapeP->lowersP[i])
            :labs(shapeP->uppersP[i])) * shapeP->stridesP[i];
        if( shapeP->elements > most )
        {
            reportError(compP, segmentP->pos, "'%s' has more than %ld elements, too many for %s",
                segmentP->kidP->symbolP->nameP, most, compP->isNative?"one array":"the PDP-1");
            return( NULL );
        }
    }
    shapeP->fromLower = (reach > (compP->isNative?INT_MAX:MAX_INTEGER));
    return( shapeP );
}

// Makes a C function and adds it to the list of those to write.
static Unit *
addUnit(Analyzer *analyzerP, UnitKind kind, Symbol *symbolP, Symbol *homeP, Node *nodeP)
{
Unit *unitP;

    unitP = arenaAlloc(&analyzerP->compP->arena, sizeof(Unit));
    unitP->kind = kind;
    unitP->symbolP = symbolP;
    unitP->homeP = homeP;
    unitP->nodeP = nodeP;
    *analyzerP->lastUnitPP = unitP;
    analyzerP->lastUnitPP = &unitP->nextP;
    return( unitP );
}

// Adds a C function to a list.
static void
listUnit(Analyzer *analyzerP, UnitList **listPP, Unit *unitP)
{
UnitList *itemP;

    itemP = arenaAlloc(&analyzerP->compP->arena, sizeof(UnitList));
    itemP->unitP = unitP;
    itemP->nextP = *listPP;
    *listPP = itemP;
}

// Gives a formal parameter a new class.
static NameClass *
newClass(Analyzer *analyzerP, Symbol *formalP)
{
NameClass *classP;

    classP = arenaAlloc(&analyzerP->compP->arena, sizeof(NameClass));
    classP->number = ++analyzerP->classCount;
    classP->kind = formalP->kind;
    classP->type = formalP->type;
    classP->isAssigned = formalP->isAssigned;
    classP->form = (formalP->kind == SYM_LABEL)?FORM_LABEL:FORM_VALUE;
    formalP->classP = classP;
    return( classP );
}

// Finds every declaration's facts, before any use is looked at.
static void
walkDeclarations(Analyzer *analyzerP, Node *nodeP)
{
Node *kidP;
Symbol *formalP;
ArrayShape *shapeP;

    if( nodeP->kind == NODE_SWITCH )
    {
        nodeP->symbolP->nodeP = nodeP;
        addNode(&analyzerP->switches, nodeP);
        return;
    }
    if( nodeP->kind == NODE_FILES )
    {
        analyzerP->compP->hasFiles = true;
        return;
    }
    if( nodeP->kind == NODE_SEGMENT )
    {
        addNode(&analyzerP->segments, nodeP);
        shapeP = makeShape(analyzerP->compP, nodeP);
        for( kidP = nodeP->kidP; kidP && (kidP->kind == NODE_DECLARED); kidP = kidP->nextP )
        {
            kidP->symbolP->shapeP = shapeP;
        }
        return;
    }
    if( nodeP->kind == NODE_PROCEDURE )
    {
        nodeP->symbolP->unitP = addUnit(analyzerP, UNIT_PROCEDURE, nodeP->symbolP, nodeP->symbolP, nodeP);
        for( formalP = nodeP->symbolP->formalsP->symbolsP; formalP; formalP = formalP->nextP )
        {
            if( ((formalP->kind == SYM_VARIABLE) && !formalP->byValue) || (formalP->kind == SYM_LABEL)
                || (formalP->kind == SYM_SWITCH) || (formalP->kind == SYM_PROCEDURE)
                || ((formalP->kind == SYM_ARRAY) && formalP->byValue) )
            {
                newClass(analyzerP, formalP);
            }
        }
    }
    for( kidP = nodeP->kidP; kidP; kidP = kidP->nextP )
    {
        // No expression holds a declaration.
        if( kidP->kind > NODE_CONDITIONAL )
        {
            walkDeclarations(analyzerP, kidP);
        }
    }
}

// Marks each switch a designational expression names as one that is reached
// from another C function, unless the expression is in ownerP, which declares
// it.
static void
noteSwitches(const Node *nodeP, bool isPassed, const Symbol *ownerP)
{
    if( nodeP->kind == NODE_CONDITIONAL )
    {
        noteSwitches(nodeP->kidP->nextP, isPassed, ownerP);
        noteSwitches(nodeP->lastKidP, isPassed, ownerP);
    }
    else if( nodeP->symbolP && (nodeP->symbolP->kind == SYM_SWITCH)
        && (isPassed || (ownerOf(nodeP->symbolP) != ownerP)) )
    {
        nodeP->symbolP->escapes = true;
    }
}

// Warns of a loop that never ends, because no integer is past its limit.
static void
checkLimits(Analyzer *analyzerP, const Node *nodeP)
{
const Node *elementP;
Constant step;
Constant limit;

    if( nodeP->kidP->type != TYPE_INTEGER )
    {
        return;
    }
    for( elementP = nodeP->kidP->nextP; elementP != nodeP->lastKidP; elementP = elementP->nextP )
    {
        if( elementP->kind != NODE_FORSTEP )
        {
            continue;
        }
        step = constantValue(elementP->kidP->nextP);
        limit = constantValue(elementP->lastKidP);
        if( (step.type != TYPE_ERROR) && (limit.type != TYPE_ERROR)
            && (((step.realValue > 0.0) && (limit.realValue >= MAX_INTEGER))
            || ((step.realValue < 0.0) && (limit.realValue <= -MAX_INTEGER))) )
        {
            reportWarning(analyzerP->compP, elementP->pos, "this never ends, since no integer is past %.0f",
                limit.realValue);
        }
    }
}

// Remembers a call and the procedure it is in.
static void
addCall(Analyzer *analyzerP, Node *callP, Symbol *homeP)
{
NameClass *classP;

    classP = callP->symbolP->isFormal?classOf(callP->symbolP):NULL;
    if( classP && !classP->callP )
    {
        classP->callP = callP;
    }
    analyzerP->callsP = growArray(analyzerP->callsP, &analyzerP->callCapacity, analyzerP->callCount + 1,
        sizeof(Call));
    analyzerP->callsP[analyzerP->callCount].callP = callP;
    analyzerP->callsP[analyzerP->callCount++].homeP = homeP;
}

// Finds every call, and what else must be known before the classes are made.
static void
collect(Analyzer *analyzerP, Node *nodeP)
{
Symbol *outerP;
Node *kidP;

    outerP = analyzerP->procedureP;
    switch( nodeP->kind )
    {
    case NODE_PROCEDURE:
        analyzerP->procedureP = nodeP->symbolP;
        if( nodeP->symbolP->isList )
        {
            addNode(&analyzerP->lists, nodeP->kidP);
        }
        break;
    case NODE_ASM:
        addNode(&analyzerP->asms, nodeP);
        break;
    case NODE_TRANSFER:
        addNode(&analyzerP->lists, nodeP->kidP->nextP->nextP->nextP);
        break;
    case NODE_CALL:
        addCall(analyzerP, nodeP, analyzerP->procedureP);
        for( kidP = nodeP->kidP; kidP; kidP = kidP->nextP )
        {
            if( kidP->type == TYPE_LABEL )
            {
                noteSwitches(kidP, true, NULL);
            }
        }
        break;
    case NODE_GOTO:
        noteSwitches(nodeP->kidP, false, analyzerP->procedureP);
        break;
    case NODE_SWITCH:
        for( kidP = nodeP->kidP; kidP; kidP = kidP->nextP )
        {
            noteSwitches(kidP, false, ownerOf(nodeP->symbolP));
        }
        break;
    case NODE_FOR:
        checkLimits(analyzerP, nodeP);
        if( (nodeP->kidP->kind == NODE_NAME) && (nodeP->kidP->nextP->nextP != nodeP->lastKidP) )
        {
            nodeP->kidP->symbolP->controlsList = true;
        }
        break;
    default:
        break;
    }
    for( kidP = nodeP->kidP; kidP; kidP = kidP->nextP )
    {
        collect(analyzerP, kidP);
    }
    analyzerP->procedureP = outerP;
}

// Gives a label a number, by which a C function can return it.
static void
numberLabel(Compiler *compP, Symbol *labelP)
{
    if( !labelP->number )
    {
        labelP->number = ++compP->labelCount;
    }
}

// Returns the C function a procedure's statements are in.
static Unit *
unitOf(const Compiler *compP, const Symbol *procedureP)
{
    return( procedureP?procedureP->unitP:compP->programUnitP );
}

// Marks a label as one that longjmp reaches, so its procedure needs a landing.
static void
escapeLabel(Compiler *compP, Symbol *labelP)
{
Unit *unitP;

    if( labelP->escapes )
    {
        return;
    }
    labelP->escapes = true;
    numberLabel(compP, labelP);
    unitP = unitOf(compP, ownerOf(labelP));
    unitP->landingsP = addLabel(compP, labelP, unitP->landingsP);
}

// Moves what must be known of a switch between it and one of its elements.
// Returns true if that changed something.
static bool
spreadSwitch(Symbol *switchP, const Node *elementP)
{
Symbol *symbolP;
bool changed;

    if( elementP->kind == NODE_CONDITIONAL )
    {
        changed = spreadSwitch(switchP, elementP->kidP->nextP);
        return( spreadSwitch(switchP, elementP->lastKidP) || changed );
    }
    symbolP = elementP->symbolP;
    changed = false;
    if( !switchP->escapes && (symbolP->isFormal || symbolP->escapes || (ownerOf(symbolP) != ownerOf(switchP))) )
    {
        switchP->escapes = true;
        changed = true;
    }
    if( (symbolP->kind == SYM_SWITCH) && !symbolP->isFormal )
    {
        if( switchP->escapes && !symbolP->escapes )
        {
            symbolP->escapes = true;
            changed = true;
        }
        if( !symbolP->needsFunction )
        {
            symbolP->needsFunction = true;
            changed = true;
        }
    }
    return( changed );
}

// Numbers each label an element of a switch can give, and marks it if the
// switch is reached by longjmp.
static void
numberElement(Compiler *compP, const Symbol *switchP, const Node *elementP)
{
    if( elementP->kind == NODE_CONDITIONAL )
    {
        numberElement(compP, switchP, elementP->kidP->nextP);
        numberElement(compP, switchP, elementP->lastKidP);
    }
    else if( (elementP->symbolP->kind == SYM_LABEL) && !elementP->symbolP->isFormal )
    {
        numberLabel(compP, elementP->symbolP);
        if( switchP->escapes )
        {
            escapeLabel(compP, elementP->symbolP);
        }
    }
}

// Finds the switches that must be C functions.
// Any other is written in place where a goto uses it.
static void
findSwitches(Analyzer *analyzerP)
{
Node *switchP;
const Node *elementP;
Symbol *symbolP;
size_t i;
bool changed;

    do
    {
        changed = false;
        for( i = 0; i < analyzerP->switches.count; i++ )
        {
            switchP = analyzerP->switches.nodesPP[i];
            for( elementP = switchP->kidP; elementP; elementP = elementP->nextP )
            {
                changed = spreadSwitch(switchP->symbolP, elementP) || changed;
                if( (elementP->kind != NODE_NAME) || (elementP->symbolP->kind != SYM_LABEL) )
                {
                    switchP->symbolP->needsFunction = true;
                }
            }
        }
    } while( changed );
    for( i = 0; i < analyzerP->switches.count; i++ )
    {
        switchP = analyzerP->switches.nodesPP[i];
        symbolP = switchP->symbolP;
        if( !symbolP->needsFunction && !symbolP->escapes )
        {
            continue;
        }
        symbolP->needsFunction = true;
        symbolP->unitP = addUnit(analyzerP, UNIT_SWITCH, symbolP, ownerOf(symbolP), switchP);
        for( elementP = switchP->kidP; elementP; elementP = elementP->nextP )
        {
            numberElement(analyzerP->compP, symbolP, elementP);
        }
    }
}

// Joins the classes of two formal parameters.
// Returns true if they were not joined before.
// Notes:
// - The formal parameters of two formal procedures are also joined, one by one.
static bool
joinClasses(Analyzer *analyzerP, Symbol *firstP, Symbol *secondP)
{
NameClass *oneP;
NameClass *otherP;
UnitList *listP;
Symbol *oneFormalP;
Symbol *otherFormalP;

    oneP = classOf(firstP);
    otherP = classOf(secondP);
    if( !oneP || !otherP || (oneP == otherP) )
    {
        return( false );
    }
    otherP->parentP = oneP;
    oneP->isAssigned = oneP->isAssigned || otherP->isAssigned;
    oneP->callP = oneP->callP?oneP->callP:otherP->callP;
    for( listP = otherP->unitsP; listP; listP = listP->nextP )
    {
        listUnit(analyzerP, &oneP->unitsP, listP->unitP);
    }
    if( !oneP->prototypeP )
    {
        oneP->prototypeP = otherP->prototypeP;
        return( true );
    }
    if( !otherP->prototypeP )
    {
        return( true );
    }
    otherFormalP = otherP->prototypeP->symbolsP;
    for( oneFormalP = oneP->prototypeP->symbolsP; oneFormalP && otherFormalP; oneFormalP = oneFormalP->nextP )
    {
        if( (oneFormalP->kind != otherFormalP->kind)
            || ((oneFormalP->kind == SYM_PROCEDURE) && (oneFormalP->type != otherFormalP->type)) )
        {
            break;
        }
        joinClasses(analyzerP, oneFormalP, otherFormalP);
        otherFormalP = otherFormalP->nextP;
    }
    if( oneFormalP || otherFormalP )
    {
        reportError(analyzerP->compP, firstP->pos,
            "the procedures passed for '%s' and for '%s' on %s do not have the same parameters", firstP->nameP,
            secondP->nameP, lineText(analyzerP->compP, firstP->pos, secondP->pos));
    }
    return( true );
}

// Adds a formal parameter by name, of a kind and a type, to those of a class
// or an adapter.
static Symbol *
addFormal(Analyzer *analyzerP, Scope *scopeP, SymbolKind kind, Type type, int dimensions, SourcePos pos)
{
Symbol *formalP;

    formalP = addSymbol(analyzerP->compP, scopeP, arenaPrint(&analyzerP->compP->arena, "p%d", ++analyzerP->madeNumber),
        kind, type, pos);
    formalP->isFormal = true;
    formalP->dimensions = dimensions;
    if( (kind != SYM_ARRAY) && (kind != SYM_STRING) && (kind != SYM_FILE) && (kind != SYM_FORMAT) )
    {
        newClass(analyzerP, formalP);
    }
    analyzerP->madePP = growArray(analyzerP->madePP, &analyzerP->madeCapacity, analyzerP->madeCount + 1,
        sizeof(Symbol *));
    analyzerP->madePP[analyzerP->madeCount++] = formalP;
    return( formalP );
}

// Gives a class of formal procedures the parameters of a procedure passed
// for it.
static void
copyPrototype(Analyzer *analyzerP, NameClass *classP, const Symbol *procedureP)
{
const Symbol *formalP;

    analyzerP->madeNumber = 0;
    classP->prototypeP = newScope(analyzerP->compP, SCOPE_FORMALS, analyzerP->compP->environmentP);
    for( formalP = firstFormal(procedureP); formalP; formalP = formalP->nextP )
    {
        addFormal(analyzerP, classP->prototypeP, formalP->kind, formalP->type, formalP->dimensions, formalP->pos);
    }
}

// Returns the function passed for a procedure or switch in a class, or NULL.
static Unit *
findPassed(const NameClass *classP, const Symbol *symbolP)
{
const UnitList *listP;

    for( listP = classP->unitsP; listP; listP = listP->nextP )
    {
        if( listP->unitP->symbolP
            && (((listP->unitP->kind == UNIT_ADAPTER) && (listP->unitP->nodeP->kidP->symbolP == symbolP))
            || ((listP->unitP->kind == UNIT_SWITCH_ADAPTER) && (listP->unitP->symbolP == symbolP))) )
        {
            return( listP->unitP );
        }
    }
    return( NULL );
}

// Returns true if a procedure has parameters that those of a class can be
// given for.
static bool
hasParameters(const Symbol *procedureP, const Scope *prototypeP)
{
const Symbol *givenP;
const Symbol *formalP;

    formalP = firstFormal(procedureP);
    for( givenP = prototypeP->symbolsP; givenP && formalP; givenP = givenP->nextP )
    {
        if( (givenP->kind != formalP->kind)
            || ((givenP->type == TYPE_NONE) && (formalP->type != TYPE_NONE)) )
        {
            return( false );
        }
        formalP = formalP->nextP;
    }
    return( !givenP && !formalP );
}

// Makes the adapter by which a procedure is passed to a class of formal ones.
// Returns false if there was one, or nothing is known of the parameters yet.
// Notes:
// - It is a procedure declared next to the one passed, all of its parameters
//   are by name, and its body is a call.
// - A procedure with other parameters than the class is called with is wrong
//   only if it is called, which cannot be known here.
static bool
addAdapter(Analyzer *analyzerP, NameClass *classP, Symbol *passedP, const Node *actualP)
{
Compiler *compP;
Symbol *adapterP;
Symbol *formalP;
Symbol *givenP;
Node *callP;
Node *nameP;

    compP = analyzerP->compP;
    if( findPassed(classP, passedP) || (passedP->isFormal && !classOf(passedP)->prototypeP) )
    {
        return( false );
    }
    if( !classP->prototypeP )
    {
        if( classP->callP && (countKids(classP->callP) != passedP->parameterCount) )
        {
            // The call tells what the parameters are.
            return( false );
        }
        copyPrototype(analyzerP, classP, passedP);
    }
    adapterP = arenaAlloc(&compP->arena, sizeof(Symbol));
    adapterP->nameP = arenaPrint(&compP->arena, "%s_adapter%d", passedP->nameP, ++analyzerP->adapterCount);
    adapterP->kind = SYM_PROCEDURE;
    adapterP->type = classP->type;
    adapterP->pos = actualP->pos;
    adapterP->scopeP = passedP->scopeP;
    adapterP->formalsP = newScope(compP, SCOPE_FORMALS, passedP->scopeP);
    adapterP->formalsP->procedureP = adapterP;
    adapterP->nodeP = newNode(compP, NODE_PROCEDURE, actualP->pos);
    adapterP->nodeP->symbolP = adapterP;
    callP = newNode(compP, NODE_CALL, actualP->pos);
    callP->symbolP = passedP;
    callP->textP = passedP->nameP;
    callP->type = passedP->type;
    addKid(adapterP->nodeP, callP);
    analyzerP->madeNumber = 0;
    for( formalP = classP->prototypeP->symbolsP; formalP; formalP = formalP->nextP )
    {
        givenP = addFormal(analyzerP, adapterP->formalsP, formalP->kind, formalP->type, formalP->dimensions,
            actualP->pos);
        joinClasses(analyzerP, formalP, givenP);
        nameP = newNode(compP, NODE_NAME, actualP->pos);
        nameP->symbolP = givenP;
        nameP->textP = givenP->nameP;
        nameP->type = givenP->type;
        addKid(callP, nameP);
    }
    adapterP->unitP = addUnit(analyzerP, UNIT_ADAPTER, adapterP, adapterP, adapterP->nodeP);
    adapterP->unitP->classP = classP;
    listUnit(analyzerP, &classP->unitsP, adapterP->unitP);
    listUnit(analyzerP, &analyzerP->adaptersP, adapterP->unitP);
    if( !hasParameters(passedP, classP->prototypeP) )
    {
        reportWarning(compP, actualP->pos,
            "the procedure '%s' is passed for is called with other parameters than '%s' has", passedP->nameP,
            passedP->nameP);
        adapterP->unitP->isMismatched = true;
        return( true );
    }
    addCall(analyzerP, callP, adapterP);
    return( true );
}

// Returns true if an actual parameter can be given for a formal one of a
// formal procedure, whose calls check.c cannot all compare.
// Notes:
// - A Boolean can be given for a number and the reverse, since one procedure
//   can take the one and another the other.
//   It is 0 or 1 either way.
static bool
kindsAgree(const Node *actualP, const Symbol *formalP)
{
const Symbol *symbolP;

    symbolP = ((actualP->kind == NODE_NAME) && !actualP->inParens)?actualP->symbolP:NULL;
    if( (formalP->kind == SYM_ARRAY) || (formalP->kind == SYM_SWITCH) || (formalP->kind == SYM_PROCEDURE)
        || (formalP->kind == SYM_FILE) || (formalP->kind == SYM_FORMAT) )
    {
        return( symbolP && (symbolP->kind == formalP->kind)
            && ((symbolP->type != TYPE_NONE) || (formalP->type == TYPE_NONE)) );
    }
    if( symbolP && ((symbolP->kind == SYM_ARRAY) || (symbolP->kind == SYM_SWITCH) || (symbolP->type == TYPE_NONE)
        || (symbolP->kind == SYM_FILE) || (symbolP->kind == SYM_FORMAT)) )
    {
        return( false );
    }
    if( formalP->kind == SYM_VARIABLE )
    {
        return( (actualP->type != TYPE_LABEL) && (actualP->type != TYPE_STRING)
            && !(symbolP && (symbolP->kind == SYM_PROCEDURE) && (symbolP->parameterCount > 0)) );
    }
    return( actualP->type == formalP->type );
}

// Notes what one call says of the procedures it passes.
// Returns true if that is new.
static bool
linkCall(Analyzer *analyzerP, Node *callP, Symbol *homeP)
{
Node *actualP;
Symbol *formalP;
Symbol *passedP;
bool changed;
int position;

    if( callP->symbolP->isFormal && !classOf(callP->symbolP)->prototypeP )
    {
        return( false );
    }
    changed = false;
    position = 1;
    formalP = firstFormal(callP->symbolP);
    for( actualP = callP->kidP; actualP && formalP; actualP = actualP->nextP )
    {
        if( !kindsAgree(actualP, formalP) )
        {
            break;
        }
        if( (formalP->kind == SYM_VARIABLE) && (actualP->kind == NODE_NAME)
            && (actualP->symbolP->kind == SYM_PROCEDURE) )
        {
            // The name of a function with no parameters is a call of it.
            actualP->kind = NODE_CALL;
            addCall(analyzerP, actualP, homeP);
            changed = true;
        }
        if( formalP->kind == SYM_PROCEDURE )
        {
            passedP = actualP->symbolP;
            changed = ((passedP->isFormal && (passedP->type == formalP->type))?joinClasses(analyzerP, formalP, passedP)
                :addAdapter(analyzerP, classOf(formalP), passedP, actualP)) || changed;
        }
        formalP = formalP->nextP;
        position++;
    }
    if( actualP || formalP )
    {
        reportError(analyzerP->compP, actualP?actualP->pos:callP->pos,
            "parameter %d of '%s' does not agree with that of the procedures passed for it", position,
            callP->symbolP->nameP);
    }
    return( changed );
}

// Gives each formal procedure that nothing is passed for the parameters of
// its first call.
// Returns true if there was one.
// Notes:
// - Such a procedure is never called, but it is still written.
static bool
inventPrototypes(Analyzer *analyzerP)
{
const Node *callP;
const Node *actualP;
NameClass *classP;
SymbolKind kind;
size_t i;
bool changed;

    changed = false;
    for( i = 0; i < analyzerP->callCount; i++ )
    {
        callP = analyzerP->callsP[i].callP;
        classP = callP->symbolP->isFormal?classOf(callP->symbolP):NULL;
        if( !classP || classP->prototypeP )
        {
            continue;
        }
        analyzerP->madeNumber = 0;
        classP->prototypeP = newScope(analyzerP->compP, SCOPE_FORMALS, analyzerP->compP->environmentP);
        for( actualP = callP->kidP; actualP; actualP = actualP->nextP )
        {
            kind = SYM_VARIABLE;
            if( (actualP->kind == NODE_NAME) && !actualP->inParens )
            {
                kind = actualP->symbolP->kind;
            }
            else if( actualP->type == TYPE_LABEL )
            {
                kind = SYM_LABEL;
            }
            else if( actualP->type == TYPE_STRING )
            {
                kind = SYM_STRING;
            }
            addFormal(analyzerP, classP->prototypeP, kind, actualP->type,
                (kind == SYM_ARRAY)?actualP->symbolP->dimensions:0, actualP->pos);
        }
        changed = true;
    }
    return( changed );
}

// Finds the procedures that can be passed for each formal one.
static void
linkProcedures(Analyzer *analyzerP)
{
size_t i;
bool changed;

    do
    {
        do
        {
            changed = false;
            for( i = 0; (i < analyzerP->callCount) && !analyzerP->compP->diag.errors; i++ )
            {
                changed = linkCall(analyzerP, analyzerP->callsP[i].callP, analyzerP->callsP[i].homeP) || changed;
            }
        } while( changed );
    } while( !analyzerP->compP->diag.errors && inventPrototypes(analyzerP) );
}

// Returns the type of a formal parameter, that of its class for an adapter's.
static Type
currentType(const Symbol *formalP)
{
    return( (isByName(formalP) && classOf(formalP))?classOf(formalP)->type:formalP->type );
}

// Makes a parameter of a formal procedure real or long real if any procedure
// passed for it takes that there, since a narrower type loses nothing by it.
static void
settleTypes(Analyzer *analyzerP)
{
const UnitList *listP;
const Node *actualP;
const Symbol *wantedP;
Node *kidP;
size_t i;
bool changed;

    do
    {
        changed = false;
        for( listP = analyzerP->adaptersP; listP; listP = listP->nextP )
        {
            wantedP = firstFormal(listP->unitP->nodeP->kidP->symbolP);
            for( actualP = listP->unitP->nodeP->kidP->kidP; actualP && wantedP && !listP->unitP->isMismatched;
                actualP = actualP->nextP )
            {
                if( (wantedP->kind == SYM_VARIABLE) && isRealType(currentType(wantedP))
                    && isArithmetic(currentType(actualP->symbolP))
                    && (currentType(actualP->symbolP) < currentType(wantedP)) )
                {
                    classOf(actualP->symbolP)->type = currentType(wantedP);
                    changed = true;
                }
                wantedP = wantedP->nextP;
            }
        }
    } while( changed );
    for( i = 0; i < analyzerP->madeCount; i++ )
    {
        analyzerP->madePP[i]->type = currentType(analyzerP->madePP[i]);
    }
    for( listP = analyzerP->adaptersP; listP; listP = listP->nextP )
    {
        for( kidP = listP->unitP->nodeP->kidP->kidP; kidP; kidP = kidP->nextP )
        {
            kidP->type = kidP->symbolP->type;
        }
    }
}

// Moves the number of subscripts between a formal array and the array passed
// for it.
// Returns true if that is new.
static bool
spreadDimensions(Analyzer *analyzerP, const Node *actualP, Symbol *formalP)
{
Symbol *passedP;

    passedP = actualP->symbolP;
    if( isByName(formalP) && (formalP->type != passedP->type) )
    {
        reportError(analyzerP->compP, actualP->pos, "'%s' is passed for an array of another type", passedP->nameP);
        return( false );
    }
    if( formalP->dimensions == passedP->dimensions )
    {
        return( false );
    }
    if( formalP->dimensions && passedP->dimensions )
    {
        reportError(analyzerP->compP, actualP->pos, "'%s' has %d subscript%s, but it is passed for an array with %d",
            passedP->nameP, passedP->dimensions, (passedP->dimensions == 1)?"":"s", formalP->dimensions);
        return( false );
    }
    if( formalP->dimensions )
    {
        passedP->dimensions = formalP->dimensions;
    }
    else
    {
        formalP->dimensions = passedP->dimensions;
    }
    return( true );
}

// Joins what an actual parameter is a formal one of to its formal.
// Returns true if that is new.
static bool
joinActual(Analyzer *analyzerP, const Node *actualP, Symbol *formalP)
{
Symbol *passedP;
NameClass *classP;
bool isAssigned;

    if( formalP->kind == SYM_ARRAY )
    {
        return( spreadDimensions(analyzerP, actualP, formalP) );
    }
    if( (actualP->kind != NODE_NAME) || actualP->inParens )
    {
        return( false );
    }
    passedP = actualP->symbolP;
    if( !isByName(passedP) || !isByName(formalP) || (passedP->kind != formalP->kind) || !classOf(passedP) )
    {
        return( false );
    }
    if( (formalP->kind == SYM_LABEL) || (formalP->kind == SYM_SWITCH) )
    {
        return( joinClasses(analyzerP, formalP, passedP) );
    }
    if( formalP->kind != SYM_VARIABLE )
    {
        return( false );
    }
    // A standard procedure's parameter has no class.
    classP = classOf(formalP);
    isAssigned = classP?classP->isAssigned:formalP->isAssigned;
    if( isAssigned && !classOf(passedP)->isAssigned )
    {
        classOf(passedP)->isAssigned = true;
        joinClasses(analyzerP, formalP, passedP);
        return( true );
    }
    return( (passedP->type == formalP->type) && joinClasses(analyzerP, formalP, passedP) );
}

// Makes the classes of the formal parameters that are passed on.
static void
makeClasses(Analyzer *analyzerP)
{
const Node *callP;
const Node *actualP;
Symbol *formalP;
Unit *unitP;
size_t i;
bool changed;

    do
    {
        changed = false;
        for( i = 0; i < analyzerP->callCount; i++ )
        {
            callP = analyzerP->callsP[i].callP;
            formalP = firstFormal(callP->symbolP);
            for( actualP = callP->kidP; actualP && formalP; actualP = actualP->nextP )
            {
                changed = joinActual(analyzerP, actualP, formalP) || changed;
                formalP = formalP->nextP;
            }
        }
    } while( changed && !analyzerP->compP->diag.errors );
    for( unitP = analyzerP->compP->unitsP; unitP; unitP = unitP->nextP )
    {
        while( unitP->classP && unitP->classP->parentP )
        {
            unitP->classP = unitP->classP->parentP;
        }
    }
}

// Notes what an actual parameter says of the form of its formal's class.
static void
classifyActual(const Node *actualP, const Symbol *formalP)
{
NameClass *classP;
const Symbol *symbolP;

    classP = classOf(formalP);
    if( !classP || isPassedOn(actualP, formalP) )
    {
        return;
    }
    symbolP = (actualP->kind == NODE_NAME)?actualP->symbolP:NULL;
    if( formalP->kind == SYM_ARRAY )
    {
        classP->isMixed = classP->isMixed || (symbolP->type != formalP->type);
        return;
    }
    if( formalP->kind == SYM_LABEL )
    {
        // Only a label, or a formal one kept as a landing and a number, needs no function.
        if( !symbolP || (isByName(symbolP) && (classOf(symbolP)->form == FORM_LABEL_THUNK)) )
        {
            classP->hasOther = true;
        }
        return;
    }
    if( isVariableNode(actualP) )
    {
        if( actualP->type != formalP->type )
        {
            classP->hasOther = true;
            classP->isMixed = true;
        }
        else if( !symbolP )
        {
            classP->hasElement = true;
        }
        else
        {
            classP->hasVariable = true;
        }
    }
    else if( constantValue(actualP).type != TYPE_ERROR )
    {
        classP->hasConstant = true;
    }
    else
    {
        classP->hasOther = true;
    }
}

// Decides the form of a class, the cheapest that serves every actual.
static PassForm
chooseForm(const NameClass *classP)
{
    if( classP->kind == SYM_LABEL )
    {
        return( classP->hasOther?FORM_LABEL_THUNK:FORM_LABEL );
    }
    if( classP->isAssigned )
    {
        if( classP->hasOther || classP->hasConstant )
        {
            return( FORM_REFERENCE );
        }
        return( classP->hasElement?FORM_ADDRESS_THUNK:FORM_ADDRESS );
    }
    if( classP->hasOther || classP->hasElement )
    {
        return( FORM_VALUE_THUNK );
    }
    return( classP->hasVariable?FORM_ADDRESS:FORM_VALUE );
}

// Decides the form of every class.
// Notes:
// - A label by value can be given a label by name, whose form must be known
//   first.
static void
chooseForms(Analyzer *analyzerP)
{
const Node *callP;
const Node *actualP;
const Symbol *formalP;
size_t i;
int pass;

    for( pass = 0; pass < 2; pass++ )
    {
        for( i = 0; i < analyzerP->callCount; i++ )
        {
            callP = analyzerP->callsP[i].callP;
            formalP = firstFormal(callP->symbolP);
            for( actualP = callP->kidP; actualP && formalP; actualP = actualP->nextP )
            {
                if( ((formalP->kind == SYM_VARIABLE) && isByName(formalP) && !pass)
                    || ((formalP->kind == SYM_LABEL) && (isByName(formalP) == !pass)) || (formalP->kind == SYM_ARRAY) )
                {
                    classifyActual(actualP, formalP);
                    if( classOf(formalP) )
                    {
                        classOf(formalP)->form = chooseForm(classOf(formalP));
                    }
                }
                formalP = formalP->nextP;
            }
        }
    }
}

// Finds whether a formal procedure can be given one of the same class.
// C cannot name such a type, so its functions are passed in a structure.
static void
findBoxes(NameClass *classP)
{
const Symbol *formalP;

    if( classP->isVisited )
    {
        classP->isBoxed = classP->isBoxed || classP->isOpen;
        return;
    }
    classP->isVisited = true;
    classP->isOpen = true;
    for( formalP = classP->prototypeP?classP->prototypeP->symbolsP:NULL; formalP; formalP = formalP->nextP )
    {
        if( formalP->kind == SYM_PROCEDURE )
        {
            findBoxes(classOf(formalP));
        }
    }
    classP->isOpen = false;
}

// Gives an actual parameter the function that is passed for it, if it needs
// one.
static void
makeThunk(Analyzer *analyzerP, Node *actualP, const Symbol *formalP, Symbol *homeP)
{
NameClass *classP;
Unit *unitP;

    classP = classOf(formalP);
    if( !classP || isPassedOn(actualP, formalP) )
    {
        return;
    }
    switch( formalP->kind )
    {
    case SYM_PROCEDURE:
        actualP->unitP = findPassed(classP, actualP->symbolP);
        return;
    case SYM_SWITCH:
        unitP = findPassed(classP, actualP->symbolP);
        if( !unitP )
        {
            unitP = addUnit(analyzerP, UNIT_SWITCH_ADAPTER, actualP->symbolP, ownerOf(actualP->symbolP), NULL);
        }
        else
        {
            actualP->unitP = unitP;
            return;
        }
        break;
    default:
        if( ((formalP->kind == SYM_VARIABLE) && !isByName(formalP)) || (classP->form == FORM_VALUE)
            || (classP->form == FORM_ADDRESS) || (classP->form == FORM_LABEL) )
        {
            return;
        }
        unitP = addUnit(analyzerP, UNIT_THUNK, NULL, homeP, actualP);
        break;
    }
    unitP->number = ++analyzerP->thunkCount;
    unitP->classP = classP;
    listUnit(analyzerP, &classP->unitsP, unitP);
    actualP->unitP = unitP;
}

// Makes the thunks for the actual parameters of every call.
static void
makeThunks(Analyzer *analyzerP)
{
Node *actualP;
const Symbol *formalP;
size_t i;

    for( i = 0; i < analyzerP->callCount; i++ )
    {
        formalP = firstFormal(analyzerP->callsP[i].callP->symbolP);
        for( actualP = analyzerP->callsP[i].callP->kidP; actualP && formalP; actualP = actualP->nextP )
        {
            makeThunk(analyzerP, actualP, formalP, analyzerP->callsP[i].homeP);
            formalP = formalP->nextP;
        }
    }
}

// Notes something in a C function that cannot be done at a break.
// whatP is what it is, for a message.
static void
refuse(Unit *unitP, SourcePos pos, const char *whatP)
{
    if( !unitP->refusedP )
    {
        unitP->refusedP = whatP;
        unitP->refusedPos = pos;
    }
}

// Notes that a C function can call another, or any of a class.
static void
addEdge(Analyzer *analyzerP, Unit *callerP, Unit *calledP, NameClass *classP)
{
CallEdge *edgeP;

    for( edgeP = callerP->callsP; edgeP; edgeP = edgeP->nextP )
    {
        if( (edgeP->unitP == calledP) && (edgeP->classP == classP) )
        {
            return;
        }
    }
    edgeP = arenaAlloc(&analyzerP->compP->arena, sizeof(CallEdge));
    edgeP->unitP = calledP;
    edgeP->classP = classP;
    edgeP->nextP = callerP->callsP;
    callerP->callsP = edgeP;
}

// Returns true if a C function is the one its procedure's statements are in.
static bool
isOwnFunction(const Unit *unitP)
{
    return( (unitP->kind == UNIT_PROGRAM) || (unitP->kind == UNIT_PROCEDURE) || (unitP->kind == UNIT_ADAPTER) );
}

// Notes a use of a variable or a formal parameter, or of the variable that
// holds a function's value, whose owner is the function.
static void
noteUse(const Analyzer *analyzerP, Unit *unitP, Symbol *symbolP, const Symbol *ownerP)
{
UseList *useP;

    if( analyzerP->compP->interruptsP )
    {
        useP = arenaAlloc(&analyzerP->compP->arena, sizeof(UseList));
        useP->symbolP = symbolP;
        useP->nextP = unitP->usesP;
        unitP->usesP = useP;
    }
    if( !isOwnFunction(unitP) || (ownerP != unitP->homeP) )
    {
        symbolP->isShared = true;
    }
}

// Notes an assignment to a variable, which its procedure's callers can see
// if the variable is not local to it.
static void
noteAssignment(Unit *unitP, const Node *nodeP)
{
const Symbol *symbolP;

    symbolP = nodeP->symbolP;
    if( (symbolP != unitP->homeP) && (symbolP->isOwn || isByName(symbolP) || (ownerOf(symbolP) != unitP->homeP)) )
    {
        unitP->hasSideEffects = true;
    }
}

// Notes the labels and switches of a designational expression.
// isPassed says that it is an actual parameter, so another C function will go
// to its labels.
static void
walkDesignation(Analyzer *analyzerP, Unit *unitP, Node *nodeP, bool isPassed)
{
Symbol *symbolP;

    if( nodeP->kind == NODE_CONDITIONAL )
    {
        walk(analyzerP, unitP, nodeP->kidP);
        walkDesignation(analyzerP, unitP, nodeP->kidP->nextP, isPassed);
        walkDesignation(analyzerP, unitP, nodeP->lastKidP, isPassed);
        return;
    }
    symbolP = nodeP->symbolP;
    if( nodeP->kind == NODE_SUBSCRIPT )
    {
        refuse(unitP, nodeP->pos, "a switch");
        walk(analyzerP, unitP, nodeP->kidP);
    }
    if( symbolP->isFormal )
    {
        noteUse(analyzerP, unitP, symbolP, ownerOf(symbolP));
        unitP->hasSideEffects = true;
        refuse(unitP, nodeP->pos, leavesP);
        if( (symbolP->kind == SYM_SWITCH) || (isByName(symbolP) && (classOf(symbolP)->form == FORM_LABEL_THUNK)) )
        {
            addEdge(analyzerP, unitP, NULL, classOf(symbolP));
        }
        return;
    }
    if( symbolP->kind == SYM_SWITCH )
    {
        unitP->hasSideEffects = unitP->hasSideEffects || symbolP->escapes;
        if( symbolP->needsFunction )
        {
            addEdge(analyzerP, unitP, symbolP->unitP, NULL);
        }
        return;
    }
    // What a switch's labels need is known already.
    if( (unitP->kind != UNIT_SWITCH) && (isPassed || !isOwnFunction(unitP) || (ownerOf(symbolP) != unitP->homeP)) )
    {
        escapeLabel(analyzerP->compP, symbolP);
        unitP->hasSideEffects = true;
        refuse(unitP, nodeP->pos, leavesP);
    }
}

// Notes the uses in an actual parameter, each in the C function it will be in.
// isOutward says that it is one of an external procedure.
static void
walkActual(Analyzer *analyzerP, Unit *unitP, Node *actualP, const Symbol *formalP, bool isOutward)
{
    if( actualP->unitP )
    {
        refuse(unitP, actualP->pos, "an actual parameter that needs a function");
        if( actualP->unitP->kind == UNIT_THUNK )
        {
            walk(analyzerP, actualP->unitP, actualP);
        }
        return;
    }
    if( (actualP->kind == NODE_NAME) && (actualP->symbolP->kind == SYM_ARRAY) )
    {
        // C needs only the first element of an array whose shape is known.
        actualP->symbolP->isPassed = actualP->symbolP->isPassed || !isOutward || !actualP->symbolP->shapeP;
        noteUse(analyzerP, unitP, actualP->symbolP, ownerOf(actualP->symbolP));
        return;
    }
    if( isPassedOn(actualP, formalP) )
    {
        noteUse(analyzerP, unitP, actualP->symbolP, ownerOf(actualP->symbolP));
        return;
    }
    if( (formalP->kind == SYM_VARIABLE) && (formalP->byAddress || (!formalP->byValue && formalP->isAssigned))
        && isVariableNode(actualP) && !classOf(formalP) )
    {
        // A standard procedure or an external one sets it.
        noteAssignment(unitP, actualP);
    }
    walk(analyzerP, unitP, actualP);
}

// Checks what only the shapes and the forms show of the actual parameters of
// an external procedure.
static void
checkOutward(Compiler *compP, const Node *callP)
{
const Node *actualP;
const Symbol *formalP;

    formalP = firstFormal(callP->symbolP);
    for( actualP = callP->kidP; actualP && formalP; actualP = actualP->nextP )
    {
        if( formalP->needsOwn && !compP->isNative && actualP->symbolP->shapeP
            && (actualP->symbolP->shapeP->elements > BANK_WORDS) )
        {
            reportError(compP, actualP->pos, "'%s' has more than the %d elements '%s' allows, so it cannot be in one bank",
                actualP->symbolP->nameP, BANK_WORDS, callP->symbolP->nameP);
        }
        if( formalP->byAddress && (actualP->kind == NODE_NAME) && isByName(actualP->symbolP)
            && classOf(actualP->symbolP)->isMixed && (classOf(actualP->symbolP)->form == FORM_REFERENCE) )
        {
            reportError(compP, actualP->pos,
                "'%s' can stand for a variable of another type here, so C cannot be given its address", actualP->symbolP->nameP);
        }
        formalP = formalP->nextP;
    }
}

// Notes what a call uses.
static void
walkCall(Analyzer *analyzerP, Unit *unitP, Node *callP)
{
Symbol *procedureP;
const Symbol *formalP;
Node *actualP;

    procedureP = callP->symbolP;
    if( procedureP->isFormal )
    {
        noteUse(analyzerP, unitP, procedureP, ownerOf(procedureP));
        addEdge(analyzerP, unitP, NULL, classOf(procedureP));
        refuse(unitP, callP->pos, "a call of a parameter");
    }
    else if( procedureP->cNameP )
    {
        unitP->hasSideEffects = true;
        checkOutward(analyzerP->compP, callP);
    }
    else if( !procedureP->isStandard )
    {
        addEdge(analyzerP, unitP, procedureP->unitP, NULL);
    }
    else if( procedureP->type == TYPE_NONE )
    {
        unitP->hasSideEffects = true;
    }
    if( procedureP->isStandard && ((procedureP->type == TYPE_NONE) || !strcmp(procedureP->nameP, "sqrt")
        || !strcmp(procedureP->nameP, "ln") || !strcmp(procedureP->nameP, "exp")) )
    {
        // The functions print a fault.
        refuse(unitP, callP->pos, arenaPrint(&analyzerP->compP->arena, "'%s'", procedureP->nameP));
    }
    formalP = firstFormal(procedureP);
    for( actualP = callP->kidP; actualP && formalP; actualP = actualP->nextP )
    {
        walkActual(analyzerP, unitP, actualP, formalP, procedureP->cNameP != NULL);
        formalP = formalP->nextP;
    }
}

// Checks that a fill statement has no more constants than its row has
// elements, when that is known.
static void
checkRow(Compiler *compP, const Node *fillP)
{
const Symbol *arrayP;
long length;
int last;
int count;

    arrayP = fillP->kidP->symbolP;
    if( !arrayP->shapeP )
    {
        return;
    }
    last = arrayP->dimensions - 1;
    length = (arrayP->shapeP->uppersP[last] - arrayP->shapeP->lowersP[last]) + 1;
    count = countKids(fillP) - 1;
    if( count > length )
    {
        reportError(compP, fillP->pos, "a row of '%s' has %ld element%s, too few for these %d constants", arrayP->nameP,
            length, (length == 1)?"":"s", count);
    }
}

// Notes every use under the node.
// A procedure within it is walked as a separate C function.
static void
walk(Analyzer *analyzerP, Unit *unitP, Node *nodeP)
{
Node *kidP;
Symbol *symbolP;
Constant value;

    if( (nodeP->type == TYPE_LABEL) && (nodeP->kind <= NODE_CONDITIONAL) )
    {
        walkDesignation(analyzerP, unitP, nodeP, true);
        return;
    }
    switch( nodeP->kind )
    {
    case NODE_PROCEDURE:
        unitP = nodeP->symbolP->unitP;
        break;
    case NODE_SWITCH:
        if( nodeP->symbolP->needsFunction )
        {
            for( kidP = nodeP->kidP; kidP; kidP = kidP->nextP )
            {
                walkDesignation(analyzerP, nodeP->symbolP->unitP, kidP, false);
            }
        }
        return;
    case NODE_DECLARED:
        return;
    case NODE_CALL:
        walkCall(analyzerP, unitP, nodeP);
        return;
    case NODE_NAME:
    case NODE_SUBSCRIPT:
        symbolP = nodeP->symbolP;
        noteUse(analyzerP, unitP, symbolP, (symbolP->kind == SYM_PROCEDURE)?symbolP:ownerOf(symbolP));
        if( (symbolP->kind == SYM_VARIABLE) && isByName(symbolP) && (classOf(symbolP)->form != FORM_VALUE)
            && (classOf(symbolP)->form != FORM_ADDRESS) )
        {
            addEdge(analyzerP, unitP, NULL, classOf(symbolP));
            refuse(unitP, nodeP->pos, "a parameter by name that needs a function");
        }
        break;
    case NODE_ASSIGN:
        for( kidP = nodeP->kidP; kidP != nodeP->lastKidP; kidP = kidP->nextP )
        {
            noteAssignment(unitP, (kidP->kind == NODE_SLICE)?kidP->kidP:kidP);
        }
        break;
    case NODE_SETTING:
        noteAssignment(unitP, nodeP->kidP);
        // What a thunk assigns to is never local to it.
        unitP->hasSideEffects = unitP->hasSideEffects || !isOwnFunction(unitP);
        break;
    case NODE_ASM:
        unitP->hasSideEffects = true;
        for( kidP = nodeP->kidP; kidP; kidP = kidP->nextP )
        {
            if( kidP->isStored )
            {
                noteAssignment(unitP, kidP);
            }
        }
        break;
    case NODE_BINARY:
        value = constantValue(nodeP->lastKidP);
        if( (nodeP->operator == TK_POWER)
            && ((value.type != TYPE_INTEGER) || ((value.intValue != 2) && (value.intValue != 3))) )
        {
            // The library's powers can print a fault.
            refuse(unitP, nodeP->pos, "a power other than 2 and 3");
        }
        break;
    case NODE_CASE:
        refuse(unitP, nodeP->pos, "a case statement");
        break;
    case NODE_FILES:
        refuse(unitP, nodeP->pos, "a file");
        break;
    case NODE_FILL:
        if( !nodeP->kidP->symbolP->shapeP )
        {
            refuse(unitP, nodeP->pos, "a fill of an array whose bounds are not constants");
        }
        noteAssignment(unitP, nodeP->kidP);
        checkRow(analyzerP->compP, nodeP);
        break;
    case NODE_FOR:
        noteAssignment(unitP, nodeP->kidP);
        break;
    case NODE_TRANSFER:
        unitP->hasTransfers = true;
        unitP->hasSideEffects = true;
        refuse(unitP, nodeP->pos, "a READ or a WRITE");
        break;
    case NODE_ITEM:
        unitP->hasSideEffects = true;
        break;
    case NODE_GOTO:
        walkDesignation(analyzerP, unitP, nodeP->kidP, false);
        return;
    default:
        break;
    }
    for( kidP = nodeP->kidP; kidP; kidP = kidP->nextP )
    {
        walk(analyzerP, unitP, kidP);
    }
}

// Walks the adapters, the C functions that are in no declaration.
static void
walkAdapters(Analyzer *analyzerP)
{
Unit *unitP;

    for( unitP = analyzerP->compP->unitsP; unitP; unitP = unitP->nextP )
    {
        if( unitP->isMismatched )
        {
            unitP->hasSideEffects = true;
        }
        else if( unitP->kind == UNIT_ADAPTER )
        {
            walk(analyzerP, unitP, unitP->nodeP->kidP);
        }
        else if( unitP->kind == UNIT_SWITCH_ADAPTER )
        {
            addEdge(analyzerP, unitP, unitP->symbolP->unitP, NULL);
        }
    }
}

// Returns true if an edge leads to something with side effects.
static bool
edgeHasEffects(const CallEdge *edgeP)
{
    return( edgeP->unitP?edgeP->unitP->hasSideEffects:edgeP->classP->hasSideEffects );
}

// Gives every C function the side effects of those it calls.
static void
spreadEffects(Compiler *compP)
{
Unit *unitP;
const CallEdge *edgeP;
bool changed;

    do
    {
        changed = false;
        for( unitP = compP->unitsP; unitP; unitP = unitP->nextP )
        {
            for( edgeP = unitP->callsP; edgeP && !unitP->hasSideEffects; edgeP = edgeP->nextP )
            {
                unitP->hasSideEffects = edgeHasEffects(edgeP);
                changed = changed || unitP->hasSideEffects;
            }
            if( unitP->classP && unitP->hasSideEffects && !unitP->classP->hasSideEffects )
            {
                unitP->classP->hasSideEffects = true;
                changed = true;
            }
        }
    } while( changed );
}

// A row of C functions still to look at.
typedef struct UnitStack
{
    Unit **unitsPP;
    size_t count;
    size_t capacity;
} UnitStack;

// Adds a C function to those to look at, unless this search had it before.
static void
pushUnit(Compiler *compP, UnitStack *stackP, Unit *unitP)
{
    if( unitP->mark != compP->searchCount )
    {
        unitP->mark = compP->searchCount;
        stackP->unitsPP = growArray(stackP->unitsPP, &stackP->capacity, stackP->count + 1, sizeof(Unit *));
        stackP->unitsPP[stackP->count++] = unitP;
    }
}

// Returns true if the calls from a C function can lead back to it.
static bool
leadsToItself(Compiler *compP, const Unit *unitP, UnitStack *stackP)
{
const Unit *atP;
const CallEdge *edgeP;
const UnitList *listP;

    compP->searchCount++;
    stackP->count = 0;
    atP = unitP;
    for( ;; )
    {
        for( edgeP = atP->callsP; edgeP; edgeP = edgeP->nextP )
        {
            if( edgeP->unitP )
            {
                pushUnit(compP, stackP, edgeP->unitP);
                continue;
            }
            for( listP = edgeP->classP->unitsP; listP; listP = listP->nextP )
            {
                pushUnit(compP, stackP, listP->unitP);
            }
        }
        if( unitP->mark == compP->searchCount )
        {
            return( true );
        }
        if( !stackP->count )
        {
            return( false );
        }
        atP = stackP->unitsPP[--stackP->count];
    }
}

// Returns true if a scope of a procedure, or one within it, has a variable
// that cannot be a local of the procedure's C function.
// The procedures nested in it are not looked at.
// Notes:
// - With no activation, cwrite.c makes an array or a file a static, which
//   every call of a recursive procedure would share.
static bool
hasUnfitVariable(const Scope *scopeP)
{
const Symbol *symbolP;

    for( symbolP = scopeP->symbolsP; symbolP; symbolP = symbolP->nextP )
    {
        if( symbolP->isOwn )
        {
            continue;
        }
        if( symbolP->isFormal || (symbolP->kind == SYM_VARIABLE) )
        {
            if( symbolP->isShared || ((symbolP->kind == SYM_ARRAY) && symbolP->byValue) )
            {
                return( true );
            }
        }
        else if( (symbolP->kind == SYM_ARRAY) || (symbolP->kind == SYM_FILE) )
        {
            return( true );
        }
    }
    for( scopeP = scopeP->innerP; scopeP; scopeP = scopeP->nextP )
    {
        if( (scopeP->kind != SCOPE_FORMALS) && hasUnfitVariable(scopeP) )
        {
            return( true );
        }
    }
    return( false );
}

// Returns true if a recursive procedure must keep its variables in an
// activation, and false if they can be locals of its C function, which c1
// saves.
static bool
needsActivation(const Unit *unitP)
{
    return( unitP->landingsP || unitP->symbolP->isShared || hasUnfitVariable(unitP->symbolP->formalsP) );
}

// Finds the recursive C functions, and which of them need an activation.
// Notes:
// - An adapter only hands on its parameters, so it needs one only if a thunk
//   uses them.
//   Nothing else is kept there while it calls.
static void
findRecursion(Compiler *compP)
{
Unit *unitP;
UnitStack stack = { NULL, 0, 0 };
const Symbol *formalP;

    for( unitP = compP->unitsP; unitP; unitP = unitP->nextP )
    {
        unitP->isRecursive = leadsToItself(compP, unitP, &stack);
        compP->isRecursive = compP->isRecursive || unitP->isRecursive;
        if( !unitP->isRecursive || ((unitP->kind != UNIT_PROCEDURE) && (unitP->kind != UNIT_ADAPTER)) )
        {
            continue;
        }
        unitP->hasActivation = (unitP->kind == UNIT_PROCEDURE) && needsActivation(unitP);
        for( formalP = firstFormal(unitP->symbolP); formalP; formalP = formalP->nextP )
        {
            unitP->hasActivation = unitP->hasActivation || formalP->isShared;
        }
        compP->usesStack = compP->usesStack || unitP->hasActivation;
    }
    free(stack.unitsPP);
}

// Returns true if an array of constant bounds is too large to be a C array.
// Notes:
// - gcc cannot link a program with more than 2 GB of C arrays.
// - An own array must be a C array.
static bool
isTooLargeForC(const Compiler *compP, const Symbol *arrayP)
{
    return( compP->isNative && !arrayP->isOwn
        && ((arrayP->shapeP->elements * nativeWords(arrayP->type)) > MAX_FIXED_WORDS) );
}

// Adds an own array's words to those of the own arrays before it and reports an
// array that exceeds what gcc can link.
static void
countOwn(Compiler *compP, const Symbol *arrayP, long *ownWordsP)
{
long before;

    if( !compP->isNative || !arrayP->shapeP )
    {
        return;
    }
    before = *ownWordsP;
    *ownWordsP = before + (arrayP->shapeP->elements * nativeWords(arrayP->type));
    if( (before <= MAX_OWN_WORDS) && (*ownWordsP > MAX_OWN_WORDS) )
    {
        reportError(compP, arrayP->pos, "the own arrays take more than 1 GB with '%s', too large for gcc",
            arrayP->nameP);
    }
}

// Decides where the arrays of one segment are.
// ownWordsP is the count of words in the own arrays so far.
static void
placeSegment(Compiler *compP, const Node *segmentP, long *ownWordsP)
{
const Node *kidP;
Symbol *arrayP;

    for( kidP = segmentP->kidP; kidP && (kidP->kind == NODE_DECLARED); kidP = kidP->nextP )
    {
        arrayP = kidP->symbolP;
        if( arrayP->shapeP && arrayP->shapeP->fromLower && arrayP->isPassed )
        {
            reportError(compP, kidP->pos, "the subscripts of '%s' are too large for an array that is a parameter",
                arrayP->nameP);
        }
        if( arrayP->isOwn || (arrayP->shapeP && !unitOf(compP, ownerOf(arrayP))->hasActivation
            && !isTooLargeForC(compP, arrayP)) )
        {
            if( arrayP->isOwn )
            {
                countOwn(compP, arrayP, ownWordsP);
            }
            arrayP->arrayPlace = ARRAY_STATIC;
            continue;
        }
        arrayP->arrayPlace = (arrayP->shapeP && !arrayP->isPassed)?ARRAY_POINTER:ARRAY_DESCRIBED;
        arrayP->scopeP->takesStack = true;
        compP->usesStack = true;
    }
}

// Decides what the variables of a procedure with a landing are.
// None is a local of its C function, since longjmp can lose what it holds.
static void
shareVariables(const Compiler *compP, const Scope *scopeP)
{
Symbol *symbolP;

    for( symbolP = scopeP->symbolsP; symbolP; symbolP = symbolP->nextP )
    {
        if( (symbolP->kind != SYM_PROCEDURE) && unitOf(compP, ownerOf(symbolP))->landingsP )
        {
            symbolP->isShared = true;
        }
    }
    for( scopeP = scopeP->innerP; scopeP; scopeP = scopeP->nextP )
    {
        if( (scopeP->kind == SCOPE_FORMALS) && scopeP->procedureP->cNameP )
        {
            continue;
        }
        shareVariables(compP, scopeP);
    }
}

// Decides where the arrays are, and what the procedures' parameters need.
static void
findPlaces(Analyzer *analyzerP)
{
Compiler *compP;
Unit *unitP;
Symbol *formalP;
long ownWords;
size_t i;

    compP = analyzerP->compP;
    ownWords = 0;
    for( i = 0; i < analyzerP->segments.count; i++ )
    {
        placeSegment(compP, analyzerP->segments.nodesPP[i], &ownWords);
    }
    for( unitP = compP->unitsP; unitP; unitP = unitP->nextP )
    {
        if( (unitP->kind != UNIT_PROCEDURE) && (unitP->kind != UNIT_ADAPTER) )
        {
            continue;
        }
        unitP->symbolP->isShared = unitP->symbolP->isShared || unitP->landingsP;
        for( formalP = firstFormal(unitP->symbolP); formalP; formalP = formalP->nextP )
        {
            if( formalP->kind != SYM_ARRAY )
            {
                continue;
            }
            // One that is never used can have any number.
            formalP->dimensions = formalP->dimensions?formalP->dimensions:1;
            formalP->arrayPlace = ARRAY_DESCRIBED;
            unitP->hasValueArrays = unitP->hasValueArrays || formalP->byValue;
        }
        compP->usesStack = compP->usesStack || unitP->hasValueArrays;
    }
    for( i = 0; i < analyzerP->madeCount; i++ )
    {
        if( (analyzerP->madePP[i]->kind == SYM_ARRAY) && !analyzerP->madePP[i]->dimensions )
        {
            analyzerP->madePP[i]->dimensions = 1;
        }
    }
    shareVariables(compP, compP->programP);
}

// Checks that each array an asm names with no subscript is a C array.
static void
checkAsms(Analyzer *analyzerP)
{
const Node *kidP;
size_t i;

    for( i = 0; i < analyzerP->asms.count; i++ )
    {
        for( kidP = analyzerP->asms.nodesPP[i]->kidP; kidP; kidP = kidP->nextP )
        {
            if( (kidP->kind == NODE_NAME) && (kidP->symbolP->kind == SYM_ARRAY)
                && (kidP->symbolP->arrayPlace != ARRAY_STATIC) )
            {
                reportError(analyzerP->compP, kidP->pos,
                    "'%s' is on the stack, so am1 can use only its elements, as in '%%%s[i]'", kidP->textP, kidP->textP);
            }
        }
    }
}

// Checks one C function that a break leads to, and makes volatile what it
// shares with the program.
static void
checkBreakUnit(Compiler *compP, const Unit *unitP)
{
const UseList *useP;
Symbol *symbolP;

    if( unitP->refusedP )
    {
        reportError(compP, unitP->refusedPos, "%s cannot be in an interrupt procedure or in what it calls", unitP->refusedP);
        return;
    }
    if( unitP->isRecursive || unitP->hasValueArrays )
    {
        reportError(compP, unitP->symbolP->pos, "'%s' %s, so an interrupt procedure cannot call it", unitP->symbolP->nameP,
            unitP->isRecursive?"is recursive":"has an array by value");
        return;
    }
    for( useP = unitP->usesP; useP; useP = useP->nextP )
    {
        symbolP = useP->symbolP;
        if( ((symbolP->kind == SYM_VARIABLE) && !symbolP->isFormal)
            || ((symbolP->kind == SYM_ARRAY) && !symbolP->isFormal && (symbolP->arrayPlace == ARRAY_STATIC)) )
        {
            symbolP->isVolatile = symbolP->isVolatile || symbolP->isOwn || (ownerOf(symbolP) != unitP->homeP);
        }
        if( (symbolP->kind == SYM_ARRAY) && !symbolP->isFormal && (symbolP->arrayPlace != ARRAY_STATIC)
            && (ownerOf(symbolP) == unitP->homeP) )
        {
            reportError(compP, symbolP->pos,
                "the bounds of '%s' are not constants, and an interrupt procedure can lead to it", symbolP->nameP);
        }
    }
}

// Returns true if a procedure is within a recursive one.
static bool
isInRecursive(const Symbol *procedureP)
{
    for( procedureP = ownerOf(procedureP); procedureP; procedureP = ownerOf(procedureP) )
    {
        if( procedureP->unitP && procedureP->unitP->isRecursive )
        {
            return( true );
        }
    }
    return( false );
}

// Finds what the interrupt procedures lead to, and checks it.
static void
findBreaks(Compiler *compP)
{
UnitStack stack = { NULL, 0, 0 };
Symbol *procedureP;
const CallEdge *edgeP;
Unit *unitP;

    compP->searchCount++;
    for( procedureP = compP->interruptsP; procedureP; procedureP = procedureP->nextListedP )
    {
        if( isInRecursive(procedureP) )
        {
            reportError(compP, procedureP->pos, "'%s' is an interrupt procedure, so it cannot be within a recursive one",
                procedureP->nameP);
        }
        pushUnit(compP, &stack, procedureP->unitP);
    }
    while( stack.count )
    {
        unitP = stack.unitsPP[--stack.count];
        unitP->inBreak = true;
        checkBreakUnit(compP, unitP);
        for( edgeP = unitP->callsP; edgeP; edgeP = edgeP->nextP )
        {
            // One of a class is refused already.
            if( edgeP->unitP )
            {
                pushUnit(compP, &stack, edgeP->unitP);
            }
        }
    }
    free(stack.unitsPP);
}

// Returns true if evaluating what a list moves can change something, and so
// perhaps READ or WRITE.
// The lists it calls are looked at by themselves.
static bool
listHasEffects(const Node *nodeP)
{
const Node *kidP;

    if( nodeP->kind == NODE_ITEM )
    {
        return( ((nodeP->kidP->kind != NODE_CALL) || (nodeP->kidP->type != TYPE_NONE)) && hasEffects(nodeP->kidP) );
    }
    for( kidP = nodeP->kidP; kidP; kidP = kidP->nextP )
    {
        if( ((nodeP->kind == NODE_FOR) && (kidP != nodeP->lastKidP))?hasEffects(kidP):listHasEffects(kidP) )
        {
            return( true );
        }
    }
    return( false );
}

// Makes a list a procedure with no parameters and no value, here and in every
// scope within this one.
static void
convertLists(const Scope *scopeP)
{
Symbol *symbolP;

    for( symbolP = scopeP->symbolsP; symbolP; symbolP = symbolP->nextP )
    {
        if( symbolP->kind == SYM_LIST )
        {
            symbolP->kind = SYM_PROCEDURE;
            symbolP->type = TYPE_NONE;
            symbolP->isList = true;
        }
    }
    for( scopeP = scopeP->innerP; scopeP; scopeP = scopeP->nextP )
    {
        convertLists(scopeP);
    }
}

// Does the steps that need the procedures passed for each formal one.
static void
analyzeCalls(Analyzer *analyzerP, Node *programP)
{
Compiler *compP;
const UnitList *listP;
size_t i;

    compP = analyzerP->compP;
    settleTypes(analyzerP);
    makeClasses(analyzerP);
    if( compP->diag.errors )
    {
        return;
    }
    chooseForms(analyzerP);
    for( listP = analyzerP->adaptersP; listP; listP = listP->nextP )
    {
        findBoxes(listP->unitP->classP);
    }
    makeThunks(analyzerP);
    walk(analyzerP, compP->programUnitP, programP);
    walkAdapters(analyzerP);
    spreadEffects(compP);
    for( i = 0; i < analyzerP->lists.count; i++ )
    {
        compP->nestsTransfers = compP->nestsTransfers || listHasEffects(analyzerP->lists.nodesPP[i]);
    }
    findRecursion(compP);
    findPlaces(analyzerP);
    checkAsms(analyzerP);
    findBreaks(compP);
}

// Decides how the entire program is written.
void
analyzeProgram(Compiler *compP, Node *programP)
{
Analyzer analyzer;

    memset(&analyzer, 0, sizeof(analyzer));
    analyzer.compP = compP;
    analyzer.lastUnitPP = &compP->programUnitP;
    convertLists(compP->programP);
    addUnit(&analyzer, UNIT_PROGRAM, NULL, NULL, programP);
    analyzer.lastUnitPP = &compP->unitsP;
    walkDeclarations(&analyzer, programP);
    collect(&analyzer, programP);
    findSwitches(&analyzer);
    linkProcedures(&analyzer);
    if( !compP->diag.errors )
    {
        analyzeCalls(&analyzer, programP);
    }
    free(analyzer.callsP);
    free(analyzer.switches.nodesPP);
    free(analyzer.segments.nodesPP);
    free(analyzer.lists.nodesPP);
    free(analyzer.asms.nodesPP);
    free(analyzer.madePP);
}

// Prints the name of a C function.
static void
dumpName(FILE *outP, const Unit *unitP)
{
    switch( unitP->kind )
    {
    case UNIT_PROGRAM:
        fprintf(outP, "the program");
        break;
    case UNIT_THUNK:
        fprintf(outP, "thunk %d", unitP->number);
        break;
    case UNIT_SWITCH_ADAPTER:
        fprintf(outP, "switch adapter %d", unitP->number);
        break;
    default:
        fprintf(outP, "%s", unitP->symbolP->nameP);
        break;
    }
}

// Prints what a C function can call.
static void
dumpEdges(FILE *outP, const Unit *unitP)
{
const CallEdge *edgeP;
const UnitList *listP;

    for( edgeP = unitP->callsP; edgeP; edgeP = edgeP->nextP )
    {
        if( edgeP->unitP )
        {
            fprintf(outP, "    calls ");
            dumpName(outP, edgeP->unitP);
            fputc('\n', outP);
            continue;
        }
        fprintf(outP, "    calls class %d:", edgeP->classP->number);
        for( listP = edgeP->classP->unitsP; listP; listP = listP->nextP )
        {
            fprintf(outP, " ");
            dumpName(outP, listP->unitP);
            fprintf(outP, "%s", listP->nextP?",":"");
        }
        fputc('\n', outP);
    }
}

// Returns how a formal parameter is passed.
static const char *
formText(const Symbol *formalP)
{
static const char *const forms[] = { "as a value", "as an address", "as a value thunk", "as an address thunk",
    "as a reference", "as a label", "as a label thunk" };

    if( !isByName(formalP) || ((formalP->kind != SYM_VARIABLE) && (formalP->kind != SYM_LABEL)) )
    {
        return( formalP->byValue?"by value":"whole" );
    }
    return( forms[classOf(formalP)->form] );
}

// Prints where each variable of a procedure is, from every scope within one.
static void
dumpVariables(FILE *outP, const Unit *unitP, const Scope *scopeP)
{
static const char *const places[] = { "static array", "stack array, a pointer", "stack array, a descriptor" };
const Symbol *symbolP;

    for( symbolP = scopeP->symbolsP; symbolP; symbolP = symbolP->nextP )
    {
        if( ((symbolP->kind == SYM_PROCEDURE) && !symbolP->isFormal) || (symbolP->kind == SYM_ERROR)
            || (symbolP->kind == SYM_DEFINE)
            || ((symbolP->kind == SYM_LABEL) && !symbolP->isFormal)
            || ((symbolP->kind == SYM_SWITCH) && !symbolP->isFormal)
            || (ownerOf(symbolP) != unitP->homeP) )
        {
            continue;
        }
        fprintf(outP, "    %s: %s", symbolP->nameP, ((symbolP->kind == SYM_ARRAY) && !symbolP->isFormal)?
            places[symbolP->arrayPlace]:((unitP->hasActivation && !symbolP->isOwn)?"activation":
            ((symbolP->isShared || symbolP->isOwn || (!symbolP->isFormal && ((symbolP->kind == SYM_FILE)
            || (symbolP->kind == SYM_FORMAT))))?"static":"local")));
        if( symbolP->isFormal )
        {
            fprintf(outP, ", passed %s", formText(symbolP));
        }
        fputc('\n', outP);
    }
    for( scopeP = scopeP->innerP; scopeP; scopeP = scopeP->nextP )
    {
        dumpVariables(outP, unitP, scopeP);
    }
}

// Prints one C function, what it calls and where its variables are.
static void
dumpUnit(FILE *outP, const Compiler *compP, const Unit *unitP)
{
    dumpName(outP, unitP);
    fprintf(outP, "%s%s%s\n", unitP->isRecursive?", recursive":"", unitP->landingsP?", landing":"",
        unitP->hasSideEffects?", side effects":"");
    if( unitP->kind == UNIT_PROCEDURE )
    {
        dumpVariables(outP, unitP, unitP->symbolP->formalsP);
    }
    else if( unitP->kind == UNIT_PROGRAM )
    {
        dumpVariables(outP, unitP, compP->programP);
    }
    dumpEdges(outP, unitP);
}

// Prints the call graph, with the place of every variable.
void
dumpCalls(FILE *outP, const Compiler *compP)
{
const Unit *unitP;

    dumpUnit(outP, compP, compP->programUnitP);
    for( unitP = compP->unitsP; unitP; unitP = unitP->nextP )
    {
        dumpUnit(outP, compP, unitP);
    }
}
