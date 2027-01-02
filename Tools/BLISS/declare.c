// declare.c - declarations, their attributes, and the switches of a module.
// A run-time initialization becomes an action of the block that has the declaration.

#include <stdlib.h>
#include <string.h>

#include "bliss.h"
#include "condition.h"
#include "constant.h"
#include "declare.h"
#include "machine.h"
#include "macro.h"
#include "parse.h"
#include "preset.h"
#include "psect.h"
#include "structure.h"
#include "symbols.h"

// The attributes that a declaration can have.
#define ALLOW_STRUCTURE 1           // a structure, REF, VOLATILE
#define ALLOW_INITIAL 2
#define ALLOW_ROUTINE 4             // NOVALUE and a linkage
#define ALLOW_RANGE 8               // SIGNED and UNSIGNED with a size
#define ALLOW_PSECT 16

typedef struct Attributes
{
    Shape *shapeP;                  // or NULL if there is no structure
    bool isVolatile;
    bool isNoValue;
    const Linkage *linkageP;        // or NULL if none was given
    const Psect *psectP;            // or NULL if none was given
    InitItem *initP;
    int initWords;
    bool hasInitial;
    bool hasPreset;
    NodeList stores;                // the values of a PRESET that only the running program knows
    int bits;                       // of SIGNED or UNSIGNED, 0 if neither was given
    bool isSigned;
} Attributes;

typedef struct PlainSwitch
{
    const char *nameP;
    bool isOn;                      // the setting when nothing sets it
} PlainSwitch;

#define DIRECT_SWITCH 0             // the index of DIRECT

// The switches that need no more than their name, with NO before it to turn one off.
// Only %SWITCHES uses their settings, except for the setting of DIRECT.
static const PlainSwitch gPlainSwitches[] =
{
    { "DIRECT", false }, { "CODE", true }, { "DEBUG", false }, { "ERRS", true }, { "OPTIMIZE", true },
    { "SAFE", true }, { "UNAMES", false }, { "ZIP", false }
};

// The switches with a value that means nothing here.
static const char *const gValueSwitches[] =
{
    "IDENT", "VERSION", "OPTLEVEL", "LIST", "ENTRY", "ENVIRONMENT", "OTS", "OTS_LINKAGE",
    "ADDRESSING_MODE"
};

// Returns true if a lexeme begins a declaration.
bool
isDeclaration(int code)
{
    switch( code )
    {
    case KW_BIND:
    case KW_BUILTIN:
    case KW_COMPILETIME:
    case KW_ENABLE:
    case KW_EXTERNAL:
    case KW_FIELD:
    case KW_FORWARD:
    case KW_GLOBAL:
    case KW_KEYWORDMACRO:
    case KW_LABEL:
    case KW_LIBRARY:
    case KW_LINKAGE:
    case KW_LITERAL:
    case KW_LOCAL:
    case KW_MACRO:
    case KW_MAP:
    case KW_OWN:
    case KW_PSECT:
    case KW_REGISTER:
    case KW_REQUIRE:
    case KW_ROUTINE:
    case KW_STACKLOCAL:
    case KW_STRUCTURE:
    case KW_SWITCHES:
    case KW_UNDECLARE:
        return( true );
    default:
        return( false );
    }
}

// Reports an attribute that this kind of declaration cannot have.
static void
checkAllowed(Compiler *compP, int allowed, int needed)
{
    if( !(allowed & needed) )
    {
        reportError(compP, compP->lexer.token.pos, "%s cannot be in this declaration", lexTokenText(compP));
    }
}

// Parses a structure attribute, which can begin with REF.
// The name gets its structure immediately, since its initial values can use the name.
static void
parseStructure(Compiler *compP, Symbol *symbolP, Attributes *attributesP, int allowed)
{
Shape *shapeP;

    checkAllowed(compP, allowed, ALLOW_STRUCTURE);
    if( attributesP->shapeP && attributesP->shapeP->structureP )
    {
        reportError(compP, compP->lexer.token.pos, "the declaration already has a structure");
    }
    shapeP = attributesP->shapeP;
    if( !shapeP )
    {
        shapeP = arenaAlloc(&compP->arena, sizeof(Shape));
        attributesP->shapeP = shapeP;
    }
    parseShape(compP, shapeP);
    if( symbolP && shapeP->structureP )
    {
        symbolP->shapeP = shapeP;
    }
}

// Parses a field attribute.
static void
parseFieldAttribute(Compiler *compP, Attributes *attributesP, int allowed)
{
    checkAllowed(compP, allowed, ALLOW_STRUCTURE);
    if( !attributesP->shapeP )
    {
        attributesP->shapeP = arenaAlloc(&compP->arena, sizeof(Shape));
    }
    parseFieldNames(compP, attributesP->shapeP);
}

// Parses a PRESET attribute, which must come after the structure.
static void
parsePresetAttribute(Compiler *compP, const Symbol *symbolP, Attributes *attributesP, int allowed, bool isPermanent)
{
SourcePos pos;

    checkAllowed(compP, allowed, ALLOW_INITIAL);
    pos = compP->lexer.token.pos;
    lexAdvance(compP);
    if( attributesP->hasPreset || attributesP->hasInitial )
    {
        reportError(compP, pos, "a declaration can have one PRESET or INITIAL");
    }
    if( !(allowed & ALLOW_INITIAL) || !symbolP->shapeP || symbolP->shapeP->isRef )
    {
        if( allowed & ALLOW_INITIAL )
        {
            reportError(compP, pos, "a PRESET needs a structure before it, and not one with REF");
        }
        compP->isRecovering = true;
        return;
    }
    attributesP->hasPreset = true;
    attributesP->initP = parsePreset(compP, symbolP, isPermanent, &attributesP->stores);
}

// Parses the size in SIGNED or UNSIGNED.
static void
parseRange(Compiler *compP, Attributes *attributesP)
{
SourcePos pos;

    pos = compP->lexer.token.pos;
    attributesP->isSigned = (compP->lexer.token.code == KW_SIGNED);
    lexAdvance(compP);
    if( compP->lexer.token.code != '(' )
    {
        reportError(compP, pos, "SIGNED and UNSIGNED with no size are only in BLISS-16 and BLISS-32");
        return;
    }
    lexAdvance(compP);
    if( parseNumber(compP, &attributesP->bits) && ((attributesP->bits < 1) || (attributesP->bits > BITS_PER_VALUE)) )
    {
        reportError(compP, pos, "the size must be from 1 to %d bits, not %d", BITS_PER_VALUE, attributesP->bits);
        attributesP->bits = BITS_PER_VALUE;
    }
    expectToken(compP, ')');
}

// Parses an attribute that is a name, which is a structure's or a linkage's.
// Returns false if the name is neither.
static bool
parseNamedAttribute(Compiler *compP, Symbol *ownerP, Attributes *attributesP, int allowed)
{
const Symbol *symbolP;

    symbolP = findTokenSymbol(compP, &compP->lexer.token);
    if( symbolP && (symbolP->kind == SYM_STRUCTURE) )
    {
        parseStructure(compP, ownerP, attributesP, allowed);
        return( true );
    }
    if( symbolP && (symbolP->kind == SYM_LINKAGE) )
    {
        checkAllowed(compP, allowed, ALLOW_ROUTINE);
        if( attributesP->linkageP )
        {
            reportError(compP, compP->lexer.token.pos, "the declaration already has the linkage '%s'",
                attributesP->linkageP->nameP);
        }
        attributesP->linkageP = symbolP->linkageP;
        lexAdvance(compP);
        return( true );
    }
    reportError(compP, compP->lexer.token.pos, "'%s' is not an attribute", compP->lexer.token.nameP);
    compP->isRecovering = true;
    return( false );
}

// Parses the attributes after a colon, if there is one.
// symbolP is the name whose initial values can use its structure, or NULL.
// isPermanent is set when the initial values must be known at link time.
static void
parseAttributes(Compiler *compP, Symbol *symbolP, Attributes *attributesP, int allowed, bool isPermanent)
{
SourcePos pos;
bool isAttribute;

    memset(attributesP, 0, sizeof(Attributes));
    startList(&attributesP->stores);
    pos = compP->lexer.token.pos;
    if( !acceptToken(compP, ':') )
    {
        return;
    }
    isAttribute = true;
    while( isAttribute && !compP->isRecovering )
    {
        switch( compP->lexer.token.code )
        {
        case LEX_NAME:
            isAttribute = parseNamedAttribute(compP, symbolP, attributesP, allowed);
            break;
        case KW_REF:
            parseStructure(compP, symbolP, attributesP, allowed);
            break;
        case KW_INITIAL:
            checkAllowed(compP, allowed, ALLOW_INITIAL);
            if( attributesP->hasPreset )
            {
                reportError(compP, compP->lexer.token.pos, "a declaration can have one PRESET or INITIAL");
            }
            lexAdvance(compP);
            attributesP->hasInitial = true;
            attributesP->initP = parseItems(compP, isPermanent, &attributesP->initWords);
            break;
        case KW_VOLATILE:
            checkAllowed(compP, allowed, ALLOW_STRUCTURE);
            lexAdvance(compP);
            attributesP->isVolatile = true;
            break;
        case KW_NOVALUE:
            checkAllowed(compP, allowed, ALLOW_ROUTINE);
            lexAdvance(compP);
            attributesP->isNoValue = true;
            break;
        case KW_SIGNED:
        case KW_UNSIGNED:
            if( !(allowed & ALLOW_RANGE) )
            {
                reportError(compP, compP->lexer.token.pos, "'%s' for data is only in BLISS-16 and BLISS-32",
                    compP->lexer.token.nameP);
            }
            parseRange(compP, attributesP);
            break;
        case KW_PSECT:
            checkAllowed(compP, allowed, ALLOW_PSECT);
            attributesP->psectP = parsePsectName(compP);
            break;
        case KW_PRESET:
            parsePresetAttribute(compP, symbolP, attributesP, allowed, isPermanent);
            break;
        case KW_FIELD:
            parseFieldAttribute(compP, attributesP, allowed);
            break;
        case KW_LONG:
        case KW_WORD:
        case KW_BYTE:
        case KW_ALIGN:
        case KW_WEAK:
        case KW_ADDRESSING_MODE:
            reportError(compP, compP->lexer.token.pos, "'%s' is only in BLISS-16 and BLISS-32",
                compP->lexer.token.nameP);
            compP->isRecovering = true;
            break;
        default:
            isAttribute = false;
            break;
        }
    }
    if( attributesP->shapeP && !attributesP->shapeP->structureP )
    {
        if( !compP->isRecovering )
        {
            reportError(compP, pos, "a FIELD attribute needs a structure");
        }
        attributesP->shapeP = NULL;
    }
}

// Copies what a name's attributes say about it to its symbol.
static void
setAttributes(Symbol *symbolP, const Attributes *attributesP)
{
    symbolP->shapeP = attributesP->shapeP;
    symbolP->isNoValue = attributesP->isNoValue;
}

// Returns the linkage that a routine's attributes give it.
static const Linkage *
routineLinkage(Compiler *compP, const Attributes *attributesP)
{
    return( attributesP->linkageP?attributesP->linkageP:compP->scopeP->linkageP );
}

// Gives a segment or a routine the program section of its attributes, or the current one of its
// storage class.
// An earlier declaration, such as a FORWARD, must agree.
static void
placeObject(Compiler *compP, SourcePos pos, Object *objectP, const Attributes *attributesP, StorageClass class)
{
const Psect *psectP;

    psectP = attributesP->psectP?attributesP->psectP:compP->scopeP->psectsPP[class];
    if( objectP->psectP && (objectP->psectP != psectP) )
    {
        reportError(compP, pos, "'%s' is in the PSECT '%s' here, and its earlier declaration says '%s'", objectP->nameP,
            psectP->nameP, objectP->psectP->nameP);
    }
    objectP->psectP = psectP;
}

// Returns how many words a data segment has, or 0 if its attributes do not say.
static int
segmentWords(const Attributes *attributesP)
{
    return( (attributesP->shapeP && !attributesP->shapeP->isRef)?attributesP->shapeP->words:1 );
}

// Returns the module's object for a name that is, or can be, declared in other modules.
// It is NULL if the module has none yet.
static Object *
findShared(Compiler *compP, const char *nameP)
{
GlobalName *globalP;
Object *objectP;

    if( (objectP = findExternal(compP, nameP)) )
    {
        return( objectP );
    }
    for( globalP = compP->moduleP->globalsP; globalP; globalP = globalP->nextP )
    {
        if( (globalP->nameP == nameP) && globalP->objectP )
        {
            return( globalP->objectP );
        }
    }
    return( NULL );
}

// Returns the symbol of a permanent segment or routine at the declaration that defines it.
// Its object can come from an earlier FORWARD in this block or an EXTERNAL.
static Symbol *
defineSymbol(Compiler *compP, const char *nameP, SourcePos pos, Storage storage, bool isRoutine)
{
Symbol *symbolP;
Object *objectP;

    symbolP = findInScope(compP, nameP);
    if( symbolP && symbolP->objectP && !symbolP->objectP->isDefined && (symbolP->objectP->isRoutine == isRoutine)
        && ((symbolP->objectP->storage != STORE_EXTERNAL) || (storage == STORE_GLOBAL)) )
    {
        objectP = symbolP->objectP;
    }
    else
    {
        symbolP = addSymbol(compP, nameP, pos, isRoutine?SYM_ROUTINE:SYM_DATA);
        objectP = (storage == STORE_GLOBAL)?findShared(compP, nameP):NULL;
        if( !objectP || objectP->isDefined )
        {
            objectP = newObject(compP, nameP, pos, storage);
        }
        symbolP->objectP = objectP;
    }
    objectP->isRoutine = isRoutine;
    objectP->storage = storage;
    objectP->pos = pos;
    objectP->isDefined = true;
    if( storage == STORE_GLOBAL )
    {
        addGlobal(compP, nameP, pos, objectP, NULL, false);
    }
    return( symbolP );
}

// Gives a segment its size and initial values.
static void
sizeSegment(Compiler *compP, SourcePos pos, Object *objectP, const Attributes *attributesP)
{
    objectP->words = segmentWords(attributesP);
    objectP->isVolatile = attributesP->isVolatile;
    if( objectP->words == 0 )
    {
        if( attributesP->shapeP->structureP->sizeP )
        {
            reportError(compP, pos, "the %s '%s' needs its size", attributesP->shapeP->structureP->nameP,
                objectP->nameP);
        }
        else
        {
            reportError(compP, pos, "the structure '%s' has no size, so '%s' needs REF",
                attributesP->shapeP->structureP->nameP, objectP->nameP);
        }
        objectP->words = 1;
    }
    if( attributesP->hasPreset )
    {
        objectP->initP = attributesP->initP;
    }
    if( attributesP->hasInitial )
    {
        objectP->initP = attributesP->initP;
        if( attributesP->initWords > objectP->words )
        {
            reportError(compP, pos, "'%s' has %d words, and its INITIAL has %d", objectP->nameP, objectP->words,
                attributesP->initWords);
        }
    }
}

// Parses OWN or GLOBAL after the word itself.
static void
parsePermanent(Compiler *compP, Storage storage)
{
const char *nameP;
Symbol *symbolP;
Attributes attributes;
SourcePos pos;

    do
    {
        if( !(nameP = expectName(compP, &pos)) )
        {
            return;
        }
        // The INITIAL can use the name.
        symbolP = defineSymbol(compP, nameP, pos, storage, false);
        parseAttributes(compP, symbolP, &attributes, ALLOW_STRUCTURE | ALLOW_INITIAL | ALLOW_PSECT, true);
        setAttributes(symbolP, &attributes);
        sizeSegment(compP, pos, symbolP->objectP, &attributes);
        placeObject(compP, pos, symbolP->objectP, &attributes, (storage == STORE_OWN)?CLASS_OWN:CLASS_GLOBAL);
        keepData(compP, symbolP->objectP);
    } while( acceptToken(compP, ',') );
}

// Parses LOCAL, STACKLOCAL or REGISTER after the word itself.
static void
parseTemporary(Compiler *compP, Storage storage, NodeList *actionsP)
{
const char *nameP;
Symbol *symbolP;
Attributes attributes;
Node *nodeP;
SourcePos pos;
int number;

    do
    {
        if( !(nameP = expectName(compP, &pos)) )
        {
            return;
        }
        if( !compP->routineP )
        {
            reportError(compP, pos, "'%s' is a local, and those are declared in routines", nameP);
            compP->isRecovering = true;
            return;
        }
        symbolP = addSymbol(compP, nameP, pos, SYM_DATA);
        symbolP->objectP = newLocal(compP, compP->routineP, nameP, pos, storage, 1);
        if( (storage == STORE_REGISTER) && acceptToken(compP, '=') )
        {
            reportError(compP, pos, "'%s' cannot be in a register of its own, the PDP-1 has none to spare", nameP);
            parseNumber(compP, &number);
        }
        parseAttributes(compP, symbolP, &attributes, ALLOW_STRUCTURE | ALLOW_INITIAL, false);
        setAttributes(symbolP, &attributes);
        sizeSegment(compP, pos, symbolP->objectP, &attributes);
        if( attributes.hasInitial || attributes.hasPreset )
        {
            nodeP = newNode(compP, NODE_INITIALIZE, pos);
            nodeP->objectP = symbolP->objectP;
            markNode(nodeP);
            appendNode(actionsP, nodeP);
        }
        if( attributes.stores.firstP )
        {
            *actionsP->lastPP = attributes.stores.firstP;
            actionsP->lastPP = attributes.stores.lastPP;
        }
    } while( acceptToken(compP, ',') );
}

// Parses the names of an EXTERNAL or EXTERNAL ROUTINE.
static void
parseExternal(Compiler *compP, bool isRoutine)
{
const char *nameP;
Symbol *symbolP;
Object *objectP;
Attributes attributes;
SourcePos pos;

    do
    {
        if( !(nameP = expectName(compP, &pos)) )
        {
            return;
        }
        symbolP = addSymbol(compP, nameP, pos, isRoutine?SYM_ROUTINE:SYM_DATA);
        parseAttributes(compP, NULL, &attributes, (isRoutine?ALLOW_ROUTINE:ALLOW_STRUCTURE) | ALLOW_PSECT, true);
        setAttributes(symbolP, &attributes);
        if( !(objectP = findShared(compP, nameP)) )
        {
            objectP = newExternal(compP, nameP, pos);
            objectP->isRoutine = isRoutine;
        }
        else if( objectP->isRoutine != isRoutine )
        {
            reportError(compP, pos, "'%s' is declared as %s on %s", nameP,
                objectP->isRoutine?"a routine":"data", lineText(compP, pos, objectP->pos));
        }
        objectP->isNoValue = objectP->isNoValue || attributes.isNoValue;
        objectP->isVolatile = objectP->isVolatile || attributes.isVolatile;
        if( isRoutine && objectP->isRoutine )
        {
            setLinkage(compP, pos, objectP, routineLinkage(compP, &attributes));
        }
        symbolP->objectP = objectP;
    } while( acceptToken(compP, ',') );
}

// Parses the names of a FORWARD or FORWARD ROUTINE.
static void
parseForward(Compiler *compP, bool isRoutine)
{
const char *nameP;
Symbol *symbolP;
Attributes attributes;
SourcePos pos;

    do
    {
        if( !(nameP = expectName(compP, &pos)) )
        {
            return;
        }
        symbolP = findInScope(compP, nameP);
        if( !symbolP || !symbolP->objectP || (symbolP->objectP->storage != STORE_EXTERNAL) )
        {
            symbolP = addSymbol(compP, nameP, pos, isRoutine?SYM_ROUTINE:SYM_DATA);
            symbolP->objectP = newObject(compP, nameP, pos, STORE_OWN);
            symbolP->objectP->isRoutine = isRoutine;
        }
        parseAttributes(compP, NULL, &attributes, (isRoutine?ALLOW_ROUTINE:ALLOW_STRUCTURE) | ALLOW_PSECT, true);
        setAttributes(symbolP, &attributes);
        symbolP->objectP->isNoValue = attributes.isNoValue;
        symbolP->objectP->psectP = attributes.psectP;
        if( isRoutine )
        {
            setLinkage(compP, pos, symbolP->objectP, routineLinkage(compP, &attributes));
        }
    } while( acceptToken(compP, ',') );
}

// Parses a routine's formals between parentheses, each with its attributes.
static void
parseFormals(Compiler *compP, Routine *routineP)
{
const char *nameP;
Symbol *symbolP;
Attributes attributes;
SourcePos pos;
size_t capacity;
Object **formalsPP;

    capacity = 0;
    formalsPP = NULL;
    if( acceptToken(compP, ')') )
    {
        return;
    }
    do
    {
        if( !(nameP = expectName(compP, &pos)) )
        {
            break;
        }
        symbolP = addSymbol(compP, nameP, pos, SYM_DATA);
        symbolP->objectP = newLocal(compP, routineP, nameP, pos, STORE_FORMAL, 1);
        parseAttributes(compP, NULL, &attributes, ALLOW_STRUCTURE, false);
        setAttributes(symbolP, &attributes);
        if( segmentWords(&attributes) > 1 )
        {
            reportError(compP, pos, "the formal '%s' is one word, so its %s needs REF", nameP,
                attributes.shapeP->structureP->nameP);
        }
        formalsPP = growArray(formalsPP, &capacity, (size_t)routineP->formalCount + 1, sizeof(Object *));
        formalsPP[routineP->formalCount++] = symbolP->objectP;
    } while( acceptToken(compP, ',') );
    if( compP->lexer.token.code == ';' )
    {
        reportError(compP, compP->lexer.token.pos,
            "output formals need a linkage that returns registers, and no routine in BLISS can have one here");
        skipList(compP);
    }
    expectToken(compP, ')');
    routineP->formalsPP = arenaAlloc(&compP->arena, ((size_t)routineP->formalCount + 1) * sizeof(Object *));
    if( formalsPP )
    {
        memcpy(routineP->formalsPP, formalsPP, (size_t)routineP->formalCount * sizeof(Object *));
        free(formalsPP);
    }
}

// Parses one routine from its name to its body.
// Returns false if there is no name.
static bool
parseRoutine(Compiler *compP, Storage storage)
{
const char *nameP;
Routine *routineP;
Routine *outerP;
Loop *loopP;
Symbol *symbolP;
Object *objectP;
Attributes attributes;
SourcePos pos;
bool wasForward;
bool wasNoValue;

    if( !(nameP = expectName(compP, &pos)) )
    {
        return( false );
    }
    symbolP = findInScope(compP, nameP);
    wasForward = symbolP && symbolP->objectP && !symbolP->objectP->isDefined;
    symbolP = defineSymbol(compP, nameP, pos, storage, true);
    objectP = symbolP->objectP;
    wasNoValue = objectP->isNoValue;
    routineP = arenaAlloc(&compP->arena, sizeof(Routine));
    routineP->objectP = objectP;
    routineP->lastLocalPP = &routineP->localsP;
    outerP = compP->routineP;
    loopP = compP->loopP;
    routineP->outerP = outerP;
    compP->routineP = routineP;
    compP->loopP = NULL;
    pushScope(compP);
    if( acceptToken(compP, '(') )
    {
        parseFormals(compP, routineP);
    }
    objectP->formals = routineP->formalCount;
    parseAttributes(compP, NULL, &attributes, ALLOW_ROUTINE | ALLOW_PSECT, true);
    if( wasForward && (wasNoValue != attributes.isNoValue) )
    {
        reportError(compP, pos, "'%s' is %s here, and its earlier declaration says otherwise", nameP,
            attributes.isNoValue?"NOVALUE":"not NOVALUE");
    }
    objectP->isNoValue = attributes.isNoValue;
    setLinkage(compP, pos, objectP, routineLinkage(compP, &attributes));
    checkBody(compP, pos, routineP);
    placeObject(compP, pos, objectP, &attributes, CLASS_CODE);
    expectToken(compP, '=');
    if( !compP->isRecovering )
    {
        routineP->bodyP = parseValue(compP);
        checkEnable(compP, routineP);
        *compP->moduleP->lastRoutinePP = routineP;
        compP->moduleP->lastRoutinePP = &routineP->nextP;
    }
    closeScope(compP);
    compP->routineP = outerP;
    compP->loopP = loopP;
    return( true );
}

// Parses ROUTINE after the word itself.
static void
parseRoutines(Compiler *compP, Storage storage)
{
    while( parseRoutine(compP, storage) && acceptToken(compP, ',') )
    {
    }
}

// Checks that a LITERAL is in the range its attribute gives.
static void
checkRange(Compiler *compP, SourcePos pos, const Node *valueP, const Attributes *attributesP)
{
int limit;
int number;
bool isGood;

    if( attributesP->bits == 0 )
    {
        return;
    }
    number = signedValue(valueP->value);
    if( attributesP->isSigned )
    {
        limit = (1 << (attributesP->bits - 1)) - 1;
        isGood = (number <= limit) && (number >= -limit);
    }
    else
    {
        isGood = (valueP->value <= ((1 << attributesP->bits) - 1));
    }
    if( !isGood )
    {
        reportError(compP, pos, "%d does not fit in %s(%d)", number, attributesP->isSigned?"SIGNED":"UNSIGNED",
            attributesP->bits);
    }
}

// Parses the value of a name that must be a compile-time constant.
static Node *
parseConstant(Compiler *compP, const char *nameP, SourcePos pos)
{
Node *valueP;

    valueP = parseValue(compP);
    if( !isConstant(valueP) )
    {
        if( !compP->isRecovering )
        {
            reportError(compP, pos, "the value of '%s' must be a compile-time constant", nameP);
        }
        valueP = makeConstant(compP, pos, 0);
    }
    return( valueP );
}

// Parses COMPILETIME after the word itself.
static void
parseCompileTimes(Compiler *compP)
{
const char *nameP;
Symbol *symbolP;
Node *valueP;
SourcePos pos;

    do
    {
        if( !(nameP = expectName(compP, &pos)) || !expectToken(compP, '=') )
        {
            return;
        }
        valueP = parseConstant(compP, nameP, pos);
        symbolP = addSymbol(compP, nameP, pos, SYM_LITERAL);
        symbolP->valueP = valueP;
        symbolP->isCompileTime = true;
    } while( acceptToken(compP, ',') );
}

// Parses LITERAL after the word itself.
static void
parseLiterals(Compiler *compP, bool isGlobal)
{
const char *nameP;
Symbol *symbolP;
Node *valueP;
Attributes attributes;
SourcePos pos;

    do
    {
        if( !(nameP = expectName(compP, &pos)) || !expectToken(compP, '=') )
        {
            return;
        }
        valueP = parseConstant(compP, nameP, pos);
        parseAttributes(compP, NULL, &attributes, ALLOW_RANGE, true);
        checkRange(compP, pos, valueP, &attributes);
        symbolP = addSymbol(compP, nameP, pos, SYM_LITERAL);
        symbolP->valueP = valueP;
        if( isGlobal )
        {
            addGlobal(compP, nameP, pos, NULL, valueP, true);
        }
    } while( acceptToken(compP, ',') );
}

// Parses EXTERNAL LITERAL after both words.
static void
parseExternalLiterals(Compiler *compP)
{
const char *nameP;
Symbol *symbolP;
Attributes attributes;
SourcePos pos;

    do
    {
        if( !(nameP = expectName(compP, &pos)) )
        {
            return;
        }
        parseAttributes(compP, NULL, &attributes, ALLOW_RANGE, true);
        symbolP = addSymbol(compP, nameP, pos, SYM_LITERAL);
        symbolP->valueP = newNode(compP, NODE_LINKED, pos);
        symbolP->valueP->textP = nameP;
    } while( acceptToken(compP, ',') );
}

// Parses BIND or BIND ROUTINE after the words themselves.
static void
parseBinds(Compiler *compP, bool isGlobal, NodeList *actionsP)
{
const char *nameP;
Symbol *symbolP;
Object *hiddenP;
Node *valueP;
Attributes attributes;
SourcePos pos;
bool isRoutine;

    isRoutine = acceptToken(compP, KW_ROUTINE);
    do
    {
        if( !(nameP = expectName(compP, &pos)) || !expectToken(compP, '=') )
        {
            return;
        }
        valueP = parseValue(compP);
        parseAttributes(compP, NULL, &attributes, isRoutine?ALLOW_ROUTINE:ALLOW_STRUCTURE, true);
        if( compP->isRecovering )
        {
            return;
        }
        if( !isLinkTime(valueP) && (isGlobal || !compP->routineP) )
        {
            reportError(compP, pos, "the value of '%s' must be a link-time constant %s", nameP,
                isGlobal?"since it is GLOBAL":"outside routines");
            valueP = makeConstant(compP, pos, 0);
        }
        symbolP = addSymbol(compP, nameP, pos, SYM_BIND);
        setAttributes(symbolP, &attributes);
        symbolP->isRoutine = isRoutine;
        symbolP->linkageP = isRoutine?routineLinkage(compP, &attributes):NULL;
        symbolP->valueP = valueP;
        if( isGlobal )
        {
            addGlobal(compP, nameP, pos, NULL, valueP, false);
        }
        else if( !isLinkTime(valueP) && (valueP->kind != NODE_NAME) )
        {
            // The value is computed once, as the block begins.
            hiddenP = newLocal(compP, compP->routineP, nameP, pos, STORE_LOCAL, 1);
            appendNode(actionsP, makeAssign(compP, pos, makeName(compP, pos, hiddenP), valueP));
            symbolP->valueP = makeFetch(compP, pos, makeName(compP, pos, hiddenP));
        }
    } while( acceptToken(compP, ',') );
}

// Parses LABEL after the word itself.
static void
parseLabelNames(Compiler *compP)
{
const char *nameP;
Symbol *symbolP;
SourcePos pos;

    do
    {
        if( !(nameP = expectName(compP, &pos)) )
        {
            return;
        }
        symbolP = addSymbol(compP, nameP, pos, SYM_LABEL);
        symbolP->labelP = arenaAlloc(&compP->arena, sizeof(Label));
        symbolP->labelP->nameP = nameP;
        symbolP->labelP->pos = pos;
        symbolP->labelP->routineP = compP->routineP;
    } while( acceptToken(compP, ',') );
}

// Parses MAP after the word itself.
static void
parseMaps(Compiler *compP)
{
const char *nameP;
Symbol *symbolP;
Symbol *newP;
Attributes attributes;
SourcePos pos;

    do
    {
        symbolP = findTokenSymbol(compP, &compP->lexer.token);
        if( !(nameP = expectName(compP, &pos)) )
        {
            return;
        }
        parseAttributes(compP, NULL, &attributes, ALLOW_STRUCTURE, true);
        if( !symbolP || ((symbolP->kind != SYM_DATA) && ((symbolP->kind != SYM_BIND) || symbolP->isRoutine)) )
        {
            reportError(compP, pos, "MAP needs the name of data, and '%s' is not one", nameP);
            continue;
        }
        newP = symbolP;
        if( symbolP != findInScope(compP, nameP) )
        {
            newP = addSymbol(compP, nameP, pos, symbolP->kind);
            newP->objectP = symbolP->objectP;
            newP->valueP = symbolP->valueP;
        }
        setAttributes(newP, &attributes);
    } while( acceptToken(compP, ',') );
}

// Parses UNDECLARE after the word itself.
static void
parseUndeclares(Compiler *compP)
{
const char *nameP;
SourcePos pos;

    do
    {
        if( !(nameP = expectName(compP, &pos)) )
        {
            return;
        }
        if( !findSymbol(compP, nameP) )
        {
            reportError(compP, pos, "'%s' is not declared", nameP);
        }
        else
        {
            undeclareSymbol(compP, nameP, pos);
        }
    } while( acceptToken(compP, ',') );
}

// Parses REQUIRE and LIBRARY, and makes the file the source of the lexemes after the semicolon.
static void
parseRequire(Compiler *compP)
{
Token token;

    lexAdvance(compP);
    token = compP->lexer.token;
    if( !expectToken(compP, LEX_STRING) )
    {
        return;
    }
    if( compP->lexer.token.code != ';' )
    {
        syntaxError(compP, "';'");
        return;
    }
    lexRequire(compP, token.pos, token.textP);
}

// Returns the plain switches that are on by default.
unsigned
defaultSwitches(void)
{
unsigned switches;
size_t i;

    switches = 0;
    for( i = 0; i < (sizeof(gPlainSwitches) / sizeof(gPlainSwitches[0])); i++ )
    {
        switches |= gPlainSwitches[i].isOn?(1u << i):0;
    }
    return( switches );
}

// Turns on the switch DIRECT for every module that does not set it.
void
startDirect(Compiler *compP)
{
    compP->scopeP->switches |= 1u << DIRECT_SWITCH;
}

// Returns true if the switch DIRECT is on here.
bool
isDirectHere(const Compiler *compP)
{
    return( ((compP->scopeP->switches >> DIRECT_SWITCH) & 1) != 0 );
}

// Returns the number of a plain switch, or -1 if the name is not one.
// Stores whether the name turns the switch on.
static int
plainSwitch(const char *nameP, bool *isOnP)
{
size_t i;

    *isOnP = strncmp(nameP, "NO", 2) != 0;
    nameP += *isOnP?0:2;
    for( i = 0; i < (sizeof(gPlainSwitches) / sizeof(gPlainSwitches[0])); i++ )
    {
        if( !strcmp(nameP, gPlainSwitches[i].nameP) )
        {
            return( (int)i );
        }
    }
    return( -1 );
}

// Stores whether a plain switch is set here as its name says, with or without NO.
// Returns false if the name is not one.
bool
findSwitch(const Compiler *compP, const char *nameP, bool *isSetP)
{
int number;
bool isOn;

    number = plainSwitch(nameP, &isOn);
    *isSetP = (number >= 0) && (((compP->scopeP->switches >> number) & 1) == (isOn?1u:0u));
    return( number >= 0 );
}

// Returns true if a name is in a list of names.
static bool
isInList(const char *nameP, const char *const *listPP, size_t count)
{
size_t i;

    for( i = 0; i < count; i++ )
    {
        if( !strcmp(nameP, listPP[i]) )
        {
            return( true );
        }
    }
    return( false );
}

// Skips a switch's value, one lexeme after an equals sign or a list in parentheses.
static void
skipValue(Compiler *compP)
{
int depth;

    if( acceptToken(compP, '=') )
    {
        lexAdvance(compP);
        return;
    }
    depth = 0;
    while( (compP->lexer.token.code != LEX_END) && (depth || (compP->lexer.token.code == '(')) )
    {
        depth += (compP->lexer.token.code == '(') - (compP->lexer.token.code == ')');
        lexAdvance(compP);
        if( depth == 0 )
        {
            break;
        }
    }
}

// Parses the STRUCTURE switch, which gives the innermost scope its default structure or none.
static void
parseDefaultStructure(Compiler *compP)
{
Shape *shapeP;

    lexAdvance(compP);
    if( !expectToken(compP, '(') )
    {
        return;
    }
    compP->scopeP->setsDefault = true;
    compP->scopeP->defaultP = NULL;
    if( compP->lexer.token.code != ')' )
    {
        shapeP = arenaAlloc(&compP->arena, sizeof(Shape));
        parseShape(compP, shapeP);
        compP->scopeP->defaultP = shapeP->structureP?shapeP:NULL;
    }
    expectToken(compP, ')');
}

// Parses the name in a LINKAGE switch, which is the linkage of the routines that name none.
static void
parseDefaultLinkage(Compiler *compP)
{
const char *nameP;
const Symbol *symbolP;
SourcePos pos;

    lexAdvance(compP);
    if( !expectToken(compP, '(') )
    {
        return;
    }
    if( acceptToken(compP, ')') )
    {
        compP->scopeP->linkageP = compP->predeclaredP->linkageP;
        return;
    }
    symbolP = findTokenSymbol(compP, &compP->lexer.token);
    if( (nameP = expectName(compP, &pos)) )
    {
        if( !symbolP || (symbolP->kind != SYM_LINKAGE) )
        {
            reportError(compP, pos, "'%s' is not a linkage", nameP);
        }
        else if( (symbolP->linkageP->type != LINKAGE_PLAIN) && (symbolP->linkageP->type != LINKAGE_BLOCK) )
        {
            reportError(compP, pos, "'%s' cannot be the linkage of every routine", nameP);
        }
        else
        {
            compP->scopeP->linkageP = symbolP->linkageP;
        }
    }
    expectToken(compP, ')');
}

// Parses the languages in a LANGUAGE switch, of which only COMMON changes something here.
static void
parseLanguages(Compiler *compP)
{
const char *nameP;
SourcePos pos;

    lexAdvance(compP);
    if( !expectToken(compP, '(') )
    {
        return;
    }
    compP->scopeP->isCommon = false;
    do
    {
        if( !(nameP = expectName(compP, &pos)) )
        {
            return;
        }
        compP->scopeP->isCommon = compP->scopeP->isCommon || !strcmp(nameP, "COMMON");
    } while( acceptToken(compP, ',') );
    expectToken(compP, ')');
}

// Parses the C1 switch, whose string is a pragma for the module's C file.
static void
parsePragma(Compiler *compP)
{
Pragma **nextPP;
Token token;

    lexAdvance(compP);
    if( !expectToken(compP, '(') )
    {
        return;
    }
    token = compP->lexer.token;
    if( expectToken(compP, LEX_STRING) )
    {
        for( nextPP = &compP->moduleP->pragmasP; *nextPP; nextPP = &(*nextPP)->nextP )
        {
        }
        *nextPP = arenaAlloc(&compP->arena, sizeof(Pragma));
        (*nextPP)->textP = token.textP;
    }
    expectToken(compP, ')');
}

// Parses the switches of a module's head or of SWITCHES.
void
parseSwitches(Compiler *compP)
{
const char *nameP;
int number;
bool isOn;

    do
    {
        nameP = compP->lexer.token.nameP;
        if( compP->lexer.token.code == KW_LINKAGE )
        {
            parseDefaultLinkage(compP);
        }
        else if( compP->lexer.token.code == KW_STRUCTURE )
        {
            parseDefaultStructure(compP);
        }
        else if( !nameP )
        {
            syntaxError(compP, "a switch");
            return;
        }
        else if( (number = plainSwitch(nameP, &isOn)) >= 0 )
        {
            compP->scopeP->switches &= ~(1u << number);
            isOn = isOn && ((number != DIRECT_SWITCH) || !compP->isNeverDirect);
            compP->scopeP->switches |= isOn?(1u << number):0;
            lexAdvance(compP);
        }
        else if( isInList(nameP, gValueSwitches, sizeof(gValueSwitches) / sizeof(gValueSwitches[0])) )
        {
            lexAdvance(compP);
            skipValue(compP);
        }
        else if( !strcmp(nameP, "C1") )
        {
            parsePragma(compP);
        }
        else if( !strcmp(nameP, "LANGUAGE") )
        {
            parseLanguages(compP);
        }
        else if( !strcmp(nameP, "MAIN") )
        {
            lexAdvance(compP);
            if( expectToken(compP, '=') )
            {
                compP->moduleP->mainNameP = expectName(compP, &compP->moduleP->mainPos);
            }
        }
        else
        {
            reportError(compP, compP->lexer.token.pos, "'%s' is not a switch", nameP);
            compP->isRecovering = true;
            return;
        }
    } while( acceptToken(compP, ',') );
}

// Reports a REGISTER declaration that is GLOBAL or EXTERNAL.
static void
refuseRegister(Compiler *compP)
{
    reportError(compP, compP->lexer.token.pos,
        "a REGISTER cannot be GLOBAL or EXTERNAL in BLISS-18, since AC and IO cannot hold a variable");
    compP->isRecovering = true;
    lexAdvance(compP);
}

// Parses what is after GLOBAL.
static void
parseGlobal(Compiler *compP, NodeList *actionsP)
{
    switch( compP->lexer.token.code )
    {
    case KW_ROUTINE:
        lexAdvance(compP);
        parseRoutines(compP, STORE_GLOBAL);
        break;
    case KW_LITERAL:
        lexAdvance(compP);
        parseLiterals(compP, true);
        break;
    case KW_BIND:
        lexAdvance(compP);
        parseBinds(compP, true, actionsP);
        break;
    case KW_REGISTER:
        refuseRegister(compP);
        break;
    default:
        parsePermanent(compP, STORE_GLOBAL);
        break;
    }
}

// Parses what is after EXTERNAL.
static void
parseExternals(Compiler *compP)
{
    if( acceptToken(compP, KW_LITERAL) )
    {
        parseExternalLiterals(compP);
    }
    else if( compP->lexer.token.code == KW_REGISTER )
    {
        refuseRegister(compP);
    }
    else
    {
        parseExternal(compP, acceptToken(compP, KW_ROUTINE));
    }
}

// Returns true if a structure's body can have a declaration that begins with this word.
static bool
isInBody(int code)
{
    return( (code == KW_LOCAL) || (code == KW_STACKLOCAL) || (code == KW_REGISTER) || (code == KW_EXTERNAL)
        || (code == KW_LITERAL) );
}

// Parses a declaration with its semicolon.
// What it does at run time is added to the actions of its block.
void
parseDeclaration(Compiler *compP, NodeList *actionsP)
{
SourcePos pos;
int code;

    pos = compP->lexer.token.pos;
    code = compP->lexer.token.code;
    if( compP->expansionP && !isInBody(code) )
    {
        reportError(compP, compP->lexer.token.pos, "'%s' cannot be declared in the body of a structure",
            compP->lexer.token.nameP);
        compP->isRecovering = true;
        code = LEX_END;
    }
    else if( (code != KW_REQUIRE) && (code != KW_LIBRARY) )
    {
        lexAdvance(compP);
    }
    switch( code )
    {
    case LEX_END:
        break;
    case KW_STRUCTURE:
        parseStructures(compP);
        break;
    case KW_FIELD:
        parseFields(compP);
        break;
    case KW_OWN:
        parsePermanent(compP, STORE_OWN);
        break;
    case KW_GLOBAL:
        parseGlobal(compP, actionsP);
        break;
    case KW_EXTERNAL:
        parseExternals(compP);
        break;
    case KW_FORWARD:
        parseForward(compP, acceptToken(compP, KW_ROUTINE));
        break;
    case KW_LOCAL:
    case KW_STACKLOCAL:
        parseTemporary(compP, STORE_LOCAL, actionsP);
        break;
    case KW_REGISTER:
        parseTemporary(compP, STORE_REGISTER, actionsP);
        break;
    case KW_ROUTINE:
        parseRoutines(compP, STORE_OWN);
        break;
    case KW_LITERAL:
        parseLiterals(compP, false);
        break;
    case KW_BIND:
        parseBinds(compP, false, actionsP);
        break;
    case KW_LABEL:
        parseLabelNames(compP);
        break;
    case KW_MAP:
        parseMaps(compP);
        break;
    case KW_UNDECLARE:
        parseUndeclares(compP);
        break;
    case KW_REQUIRE:
    case KW_LIBRARY:
        parseRequire(compP);
        break;
    case KW_SWITCHES:
        parseSwitches(compP);
        break;
    case KW_COMPILETIME:
        parseCompileTimes(compP);
        break;
    case KW_LINKAGE:
        parseLinkages(compP);
        break;
    case KW_BUILTIN:
        parseBuiltins(compP);
        break;
    case KW_PSECT:
        parsePsects(compP);
        break;
    case KW_ENABLE:
        parseEnable(compP, pos, actionsP);
        break;
    case KW_MACRO:
    case KW_KEYWORDMACRO:
        parseMacros(compP, code == KW_KEYWORDMACRO);
        break;
    default:
        break;
    }
    if( compP->isRecovering || (compP->lexer.token.code != ';') )
    {
        syntaxError(compP, "';' after the declaration");
        recover(compP);
    }
    acceptToken(compP, ';');
}
