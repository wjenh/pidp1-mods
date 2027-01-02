// symbols.c - the names of a program, and what they stand for.
// While a module is parsed its names are in a chain of scopes, one for each block.
// When every module is parsed, linkModules() joins what they share and gives
// everything its name in C.

#include <ctype.h>
#include <string.h>

#include "bliss.h"
#include "chars.h"
#include "condition.h"
#include "constant.h"
#include "declare.h"
#include "machine.h"
#include "psect.h"
#include "symbols.h"

typedef struct PredeclaredFunction
{
    const char *nameP;
    Function function;
    Operator op;
} PredeclaredFunction;

static const PredeclaredFunction gFunctions[] =
{
    { "ABS", FUNCTION_ABS, OP_ADD }, { "SIGN", FUNCTION_SIGN, OP_ADD },
    { "MAX", FUNCTION_EXTREME, OP_GTR }, { "MAXA", FUNCTION_EXTREME, OP_GTR },
    { "MAXU", FUNCTION_EXTREME, OP_GTRU },
    { "MIN", FUNCTION_EXTREME, OP_LSS }, { "MINA", FUNCTION_EXTREME, OP_LSS },
    { "MINU", FUNCTION_EXTREME, OP_LSSU },
    { "SIGNAL", FUNCTION_SIGNAL, OP_ADD }, { "SIGNAL_STOP", FUNCTION_SIGNAL_STOP, OP_ADD },
    { "SETUNWIND", FUNCTION_SETUNWIND, OP_ADD }
};

// The names that a global cannot have in C.
static const char *const gCWords[] =
{
    "auto", "break", "case", "char", "const", "continue", "default", "do", "double", "else", "enum", "extern",
    "float", "for", "goto", "if", "inline", "int", "long", "main", "register", "restrict", "return", "short",
    "signed", "sizeof", "static", "struct", "switch", "typedef", "union", "unsigned", "void", "volatile",
    "while", "asm", "__word", "__fiodec", "__type340", "__dpy", "__dpyi", "__sbs", "__asm"
};

// Adds a predeclared name to the outermost scope.
static Symbol *
predeclare(Compiler *compP, const char *nameP, SymbolKind kind)
{
SourcePos pos = { 0 };

    return( addSymbol(compP, lexIntern(compP, nameP), pos, kind) );
}

// Makes the outermost scope, with the predeclared names except the structures.
void
declarePredeclared(Compiler *compP)
{
Symbol *symbolP;
size_t i;

    pushScope(compP);
    compP->predeclaredP = compP->scopeP;
    compP->scopeP->switches = defaultSwitches();
    for( i = 0; i < (sizeof(gFunctions) / sizeof(gFunctions[0])); i++ )
    {
        symbolP = predeclare(compP, gFunctions[i].nameP, SYM_FUNCTION);
        symbolP->function = gFunctions[i].function;
        symbolP->op = gFunctions[i].op;
    }
    declareCharFunctions(compP);
    declareLinkages(compP);
    declarePsects(compP);
}

// Begins the scope of a block or a routine's formals.
void
pushScope(Compiler *compP)
{
Scope *scopeP;

    scopeP = arenaAlloc(&compP->arena, sizeof(Scope));
    scopeP->outerP = compP->scopeP;
    if( compP->scopeP )
    {
        scopeP->switches = compP->scopeP->switches;
        scopeP->isCommon = compP->scopeP->isCommon;
        scopeP->linkageP = compP->scopeP->linkageP;
        memcpy(scopeP->psectsPP, compP->scopeP->psectsPP, sizeof(scopeP->psectsPP));
    }
    compP->scopeP = scopeP;
}

// Ends the innermost scope.
void
popScope(Compiler *compP)
{
    compP->scopeP = compP->scopeP->outerP;
}

// Returns the innermost scope's symbol of a name, or NULL if it has none.
Symbol *
findInScope(Compiler *compP, const char *nameP)
{
Symbol *symbolP;

    for( symbolP = compP->scopeP->symbolsP; symbolP && (symbolP->nameP != nameP); symbolP = symbolP->nextP )
    {
    }
    return( symbolP );
}

// Returns what a name means here, or NULL if it is not declared.
Symbol *
findSymbol(Compiler *compP, const char *nameP)
{
Scope *scopeP;
Symbol *symbolP;

    for( scopeP = compP->scopeP; scopeP; scopeP = scopeP->outerP )
    {
        for( symbolP = scopeP->symbolsP; symbolP; symbolP = symbolP->nextP )
        {
            if( symbolP->nameP == nameP )
            {
                return( symbolP );
            }
        }
    }
    return( NULL );
}

// Returns what a name that is a lexeme means here, or NULL if it is not declared.
// A name that %UNQUOTE bound keeps the meaning that it had there.
Symbol *
findTokenSymbol(Compiler *compP, const Token *tokenP)
{
    return( tokenP->symbolP?tokenP->symbolP:findSymbol(compP, tokenP->nameP) );
}

// Hides a name in the innermost scope, whether it is declared there or outside it.
// A lexeme that is bound to it can still use it.
void
undeclareSymbol(Compiler *compP, const char *nameP, SourcePos pos)
{
Symbol *symbolP;

    if( (symbolP = findInScope(compP, nameP)) )
    {
        symbolP->isHidden = true;
    }
    addSymbol(compP, nameP, pos, SYM_UNDECLARED);
}

// Adds a name to the innermost scope and returns its symbol.
// A second declaration in one scope is an error, and hides the first.
Symbol *
addSymbol(Compiler *compP, const char *nameP, SourcePos pos, SymbolKind kind)
{
Symbol *symbolP;

    symbolP = findInScope(compP, nameP);
    if( symbolP && !symbolP->isHidden && (symbolP->kind != SYM_UNDECLARED) && (symbolP->kind != SYM_ERROR) )
    {
        reportError(compP, pos, "'%s' is already declared in this block, on %s", nameP,
            lineText(compP, pos, symbolP->pos));
        symbolP->kind = SYM_ERROR;
    }
    symbolP = arenaAlloc(&compP->arena, sizeof(Symbol));
    symbolP->nameP = nameP;
    symbolP->kind = kind;
    symbolP->pos = pos;
    symbolP->nextP = compP->scopeP->symbolsP;
    compP->scopeP->symbolsP = symbolP;
    return( symbolP );
}

// Returns a new data segment or routine that belongs to the current module.
Object *
newObject(Compiler *compP, const char *nameP, SourcePos pos, Storage storage)
{
Object *objectP;

    objectP = arenaAlloc(&compP->arena, sizeof(Object));
    objectP->nameP = nameP;
    objectP->pos = pos;
    objectP->storage = storage;
    objectP->formals = -1;
    objectP->moduleP = compP->moduleP;
    return( objectP );
}

// Adds a permanent segment to its module, once.
void
keepData(Compiler *compP, Object *objectP)
{
    *compP->moduleP->lastDataPP = objectP;
    compP->moduleP->lastDataPP = &objectP->nextP;
}

// Returns the current module's object for an EXTERNAL name, or NULL if it has none.
Object *
findExternal(Compiler *compP, const char *nameP)
{
Object *objectP;

    for( objectP = compP->moduleP->externalsP; objectP && (objectP->nameP != nameP); objectP = objectP->nextExternalP )
    {
    }
    return( objectP );
}

// Returns a new object for an EXTERNAL name in the current module.
Object *
newExternal(Compiler *compP, const char *nameP, SourcePos pos)
{
Object *objectP;

    objectP = newObject(compP, nameP, pos, STORE_EXTERNAL);
    *compP->moduleP->lastExternalPP = objectP;
    compP->moduleP->lastExternalPP = &objectP->nextExternalP;
    return( objectP );
}

// Returns a new local segment of a routine.
// A formal is not in the routine's list, since it is not declared with the others.
Object *
newLocal(Compiler *compP, Routine *routineP, const char *nameP, SourcePos pos, Storage storage, int words)
{
Object *objectP;

    objectP = newObject(compP, nameP, pos, storage);
    objectP->routineP = routineP;
    objectP->words = words;
    objectP->isDefined = true;
    if( storage != STORE_FORMAL )
    {
        *routineP->lastLocalPP = objectP;
        routineP->lastLocalPP = &objectP->nextP;
    }
    return( objectP );
}

// Adds a name that other modules can use, of an object or of a value.
void
addGlobal(Compiler *compP, const char *nameP, SourcePos pos, Object *objectP, Node *valueP, bool isLiteral)
{
GlobalName *globalP;

    globalP = arenaAlloc(&compP->arena, sizeof(GlobalName));
    globalP->nameP = nameP;
    globalP->pos = pos;
    globalP->objectP = objectP;
    globalP->valueP = valueP;
    globalP->isLiteral = isLiteral;
    globalP->moduleP = compP->moduleP;
    *compP->moduleP->lastGlobalPP = globalP;
    compP->moduleP->lastGlobalPP = &globalP->nextP;
}

// Returns the first module's global name, or NULL if no module has it.
static GlobalName *
findGlobal(Compiler *compP, const char *nameP)
{
Module *moduleP;
GlobalName *globalP;

    for( moduleP = compP->modulesP; moduleP; moduleP = moduleP->nextP )
    {
        for( globalP = moduleP->globalsP; globalP; globalP = globalP->nextP )
        {
            if( globalP->nameP == nameP )
            {
                return( globalP );
            }
        }
    }
    return( NULL );
}

// Returns the value of an EXTERNAL LITERAL, or 0 after printing an error if no
// module declares it.
static Node *
linkedLiteral(Compiler *compP, const Node *nodeP)
{
GlobalName *globalP;

    globalP = findGlobal(compP, nodeP->textP);
    if( !globalP && isUnwindName(nodeP->textP) )
    {
        return( makeConstant(compP, nodeP->pos, UNWIND_CONDITION) );
    }
    if( !globalP || !globalP->isLiteral )
    {
        reportError(compP, nodeP->pos, "no module has a GLOBAL LITERAL '%s'", nodeP->textP);
        return( makeConstant(compP, nodeP->pos, 0) );
    }
    return( copyNode(compP, nodeP->pos, globalP->valueP) );
}

// Joins an EXTERNAL name to what another module declares.
// A name that no module declares is left to C.
static void
linkExternal(Compiler *compP, Object *objectP)
{
GlobalName *globalP;

    if( !(globalP = findGlobal(compP, objectP->nameP)) )
    {
        return;
    }
    if( globalP->isLiteral )
    {
        reportError(compP, objectP->pos, "'%s' is a GLOBAL LITERAL, on %s", objectP->nameP,
            lineText(compP, objectP->pos, globalP->pos));
    }
    else if( globalP->objectP )
    {
        objectP->definedP = globalP->objectP;
        if( objectP->isRoutine != globalP->objectP->isRoutine )
        {
            reportError(compP, objectP->pos, "'%s' is %s, on %s", objectP->nameP,
                globalP->objectP->isRoutine?"a routine":"data, not a routine",
                lineText(compP, objectP->pos, globalP->pos));
        }
        else if( objectP->isRoutine )
        {
            checkLinkage(compP, objectP->pos, objectP, globalP->objectP);
        }
        objectP->isNoValue = globalP->objectP->isNoValue;
        objectP->formals = globalP->objectP->formals;
    }
    else
    {
        objectP->aliasP = globalP->valueP;
    }
}

// Replaces the value that an external name is bound to by what it stands for, through the
// GLOBAL BINDs of other modules.
// An object in the result must then have a name in C that every module can use.
static void
resolveAlias(Compiler *compP, Object *objectP)
{
Object *baseP;
const Node *nameP;

    if( objectP->isResolved )
    {
        return;
    }
    if( objectP->isResolving )
    {
        reportError(compP, objectP->aliasP->pos, "the GLOBAL BIND of '%s' leads back to itself", objectP->nameP);
        objectP->aliasP = makeConstant(compP, objectP->aliasP->pos, 0);
        objectP->isResolved = true;
        return;
    }
    objectP->isResolving = true;
    objectP->aliasP = resolveValue(compP, objectP->aliasP);
    objectP->isResolved = true;
    if( (nameP = nameInValue(objectP->aliasP)) )
    {
        baseP = nameP->objectP->definedP?nameP->objectP->definedP:nameP->objectP;
        baseP->isExposed = (baseP->storage != STORE_GLOBAL) && (baseP->storage != STORE_EXTERNAL);
    }
}

// Returns a link-time value with the names that other modules bind and the EXTERNAL LITERALs in
// it replaced by what they are.
Node *
resolveValue(Compiler *compP, Node *nodeP)
{
Node *resultP;

    switch( nodeP->kind )
    {
    case NODE_NAME:
        if( !nodeP->objectP->aliasP )
        {
            return( nodeP );
        }
        resolveAlias(compP, nodeP->objectP);
        resultP = copyNode(compP, nodeP->pos, nodeP->objectP->aliasP);
        return( makeIndex(compP, nodeP->pos, resultP, makeNumber(compP, nodeP->pos, nodeP->offset)) );
    case NODE_LINKED:
        return( linkedLiteral(compP, nodeP) );
    case NODE_POINTER:
        resultP = makePointer(compP, nodeP->pos, resolveValue(compP, nodeP->leftP));
        return( makeIndex(compP, nodeP->pos, resultP, makeNumber(compP, nodeP->pos, nodeP->offset)) );
    case NODE_BINARY:
        return( makeBinary(compP, nodeP->pos, nodeP->op, resolveValue(compP, nodeP->leftP),
            resolveValue(compP, nodeP->rightP)) );
    default:
        return( nodeP );
    }
}

// Returns a name as C has it, in lower case and with two underscores for a dollar sign.
// A name from %NAME that has small letters keeps its letters, and any other character in the
// name becomes its code.
static char *
lowerName(Compiler *compP, const char *nameP)
{
static const char digits[] = "0123456789abcdef";
char *copyP;
char *toP;
const char *fromP;
bool isMixed;

    copyP = arenaAlloc(&compP->arena, (4 * strlen(nameP)) + 2);
    toP = copyP;
    isMixed = false;
    for( fromP = nameP; *fromP; fromP++ )
    {
        isMixed = isMixed || islower((unsigned char)*fromP);
    }
    if( isdigit((unsigned char)*nameP) )
    {
        *toP++ = '_';
    }
    for( ; *nameP; nameP++ )
    {
        if( *nameP == '$' )
        {
            *toP++ = '_';
            *toP++ = '_';
        }
        else if( isalnum((unsigned char)*nameP) || (*nameP == '_') )
        {
            *toP++ = isMixed?*nameP:(char)tolower((unsigned char)*nameP);
        }
        else
        {
            *toP++ = '_';
            *toP++ = 'x';
            *toP++ = digits[(*nameP >> 4) & 017];
            *toP++ = digits[*nameP & 017];
        }
    }
    return( copyP );
}

// Returns the name in C of a global one.
static const char *
globalCName(Compiler *compP, const char *nameP)
{
const char *cNameP;
size_t i;

    cNameP = lowerName(compP, nameP);
    for( i = 0; i < (sizeof(gCWords) / sizeof(gCWords[0])); i++ )
    {
        if( !strcmp(gCWords[i], cNameP) )
        {
            cNameP = arenaPrint(&compP->arena, "%s_", cNameP);
        }
    }
    return( lexIntern(compP, cNameP) );
}

// Returns true if a global or external name of some module has this name in C.
static bool
isGlobalInC(Compiler *compP, const char *cNameP)
{
Module *moduleP;
GlobalName *globalP;
Object *objectP;

    for( moduleP = compP->modulesP; moduleP; moduleP = moduleP->nextP )
    {
        for( globalP = moduleP->globalsP; globalP; globalP = globalP->nextP )
        {
            if( globalP->objectP && (globalP->objectP->cNameP == cNameP) )
            {
                return( true );
            }
        }
        for( objectP = moduleP->externalsP; objectP; objectP = objectP->nextExternalP )
        {
            if( objectP->cNameP == cNameP )
            {
                return( true );
            }
        }
    }
    return( false );
}

// Gives an object that is not global a name with a number, which no other object has.
static void
nameObject(Compiler *compP, Object *objectP)
{
const char *startP;

    if( objectP->cNameP )
    {
        return;
    }
    startP = lowerName(compP, objectP->nameP);
    do
    {
        objectP->cNameP = lexIntern(compP, arenaPrint(&compP->arena, objectP->isExposed?"%s_%d_%s":"%s_%d", startP,
            ++objectP->moduleP->names, lowerName(compP, objectP->moduleP->nameP)));
    } while( isGlobalInC(compP, objectP->cNameP) );
}

// Names everything in one module that only it uses.
static void
nameModule(Compiler *compP, Module *moduleP)
{
Object *objectP;
Routine *routineP;
int i;

    for( objectP = moduleP->dataP; objectP; objectP = objectP->nextP )
    {
        nameObject(compP, objectP);
    }
    for( routineP = moduleP->routinesP; routineP; routineP = routineP->nextP )
    {
        nameObject(compP, routineP->objectP);
        for( i = 0; i < routineP->formalCount; i++ )
        {
            nameObject(compP, routineP->formalsPP[i]);
        }
        for( objectP = routineP->localsP; objectP; objectP = objectP->nextP )
        {
            nameObject(compP, objectP);
        }
    }
}

// Reports a global name that two modules declare, or two that are the same in C.
static void
checkGlobal(Compiler *compP, const GlobalName *globalP)
{
const Module *moduleP;
const GlobalName *otherP;

    for( moduleP = compP->modulesP; moduleP; moduleP = moduleP->nextP )
    {
        for( otherP = moduleP->globalsP; otherP; otherP = otherP->nextP )
        {
            if( otherP == globalP )
            {
                return;
            }
            if( (otherP->nameP == globalP->nameP)
                || (otherP->objectP && globalP->objectP && (otherP->objectP->cNameP == globalP->objectP->cNameP)) )
            {
                reportError(compP, globalP->pos, "the global name '%s' is also declared on %s", globalP->nameP,
                    lineText(compP, globalP->pos, otherP->pos));
                return;
            }
        }
    }
}

// Joins the modules' external names to the global ones, and names everything in C.
void
linkModules(Compiler *compP)
{
Module *moduleP;
GlobalName *globalP;
Object *objectP;

    for( moduleP = compP->modulesP; moduleP; moduleP = moduleP->nextP )
    {
        for( globalP = moduleP->globalsP; globalP; globalP = globalP->nextP )
        {
            if( globalP->objectP )
            {
                globalP->objectP->cNameP = globalCName(compP, globalP->nameP);
            }
        }
        for( objectP = moduleP->externalsP; objectP; objectP = objectP->nextExternalP )
        {
            if( !objectP->isDefined )
            {
                // A name in an am1 file is kept as-is, even if it is one of gCWords.
                objectP->cNameP = isAm1Linkage(objectP->linkageP)?lowerName(compP, objectP->nameP):
                    globalCName(compP, objectP->nameP);
                linkExternal(compP, objectP);
            }
        }
    }
    for( moduleP = compP->modulesP; moduleP; moduleP = moduleP->nextP )
    {
        for( globalP = moduleP->globalsP; globalP; globalP = globalP->nextP )
        {
            checkGlobal(compP, globalP);
        }
        for( objectP = moduleP->externalsP; objectP; objectP = objectP->nextExternalP )
        {
            if( objectP->aliasP )
            {
                resolveAlias(compP, objectP);
            }
        }
    }
    for( moduleP = compP->modulesP; moduleP; moduleP = moduleP->nextP )
    {
        nameModule(compP, moduleP);
    }
}
