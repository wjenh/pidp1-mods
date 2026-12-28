// symbols.c - scopes and the names declared in them, and the names the
// Modified Report declares in the environmental block, its Appendix 2.

#include <string.h>
#include <strings.h>

#include "symbols.h"

typedef struct Standard
{
    const char *nameP;
    Type type;
    // One word for each formal parameter, its name after its mode.
    // "vi" is an integer by value, "vr" a real by value, "ni" an integer by
    // name that the procedure sets, "nr" a real one, "s" a string and "f" a
    // file.
    const char *formalsP;
    bool isAdded;                   // it is not in the Report
} Standard;

static const Standard standards[] =
{
    { "abs", TYPE_REAL, "vr:E", false },
    { "iabs", TYPE_INTEGER, "vi:E", false },
    { "sign", TYPE_INTEGER, "vr:E", false },
    { "entier", TYPE_INTEGER, "vr:E", false },
    { "sqrt", TYPE_REAL, "vr:E", false },
    { "sin", TYPE_REAL, "vr:E", false },
    { "cos", TYPE_REAL, "vr:E", false },
    { "arctan", TYPE_REAL, "vr:E", false },
    { "ln", TYPE_REAL, "vr:E", false },
    { "exp", TYPE_REAL, "vr:E", false },
    { "stop", TYPE_NONE, "", false },
    { "fault", TYPE_NONE, "s:str vr:r", false },
    { "inchar", TYPE_NONE, "vi:channel s:str ni:int", false },
    { "outchar", TYPE_NONE, "vi:channel s:str vi:int", false },
    { "length", TYPE_INTEGER, "s:str", false },
    { "outstring", TYPE_NONE, "vi:channel s:str", false },
    { "outterminator", TYPE_NONE, "vi:channel", false },
    { "ininteger", TYPE_NONE, "vi:channel ni:int", false },
    { "outinteger", TYPE_NONE, "vi:channel vi:int", false },
    { "inreal", TYPE_NONE, "vi:channel nr:re", false },
    { "outreal", TYPE_NONE, "vi:channel vr:re", false },
    { "maxreal", TYPE_REAL, "", false },
    { "minreal", TYPE_REAL, "", false },
    { "maxint", TYPE_INTEGER, "", false },
    { "epsilon", TYPE_REAL, "", false },
    { "open", TYPE_NONE, "f:file s:str", true },
    { "close", TYPE_NONE, "f:file", true },
    { "rewind", TYPE_NONE, "f:file", true },
    { "channel", TYPE_NONE, "vi:channel f:file", true },
    { "land", TYPE_INTEGER, "vi:a vi:b", true },
    { "lor", TYPE_INTEGER, "vi:a vi:b", true },
    { "lxor", TYPE_INTEGER, "vi:a vi:b", true },
    { "lnot", TYPE_INTEGER, "vi:a", true },
    // Each takes any number of parameters, of any arithmetic type.
    { "max", TYPE_REAL, "vr:a vr:b", true },
    { "min", TYPE_REAL, "vr:a vr:b", true }
};

// The statements that are written as calls.
static const char *const transfers[] = { "read", "write" };

// Returns a new scope within outerP, which is NULL for the environment.
Scope *
newScope(Compiler *compP, ScopeKind kind, Scope *outerP)
{
Scope *scopeP;
Scope **linkPP;

    scopeP = arenaAlloc(&compP->arena, sizeof(Scope));
    scopeP->kind = kind;
    scopeP->number = compP->scopeCount++;
    scopeP->outerP = outerP;
    scopeP->lastSymbolPP = &scopeP->symbolsP;
    if( outerP )
    {
        for( linkPP = &outerP->innerP; *linkPP; linkPP = &(*linkPP)->nextP )
        {
        }
        *linkPP = scopeP;
    }
    return( scopeP );
}

// Returns the symbol declared in this scope itself, or NULL.
Symbol *
findInScope(const Scope *scopeP, const char *nameP)
{
Symbol *symbolP;

    for( symbolP = scopeP->symbolsP; symbolP; symbolP = symbolP->nextP )
    {
        if( !strcmp(symbolP->nameP, nameP) )
        {
            return( symbolP );
        }
    }
    return( NULL );
}

// Returns the symbol the name means in this scope, or NULL.
Symbol *
findSymbol(const Scope *scopeP, const char *nameP)
{
Symbol *symbolP;

    for( ; scopeP; scopeP = scopeP->outerP )
    {
        if( (symbolP = findInScope(scopeP, nameP)) )
        {
            return( symbolP );
        }
    }
    return( NULL );
}

// Returns a symbol the name would mean if its letters' case did not matter,
// or NULL.
Symbol *
findCaseless(const Scope *scopeP, const char *nameP)
{
Symbol *symbolP;

    for( ; scopeP; scopeP = scopeP->outerP )
    {
        for( symbolP = scopeP->symbolsP; symbolP; symbolP = symbolP->nextP )
        {
            if( (symbolP->kind != SYM_ERROR) && !strcasecmp(symbolP->nameP, nameP) )
            {
                return( symbolP );
            }
        }
    }
    return( NULL );
}

// Returns a label of the name in some scope within this one, or NULL.
Symbol *
findInnerLabel(const Scope *scopeP, const char *nameP)
{
Symbol *symbolP;

    for( scopeP = scopeP->innerP; scopeP; scopeP = scopeP->nextP )
    {
        symbolP = findInScope(scopeP, nameP);
        if( symbolP && (symbolP->kind == SYM_LABEL) && !symbolP->isFormal )
        {
            return( symbolP );
        }
        if( (symbolP = findInnerLabel(scopeP, nameP)) )
        {
            return( symbolP );
        }
    }
    return( NULL );
}

// Adds a symbol to the scope without asking if the name is taken.
Symbol *
addSymbol(Compiler *compP, Scope *scopeP, const char *nameP, SymbolKind kind, Type type, SourcePos pos)
{
Symbol *symbolP;

    symbolP = arenaAlloc(&compP->arena, sizeof(Symbol));
    symbolP->nameP = nameP;
    symbolP->kind = kind;
    symbolP->type = type;
    symbolP->pos = pos;
    symbolP->scopeP = scopeP;
    symbolP->parameterCount = -1;
    *scopeP->lastSymbolPP = symbolP;
    scopeP->lastSymbolPP = &symbolP->nextP;
    return( symbolP );
}

// Declares a name in the scope and returns its symbol.
// Reports a name that the scope already has.
Symbol *
declareSymbol(Compiler *compP, Scope *scopeP, const char *nameP, SymbolKind kind, Type type, SourcePos pos)
{
Symbol *earlierP;

    earlierP = findInScope(scopeP, nameP);
    if( earlierP && (earlierP->kind != SYM_ERROR) && (kind != SYM_ERROR) )
    {
        reportError(compP, pos, "'%s' is already declared in this block, on %s", nameP,
            lineText(compP, pos, earlierP->pos));
    }
    return( addSymbol(compP, scopeP, nameP, kind, type, pos) );
}

// Takes back the last declaration of a scope, a procedure's, and the scope of
// its formal parameters.
void
dropLast(Scope *outerP, Symbol *symbolP)
{
Symbol **symbolPP;
Scope **scopePP;

    for( symbolPP = &outerP->symbolsP; *symbolPP != symbolP; symbolPP = &(*symbolPP)->nextP )
    {
    }
    *symbolPP = NULL;
    outerP->lastSymbolPP = symbolPP;
    for( scopePP = &outerP->innerP; *scopePP != symbolP->formalsP; scopePP = &(*scopePP)->nextP )
    {
    }
    *scopePP = NULL;
}

// Declares one formal parameter of a standard procedure from its word.
static void
declareStandardFormal(Compiler *compP, Scope *formalsP, const char *wordP, size_t length)
{
const char *nameP;
Symbol *formalP;
SourcePos nowhere = { 0 };

    nameP = (const char *)memchr(wordP, ':', length) + 1;
    formalP = addSymbol(compP, formalsP, arenaText(&compP->arena, nameP, length - (size_t)(nameP - wordP)),
        SYM_VARIABLE, (wordP[1] == 'i')?TYPE_INTEGER:TYPE_REAL, nowhere);
    formalP->isFormal = true;
    formalP->byValue = (wordP[0] == 'v');
    formalP->isAssigned = (wordP[0] == 'n');
    if( wordP[0] == 's' )
    {
        formalP->kind = SYM_STRING;
        formalP->type = TYPE_STRING;
    }
    else if( wordP[0] == 'f' )
    {
        formalP->kind = SYM_FILE;
        formalP->type = TYPE_FILE;
    }
}

// Declares READ, WRITE and the console's file.
static void
declareTransfers(Compiler *compP)
{
Symbol *symbolP;
size_t i;
SourcePos nowhere = { 0 };

    for( i = 0; i < (sizeof(transfers) / sizeof(transfers[0])); i++ )
    {
        symbolP = addSymbol(compP, compP->environmentP, transfers[i], SYM_PROCEDURE, TYPE_NONE, nowhere);
        symbolP->isStandard = true;
        symbolP->isTransfer = true;
    }
    symbolP = addSymbol(compP, compP->environmentP, "console", SYM_FILE, TYPE_FILE, nowhere);
    symbolP->isStandard = true;
    symbolP->fileP = arenaAlloc(&compP->arena, sizeof(FileFacts));
    symbolP->fileP->nameP = "console";
    symbolP->fileP->canRead = true;
    symbolP->fileP->canWrite = true;
}

// Makes the environment's scope, with the standard procedures, and the scope
// of the program's labels within it.
// Notes:
// - The Report puts those labels in the environment itself, where a label
//   "sin" would be declared twice.
//   A scope between lets it hide the function.
void
declareEnvironment(Compiler *compP)
{
size_t i;
Symbol *symbolP;
const char *wordP;
size_t length;
SourcePos nowhere = { 0 };

    compP->environmentP = newScope(compP, SCOPE_ENVIRONMENT, NULL);
    for( i = 0; i < (sizeof(standards) / sizeof(standards[0])); i++ )
    {
        if( compP->strict && standards[i].isAdded )
        {
            continue;
        }
        symbolP = addSymbol(compP, compP->environmentP, standards[i].nameP, SYM_PROCEDURE, standards[i].type, nowhere);
        symbolP->isStandard = true;
        symbolP->isExtreme = !strcmp(standards[i].nameP, "max") || !strcmp(standards[i].nameP, "min");
        symbolP->givesValue = true;
        symbolP->formalsP = newScope(compP, SCOPE_FORMALS, compP->environmentP);
        symbolP->formalsP->procedureP = symbolP;
        symbolP->parameterCount = 0;
        for( wordP = standards[i].formalsP; *wordP; wordP += length )
        {
            wordP += strspn(wordP, " ");
            length = strcspn(wordP, " ");
            declareStandardFormal(compP, symbolP->formalsP, wordP, length);
            symbolP->parameterCount++;
        }
    }
    if( !compP->strict )
    {
        declareTransfers(compP);
    }
    compP->programP = newScope(compP, SCOPE_PROGRAM, compP->environmentP);
}
