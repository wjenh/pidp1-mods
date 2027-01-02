// structure.c - structures and fields, and references to them.
// A structure's body is kept as lexemes and parsed again at each reference.
// Each reference can then use its actuals wherever the language needs a constant, and has
// separate locals.
// The body is parsed in the scope of its declaration, as that scope was then, with one scope
// inside it for the formals.
//
// Each actual is evaluated once.
// Its tree replaces the formal if that evaluates it once, and otherwise its value goes to a
// local first.

#include <stdlib.h>
#include <string.h>

#include "bliss.h"
#include "constant.h"
#include "parse.h"
#include "structure.h"
#include "symbols.h"

// The expressions between the brackets of a reference.
typedef struct ActualList
{
    Node **nodesPP;                 // NULL for one that is left out
    int count;
    size_t capacity;
} ActualList;

// BLISS-36 has these, with words of 36 bits.
static const char gPredeclared[] =
    "VECTOR[I; N] = [N] (VECTOR + I),"
    "BITVECTOR[I; N] = [(N + 17) / 18] (BITVECTOR + I / 18)<I MOD 18, 1, 0>,"
    "BLOCK[O, P, S, E; BS] = [BS] (BLOCK + O)<P, S, E>,"
    "BLOCKVECTOR[I, O, P, S, E; N, BS] = [N * BS] (BLOCKVECTOR + (I * BS + O))<P, S, E>;";

// Declares the predeclared structures in the outermost scope.
void
declareStructures(Compiler *compP)
{
SourceFile *fileP;

    fileP = arenaAlloc(&compP->arena, sizeof(SourceFile));
    fileP->nameP = "the predeclared structures";
    fileP->textP = gPredeclared;
    fileP->length = sizeof(gPredeclared) - 1;
    fileP->index = -1;
    compP->lexer.streamP = NULL;
    lexPush(compP, fileP);
    lexAdvance(compP);
    parseStructures(compP);
}

// Counts a name in a structure's body or size if it is the structure or one of its formals.
static void
countUse(Structure *structureP, const char *nameP, bool isSize)
{
int i;

    if( !isSize && (nameP == structureP->nameP) )
    {
        structureP->baseUses++;
    }
    for( i = 0; i < structureP->formalCount; i++ )
    {
        if( structureP->formalsP[i].nameP == nameP )
        {
            structureP->formalsP[i].sizeUses += isSize?1:0;
            structureP->formalsP[i].bodyUses += isSize?0:1;
        }
    }
}

// Notes what a lexeme of a body and the one before it show about how the body is evaluated.
static void
noteLexeme(Structure *structureP, int lastCode, int code)
{
    if( (code == KW_BEGIN) || (code == ';') || isControl(code) )
    {
        structureP->isPlain = false;
    }
    if( code == '=' )
    {
        structureP->isPlain = false;
        structureP->isQuiet = false;
    }
    if( (code == '(') && ((lastCode == LEX_NAME) || (lastCode == ')') || (lastCode == '>') || (lastCode == ']')
        || (lastCode == KW_END)) )
    {
        structureP->isQuiet = false;
    }
}

// Returns 1 if a lexeme opens something that another closes, -1 if it closes it, or 0.
static int
nesting(int code)
{
    switch( code )
    {
    case '(':
    case '[':
    case '<':
    case KW_BEGIN:
    case KW_SET:
        return( 1 );
    case ')':
    case ']':
    case '>':
    case KW_END:
    case KW_TES:
        return( -1 );
    default:
        return( 0 );
    }
}

// Keeps the lexemes of a structure's size or body, with LEX_END after them.
// The lexeme that ends them is then current.
static const Token *
keepLexemes(Compiler *compP, Structure *structureP, bool isSize)
{
Token *tokensP;
Token *keptP;
size_t capacity;
size_t count;
int depth;
int code;
int lastCode;

    tokensP = NULL;
    capacity = 0;
    count = 0;
    depth = 0;
    lastCode = LEX_END;
    for( ; ; lexAdvance(compP) )
    {
        code = compP->lexer.token.code;
        tokensP = growArray(tokensP, &capacity, count + 1, sizeof(Token));
        tokensP[count++] = compP->lexer.token;
        if( (code == LEX_END) || (code == KW_ELUDOM)
            || ((depth == 0) && ((code == ';') || (code == ',') || (nesting(code) < 0))) )
        {
            break;
        }
        depth += nesting(code);
        if( code == LEX_NAME )
        {
            countUse(structureP, compP->lexer.token.nameP, isSize);
        }
        if( !isSize )
        {
            noteLexeme(structureP, lastCode, code);
        }
        lastCode = code;
    }
    tokensP[count - 1].code = LEX_END;
    keptP = arenaAlloc(&compP->arena, count * sizeof(Token));
    memcpy(keptP, tokensP, count * sizeof(Token));
    free(tokensP);
    return( keptP );
}

// Parses one list of a structure's formals, those for access or those for allocation.
// It ends at a semicolon or a bracket.
static void
parseStructureFormals(Compiler *compP, Structure *structureP, size_t *capacityP, bool isAllocation)
{
StructureFormal *formalP;
const char *nameP;
SourcePos pos;
int i;

    if( (compP->lexer.token.code == ';') || (compP->lexer.token.code == ']') )
    {
        return;
    }
    do
    {
        if( !(nameP = expectName(compP, &pos)) )
        {
            return;
        }
        for( i = 0; (i < structureP->formalCount) && (structureP->formalsP[i].nameP != nameP); i++ )
        {
        }
        if( (i < structureP->formalCount) || (nameP == structureP->nameP) )
        {
            reportError(compP, pos, "'%s' is already a name of this structure", nameP);
        }
        structureP->formalsP = growArray(structureP->formalsP, capacityP, (size_t)structureP->formalCount + 1,
            sizeof(StructureFormal));
        formalP = &structureP->formalsP[structureP->formalCount++];
        memset(formalP, 0, sizeof(StructureFormal));
        formalP->nameP = nameP;
        formalP->pos = pos;
        if( isAllocation && acceptToken(compP, '=') )
        {
            formalP->defaultP = parseValue(compP);
            if( !isConstant(formalP->defaultP) && !compP->isRecovering )
            {
                reportError(compP, pos, "the default of '%s' must be a compile-time constant", nameP);
                formalP->defaultP = makeConstant(compP, pos, 1);
            }
        }
    } while( acceptToken(compP, ',') );
}

// Begins a scope with the names of a structure and its formals, for reading its size and body.
// A macro with one of those names is not expanded there.
static void
pushFormals(Compiler *compP, const Structure *structureP)
{
Object *objectP;
const char *nameP;
int i;

    pushScope(compP);
    for( i = -1; i < structureP->formalCount; i++ )
    {
        nameP = (i < 0)?structureP->nameP:structureP->formalsP[i].nameP;
        if( !findInScope(compP, nameP) )
        {
            // A lexical function in the body must not take the name for a constant.
            objectP = newObject(compP, nameP, structureP->pos, STORE_EXTERNAL);
            addSymbol(compP, nameP, structureP->pos, SYM_ACTUAL)->valueP = makeFetch(compP, structureP->pos,
                makeName(compP, structureP->pos, objectP));
        }
    }
}

// Parses one structure from its name to the end of its body.
// Returns NULL after a syntax error.
static Structure *
parseStructure(Compiler *compP, const char *nameP, SourcePos pos)
{
Structure *structureP;
StructureFormal *formalsP;
size_t capacity;

    structureP = arenaAlloc(&compP->arena, sizeof(Structure));
    structureP->nameP = nameP;
    structureP->pos = pos;
    structureP->isPredeclared = (compP->scopeP == compP->predeclaredP);
    structureP->isPlain = true;
    structureP->isQuiet = true;
    capacity = 0;
    expectToken(compP, '[');
    parseStructureFormals(compP, structureP, &capacity, false);
    structureP->accessCount = structureP->formalCount;
    if( acceptToken(compP, ';') )
    {
        parseStructureFormals(compP, structureP, &capacity, true);
    }
    pushFormals(compP, structureP);
    expectToken(compP, ']');
    expectToken(compP, '=');
    formalsP = structureP->formalsP;
    structureP->formalsP = arenaAlloc(&compP->arena, ((size_t)structureP->formalCount + 1) * sizeof(StructureFormal));
    if( formalsP )
    {
        memcpy(structureP->formalsP, formalsP, (size_t)structureP->formalCount * sizeof(StructureFormal));
        free(formalsP);
    }
    if( compP->isRecovering )
    {
        popScope(compP);
        return( NULL );
    }
    if( acceptToken(compP, '[') )
    {
        structureP->sizeP = keepLexemes(compP, structureP, true);
        expectToken(compP, ']');
    }
    structureP->bodyP = keepLexemes(compP, structureP, false);
    popScope(compP);
    if( structureP->bodyP->code == LEX_END )
    {
        syntaxError(compP, "the body of the structure");
    }
    return( compP->isRecovering?NULL:structureP );
}

// Parses a STRUCTURE declaration after the word itself.
// Every structure keeps the scope as it is before the structure's name is added.
void
parseStructures(Compiler *compP)
{
Structure *structureP;
const char *nameP;
SourcePos pos;

    do
    {
        nameP = expectName(compP, &pos);
        if( !nameP || !(structureP = parseStructure(compP, nameP, pos)) )
        {
            return;
        }
        structureP->scopeP = arenaAlloc(&compP->arena, sizeof(Scope));
        *structureP->scopeP = *compP->scopeP;
        addSymbol(compP, nameP, pos, SYM_STRUCTURE)->structureP = structureP;
    } while( acceptToken(compP, ',') );
}

// Parses the components in brackets of a field, and adds its name.
// Returns its symbol, or NULL after a syntax error.
static Symbol *
parseField(Compiler *compP, const char *nameP, SourcePos pos)
{
Symbol *symbolP;
NodeList components;
Node *nodeP;

    startList(&components);
    expectToken(compP, '[');
    do
    {
        nodeP = parseValue(compP);
        if( !isConstant(nodeP) && !compP->isRecovering )
        {
            reportError(compP, nodeP->pos, "a component of the field '%s' must be a compile-time constant", nameP);
            nodeP = makeConstant(compP, pos, 0);
        }
        appendNode(&components, nodeP);
    } while( acceptToken(compP, ',') );
    expectToken(compP, ']');
    if( compP->isRecovering )
    {
        return( NULL );
    }
    symbolP = addSymbol(compP, nameP, pos, SYM_FIELD);
    symbolP->valueP = components.firstP;
    return( symbolP );
}

// Adds a field to the end of a list.
static void
addFieldUse(Compiler *compP, FieldUse **firstPP, const Symbol *symbolP)
{
FieldUse *useP;

    useP = arenaAlloc(&compP->arena, sizeof(FieldUse));
    useP->symbolP = symbolP;
    while( *firstPP )
    {
        firstPP = &(*firstPP)->nextP;
    }
    *firstPP = useP;
}

// Parses the fields between SET and TES, and adds the set's name.
static void
parseFieldSet(Compiler *compP, const char *setNameP, SourcePos setPos)
{
FieldUse *fieldsP;
const Symbol *symbolP;
const char *nameP;
SourcePos pos;

    fieldsP = NULL;
    do
    {
        nameP = expectName(compP, &pos);
        symbolP = (nameP && expectToken(compP, '='))?parseField(compP, nameP, pos):NULL;
        if( symbolP )
        {
            addFieldUse(compP, &fieldsP, symbolP);
        }
    } while( !compP->isRecovering && acceptToken(compP, ',') );
    expectToken(compP, KW_TES);
    addSymbol(compP, setNameP, setPos, SYM_FIELD_SET)->fieldsP = fieldsP;
    if( compP->isRecovering )
    {
        // What is after the set is skipped with the rest of the declaration.
        while( (compP->lexer.token.code != KW_TES) && (compP->lexer.token.code != ';')
            && (compP->lexer.token.code != KW_ELUDOM) && (compP->lexer.token.code != LEX_END) )
        {
            lexAdvance(compP);
        }
        acceptToken(compP, KW_TES);
    }
}

// Parses a FIELD declaration after the word itself.
void
parseFields(Compiler *compP)
{
const char *nameP;
SourcePos pos;

    do
    {
        if( !(nameP = expectName(compP, &pos)) || !expectToken(compP, '=') )
        {
            return;
        }
        if( acceptToken(compP, KW_SET) )
        {
            parseFieldSet(compP, nameP, pos);
        }
        else
        {
            parseField(compP, nameP, pos);
        }
    } while( acceptToken(compP, ',') );
}

// Parses a field attribute, whose fields and sets are added to a shape.
void
parseFieldNames(Compiler *compP, Shape *shapeP)
{
const Symbol *symbolP;
const FieldUse *useP;
const char *nameP;
SourcePos pos;

    lexAdvance(compP);
    expectToken(compP, '(');
    do
    {
        symbolP = findTokenSymbol(compP, &compP->lexer.token);
        if( !(nameP = expectName(compP, &pos)) )
        {
            return;
        }
        if( symbolP && (symbolP->kind == SYM_FIELD) )
        {
            addFieldUse(compP, &shapeP->fieldsP, symbolP);
        }
        else if( symbolP && (symbolP->kind == SYM_FIELD_SET) )
        {
            for( useP = symbolP->fieldsP; useP; useP = useP->nextP )
            {
                addFieldUse(compP, &shapeP->fieldsP, useP->symbolP);
            }
        }
        else
        {
            reportError(compP, pos, "'%s' is not a field or a set of fields", nameP);
        }
    } while( acceptToken(compP, ',') );
    expectToken(compP, ')');
}

// Returns true if an actual can be written wherever its formal is.
// Otherwise it is evaluated before the body.
static bool
isInPlace(const Compiler *compP, const Structure *structureP, const Node *nodeP, int uses)
{
const Object *objectP;

    if( isLinkTime(nodeP) || (nodeP->kind == NODE_NAME) || !compP->routineP )
    {
        return( true );
    }
    if( (uses == 1) && structureP->isPlain )
    {
        return( true );
    }
    if( (nodeP->kind != NODE_FETCH) || nodeP->positionP || (nodeP->leftP->kind != NODE_NAME) )
    {
        return( false );
    }
    objectP = nodeP->leftP->objectP;
    return( !objectP->isVolatile && (structureP->isQuiet || (objectP->storage == STORE_TEMPORARY)) );
}

// Gives a formal its actual in the scope of a reference.
// An actual that must be evaluated before the body is added to the list beforeP.
static void
bindFormal(Compiler *compP, const Structure *structureP, const char *nameP, Node *actualP, int uses,
    NodeList *beforeP)
{
Object *objectP;

    if( !uses )
    {
        // The actual is evaluated only for its effects.
        if( actualP->hasEffects && compP->routineP )
        {
            appendNode(beforeP, actualP);
        }
        return;
    }
    if( !isInPlace(compP, structureP, actualP, uses) )
    {
        objectP = newLocal(compP, compP->routineP, nameP, actualP->pos, STORE_TEMPORARY, 1);
        appendNode(beforeP, makeAssign(compP, actualP->pos, makeName(compP, actualP->pos, objectP), actualP));
        actualP = makeFetch(compP, actualP->pos, makeName(compP, actualP->pos, objectP));
    }
    addSymbol(compP, nameP, actualP->pos, SYM_ACTUAL)->valueP = actualP;
}

// Returns an address after what must be done before it.
static Node *
putBefore(Compiler *compP, NodeList *beforeP, Node *resultP)
{
Node *blockP;
Node *fieldP;

    if( !beforeP->firstP )
    {
        return( resultP );
    }
    blockP = newNode(compP, NODE_BLOCK, resultP->pos);
    blockP->hasValue = true;
    appendNode(beforeP, (resultP->kind == NODE_FIELD)?resultP->leftP:resultP);
    blockP->listP = beforeP->firstP;
    markNode(blockP);
    if( resultP->kind != NODE_FIELD )
    {
        return( blockP );
    }
    // The field stays outermost, where a fetch or an assignment looks for it.
    fieldP = copyNode(compP, resultP->pos, resultP);
    fieldP->leftP = blockP;
    markNode(fieldP);
    return( fieldP );
}

// Parses the size or the body of a structure with a value for each formal.
// A value is NULL if there is none, and then the formal is not used.
// baseP is the address that the structure's name stands for.
static Node *
expand(Compiler *compP, const Structure *structureP, SourcePos pos, Node **valuesPP, Node *baseP, bool isSize)
{
const StructureFormal *formalP;
const Expansion *outerExpansionP;
Expansion expansion;
LexState lexState;
NodeList before;
SourcePos noPlace = { 0 };
Scope *outerScopeP;
Loop *loopP;
Node *resultP;
int parens;
int i;

    startList(&before);
    outerScopeP = compP->scopeP;
    compP->scopeP = structureP->scopeP;
    pushScope(compP);
    if( baseP )
    {
        bindFormal(compP, structureP, structureP->nameP, baseP, structureP->baseUses, &before);
    }
    for( i = 0; i < structureP->formalCount; i++ )
    {
        formalP = &structureP->formalsP[i];
        if( valuesPP[i] )
        {
            bindFormal(compP, structureP, formalP->nameP, valuesPP[i], isSize?formalP->sizeUses:formalP->bodyUses,
                &before);
        }
    }
    expansion.structureP = structureP;
    expansion.pos = pos;
    expansion.baseP = (baseP && (baseP->kind == NODE_NAME))?baseP->objectP:NULL;
    outerExpansionP = compP->expansionP;
    expansion.outerP = outerExpansionP;
    compP->expansionP = &expansion;
    loopP = compP->loopP;
    compP->loopP = NULL;
    lexReplay(compP, isSize?structureP->sizeP:structureP->bodyP, structureP->isPredeclared?pos:noPlace, &lexState);
    parens = compP->parens;
    compP->parens = compP->lexer.parens;
    resultP = isSize?parseValue(compP):parseExpression(compP);
    if( compP->lexer.token.code != LEX_END )
    {
        syntaxError(compP, isSize?"an operator or the end of the size":"an operator or the end of the body");
    }
    // An error in the body does not stop the parsing of the reference.
    compP->isRecovering = false;
    lexRestore(compP, &lexState);
    compP->parens = parens;
    compP->loopP = loopP;
    compP->expansionP = outerExpansionP;
    compP->scopeP = outerScopeP;
    return( putBefore(compP, &before, resultP) );
}

// Returns a structure's words with these allocation values, or 0 if one that is needed is missing.
// It returns 1 after reporting a size that no segment can have.
static int
structureWords(Compiler *compP, const Structure *structureP, SourcePos pos, Node **valuesPP)
{
const Node *nodeP;
int words;
int i;

    if( !structureP->sizeP )
    {
        return( 0 );
    }
    for( i = 0; i < structureP->formalCount; i++ )
    {
        if( structureP->formalsP[i].sizeUses && !valuesPP[i] )
        {
            return( 0 );
        }
    }
    nodeP = expand(compP, structureP, pos, valuesPP, NULL, true);
    if( !isConstant(nodeP) )
    {
        reportError(compP, pos, "the size of the structure '%s' must be a compile-time constant", structureP->nameP);
        return( 1 );
    }
    words = signedValue(nodeP->value);
    if( words < 1 )
    {
        reportError(compP, pos, "a %s cannot have %d words", structureP->nameP, words);
        return( 1 );
    }
    return( words );
}

// Returns an array for the values of a structure's formals, with the defaults in it.
static Node **
newValues(Compiler *compP, const Structure *structureP)
{
Node **valuesPP;
int i;

    valuesPP = arenaAlloc(&compP->arena, ((size_t)structureP->formalCount + 1) * sizeof(Node *));
    for( i = structureP->accessCount; i < structureP->formalCount; i++ )
    {
        valuesPP[i] = structureP->formalsP[i].defaultP;
    }
    return( valuesPP );
}

// Parses the allocation values of a structure up to the bracket after them.
// A value that is left out keeps its default.
static void
parseAllocation(Compiler *compP, const Structure *structureP, Node **valuesPP)
{
Node *nodeP;
SourcePos pos;
int code;
int i;

    i = structureP->accessCount;
    pos = compP->lexer.token.pos;
    do
    {
        code = compP->lexer.token.code;
        if( (code == KW_LONG) || (code == KW_WORD) || (code == KW_BYTE) || (code == KW_SIGNED)
            || (code == KW_UNSIGNED) )
        {
            reportError(compP, compP->lexer.token.pos, "'%s' is only in BLISS-16 and BLISS-32",
                compP->lexer.token.nameP);
            lexAdvance(compP);
        }
        else if( (code != ',') && (code != ']') )
        {
            nodeP = parseValue(compP);
            if( !isConstant(nodeP) && !compP->isRecovering )
            {
                reportError(compP, nodeP->pos, "this expression must be a compile-time constant");
                nodeP = makeConstant(compP, nodeP->pos, 1);
            }
            if( i < structureP->formalCount )
            {
                valuesPP[i] = nodeP;
            }
            else if( !compP->isRecovering )
            {
                reportWarning(compP, pos, "this gives %d allocation values to the structure '%s', which has %d",
                    (i - structureP->accessCount) + 1, structureP->nameP,
                    structureP->formalCount - structureP->accessCount);
            }
        }
        i++;
    } while( acceptToken(compP, ',') );
    expectToken(compP, ']');
}

// Parses a structure attribute into a shape.
// The shape's structure stays NULL if there is none to parse.
void
parseShape(Compiler *compP, Shape *shapeP)
{
const Symbol *symbolP;
SourcePos pos;

    shapeP->isRef = acceptToken(compP, KW_REF);
    pos = compP->lexer.token.pos;
    symbolP = (compP->lexer.token.code == LEX_NAME)?findTokenSymbol(compP, &compP->lexer.token):NULL;
    if( !symbolP || (symbolP->kind != SYM_STRUCTURE) )
    {
        syntaxError(compP, shapeP->isRef?"a structure after REF":"a structure");
        return;
    }
    lexAdvance(compP);
    shapeP->structureP = symbolP->structureP;
    shapeP->valuesPP = newValues(compP, shapeP->structureP);
    if( acceptToken(compP, '[') )
    {
        parseAllocation(compP, shapeP->structureP, shapeP->valuesPP);
    }
    if( !compP->isRecovering )
    {
        shapeP->words = structureWords(compP, shapeP->structureP, pos, shapeP->valuesPP);
    }
}

// Adds an actual to a list, or NULL for one that is left out.
static void
addActual(ActualList *actualsP, Node *nodeP)
{
    actualsP->nodesPP = growArray(actualsP->nodesPP, &actualsP->capacity, (size_t)actualsP->count + 1, sizeof(Node *));
    actualsP->nodesPP[actualsP->count++] = nodeP;
}

// Parses a field name as an actual, which stands for its components.
// The name of a segment can be used only with the fields of its attribute.
static void
parseFieldActual(Compiler *compP, const Symbol *fieldP, const Symbol *ownerP, ActualList *actualsP)
{
const FieldUse *useP;
const Node *nodeP;
SourcePos pos;

    pos = compP->lexer.token.pos;
    lexAdvance(compP);
    if( ownerP )
    {
        for( useP = ownerP->shapeP->fieldsP; useP && (useP->symbolP != fieldP); useP = useP->nextP )
        {
        }
        if( !useP )
        {
            reportError(compP, pos, "the field '%s' is not in a FIELD attribute of '%s'", fieldP->nameP, ownerP->nameP);
        }
    }
    for( nodeP = fieldP->valueP; nodeP; nodeP = nodeP->nextP )
    {
        addActual(actualsP, copyNode(compP, pos, nodeP));
    }
}

// Parses actuals up to a bracket or a semicolon.
// ownerP is the segment of a reference that uses the segment's structure, or NULL.
static void
parseActualList(Compiler *compP, const Symbol *ownerP, ActualList *actualsP)
{
const Symbol *symbolP;
int code;

    if( compP->lexer.token.code == ']' )
    {
        return;
    }
    do
    {
        code = compP->lexer.token.code;
        symbolP = (code == LEX_NAME)?findTokenSymbol(compP, &compP->lexer.token):NULL;
        if( (code == ',') || (code == ']') || (code == ';') )
        {
            addActual(actualsP, NULL);
        }
        else if( symbolP && (symbolP->kind == SYM_FIELD) )
        {
            parseFieldActual(compP, symbolP, ownerP, actualsP);
        }
        else
        {
            addActual(actualsP, parseValue(compP));
        }
    } while( acceptToken(compP, ',') );
}

// Returns what a structure makes of its base and a list of actuals, and frees the list.
// valuesPP has the allocation values.
static Node *
refer(Compiler *compP, const Structure *structureP, SourcePos pos, Node **valuesPP, Node *baseP,
    ActualList *actualsP)
{
Node **allPP;
bool isGood;
int i;

    allPP = arenaAlloc(&compP->arena, ((size_t)structureP->formalCount + 1) * sizeof(Node *));
    memcpy(allPP, valuesPP, (size_t)structureP->formalCount * sizeof(Node *));
    if( actualsP->count > structureP->accessCount )
    {
        reportWarning(compP, pos, "this gives %d actuals to the structure '%s', which has %d", actualsP->count,
            structureP->nameP, structureP->accessCount);
    }
    for( i = 0; (i < actualsP->count) && (i < structureP->accessCount); i++ )
    {
        allPP[i] = actualsP->nodesPP[i];
    }
    free(actualsP->nodesPP);
    isGood = true;
    for( i = 0; i < structureP->formalCount; i++ )
    {
        if( structureP->formalsP[i].bodyUses && !allPP[i] )
        {
            reportError(compP, pos, "the structure '%s' needs a value for '%s' here", structureP->nameP,
                structureP->formalsP[i].nameP);
            isGood = false;
        }
    }
    return( isGood?expand(compP, structureP, pos, allPP, baseP, false):makeConstant(compP, pos, 0) );
}

// Warns at a reference that is surely outside its segment.
static void
checkPlace(Compiler *compP, SourcePos pos, const Symbol *symbolP, const Node *baseP, const Node *resultP)
{
int word;

    resultP = (resultP->kind == NODE_FIELD)?resultP->leftP:resultP;
    if( (baseP->kind != NODE_NAME) || (resultP->kind != NODE_NAME) || (baseP->objectP != resultP->objectP)
        || !symbolP->shapeP->words )
    {
        return;
    }
    word = resultP->offset - baseP->offset;
    if( (word < 0) || (word >= symbolP->shapeP->words) )
    {
        reportWarning(compP, pos, "word %d is outside '%s', which has %d words", word, symbolP->nameP,
            symbolP->shapeP->words);
    }
}

// Returns the default structure here, or NULL if there is none.
static const Shape *
defaultShape(const Compiler *compP)
{
const Scope *scopeP;

    for( scopeP = compP->scopeP; scopeP && !scopeP->setsDefault; scopeP = scopeP->outerP )
    {
    }
    return( scopeP?scopeP->defaultP:NULL );
}

// Parses the actuals in brackets after an address, and returns the field or address that
// they select.
// symbolP is the name that is the address, or NULL for any other address, which can be a field.
Node *
parseReference(Compiler *compP, const Symbol *symbolP, Node *addressP)
{
ActualList actuals = { 0 };
const Shape *shapeP;
const Symbol *ownerP;
Node *resultP;
SourcePos pos;

    pos = compP->lexer.token.pos;
    ownerP = (symbolP && symbolP->shapeP)?symbolP:NULL;
    shapeP = ownerP?ownerP->shapeP:defaultShape(compP);
    if( !symbolP && !shapeP )
    {
        // This is often a missing semicolon before the label of a CASE.
        reportError(compP, pos, "'[' after an expression needs a default structure, and there is none");
        compP->isRecovering = true;
        return( addressP );
    }
    if( !symbolP && shapeP->isRef && (addressP->kind == NODE_FIELD) && isConstant(addressP->sizeP)
        && (addressP->sizeP->value != BITS_PER_VALUE) )
    {
        reportWarning(compP, pos, "REF takes the whole word as the address here, not its field of %d bits",
            signedValue(addressP->sizeP->value));
    }
    addressP = symbolP?addressP:asValue(compP, addressP);
    lexAdvance(compP);
    parseActualList(compP, ownerP, &actuals);
    expectToken(compP, ']');
    if( !shapeP || compP->isRecovering )
    {
        if( !compP->isRecovering && (symbolP->kind != SYM_ERROR) )
        {
            reportError(compP, pos, "'%s' has no structure, and there is no default one", symbolP->nameP);
        }
        free(actuals.nodesPP);
        return( addressP );
    }
    addressP = shapeP->isRef?makeFetch(compP, pos, addressP):addressP;
    resultP = refer(compP, shapeP->structureP, pos, shapeP->valuesPP, addressP, &actuals);
    if( ownerP && !shapeP->isRef )
    {
        checkPlace(compP, pos, ownerP, addressP, resultP);
    }
    return( resultP );
}

// Parses a reference that names its structure, from the bracket after that name.
// The segment's address is the first actual, and allocation values can be after a semicolon.
Node *
parseGeneralReference(Compiler *compP, const Structure *structureP, SourcePos pos)
{
ActualList actuals = { 0 };
Node **valuesPP;
Node *addressP;

    lexAdvance(compP);
    addressP = NULL;
    if( (compP->lexer.token.code != ',') && (compP->lexer.token.code != ';') && (compP->lexer.token.code != ']') )
    {
        addressP = parseValue(compP);
    }
    if( acceptToken(compP, ',') )
    {
        parseActualList(compP, NULL, &actuals);
    }
    valuesPP = newValues(compP, structureP);
    if( acceptToken(compP, ';') )
    {
        parseAllocation(compP, structureP, valuesPP);
    }
    else
    {
        expectToken(compP, ']');
    }
    if( compP->isRecovering )
    {
        free(actuals.nodesPP);
        return( makeConstant(compP, pos, 0) );
    }
    if( !addressP && structureP->baseUses )
    {
        reportError(compP, pos, "a reference by the name of the structure '%s' needs the segment's address first",
            structureP->nameP);
        addressP = makeConstant(compP, pos, 0);
    }
    return( refer(compP, structureP, pos, valuesPP, addressP, &actuals) );
}
