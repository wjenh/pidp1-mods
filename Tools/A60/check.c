// check.c - gives every name its declaration and every expression its type,
// and checks both against the Modified Report.
//
// The tree is walked once and every call is remembered.
// The calls are checked after the walk because a call can come before the
// body that shows how a formal parameter is used.
// What a body shows can also depend on calls within it since a formal
// parameter can be passed.

#include <stdlib.h>
#include <string.h>

#include "analyze.h"
#include "check.h"
#include "devices.h"
#include "symbols.h"

typedef struct Checker
{
    Compiler *compP;
    Scope *scopeP;
    // While an array's bounds are read, the block that declares it.
    // Nothing declared there can be used in them.
    Scope *boundsScopeP;
    Node **callsPP;
    size_t callCount;
    size_t callCapacity;
    Node **readsPP;                 // the READ statements
    size_t readCount;
    size_t readCapacity;
} Checker;

static Type checkExpression(Checker *checkP, Node *nodeP);
static Type checkDestination(Checker *checkP, Node *nodeP);
static Type checkSetting(Checker *checkP, Node *nodeP);
static void checkStatement(Checker *checkP, Node *nodeP);

// Returns "an" before a type that begins with a vowel, otherwise "a".
static const char *
articleFor(Type type)
{
    return( ((type == TYPE_INTEGER) || (type == TYPE_ERROR))?"an":"a" );
}

// Reports a name that has no declaration where it is used.
static void
reportUndeclared(Checker *checkP, const Node *nodeP)
{
Symbol *symbolP;

    if( (symbolP = findInnerLabel(checkP->scopeP, nodeP->textP))
        || (symbolP = findInnerLabel(checkP->compP->programP, nodeP->textP)) )
    {
        reportError(checkP->compP, nodeP->pos,
            "'%s' is not declared here, the label on %s is inside a %s and cannot be reached from outside it",
            nodeP->textP, lineText(checkP->compP, nodeP->pos, symbolP->pos), (symbolP->scopeP->kind == SCOPE_FOR)?"'for' statement":
            ((symbolP->scopeP->kind == SCOPE_BODY)?"procedure":"block"));
    }
    else if( (symbolP = findCaseless(checkP->scopeP, nodeP->textP)) )
    {
        reportError(checkP->compP, nodeP->pos, "'%s' is not declared, but '%s' is", nodeP->textP, symbolP->nameP);
    }
    else
    {
        reportError(checkP->compP, nodeP->pos, "'%s' is not declared", nodeP->textP);
    }
}

// Finds the declaration of the node's name and returns its symbol.
// Notes:
// - A name with no declaration is reported once.
//   It is then declared with an unknown kind in the program's outermost scope.
// - A definition's name is put in place as it is read so one that is still
//   here was used above the definition.
//   It is also reported once.
static Symbol *
resolve(Checker *checkP, Node *nodeP)
{
Symbol *symbolP;

    symbolP = findSymbol(checkP->scopeP, nodeP->textP);
    if( !symbolP )
    {
        reportUndeclared(checkP, nodeP);
        symbolP = addSymbol(checkP->compP, checkP->compP->programP, nodeP->textP, SYM_ERROR, TYPE_ERROR, nodeP->pos);
    }
    else if( symbolP->kind == SYM_DEFINE )
    {
        reportError(checkP->compP, nodeP->pos, "'%s' is used above its definition, on %s", nodeP->textP,
            lineText(checkP->compP, nodeP->pos, symbolP->pos));
        symbolP->kind = SYM_ERROR;
        symbolP->type = TYPE_ERROR;
    }
    else if( checkP->boundsScopeP && (symbolP->scopeP == checkP->boundsScopeP) && (symbolP->kind != SYM_ERROR) )
    {
        reportError(checkP->compP, nodeP->pos,
            "'%s' is declared in the same block as this array, the array's bounds cannot use it", nodeP->textP);
    }
    // An element of a READ's or WRITE's list is resolved again as an expression.
    // The error is reported only the first time.
    if( symbolP->isInterrupt && (nodeP->symbolP != symbolP) )
    {
        reportError(checkP->compP, nodeP->pos, "'%s' is an interrupt procedure, which only a break can call", nodeP->textP);
    }
    nodeP->symbolP = symbolP;
    return( symbolP );
}

// Returns true if the symbol's kind is not known, nothing can be said of
// how it is used.
static bool
isUnknown(const Symbol *symbolP)
{
    return( (symbolP->kind == SYM_ERROR) || (symbolP->kind == SYM_UNSPECIFIED) );
}

// Remembers a call for checkCalls().
static void
addCall(Checker *checkP, Node *callP)
{
    checkP->callsPP = growArray(checkP->callsPP, &checkP->callCapacity, checkP->callCount + 1, sizeof(Node *));
    checkP->callsPP[checkP->callCount++] = callP;
}

// Checks the number of parameters in a call.
// The first call of a formal procedure sets the number for the others.
static void
checkCount(Checker *checkP, Node *callP)
{
Symbol *procedureP;
int count;

    procedureP = callP->symbolP;
    count = countKids(callP);
    if( procedureP->isFormal && (procedureP->parameterCount < 0) )
    {
        procedureP->parameterCount = count;
        procedureP->firstCallPos = callP->pos;
        procedureP->firstCallP = callP;
    }
    else if( count != procedureP->parameterCount )
    {
        if( procedureP->isFormal )
        {
            reportError(checkP->compP, callP->pos,
                "'%s' has %d parameter%s here but %d on %s", procedureP->nameP, count, (count == 1)?"":"s",
                procedureP->parameterCount, lineText(checkP->compP, callP->pos, procedureP->firstCallPos));
        }
        else
        {
            reportError(checkP->compP, callP->pos, "'%s' takes %d parameter%s, not %d", procedureP->nameP,
                procedureP->parameterCount, (procedureP->parameterCount == 1)?"":"s", count);
        }
    }
}

// Makes a procedure's name alone into a call of it, and returns its type.
static Type
callByName(Checker *checkP, Node *nodeP)
{
Symbol *symbolP;

    symbolP = nodeP->symbolP;
    nodeP->kind = NODE_CALL;
    nodeP->type = (symbolP->kind == SYM_LIST)?TYPE_NONE:symbolP->type;
    checkCount(checkP, nodeP);
    addCall(checkP, nodeP);
    return( nodeP->type );
}

// Gives a name used as an expression its type.
static Type
checkName(Checker *checkP, Node *nodeP)
{
Symbol *symbolP;

    symbolP = resolve(checkP, nodeP);
    switch( symbolP->kind )
    {
    case SYM_VARIABLE:
    case SYM_LABEL:
    case SYM_STRING:
    case SYM_FILE:
    case SYM_FORMAT:
    case SYM_LIST:
        return( symbolP->type );
    case SYM_PROCEDURE:
        if( symbolP->type == TYPE_NONE )
        {
            // resolve() has reported an interrupt procedure.
            if( !symbolP->isInterrupt )
            {
                reportError(checkP->compP, nodeP->pos,
                    "'%s' is a procedure with no type, it gives no value", nodeP->textP);
            }
            return( TYPE_ERROR );
        }
        return( callByName(checkP, nodeP) );
    case SYM_ARRAY:
    case SYM_SWITCH:
        reportError(checkP->compP, nodeP->pos, "'%s' is %s and needs a subscript here", nodeP->textP,
            symbolText(checkP->compP, symbolP));
        return( TYPE_ERROR );
    default:
        return( TYPE_ERROR );
    }
}

// Makes the constants of a real expression long real, when what it is used in is,
// so that they keep their digits.
static void
widen(Node *nodeP)
{
Node *kidP;

    if( nodeP->type != TYPE_REAL )
    {
        return;
    }
    switch( nodeP->kind )
    {
    case NODE_CALL:
        // Only a standard function takes a long real for its real.
        if( !nodeP->symbolP->isStandard )
        {
            return;
        }
        break;
    case NODE_REAL:
    case NODE_UNARY:
    case NODE_BINARY:
    case NODE_CONDITIONAL:
        break;
    default:
        return;
    }
    nodeP->type = TYPE_LONG;
    for( kidP = nodeP->kidP; kidP; kidP = kidP->nextP )
    {
        widen(kidP);
    }
}

// Makes two operands long real as far as they can be, if either is.
static void
widenBoth(Node *leftP, Node *rightP)
{
    if( isArithmetic(leftP->type) && isArithmetic(rightP->type)
        && (widerType(leftP->type, rightP->type) == TYPE_LONG) )
    {
        widen(leftP);
        widen(rightP);
    }
}

// Reports an expression, already checked, that is not arithmetic.
// roleP says what it is in the message, such as "a subscript".
static void
requireArithmetic(Checker *checkP, const Node *nodeP, const char *roleP)
{
    if( !isArithmetic(nodeP->type) && (nodeP->type != TYPE_ERROR) )
    {
        reportError(checkP->compP, nodeP->pos, "%s must be arithmetic, not %s", roleP, typeText(nodeP->type));
    }
}

// Checks an expression that must be arithmetic.
static void
needArithmetic(Checker *checkP, Node *nodeP, const char *roleP)
{
    checkExpression(checkP, nodeP);
    requireArithmetic(checkP, nodeP, roleP);
}

// Checks an expression that must be Boolean.
static void
needBoolean(Checker *checkP, Node *nodeP, const char *roleP)
{
Type type;

    type = checkExpression(checkP, nodeP);
    if( (type != TYPE_BOOLEAN) && (type != TYPE_ERROR) )
    {
        reportError(checkP->compP, nodeP->pos, "%s must be Boolean, not %s", roleP, typeText(type));
    }
}

// Checks an expression that must be designational.
static void
needLabel(Checker *checkP, Node *nodeP, const char *roleP)
{
Type type;

    type = checkExpression(checkP, nodeP);
    if( (type != TYPE_LABEL) && (type != TYPE_ERROR) )
    {
        reportError(checkP->compP, nodeP->pos,
            "%s must be a label or a switch's element, not %s", roleP, typeText(type));
    }
}

// Gives an array's or a switch's element its type.
static Type
checkSubscript(Checker *checkP, Node *nodeP)
{
Symbol *symbolP;
Node *kidP;
int count;

    symbolP = resolve(checkP, nodeP);
    for( kidP = nodeP->kidP; kidP; kidP = kidP->nextP )
    {
        needArithmetic(checkP, kidP, "a subscript");
    }
    if( isUnknown(symbolP) )
    {
        return( TYPE_ERROR );
    }
    if( (symbolP->kind != SYM_ARRAY) && (symbolP->kind != SYM_SWITCH) )
    {
        reportError(checkP->compP, nodeP->pos, "'%s' is %s, it cannot have a subscript", nodeP->textP,
            symbolText(checkP->compP, symbolP));
        return( TYPE_ERROR );
    }
    // A row's "*" is its last subscript and is not a kid.
    count = countKids(nodeP) + (nodeP->kind == NODE_ROW);
    if( (symbolP->kind == SYM_SWITCH) && (count != 1) )
    {
        reportError(checkP->compP, nodeP->pos, "'%s' is a switch and takes 1 subscript, not %d", nodeP->textP, count);
    }
    else if( symbolP->kind == SYM_ARRAY )
    {
        // A formal array has as many as its first use shows.
        if( symbolP->dimensions == 0 )
        {
            symbolP->dimensions = count;
        }
        else if( (symbolP->dimensions != count) && !symbolP->isMisused )
        {
            symbolP->isMisused = true;
            reportError(checkP->compP, nodeP->pos, "'%s' has %d subscript%s here but %d elsewhere", nodeP->textP,
                count, (count == 1)?"":"s", symbolP->dimensions);
        }
    }
    return( symbolP->type );
}

// Checks what "open" is given, along with what any call needs.
// Notes:
// - c1 must be told the devices, and only a string written here shows which.
static void
checkOpen(Checker *checkP, const Node *nodeP)
{
const Node *fileP;
const Node *nameP;

    fileP = nodeP->kidP;
    nameP = fileP?fileP->nextP:NULL;
    if( !nameP )
    {
        return;
    }
    if( fileP->symbolP && (fileP->symbolP->kind == SYM_FILE) && fileP->symbolP->isStandard )
    {
        reportError(checkP->compP, nodeP->pos, "the console is always open");
    }
    if( nameP->kind == NODE_STRING )
    {
        needFileDevices(checkP->compP, nameP->pos, nameP->stringP);
    }
    else if( !checkP->compP->namesDevices )
    {
        reportWarning(checkP->compP, nodeP->pos,
            "the file's device is not known here, a declaration such as 'device ufs' must name it");
    }
}

// Makes the operands of "max" or "min" from here on one operation, or leaves
// a single one as it is.
// Returns it, and leaves *restPP at the first operand not used.
// Notes:
// - The two halves are nearly equal, a long list makes no deep expression.
static Node *
joinOperands(Checker *checkP, Node **restPP, int count, TokenKind operator)
{
Node *nodeP;
Node *leftP;

    if( count == 1 )
    {
        nodeP = *restPP;
        *restPP = nodeP->nextP;
        nodeP->nextP = NULL;
        return( nodeP );
    }
    leftP = joinOperands(checkP, restPP, count / 2, operator);
    nodeP = newNode(checkP->compP, NODE_BINARY, leftP->pos);
    nodeP->operator = operator;
    addKid(nodeP, leftP);
    addKid(nodeP, joinOperands(checkP, restPP, count - (count / 2), operator));
    nodeP->type = (isArithmetic(leftP->type) && isArithmetic(nodeP->lastKidP->type))
        ?widerType(leftP->type, nodeP->lastKidP->type):TYPE_ERROR;
    widenBoth(leftP, nodeP->lastKidP);
    return( nodeP );
}

// Makes a call of "max" or "min" an operation, and returns its type.
static Type
checkExtreme(Checker *checkP, Node *nodeP)
{
Node *kidP;
Node *joinedP;
TokenKind operator;
int count;

    for( kidP = nodeP->kidP; kidP; kidP = kidP->nextP )
    {
        needArithmetic(checkP, kidP, "a parameter of this function");
    }
    if( (count = countKids(nodeP)) < 2 )
    {
        reportError(checkP->compP, nodeP->pos, "'%s' takes 2 parameters or more, not %d", nodeP->textP, count);
        return( TYPE_ERROR );
    }
    operator = !strcmp(nodeP->textP, "max")?TK_MAX:TK_MIN;
    kidP = nodeP->kidP;
    joinedP = joinOperands(checkP, &kidP, count, operator);
    nodeP->kind = NODE_BINARY;
    nodeP->operator = operator;
    nodeP->kidP = joinedP->kidP;
    nodeP->lastKidP = joinedP->lastKidP;
    nodeP->depth = joinedP->depth;
    return( joinedP->type );
}

// Returns the type of a call's value.
// Notes:
// - A standard function of a real gives a long real for a long real.
static Type
callType(const Node *callP)
{
Type type;

    type = callP->symbolP->type;
    if( callP->symbolP->isStandard && (type == TYPE_REAL) && callP->kidP && (callP->kidP->type == TYPE_LONG) )
    {
        return( TYPE_LONG );
    }
    return( type );
}

// Gives a function designator or a procedure statement its type.
// Notes:
// - An actual parameter that is only a name is looked up and not checked as
//   an expression.
//   It can be an array, a switch or a procedure, and only the formal parameter
//   tells if a procedure's name is a call of it.
static Type
checkCall(Checker *checkP, Node *nodeP)
{
Symbol *symbolP;
Node *kidP;

    symbolP = resolve(checkP, nodeP);
    if( symbolP->isExtreme )
    {
        return( checkExtreme(checkP, nodeP) );
    }
    for( kidP = nodeP->kidP; kidP; kidP = kidP->nextP )
    {
        if( (kidP->kind == NODE_NAME) && !kidP->inParens )
        {
            resolve(checkP, kidP);
            kidP->type = kidP->symbolP->type;
            if( kidP->symbolP->isTransfer )
            {
                reportError(checkP->compP, kidP->pos, "'%s' is a statement, it cannot be a parameter", kidP->textP);
                kidP->kind = NODE_ERROR;
                kidP->type = TYPE_ERROR;
            }
        }
        else
        {
            checkExpression(checkP, kidP);
        }
    }
    if( isUnknown(symbolP) )
    {
        return( TYPE_ERROR );
    }
    if( symbolP->kind != SYM_PROCEDURE )
    {
        reportError(checkP->compP, nodeP->pos, "'%s' is %s, not a procedure", nodeP->textP,
            symbolText(checkP->compP, symbolP));
        return( TYPE_ERROR );
    }
    if( symbolP->isTransfer && nodeP->kidP )
    {
        reportError(checkP->compP, nodeP->pos, "'%s' is a statement, it gives no value", nodeP->textP);
        return( TYPE_ERROR );
    }
    if( symbolP->isTransfer )
    {
        reportError(checkP->compP, nodeP->pos,
            "'%s' is a statement, and the least it can have is a file, as in '%s(f)'",
            nodeP->textP, nodeP->textP);
        return( TYPE_ERROR );
    }
    if( checkP->compP->isLinux && symbolP->headerP && isDeviceHeader(symbolP->headerP) )
    {
        reportError(checkP->compP, nodeP->pos, "'%s' uses a PDP-1 device, which Linux does not have", nodeP->textP);
    }
    if( symbolP->isStandard && !strcmp(symbolP->nameP, "open") )
    {
        checkOpen(checkP, nodeP);
    }
    checkCount(checkP, nodeP);
    addCall(checkP, nodeP);
    return( callType(nodeP) );
}

// Gives an operation with one operand its type.
static Type
checkUnary(Checker *checkP, Node *nodeP)
{
    if( nodeP->operator == TK_NOT )
    {
        needBoolean(checkP, nodeP->kidP, "the operand of 'not'");
        return( TYPE_BOOLEAN );
    }
    needArithmetic(checkP, nodeP->kidP, "the operand of a sign");
    return( isArithmetic(nodeP->kidP->type)?nodeP->kidP->type:TYPE_ERROR );
}

// Checks an expression whose value must be an integer, for its bits.
static void
needInteger(Checker *checkP, Node *nodeP, const char *roleP)
{
Type type;

    type = checkExpression(checkP, nodeP);
    if( (type != TYPE_INTEGER) && (type != TYPE_ERROR) )
    {
        reportError(checkP->compP, nodeP->pos, "%s must be an integer, not %s", roleP, typeText(type));
    }
}

// Gives an operation with two operands its type.
static Type
checkBinary(Checker *checkP, Node *nodeP)
{
const char *roleP;
Node *leftP;
Node *rightP;

    leftP = nodeP->kidP;
    rightP = leftP->nextP;
    roleP = arenaPrint(&checkP->compP->arena, "an operand of '%s'", lexKindText(nodeP->operator));
    switch( nodeP->operator )
    {
    case TK_EQV:
    case TK_IMP:
    case TK_OR:
    case TK_AND:
        needBoolean(checkP, leftP, roleP);
        needBoolean(checkP, rightP, roleP);
        return( TYPE_BOOLEAN );
    case TK_JOIN:
        needInteger(checkP, leftP, roleP);
        needInteger(checkP, rightP, roleP);
        return( TYPE_INTEGER );
    default:
        break;
    }
    checkExpression(checkP, leftP);
    checkExpression(checkP, rightP);
    if( ((nodeP->operator == TK_EQUAL) || (nodeP->operator == TK_NEQ)) && (leftP->type == TYPE_BOOLEAN)
        && (rightP->type == TYPE_BOOLEAN) )
    {
        reportError(checkP->compP, nodeP->pos, "'%s' compares only numbers, use 'eqv' for Boolean values",
            lexKindText(nodeP->operator));
        return( TYPE_BOOLEAN );
    }
    requireArithmetic(checkP, leftP, roleP);
    requireArithmetic(checkP, rightP, roleP);
    widenBoth(leftP, rightP);
    if( (nodeP->operator >= TK_LESS) && (nodeP->operator <= TK_NEQ) )
    {
        return( TYPE_BOOLEAN );
    }
    if( !isArithmetic(leftP->type) || !isArithmetic(rightP->type) )
    {
        return( TYPE_ERROR );
    }
    if( nodeP->operator == TK_SLASH )
    {
        return( widerType(TYPE_REAL, widerType(leftP->type, rightP->type)) );
    }
    if( (nodeP->operator == TK_DIV) || (nodeP->operator == TK_MOD) )
    {
        if( (leftP->type != TYPE_INTEGER) || (rightP->type != TYPE_INTEGER) )
        {
            reportError(checkP->compP, nodeP->pos, "both operands of '%s' must be integer",
                (nodeP->operator == TK_DIV)?"div":"mod");
        }
        return( TYPE_INTEGER );
    }
    return( widerType(leftP->type, rightP->type) );
}

// Gives a conditional expression its type.
static Type
checkConditional(Checker *checkP, Node *nodeP)
{
Type thenType;
Type elseType;

    needBoolean(checkP, nodeP->kidP, "the condition after 'if'");
    thenType = checkExpression(checkP, nodeP->kidP->nextP);
    elseType = checkExpression(checkP, nodeP->lastKidP);
    if( (thenType == TYPE_ERROR) || (elseType == TYPE_ERROR) )
    {
        return( TYPE_ERROR );
    }
    if( isArithmetic(thenType) && isArithmetic(elseType) )
    {
        widenBoth(nodeP->kidP->nextP, nodeP->lastKidP);
        return( widerType(thenType, elseType) );
    }
    if( thenType != elseType )
    {
        reportError(checkP->compP, nodeP->pos, "the two parts of this conditional expression are %s and %s",
            typeText(thenType), typeText(elseType));
        return( TYPE_ERROR );
    }
    return( thenType );
}

// Checks an expression, gives its node its type and returns the type.
static Type
checkExpression(Checker *checkP, Node *nodeP)
{
Type type;

    switch( nodeP->kind )
    {
    case NODE_INTEGER:
        type = TYPE_INTEGER;
        break;
    case NODE_REAL:
        type = TYPE_REAL;
        break;
    case NODE_BOOLEAN:
        type = TYPE_BOOLEAN;
        break;
    case NODE_STRING:
        type = TYPE_STRING;
        break;
    case NODE_NAME:
        type = checkName(checkP, nodeP);
        break;
    case NODE_SUBSCRIPT:
        type = checkSubscript(checkP, nodeP);
        break;
    case NODE_CALL:
        type = checkCall(checkP, nodeP);
        if( type == TYPE_NONE )
        {
            reportError(checkP->compP, nodeP->pos,
                "'%s' is a procedure with no type, it gives no value", nodeP->textP);
            type = TYPE_ERROR;
        }
        break;
    case NODE_UNARY:
        type = checkUnary(checkP, nodeP);
        break;
    case NODE_BINARY:
        type = checkBinary(checkP, nodeP);
        break;
    case NODE_CONDITIONAL:
        type = checkConditional(checkP, nodeP);
        break;
    case NODE_SLICE:
        needInteger(checkP, nodeP->kidP, "the word of a slice");
        type = TYPE_INTEGER;
        break;
    case NODE_SETTING:
        type = checkSetting(checkP, nodeP);
        break;
    case NODE_ROW:
        reportError(checkP->compP, nodeP->pos, "a row can stand only in 'read(f, n, a[*])' and 'write(f, n, a[*])'");
        type = TYPE_ERROR;
        break;
    default:
        type = TYPE_ERROR;
        break;
    }
    // In the Report an expression is never a string.
    if( checkP->compP->strict && (type == TYPE_STRING) && ((nodeP->kind == NODE_CONDITIONAL) || nodeP->inParens) )
    {
        reportError(checkP->compP, nodeP->pos,
            "a string cannot be in an 'if' or in parentheses in the Modified Report");
        type = TYPE_ERROR;
    }
    nodeP->type = type;
    return( type );
}

// Returns true if the scope is within the body of the procedure.
static bool
isWithin(const Scope *scopeP, const Symbol *procedureP)
{
    for( ; scopeP; scopeP = scopeP->outerP )
    {
        if( (scopeP->kind == SCOPE_FORMALS) && (scopeP->procedureP == procedureP) )
        {
            return( true );
        }
    }
    return( false );
}

// Checks the word some bits of which are assigned to, and returns the type of
// what they can hold.
static Type
checkSliceSet(Checker *checkP, Node *wordP)
{
Type type;

    if( wordP->inParens || ((wordP->kind != NODE_NAME) && (wordP->kind != NODE_SUBSCRIPT))
        || ((wordP->kind == NODE_NAME) && (resolve(checkP, wordP)->kind == SYM_PROCEDURE)) )
    {
        reportError(checkP->compP, wordP->pos, "only a variable can have its bits assigned to");
        return( TYPE_ERROR );
    }
    type = checkDestination(checkP, wordP);
    if( (type != TYPE_INTEGER) && (type != TYPE_ERROR) )
    {
        reportError(checkP->compP, wordP->pos, "the word of a slice must be an integer, not %s", typeText(type));
        type = TYPE_ERROR;
    }
    return( type );
}

// Checks one destination of an assignment and returns its type.
static Type
checkDestination(Checker *checkP, Node *nodeP)
{
Symbol *symbolP;

    if( nodeP->kind == NODE_ERROR )
    {
        return( nodeP->type = TYPE_ERROR );
    }
    if( nodeP->kind == NODE_SLICE )
    {
        return( nodeP->type = checkSliceSet(checkP, nodeP->kidP) );
    }
    if( nodeP->kind == NODE_SUBSCRIPT )
    {
        nodeP->type = checkSubscript(checkP, nodeP);
        if( nodeP->type == TYPE_LABEL )
        {
            reportError(checkP->compP, nodeP->pos, "'%s' is a switch, it cannot be assigned to", nodeP->textP);
            nodeP->type = TYPE_ERROR;
        }
        return( nodeP->type );
    }
    symbolP = resolve(checkP, nodeP);
    nodeP->type = symbolP->type;
    if( isUnknown(symbolP) )
    {
        nodeP->type = TYPE_ERROR;
    }
    else if( symbolP->kind == SYM_VARIABLE )
    {
        symbolP->isAssigned = true;
    }
    else if( (symbolP->kind == SYM_PROCEDURE) && (symbolP->type != TYPE_NONE) && !symbolP->isFormal )
    {
        symbolP->givesValue = true;
        if( !isWithin(checkP->scopeP, symbolP) )
        {
            reportError(checkP->compP, nodeP->pos, "'%s' can be assigned to only within its body", nodeP->textP);
        }
    }
    else
    {
        reportError(checkP->compP, nodeP->pos, "'%s' is %s, it cannot be assigned to", nodeP->textP,
            symbolText(checkP->compP, symbolP));
        nodeP->type = TYPE_ERROR;
    }
    return( nodeP->type );
}

// Checks an expression, and that its value can be assigned to a variable of a
// type.
static void
checkAssigned(Checker *checkP, const Node *nodeP, Type destinationType, Node *valueP)
{
Type type;

    type = checkExpression(checkP, valueP);
    if( destinationType == TYPE_LONG )
    {
        widen(valueP);
    }
    if( (type != TYPE_ERROR) && (destinationType != TYPE_ERROR) && (type != destinationType)
        && !(isArithmetic(type) && isArithmetic(destinationType)) )
    {
        reportError(checkP->compP, nodeP->pos, "%s %s value cannot be assigned to %s %s variable", articleFor(type),
            typeText(type), articleFor(destinationType), typeText(destinationType));
    }
}

// Gives an assignment within an expression its type, that of the variable.
static Type
checkSetting(Checker *checkP, Node *nodeP)
{
Type type;

    type = checkDestination(checkP, nodeP->kidP);
    checkAssigned(checkP, nodeP, type, nodeP->lastKidP);
    return( type );
}

// Checks an assignment statement.
static void
checkAssignment(Checker *checkP, Node *nodeP)
{
Node *kidP;
Type type;
Type destinationType;

    destinationType = TYPE_ERROR;
    for( kidP = nodeP->kidP; kidP != nodeP->lastKidP; kidP = kidP->nextP )
    {
        type = checkDestination(checkP, kidP);
        if( destinationType == TYPE_ERROR )
        {
            destinationType = type;
        }
        else if( (type != destinationType) && (type != TYPE_ERROR) )
        {
            reportError(checkP->compP, kidP->pos, "every variable to the left of ':=' must have the same type, "
                "and these are %s and %s", typeText(destinationType), typeText(type));
        }
    }
    checkAssigned(checkP, nodeP, destinationType, kidP);
}

// Checks the variable after "for".
static void
checkControlled(Checker *checkP, Node *nodeP)
{
Symbol *symbolP;

    if( (nodeP->kind == NODE_SUBSCRIPT) || (nodeP->kind == NODE_ROW) )
    {
        reportError(checkP->compP, nodeP->pos, "the variable after 'for' cannot have a subscript");
        checkSubscript(checkP, nodeP);
        return;
    }
    if( nodeP->kind != NODE_NAME )
    {
        // The parser has reported a NODE_ERROR.
        if( nodeP->kind != NODE_ERROR )
        {
            reportError(checkP->compP, nodeP->pos, "expected a variable after 'for'");
        }
        nodeP->type = TYPE_ERROR;
        return;
    }
    symbolP = resolve(checkP, nodeP);
    nodeP->type = symbolP->type;
    if( isUnknown(symbolP) )
    {
        return;
    }
    if( (symbolP->kind != SYM_VARIABLE) || !isArithmetic(symbolP->type) )
    {
        reportError(checkP->compP, nodeP->pos, "expected an integer or real variable after 'for', and '%s' is %s",
            nodeP->textP, symbolText(checkP->compP, symbolP));
        return;
    }
    symbolP->isAssigned = true;
}

// Checks a for statement.
static void
checkFor(Checker *checkP, Node *nodeP)
{
Node *kidP;
Node *partP;

    checkControlled(checkP, nodeP->kidP);
    for( kidP = nodeP->kidP->nextP; kidP != nodeP->lastKidP; kidP = kidP->nextP )
    {
        partP = kidP->kidP;
        needArithmetic(checkP, partP, "a value in a 'for' list");
        if( nodeP->kidP->type == TYPE_LONG )
        {
            widen(partP);
        }
        if( kidP->kind == NODE_FORSTEP )
        {
            needArithmetic(checkP, partP->nextP, "the expression after 'step'");
            needArithmetic(checkP, partP->nextP->nextP, "the expression after 'until'");
            widenBoth(nodeP->kidP, partP->nextP);
            widenBoth(nodeP->kidP, partP->nextP->nextP);
        }
        else if( kidP->kind == NODE_FORWHILE )
        {
            needBoolean(checkP, partP->nextP, "the condition after 'while'");
        }
    }
    checkP->scopeP = nodeP->scopeP;
    checkStatement(checkP, kidP);
    checkP->scopeP = nodeP->scopeP->outerP;
}

// Returns true if a bound is an integer with or without a sign, which is all
// an own array can have.
static bool
isConstantBound(const Node *nodeP)
{
    if( nodeP->inParens )
    {
        return( false );
    }
    if( (nodeP->kind == NODE_UNARY) && (nodeP->operator != TK_NOT) )
    {
        nodeP = nodeP->kidP;
    }
    return( ((nodeP->kind == NODE_INTEGER) || (nodeP->kind == NODE_ERROR)) && !nodeP->inParens );
}

// Checks the bounds of one array segment.
static void
checkSegment(Checker *checkP, Node *segmentP)
{
Node *kidP;
Node *lowerP;
Node *upperP;

    for( kidP = segmentP->kidP; kidP; kidP = kidP->nextP )
    {
        if( kidP->kind != NODE_BOUNDS )
        {
            continue;
        }
        lowerP = kidP->kidP;
        upperP = lowerP->nextP;
        checkP->boundsScopeP = checkP->scopeP;
        needArithmetic(checkP, lowerP, "an array's lower bound");
        needArithmetic(checkP, upperP, "an array's upper bound");
        checkP->boundsScopeP = NULL;
        if( segmentP->kidP->symbolP && segmentP->kidP->symbolP->isOwn
            && (!isConstantBound(lowerP) || !isConstantBound(upperP)) )
        {
            reportError(checkP->compP, kidP->pos, "the bounds of an 'own' array must be integers written as numbers");
        }
    }
}

// Checks a procedure's body.
static void
checkProcedure(Checker *checkP, Node *nodeP)
{
Symbol *procedureP;

    procedureP = nodeP->symbolP;
    checkP->scopeP = nodeP->scopeP;
    checkStatement(checkP, nodeP->kidP);
    checkP->scopeP = procedureP->scopeP;
    if( (procedureP->type != TYPE_NONE) && !procedureP->givesValue )
    {
        reportError(checkP->compP, procedureP->pos, "'%s' is %s, but its body never assigns it a value",
            procedureP->nameP, symbolText(checkP->compP, procedureP));
    }
}

// Checks one element of a list.
// A list's name is a call of it.
static void
checkItem(Checker *checkP, Node *nodeP)
{
Node *kidP;
Type type;

    kidP = nodeP->kidP;
    if( (kidP->kind == NODE_NAME) && !kidP->inParens && (resolve(checkP, kidP)->kind == SYM_LIST) )
    {
        callByName(checkP, kidP);
        return;
    }
    type = checkExpression(checkP, kidP);
    if( !isArithmetic(type) && (type != TYPE_BOOLEAN) && (type != TYPE_ERROR) )
    {
        reportError(checkP->compP, kidP->pos, "an element of a list must be arithmetic or Boolean, not %s%s",
            typeText(type), (type == TYPE_STRING)?", and text goes in a format":"");
    }
    nodeP->type = type;
}

// Makes a call of a procedure that the program declares as "read" or "write",
// from what was read as a READ or WRITE.
static void
checkOwnTransfer(Checker *checkP, Node *nodeP)
{
Node *callP;
Node *actualP;
Node *nextP;

    callP = nodeP->kidP;
    if( (callP->nextP->kind != NODE_DUMMY) || (nodeP->lastKidP->kind != NODE_DUMMY) )
    {
        reportError(checkP->compP, nodeP->pos,
            "'%s' is a procedure of this program, it takes no action labels", nodeP->textP);
    }
    nodeP->kind = NODE_CALL;
    nodeP->kidP = nodeP->lastKidP = NULL;
    for( actualP = callP->kidP; actualP; actualP = nextP )
    {
        nextP = actualP->nextP;
        actualP = (actualP->kind == NODE_ITEM)?actualP->kidP:actualP;
        if( (actualP->kind > NODE_CONDITIONAL) || (actualP->kind == NODE_FREE) || (actualP->kind == NODE_WORDS) )
        {
            reportError(checkP->compP, actualP->pos,
                "'%s' is a procedure of this program, this cannot be a parameter of it", nodeP->textP);
            actualP->kind = NODE_ERROR;
            actualP->kidP = NULL;
        }
        actualP->nextP = NULL;
        addKid(nodeP, actualP);
    }
    nodeP->type = checkCall(checkP, nodeP);
}

// Returns the node for the file of a READ or WRITE, having checked it.
// What is in brackets after it is in *positionPP.
static Node *
checkFile(Checker *checkP, Node *nodeP, bool writing, Node **positionPP)
{
Node *fileP;
Node *positionP;
const FileFacts *factsP;

    fileP = newNode(checkP->compP, NODE_NAME, nodeP->pos);
    fileP->type = TYPE_ERROR;
    if( ((nodeP->kind != NODE_NAME) && (nodeP->kind != NODE_SUBSCRIPT)) || nodeP->inParens )
    {
        reportError(checkP->compP, nodeP->pos, "expected a file");
        return( fileP );
    }
    fileP->textP = nodeP->textP;
    fileP->type = resolve(checkP, fileP)->type;
    if( isUnknown(fileP->symbolP) )
    {
        return( fileP );
    }
    if( fileP->symbolP->kind != SYM_FILE )
    {
        reportError(checkP->compP, nodeP->pos, "expected a file, and '%s' is %s", nodeP->textP,
            symbolText(checkP->compP, fileP->symbolP));
        return( fileP );
    }
    factsP = fileP->symbolP->fileP;
    if( factsP && !(writing?factsP->canWrite:factsP->canRead) )
    {
        reportError(checkP->compP, nodeP->pos, "'%s' is declared '%s', it cannot be %s", nodeP->textP,
            writing?"in":"out", writing?"written":"read");
    }
    if( nodeP->kind == NODE_NAME )
    {
        return( fileP );
    }
    positionP = nodeP->kidP;
    if( positionP->nextP )
    {
        reportError(checkP->compP, nodeP->pos, "a file has only one thing in brackets after it");
        positionP->nextP = NULL;
    }
    if( (positionP->kind == NODE_NAME) && !positionP->inParens && !findSymbol(checkP->scopeP, positionP->textP)
        && (!strcmp(positionP->textP, "no") || !strcmp(positionP->textP, "dbl") || !strcmp(positionP->textP, "page")) )
    {
        positionP->kind = NODE_SPACING;
        if( !writing || (factsP && factsP->record) )
        {
            reportError(checkP->compP, nodeP->pos, "'%s' is only for writing text", positionP->textP);
        }
    }
    else
    {
        needArithmetic(checkP, positionP, "the number after a file");
        if( !writing && factsP && !factsP->record )
        {
            reportError(checkP->compP, nodeP->pos, "'%s' is a text file, it has no numbered records", nodeP->textP);
        }
    }
    *positionPP = positionP;
    return( fileP );
}

// Checks the form of a READ or WRITE, its second parameter, against its file.
static void
checkForm(Checker *checkP, const Node *fileP, Node *formP)
{
const FileFacts *factsP;
bool isWords;

    isWords = (formP->kind == NODE_WORDS) || (formP->kind == NODE_ROW);
    factsP = fileP->symbolP?fileP->symbolP->fileP:NULL;
    if( !factsP )
    {
        return;
    }
    if( factsP->record && !isWords )
    {
        reportError(checkP->compP, fileP->pos,
            "'%s' is a file of records, only '*' or 'n, a[*]' can follow it", fileP->symbolP->nameP);
    }
    else if( !factsP->record && isWords )
    {
        reportError(checkP->compP, fileP->pos,
            "'%s' is a text file, its words cannot be transferred unedited", fileP->symbolP->nameP);
    }
}

// Returns true if an element of a READ's or WRITE's list is an array's name
// with no subscript.
static bool
isArrayName(Checker *checkP, const Node *nodeP)
{
    return( nodeP && (nodeP->kind == NODE_ITEM) && (nodeP->kidP->kind == NODE_NAME) && !nodeP->kidP->inParens
        && (resolve(checkP, nodeP->kidP)->kind == SYM_ARRAY) );
}

// Returns the node for the form of a READ or WRITE, having checked it.
// *restPP is its second parameter, and is left at the first element.
// Notes:
// - checkForm() reports a form that a file of records cannot have, except a row.
static Node *
checkSecond(Checker *checkP, const Node *fileP, Node **restPP)
{
const FileFacts *factsP;
Node *secondP;
Node *formP;

    secondP = *restPP;
    if( !secondP )
    {
        return( NULL );
    }
    if( (secondP->kind == NODE_FREE) || (secondP->kind == NODE_WORDS) )
    {
        *restPP = secondP->nextP;
        if( !*restPP )
        {
            reportError(checkP->compP, secondP->pos, "expected a list after '%s'",
                (secondP->kind == NODE_FREE)?"/":"*");
        }
        secondP->nextP = NULL;
        return( secondP );
    }
    formP = (secondP->kind == NODE_ITEM)?secondP->kidP:secondP;
    if( secondP->nextP && (secondP->nextP->kind == NODE_ITEM) && (secondP->nextP->kidP->kind == NODE_ROW) )
    {
        // "n, a[*]" is the row, with n as its last kid.
        *restPP = secondP->nextP->nextP;
        if( formP->kind > NODE_CONDITIONAL )
        {
            reportError(checkP->compP, formP->pos,
                "expected the number of words before the row, and a record's number goes after the file, as in 'f [n]'");
        }
        else
        {
            needArithmetic(checkP, formP, "the number of words");
        }
        secondP = secondP->nextP->kidP;
        formP->nextP = NULL;
        secondP->type = checkSubscript(checkP, secondP);
        if( secondP->symbolP->kind == SYM_SWITCH )
        {
            reportError(checkP->compP, secondP->pos, "'%s' is a switch, not an array", secondP->textP);
        }
        addKid(secondP, formP);
        if( *restPP )
        {
            reportError(checkP->compP, (*restPP)->pos, "nothing can follow the row");
            *restPP = NULL;
        }
        return( secondP );
    }
    *restPP = secondP->nextP;
    if( (formP->kind == NODE_NAME) && !formP->inParens )
    {
        formP->type = resolve(checkP, formP)->type;
        if( (formP->symbolP->kind == SYM_FORMAT) || isUnknown(formP->symbolP) )
        {
            return( formP );
        }
    }
    factsP = fileP->symbolP?fileP->symbolP->fileP:NULL;
    if( !factsP || !factsP->record || (formP->kind == NODE_ROW) )
    {
        reportError(checkP->compP, formP->pos, "expected a format, '/' or '*' after the file");
    }
    if( (!factsP || factsP->record) && isArrayName(checkP, *restPP) )
    {
        // The "[*]" of a row is missing, and the array is not reported again.
        *restPP = (*restPP)->nextP;
    }
    return( formP );
}

// Checks a READ or WRITE, and gives its node the kids tree.h has for it.
static void
checkTransfer(Checker *checkP, Node *nodeP)
{
Symbol *symbolP;
Node *argumentP;
Node *restP;
Node *fileP;
Node *positionP;
Node *formP;
Node *listP;
Node *endP;
Node *errorP;
Node *nextP;
bool writing;

    symbolP = findSymbol(checkP->scopeP, nodeP->textP);
    if( !symbolP->isTransfer )
    {
        checkOwnTransfer(checkP, nodeP);
        return;
    }
    nodeP->symbolP = symbolP;
    writing = !strcmp(nodeP->textP, "write");
    argumentP = nodeP->kidP->kidP;
    if( !argumentP )
    {
        return;
    }
    endP = nodeP->kidP->nextP;
    errorP = endP->nextP;
    endP->nextP = NULL;
    checkStatement(checkP, endP);
    checkStatement(checkP, errorP);
    restP = argumentP->nextP;
    positionP = newNode(checkP->compP, NODE_DUMMY, nodeP->pos);
    fileP = checkFile(checkP, argumentP, writing, &positionP);
    listP = newNode(checkP->compP, NODE_COMPOUND, nodeP->pos);
    if( (formP = checkSecond(checkP, fileP, &restP)) )
    {
        checkForm(checkP, fileP, formP);
    }
    else
    {
        formP = newNode(checkP->compP, NODE_DUMMY, nodeP->pos);
        if( fileP->symbolP && fileP->symbolP->fileP && fileP->symbolP->fileP->record )
        {
            reportError(checkP->compP, fileP->pos, "'%s' is a file of records, which have no lines",
                fileP->symbolP->nameP);
        }
    }
    for( ; restP; restP = nextP )
    {
        nextP = restP->nextP;
        restP->nextP = NULL;
        addKid(listP, restP);
        checkStatement(checkP, restP);
    }
    nodeP->kidP = nodeP->lastKidP = NULL;
    addKid(nodeP, fileP);
    addKid(nodeP, positionP);
    addKid(nodeP, formP);
    addKid(nodeP, listP);
    addKid(nodeP, endP);
    addKid(nodeP, errorP);
    if( !writing )
    {
        checkP->readsPP = growArray(checkP->readsPP, &checkP->readCapacity, checkP->readCount + 1, sizeof(Node *));
        checkP->readsPP[checkP->readCount++] = nodeP;
    }
}

// Checks a fill statement.
// Notes:
// - An octal constant can have the sign bit, which no other can.
static void
checkFill(Checker *checkP, Node *nodeP)
{
Node *rowP;
Node *kidP;

    rowP = nodeP->kidP;
    if( rowP->kind == NODE_ERROR )
    {
        return;
    }
    rowP->type = checkSubscript(checkP, rowP);
    if( rowP->type == TYPE_LABEL )
    {
        reportError(checkP->compP, rowP->pos, "'%s' is a switch, not an array", rowP->textP);
        return;
    }
    for( kidP = rowP->nextP; kidP; kidP = kidP->nextP )
    {
        checkAssigned(checkP, kidP, rowP->type, kidP);
        if( (kidP->type != TYPE_ERROR) && (kidP->kind != NODE_INTEGER) && (constantValue(kidP).type == TYPE_ERROR) )
        {
            reportError(checkP->compP, kidP->pos, "an array can be filled only with constants");
        }
    }
}

// Checks the variables of an asm statement.
static void
checkAsm(Checker *checkP, Node *nodeP)
{
Node *kidP;
Symbol *symbolP;

    for( kidP = nodeP->kidP; kidP; kidP = kidP->nextP )
    {
        if( kidP->kind == NODE_SUBSCRIPT )
        {
            kidP->type = checkSubscript(checkP, kidP);
            if( kidP->type == TYPE_LABEL )
            {
                reportError(checkP->compP, kidP->pos, "'%s' is a switch, which am1 cannot use", kidP->textP);
            }
            continue;
        }
        if( kidP->kind != NODE_NAME )
        {
            continue;
        }
        symbolP = resolve(checkP, kidP);
        kidP->type = symbolP->type;
        if( symbolP->kind == SYM_VARIABLE )
        {
            symbolP->isAssigned = symbolP->isAssigned || kidP->isStored;
        }
        else if( (symbolP->kind == SYM_ARRAY) && symbolP->isFormal )
        {
            reportError(checkP->compP, kidP->pos, "'%s' is a parameter, so am1 can use only its elements, as in '%%%s[i]'",
                kidP->textP, kidP->textP);
        }
        else if( (symbolP->kind != SYM_ARRAY) && !isUnknown(symbolP) && !symbolP->isInterrupt )
        {
            reportError(checkP->compP, kidP->pos, "'%s' is %s, and am1 can use only variables and arrays", kidP->textP,
                symbolText(checkP->compP, symbolP));
        }
    }
}

// Checks a statement or a declaration and all that is under it.
static void
checkStatement(Checker *checkP, Node *nodeP)
{
Node *kidP;

    switch( nodeP->kind )
    {
    case NODE_BLOCK:
        checkP->scopeP = nodeP->scopeP;
        break;
    case NODE_ASSIGN:
        checkAssignment(checkP, nodeP);
        return;
    case NODE_CALL:
        nodeP->type = checkCall(checkP, nodeP);
        if( nodeP->kind != NODE_CALL )
        {
            reportError(checkP->compP, nodeP->pos, "'%s' only gives a value, it cannot be a statement", nodeP->textP);
        }
        return;
    case NODE_WHILE:
        needBoolean(checkP, nodeP->kidP, "the condition after 'while'");
        checkStatement(checkP, nodeP->lastKidP);
        return;
    case NODE_UNTIL:
        checkStatement(checkP, nodeP->kidP);
        needBoolean(checkP, nodeP->lastKidP, "the condition after 'until'");
        return;
    case NODE_CASE:
        needArithmetic(checkP, nodeP->kidP, "the expression after 'case'");
        for( kidP = nodeP->kidP->nextP; kidP; kidP = kidP->nextP )
        {
            checkStatement(checkP, kidP);
        }
        return;
    case NODE_FILL:
        checkFill(checkP, nodeP);
        return;
    case NODE_ASM:
        checkAsm(checkP, nodeP);
        return;
    case NODE_TRANSFER:
        checkTransfer(checkP, nodeP);
        return;
    case NODE_ITEM:
        checkItem(checkP, nodeP);
        return;
    case NODE_GOTO:
        needLabel(checkP, nodeP->kidP, "the place after 'go to'");
        return;
    case NODE_FOR:
        checkFor(checkP, nodeP);
        return;
    case NODE_SEGMENT:
        checkSegment(checkP, nodeP);
        return;
    case NODE_PROCEDURE:
        checkProcedure(checkP, nodeP);
        return;
    case NODE_SWITCH:
        for( kidP = nodeP->kidP; kidP; kidP = kidP->nextP )
        {
            needLabel(checkP, kidP, "an element of a switch");
        }
        return;
    case NODE_IF:
        needBoolean(checkP, nodeP->kidP, "the condition after 'if'");
        for( kidP = nodeP->kidP->nextP; kidP; kidP = kidP->nextP )
        {
            checkStatement(checkP, kidP);
        }
        return;
    case NODE_COMPOUND:
    case NODE_LABELED:
    case NODE_ARRAYS:
    case NODE_LISTS:
        break;
    default:
        return;
    }
    for( kidP = nodeP->kidP; kidP; kidP = kidP->nextP )
    {
        checkStatement(checkP, kidP);
    }
    if( nodeP->kind == NODE_BLOCK )
    {
        checkP->scopeP = nodeP->scopeP->outerP;
    }
}

// Returns the symbol of an actual parameter that is only a name, or NULL if the
// actual is an expression.
static Symbol *
passedSymbol(const Node *actualP)
{
    return( ((actualP->kind == NODE_NAME) && !actualP->inParens)?actualP->symbolP:NULL );
}

static void readList(Checker *checkP, Symbol *listP, bool certain);

// Marks what is under a list's node as set by a READ.
// certain is false if the list may never be read, or if its format can take
// expressions, and then one is a fault only when a value is read for it.
static void
readElements(Checker *checkP, Node *nodeP, bool certain)
{
Node *kidP;

    if( nodeP->kind == NODE_FOR )
    {
        readElements(checkP, nodeP->lastKidP, certain);
        return;
    }
    if( nodeP->kind != NODE_ITEM )
    {
        for( kidP = nodeP->kidP; kidP; kidP = kidP->nextP )
        {
            readElements(checkP, kidP, certain);
        }
        return;
    }
    kidP = nodeP->kidP;
    if( (kidP->kind == NODE_CALL) && (kidP->symbolP->kind == SYM_LIST) )
    {
        readList(checkP, kidP->symbolP, certain);
    }
    else if( !kidP->inParens && (kidP->kind == NODE_NAME) && (kidP->symbolP->kind == SYM_VARIABLE) )
    {
        kidP->symbolP->isAssigned = true;
    }
    else if( certain && (kidP->type != TYPE_ERROR) && (kidP->inParens || (kidP->kind != NODE_SUBSCRIPT)) )
    {
        reportError(checkP->compP, kidP->pos, "a 'read' sets this, it must be a variable");
    }
}

// Marks a list as one that a READ uses, and what it holds as set by it.
static void
readList(Checker *checkP, Symbol *listP, bool certain)
{
    if( listP->mustRead || (listP->isRead && !certain) )
    {
        return;
    }
    listP->isRead = true;
    listP->mustRead = certain;
    if( listP->nodeP )
    {
        readElements(checkP, listP->nodeP->kidP, certain);
    }
}

// Marks what every READ sets.
static void
findReads(Checker *checkP)
{
size_t i;
Node *formP;
bool certain;

    for( i = 0; i < checkP->readCount; i++ )
    {
        formP = checkP->readsPP[i]->kidP->nextP->nextP;
        certain = (formP->kind != NODE_NAME)
            || (formP->symbolP && formP->symbolP->formatP && !formP->symbolP->formatP->takesValues);
        readElements(checkP, formP->nextP, certain);
    }
}

// Moves what is known of a list to one that is passed for it.
// Returns true if that was new.
// Notes:
// - formalP is NULL if the list is passed to a formal procedure, which can do
//   anything with it.
static bool
spreadRead(Checker *checkP, const Symbol *formalP, Symbol *passedP)
{
bool certain;

    certain = formalP && formalP->mustRead;
    if( (passedP->kind != SYM_LIST) || (formalP && !formalP->isRead) || passedP->mustRead
        || (passedP->isRead && !certain) )
    {
        return( false );
    }
    readList(checkP, passedP, certain);
    return( true );
}

// Moves what is known of one formal parameter to a formal passed on to it.
// Returns true if that was new.
static bool
spreadFacts(const Symbol *formalP, Symbol *passedP)
{
bool changed;

    changed = false;
    if( !passedP->isFormal || (passedP->kind != formalP->kind) )
    {
        return( false );
    }
    if( (formalP->kind == SYM_VARIABLE) && (formalP->byAddress || (!formalP->byValue && formalP->isAssigned))
        && !passedP->isAssigned )
    {
        passedP->isAssigned = true;
        changed = true;
    }
    if( (formalP->kind == SYM_ARRAY) && (passedP->dimensions == 0) && (formalP->dimensions != 0) )
    {
        passedP->dimensions = formalP->dimensions;
        changed = true;
    }
    return( changed );
}

// Finds which formal parameters a body can assign to and how many dimensions
// formal arrays have, through every chain of calls that passes them on.
static void
spreadAllFacts(Checker *checkP)
{
size_t i;
Node *actualP;
Symbol *formalP;
Symbol *passedP;
bool changed;

    do
    {
        changed = false;
        for( i = 0; i < checkP->callCount; i++ )
        {
            if( !checkP->callsPP[i]->symbolP->formalsP )
            {
                for( actualP = checkP->callsPP[i]->kidP; actualP; actualP = actualP->nextP )
                {
                    passedP = passedSymbol(actualP);
                    changed = (passedP && spreadRead(checkP, NULL, passedP)) || changed;
                }
                continue;
            }
            formalP = checkP->callsPP[i]->symbolP->formalsP->symbolsP;
            for( actualP = checkP->callsPP[i]->kidP; actualP && formalP; actualP = actualP->nextP )
            {
                if( (passedP = passedSymbol(actualP))
                    && (spreadFacts(formalP, passedP) || spreadRead(checkP, formalP, passedP)) )
                {
                    changed = true;
                }
                formalP = formalP->nextP;
            }
        }
    } while( changed );
}

// Returns what an actual parameter is, for a message.
static const char *
actualText(Checker *checkP, const Node *actualP)
{
const Symbol *symbolP;

    if( (symbolP = passedSymbol(actualP)) )
    {
        return( arenaPrint(&checkP->compP->arena, "'%s', %s", symbolP->nameP, symbolText(checkP->compP, symbolP)) );
    }
    switch( actualP->type )
    {
    case TYPE_LABEL:
        return( "a designational expression" );
    case TYPE_STRING:
        return( "a string" );
    default:
        return( arenaPrint(&checkP->compP->arena, "%s %s expression", articleFor(actualP->type),
            typeText(actualP->type)) );
    }
}

// Returns true if a value of the actual's type can be used where the formal's
// type is specified.
// One is converted to the other if both are arithmetic.
static bool
typesAgree(Type formalType, Type actualType)
{
    return( (formalType == actualType) || (isArithmetic(formalType) && isArithmetic(actualType)) );
}

// Returns the type of an actual parameter used as an expression, or TYPE_NONE
// if it is not one.
// A function's name alone is a call of it if the function has no parameters.
static Type
actualValueType(Checker *checkP, Node *actualP)
{
Symbol *symbolP;

    if( !(symbolP = passedSymbol(actualP)) )
    {
        return( actualP->type );
    }
    if( isUnknown(symbolP) )
    {
        return( TYPE_ERROR );
    }
    if( (symbolP->kind == SYM_VARIABLE) || (symbolP->kind == SYM_LABEL) || (symbolP->kind == SYM_STRING) )
    {
        return( symbolP->type );
    }
    if( (symbolP->kind == SYM_PROCEDURE) && (symbolP->type != TYPE_NONE) && (symbolP->parameterCount <= 0) )
    {
        return( callByName(checkP, actualP) );
    }
    return( TYPE_NONE );
}

// Returns the kind of parameter an actual is, taking expressions together.
static SymbolKind
actualKind(const Node *actualP)
{
const Symbol *symbolP;

    if( (symbolP = passedSymbol(actualP)) )
    {
        return( symbolP->kind );
    }
    switch( actualP->type )
    {
    case TYPE_ERROR:
        return( SYM_ERROR );
    case TYPE_LABEL:
        return( SYM_LABEL );
    case TYPE_STRING:
        return( SYM_STRING );
    default:
        return( SYM_VARIABLE );
    }
}

// Checks a procedure passed for a formal one against the first call of the
// formal in its body.
// Notes:
// - A body can choose which of its calls to make by other parameters, and the
//   procedures passed can differ to match.
//   A wrong type is therefore a warning.
static void
checkPassedProcedure(Checker *checkP, const Node *actualP, const Symbol *passedP, const Symbol *formalP)
{
const Node *givenP;
const Symbol *wantedP;
SymbolKind given;
SymbolKind wanted;
int position;

    if( (passedP->parameterCount < 0) || (formalP->parameterCount < 0) )
    {
        return;
    }
    if( passedP->parameterCount != formalP->parameterCount )
    {
        reportError(checkP->compP, actualP->pos,
            "'%s' takes %d parameter%s, but it is passed for '%s', which has %d on %s", passedP->nameP,
            passedP->parameterCount, (passedP->parameterCount == 1)?"":"s", formalP->nameP, formalP->parameterCount,
            lineText(checkP->compP, actualP->pos, formalP->firstCallPos));
        return;
    }
    if( !passedP->formalsP || !formalP->firstCallP )
    {
        return;
    }
    wantedP = passedP->formalsP->symbolsP;
    position = 1;
    for( givenP = formalP->firstCallP->kidP; givenP && wantedP; givenP = givenP->nextP )
    {
        given = actualKind(givenP);
        wanted = wantedP->kind;
        // The name of a function with no parameters can be a call of it, so
        // it's an expression.
        if( (wanted == SYM_VARIABLE) && (given == SYM_PROCEDURE) && (givenP->symbolP->type != TYPE_NONE)
            && (givenP->symbolP->parameterCount <= 0) )
        {
            given = SYM_VARIABLE;
        }
        if( (given == SYM_ERROR) || (given == SYM_UNSPECIFIED) || (wanted == SYM_ERROR) || (wanted == SYM_UNSPECIFIED) )
        {
            // Nothing is known of one of the two.
        }
        else if( given != wanted )
        {
            reportError(checkP->compP, actualP->pos,
                "parameter %d of '%s' is %s, but '%s', which it is passed for, has %s there on %s", position,
                passedP->nameP, symbolText(checkP->compP, wantedP), formalP->nameP, actualText(checkP, givenP),
                lineText(checkP->compP, actualP->pos, givenP->pos));
        }
        else if( (given == SYM_VARIABLE) && !typesAgree(wantedP->type, givenP->type) && (givenP->type != TYPE_ERROR)
            && (givenP->type != TYPE_NONE) )
        {
            reportWarning(checkP->compP, actualP->pos,
                "parameter %d of '%s' is %s, but '%s', which it is passed for, has %s there on %s", position,
                passedP->nameP, symbolText(checkP->compP, wantedP), formalP->nameP, actualText(checkP, givenP),
                lineText(checkP->compP, actualP->pos, givenP->pos));
        }
        wantedP = wantedP->nextP;
        position++;
    }
}

// Returns true if an actual parameter agrees with its formal in kind and
// type, by the table of the Modified Report, 4.7.5.5.
static bool
parameterAgrees(Checker *checkP, Node *actualP, const Symbol *formalP)
{
Symbol *passedP;
Type type;

    passedP = passedSymbol(actualP);
    if( passedP && isUnknown(passedP) )
    {
        return( true );
    }
    switch( formalP->kind )
    {
    case SYM_VARIABLE:
    case SYM_LABEL:
    case SYM_STRING:
        type = actualValueType(checkP, actualP);
        return( (type == TYPE_ERROR) || typesAgree(formalP->type, type) );
    case SYM_SWITCH:
    case SYM_FILE:
    case SYM_FORMAT:
    case SYM_LIST:
        return( (actualP->type == TYPE_ERROR) || (passedP && (passedP->kind == formalP->kind)) );
    case SYM_ARRAY:
        if( !passedP || (passedP->kind != SYM_ARRAY) )
        {
            return( actualP->type == TYPE_ERROR );
        }
        // Only an array by value can be converted, since it is copied.
        return( (passedP->type == formalP->type) || (formalP->byValue && typesAgree(formalP->type, passedP->type)) );
    case SYM_PROCEDURE:
        if( !passedP || (passedP->kind != SYM_PROCEDURE) || passedP->isTransfer )
        {
            return( actualP->type == TYPE_ERROR );
        }
        return( (formalP->type == TYPE_NONE) || typesAgree(formalP->type, passedP->type) );
    default:
        return( true );
    }
}

// Checks an actual parameter of an external procedure for what C needs,
// along with what any procedure needs.
static void
checkOutward(Checker *checkP, const Node *callP, const Node *actualP, const Symbol *formalP, int position)
{
const Symbol *passedP;

    passedP = passedSymbol(actualP);
    // A Boolean for a number, or the other way, has a separate message.
    if( formalP->byAddress && (actualP->type != TYPE_ERROR)
        && ((actualP->type == TYPE_BOOLEAN) == (formalP->type == TYPE_BOOLEAN)) && ((actualP->type != formalP->type)
        || !((passedP && (passedP->kind == SYM_VARIABLE)) ||
        (!actualP->inParens && (actualP->kind == NODE_SUBSCRIPT)))) )
    {
        reportError(checkP->compP, actualP->pos,
            "parameter %d of '%s', '%s', must be %s, C is given its address",
            position, callP->symbolP->nameP, formalP->nameP, symbolText(checkP->compP, formalP));
    }
    if( formalP->needsOwn && passedP && (!passedP->isOwn || passedP->isFormal) )
    {
        reportError(checkP->compP, actualP->pos,
            "parameter %d of '%s', '%s', must be an array declared as 'own', since C keeps using it", position,
            callP->symbolP->nameP, formalP->nameP);
    }
}

// Returns true if every parameter of an external procedure is a value so
// that it can stand for a formal procedure.
static bool
hasOnlyValues(const Symbol *procedureP)
{
const Symbol *formalP;

    for( formalP = procedureP->formalsP->symbolsP; formalP; formalP = formalP->nextP )
    {
        if( formalP->byAddress || (formalP->kind == SYM_ARRAY) || (formalP->kind == SYM_FILE) )
        {
            return( false );
        }
    }
    return( true );
}

// Reports an external procedure passed as a parameter if it cannot be.
static void
checkPassedExternal(Checker *checkP, const Node *actualP)
{
const Symbol *passedP;

    passedP = passedSymbol(actualP);
    if( passedP && passedP->cNameP && !hasOnlyValues(passedP) )
    {
        reportError(checkP->compP, actualP->pos,
            "'%s' is external, and cannot be passed since it has a parameter that is not a value", passedP->nameP);
    }
}

// Checks one actual parameter against its formal.
static void
checkParameter(Checker *checkP, const Node *callP, Node *actualP, const Symbol *formalP, int position)
{
const Symbol *passedP;

    if( !parameterAgrees(checkP, actualP, formalP) )
    {
        reportError(checkP->compP, actualP->pos, "parameter %d of '%s', '%s', is %s%s, and this actual is %s", position,
            callP->symbolP->nameP, formalP->nameP, symbolText(checkP->compP, formalP),
            (formalP->byValue && !formalP->byAddress)?" by value":"",
            actualText(checkP, actualP));
        return;
    }
    passedP = passedSymbol(actualP);
    if( passedP && isUnknown(passedP) )
    {
        return;
    }
    if( callP->symbolP->cNameP )
    {
        checkOutward(checkP, callP, actualP, formalP, position);
    }
    if( (formalP->kind == SYM_VARIABLE) && (formalP->type == TYPE_LONG) && !formalP->byAddress )
    {
        widen(actualP);
    }
    if( (formalP->kind == SYM_VARIABLE) && !formalP->byValue && formalP->isAssigned && (actualP->type != TYPE_ERROR)
        && (actualP->inParens || (!passedP && (actualP->kind != NODE_SUBSCRIPT))) )
    {
        reportWarning(checkP->compP, actualP->pos,
            "'%s' can assign to its parameter '%s', and this actual is not a variable", callP->symbolP->nameP,
            formalP->nameP);
    }
    if( (formalP->kind == SYM_ARRAY) && passedP && (formalP->dimensions != 0) && (passedP->dimensions != 0)
        && (formalP->dimensions != passedP->dimensions) && !formalP->isMisused && !passedP->isMisused )
    {
        reportError(checkP->compP, actualP->pos, "'%s' uses its parameter '%s' with %d subscript%s, and '%s' has %d",
            callP->symbolP->nameP, formalP->nameP, formalP->dimensions, (formalP->dimensions == 1)?"":"s",
            passedP->nameP, passedP->dimensions);
    }
    if( (formalP->kind == SYM_PROCEDURE) && passedP )
    {
        checkPassedExternal(checkP, actualP);
        checkPassedProcedure(checkP, actualP, passedP, formalP);
    }
}

// Checks the parameters of every call.
// Notes:
// - A function's name can become a call here, which adds to the list.
static void
checkCalls(Checker *checkP)
{
size_t i;
Node *callP;
Node *actualP;
Symbol *formalP;
int position;

    for( i = 0; i < checkP->callCount; i++ )
    {
        callP = checkP->callsPP[i];
        if( !callP->symbolP->formalsP )
        {
            // A formal procedure's call, whose parameters are not known.
            for( actualP = callP->kidP; actualP; actualP = actualP->nextP )
            {
                checkPassedExternal(checkP, actualP);
            }
            continue;
        }
        formalP = callP->symbolP->formalsP->symbolsP;
        position = 1;
        for( actualP = callP->kidP; actualP && formalP; actualP = actualP->nextP )
        {
            checkParameter(checkP, callP, actualP, formalP, position++);
            formalP = formalP->nextP;
        }
    }
}

// Returns what the calls pass for a formal parameter, or NULL if none does.
static const char *
suggestSpecification(Checker *checkP, const Symbol *procedureP, const Symbol *wantedP)
{
size_t i;
Node *actualP;
const Symbol *formalP;
const Symbol *passedP;

    for( i = 0; i < checkP->callCount; i++ )
    {
        if( checkP->callsPP[i]->symbolP != procedureP )
        {
            continue;
        }
        formalP = procedureP->formalsP->symbolsP;
        for( actualP = checkP->callsPP[i]->kidP; actualP && formalP; actualP = actualP->nextP )
        {
            if( (formalP == wantedP) && (actualP->type != TYPE_ERROR) )
            {
                passedP = passedSymbol(actualP);
                if( passedP && (passedP->kind == SYM_PROCEDURE) && (passedP->type != TYPE_NONE)
                    && (passedP->parameterCount == 0) )
                {
                    // The name of a function with no parameters is nearly always a
                    // call of the function.
                    return( typeText(passedP->type) );
                }
                if( passedP && (passedP->kind == SYM_PROCEDURE) )
                {
                    return( (passedP->type == TYPE_NONE)?"procedure":
                        arenaPrint(&checkP->compP->arena, "%s procedure", typeText(passedP->type)) );
                }
                if( passedP && (passedP->kind == SYM_SWITCH) )
                {
                    return( "switch" );
                }
                return( arenaPrint(&checkP->compP->arena, "%s%s", typeText(actualP->type),
                    (passedP && (passedP->kind == SYM_ARRAY))?" array":"") );
            }
            formalP = formalP->nextP;
        }
    }
    return( NULL );
}

// Reports the formal parameters with no specification in the scope and in
// every scope within it.
static void
checkSpecified(Checker *checkP, const Scope *scopeP)
{
const Symbol *symbolP;
const char *suggestionP;

    if( scopeP->kind == SCOPE_FORMALS )
    {
        for( symbolP = scopeP->symbolsP; symbolP; symbolP = symbolP->nextP )
        {
            if( symbolP->kind != SYM_UNSPECIFIED )
            {
                continue;
            }
            suggestionP = suggestSpecification(checkP, scopeP->procedureP, symbolP);
            if( suggestionP )
            {
                reportError(checkP->compP, symbolP->pos,
                    "the formal parameter '%s' has no specification, its calls suggest '%s %s'", symbolP->nameP,
                    suggestionP, symbolP->nameP);
            }
            else
            {
                reportError(checkP->compP, symbolP->pos,
                    "the formal parameter '%s' has no specification", symbolP->nameP);
            }
        }
    }
    for( scopeP = scopeP->innerP; scopeP; scopeP = scopeP->nextP )
    {
        checkSpecified(checkP, scopeP);
    }
}

// Checks that the interrupt procedures have different channels, or that there
// is one with none.
// Notes:
// - The later ones come first in the list.
//   Each is compared with the first declared for having a channel so that one
//   mistake is one message.
static void
checkInterrupts(Checker *checkP)
{
const Symbol *symbolP;
const Symbol *earlierP;
const Symbol *firstP;

    for( firstP = checkP->compP->interruptsP; firstP && firstP->nextListedP; firstP = firstP->nextListedP )
    {
    }
    for( symbolP = checkP->compP->interruptsP; symbolP != firstP; symbolP = symbolP->nextListedP )
    {
        if( (symbolP->channel < 0) || (firstP->channel < 0) )
        {
            reportError(checkP->compP, symbolP->pos,
                "'%s' and '%s', on %s, must both have channels, since there is more than one interrupt procedure",
                symbolP->nameP, firstP->nameP, lineText(checkP->compP, symbolP->pos, firstP->pos));
            continue;
        }
        for( earlierP = symbolP->nextListedP; earlierP && (earlierP->channel != symbolP->channel);
            earlierP = earlierP->nextListedP )
        {
        }
        if( earlierP )
        {
            reportError(checkP->compP, symbolP->pos, "channel %d has '%s' already, on %s", symbolP->channel,
                earlierP->nameP, lineText(checkP->compP, symbolP->pos, earlierP->pos));
        }
    }
}

// Checks the entire program.
void
checkProgram(Compiler *compP, Node *programP)
{
Checker checker;

    memset(&checker, 0, sizeof(checker));
    checker.compP = compP;
    checker.scopeP = compP->programP;
    checkStatement(&checker, programP);
    findReads(&checker);
    spreadAllFacts(&checker);
    checkCalls(&checker);
    checkSpecified(&checker, compP->programP);
    checkInterrupts(&checker);
    free(checker.callsPP);
    free(checker.readsPP);
}
