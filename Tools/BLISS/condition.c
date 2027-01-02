// condition.c - ENABLE, and the functions that signal.
// What they need at run time is in Lib/condition.c.

#include <string.h>

#include "bliss.h"
#include "condition.h"
#include "parse.h"
#include "symbols.h"

// Returns true if a name is one of those for the condition of an unwind.
bool
isUnwindName(const char *nameP)
{
    return( !strcmp(nameP, "SS$UNW") || !strcmp(nameP, "SS$_UNWIND") );
}

// Returns false after reporting an error if the routine being compiled cannot have a signal
// or an ENABLE, else true.
static bool
isAllowed(Compiler *compP, SourcePos pos, const char *nameP)
{
const Linkage *linkageP;

    if( !compP->routineP )
    {
        reportError(compP, pos, "'%s' must be in a routine", nameP);
        return( false );
    }
    linkageP = compP->routineP->objectP->linkageP;
    if( linkageP && (linkageP->type == LINKAGE_INTERRUPT) )
    {
        reportError(compP, pos, "'%s' cannot be in a routine that handles breaks", nameP);
        return( false );
    }
    compP->usesConditions = true;
    return( true );
}

// Returns the run-time library's routine for one of the functions.
static Object *
signalRoutine(Compiler *compP, Function function, SourcePos pos)
{
const char *nameP;
Object *objectP;

    nameP = lexIntern(compP, (function == FUNCTION_SIGNAL)?"BlSignal":
        ((function == FUNCTION_SIGNAL_STOP)?"BlSignalStop":"BlSetUnwind"));
    if( !(objectP = findExternal(compP, nameP)) )
    {
        objectP = newExternal(compP, nameP, pos);
        objectP->isRoutine = true;
        objectP->isNoValue = (function != FUNCTION_SIGNAL);
    }
    return( objectP );
}

// Parses SIGNAL, SIGNAL_STOP or SETUNWIND after its name.
Node *
parseSignalFunction(Compiler *compP, const Symbol *symbolP, SourcePos pos)
{
Node *actualsP;
Node *nodeP;
int count;

    actualsP = parseOperands(compP, &count);
    if( compP->isRecovering || !isAllowed(compP, pos, symbolP->nameP) )
    {
        return( makeConstant(compP, pos, 0) );
    }
    if( symbolP->function == FUNCTION_SETUNWIND )
    {
        if( count )
        {
            reportError(compP, pos, "'%s' has no operands", symbolP->nameP);
            return( makeConstant(compP, pos, 0) );
        }
    }
    else if( !count )
    {
        reportError(compP, pos, "'%s' needs a condition value", symbolP->nameP);
        return( makeConstant(compP, pos, 0) );
    }
    nodeP = newNode(compP, NODE_SIGNAL, pos);
    nodeP->textP = symbolP->nameP;
    nodeP->objectP = signalRoutine(compP, symbolP->function, pos);
    nodeP->isNoValue = nodeP->objectP->isNoValue;
    nodeP->listP = actualsP;
    markNode(nodeP);
    return( nodeP );
}

// Parses the name of an ENABLE's handler.
// Returns it as a name node, or NULL after reporting an error.
static Node *
parseHandler(Compiler *compP)
{
const char *nameP;
const Symbol *symbolP;
Node *nodeP;
SourcePos pos;

    if( !(nameP = expectName(compP, &pos)) )
    {
        return( NULL );
    }
    symbolP = findSymbol(compP, nameP);
    nodeP = NULL;
    if( symbolP && (symbolP->kind == SYM_ROUTINE) )
    {
        nodeP = makeName(compP, pos, symbolP->objectP);
    }
    else if( symbolP && (symbolP->kind == SYM_BIND) && symbolP->isRoutine && isLinkTime(symbolP->valueP) )
    {
        nodeP = copyNode(compP, pos, symbolP->valueP);
    }
    if( !nodeP && (!symbolP || (symbolP->kind != SYM_ERROR)) )
    {
        reportError(compP, pos, "'%s' is not a routine, and ENABLE needs the name of one", nameP);
    }
    return( nodeP );
}

// Parses an actual of an ENABLE, which is the name of a data segment.
// Returns NULL after reporting an error.
static Node *
parseEnableActual(Compiler *compP)
{
const char *nameP;
const Symbol *symbolP;
Node *nodeP;
SourcePos pos;

    if( !(nameP = expectName(compP, &pos)) )
    {
        return( NULL );
    }
    symbolP = findSymbol(compP, nameP);
    if( !symbolP || (symbolP->kind != SYM_DATA) || (symbolP->objectP->storage > STORE_LOCAL) )
    {
        reportError(compP, pos, "'%s' is not a data segment, and an actual of ENABLE is the name of one", nameP);
        return( NULL );
    }
    nodeP = makeName(compP, pos, symbolP->objectP);
    checkLevel(compP, pos, symbolP, nodeP);
    return( nodeP );
}

// Parses ENABLE after the word itself, and adds it to the actions of its block.
// It does nothing there, since the handler is established before all of the actions.
void
parseEnable(Compiler *compP, SourcePos pos, NodeList *actionsP)
{
Node *enableP;
Node *actualP;
NodeList actuals;

    enableP = newNode(compP, NODE_ENABLE, pos);
    enableP->leftP = parseHandler(compP);
    startList(&actuals);
    if( acceptToken(compP, '(') )
    {
        do
        {
            if( (actualP = parseEnableActual(compP)) )
            {
                appendNode(&actuals, actualP);
            }
        } while( !compP->isRecovering && acceptToken(compP, ',') );
        expectToken(compP, ')');
    }
    enableP->listP = actuals.firstP;
    if( !isAllowed(compP, pos, "ENABLE") )
    {
        return;
    }
    if( compP->routineP->enableP )
    {
        reportError(compP, pos, "the routine already has an ENABLE, on %s",
            lineText(compP, pos, compP->routineP->enableP->pos));
        return;
    }
    if( compP->isInterpreted )
    {
        reportWarning(compP, pos, "c1 -interp has no setjmp, so it stops when it gets here");
    }
    compP->routineP->enableP = enableP;
    markNode(enableP);
    appendNode(actionsP, enableP);
}

// Reports an ENABLE that is not in the outermost block of its routine, whose body is parsed.
void
checkEnable(Compiler *compP, const Routine *routineP)
{
const Node *itemP;

    if( !routineP->enableP )
    {
        return;
    }
    for( itemP = routineP->bodyP->listP; itemP && (itemP != routineP->enableP); itemP = itemP->nextP )
    {
    }
    if( !itemP || (routineP->bodyP->kind != NODE_BLOCK) )
    {
        reportError(compP, routineP->enableP->pos, "ENABLE must be in the outermost block of its routine");
    }
}

// Gives an ENABLE's handler what its name stands for in all the modules, and reports the names
// that the ENABLE cannot have.
void
linkEnable(Compiler *compP, Node *enableP)
{
const Object *objectP;
const Node *actualP;
Node *nodeP;

    nodeP = resolveValue(compP, enableP->leftP);
    enableP->leftP = nodeP;
    objectP = nodeP->objectP;
    if( (nodeP->kind != NODE_NAME) || !objectP->isRoutine )
    {
        reportError(compP, nodeP->pos, "the handler of an ENABLE must be a routine");
    }
    else if( objectP->linkageP && (objectP->linkageP->type != LINKAGE_PLAIN) )
    {
        reportError(compP, nodeP->pos, "the handler '%s' must have the default linkage, not '%s'", objectP->nameP,
            objectP->linkageP->nameP);
    }
    else if( (objectP->formals >= 0) && (objectP->formals != HANDLER_FORMALS) )
    {
        reportError(compP, nodeP->pos, "the handler '%s' must have %d formals, and it has %d", objectP->nameP,
            HANDLER_FORMALS, objectP->formals);
    }
    else if( objectP->isNoValue )
    {
        reportWarning(compP, nodeP->pos, "the handler '%s' is NOVALUE, so it must ask for an unwind at every signal",
            objectP->nameP);
    }
    for( actualP = enableP->listP; actualP; actualP = actualP->nextP )
    {
        if( !actualP->objectP->isVolatile )
        {
            reportError(compP, actualP->pos, "'%s' must be VOLATILE to be an actual of ENABLE", actualP->objectP->nameP);
        }
    }
}
