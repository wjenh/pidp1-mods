// check.c - c1's semantic checks, called from the grammar's actions.
// Declarations are entered into the scopes as they are read.
// Expressions come back typed, with every implicit conversion as an N_CONV
// node and every constant part folded by targetarith.c in the target's
// arithmetic.
//
// An expression that has failed a check is replaced by an error node, an
// int constant of the private type gErrTypeP.
// Every check passes an error node through silently, so one mistake gives
// one message rather than a cascade.
//
// The context kept while reading is the stack of declaration specifiers
// that grammar.y describes, the function being defined, its labels, the
// enclosing loops and switches, the structs and enums being defined, and
// the "pending" list of tag definitions and enumeration constants.
// The next declaration or statement takes the pending list, so the tree
// keeps them in source order.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "fiodec.h"
#include "gen.h"
#include "placed.h"
#include "t340lit.h"

#define MAX_SPEC_DEPTH 256
#define MAX_NEST 128
#define MAX_ARGS 256

typedef struct SwitchCase
{
    long long value;
    struct SwitchCase *nextP;
} SwitchCase;

typedef struct SwitchCtx
{
    Type *typeP;
    SwitchCase *casesP;
    int hasDefault;
    struct SwitchCtx *outerP;
} SwitchCtx;

typedef struct Label
{
    const char *nameP;
    int defined;
    int used;
    SrcLoc useLoc;
    struct Label *nextP;
} Label;

static DeclSpec *gSpecStack[MAX_SPEC_DEPTH];
static int gSpecDepth = 0;

static Tag *gTagStack[MAX_NEST];
static int gTagSpecDepth[MAX_NEST];
static long long gEnumNext[MAX_NEST];
static int gTagDepth = 0;

static char gBlockOwnsScope[MAX_NEST * 4];
static int gBlockDepth = 0;

static Node *gPendingP = NULL;
static int gComplitCount = 0;       // the file's static compound literals

// #pragma complement(bits), found by the scan of the program's files before
// any is checked, so a pragma in a later file also reaches the earlier ones.
static int gComplementBits = 0;
// Set while one of the program's files is checked.
// The library's and the packages' files keep C's conversion and give no
// warning for it.
static int gProgramFile = 0;
static Type *gErrTypeP = NULL;
static int gTypesReady = 0;

static Symbol *gFuncP = NULL;
static int gFuncInlineExt = 0;
static Type *gFuncTypeP = NULL;
static ParamList *gFuncParamsP = NULL;
static Node *gFuncPendingP = NULL;
static int gBodyNext = 0;
static int gOldParams = 0;
static int gLoopDepth = 0;
static int gBreakDepth = 0;
static SwitchCtx *gSwitchP = NULL;
static Label *gLabelsP = NULL;
static SrcLoc gCloseLoc;            // the last compound statement's '}'
static struct SetjmpUse *gSetjmpsP = NULL;  // setjmp's names in the function

int gCheckNoImplicitWarnings = 0;
int gCheckNoLocalWarnings = 0;
int gCheckRotateReversed = 0;
int gCheckRotateIdiom = 1;
int gCheckMainParams = -1;

static Node *convAssign(Node *nP, Type *toP, SrcLoc loc, const char *contextP);
static void setjmpAllowTest(Node *condP);
static void setjmpAllowStmt(Node *exprP);
static void setjmpRefuseRest(void);
static void dtNoteTag(const char *nameP, Type *typeP, int typedefName);

// Empties every per-file state for the next translation unit.
void
checkReset(void)
{
    if( !gTypesReady )
    {
        typeInit();
        gErrTypeP = treeAlloc(sizeof(Type));
        gErrTypeP->kind = TY_INT;
        gErrTypeP->arrayLen = -1;
        gErrTypeP->unqualP = gErrTypeP;
        gTypesReady = 1;
    }
    symReset();
    gSpecDepth = 0;
    gTagDepth = 0;
    gBlockDepth = 0;
    gPendingP = NULL;
    gComplitCount = 0;
    gFuncP = NULL;
    gFuncInlineExt = 0;
    gFuncTypeP = NULL;
    gFuncParamsP = NULL;
    gFuncPendingP = NULL;
    gBodyNext = 0;
    gOldParams = 0;
    gLoopDepth = 0;
    gBreakDepth = 0;
    gSwitchP = NULL;
    gLabelsP = NULL;
    gSetjmpsP = NULL;
}

// Returns the pending tag definitions and enumeration constants, followed
// by itemsP, and empties the pending list.
Node *
checkTakePending(Node *itemsP)
{
Node *listP;

    listP = treeAppend(gPendingP, itemsP);
    gPendingP = NULL;
    return listP;
}

// Adds a node to the pending list.
static void
checkAddPending(Node *nP)
{
    gPendingP = treeAppend(gPendingP, nP);
}

// Returns an error node, which carries no value and silences the checks it
// reaches.
static Node *
errNode(SrcLoc loc)
{
Node *nP;

    nP = treeConst(loc, gErrTypeP, 0);
    nP->nameP = "error";
    return nP;
}

// Returns nonzero for an error node.
static int
isErr(Node *nP)
{
    return ( !nP || (nP->typeP == gErrTypeP) );
}

// Returns the name gcc gives an operator in "invalid operands" messages.
static const char *
opSpelling(NodeKind kind)
{
    switch( kind )
    {
    case N_MUL:
        return "*";
    case N_DIV:
        return "/";
    case N_MOD:
        return "%";
    case N_ADD:
        return "+";
    case N_SUB:
        return "-";
    case N_SHL:
        return "<<";
    case N_SHR:
        return ">>";
    case N_LT:
        return "<";
    case N_GT:
        return ">";
    case N_LE:
        return "<=";
    case N_GE:
        return ">=";
    case N_EQ:
        return "==";
    case N_NE:
        return "!=";
    case N_BAND:
        return "&";
    case N_BXOR:
        return "^";
    case N_BOR:
        return "|";
    case N_LAND:
        return "&&";
    case N_LOR:
        return "||";
    default:
        return "?";
    }
}

// Declaration specifiers

// Returns a new, empty specifier record at loc.
static DeclSpec *
specNew(SrcLoc loc)
{
DeclSpec *sP;

    sP = treeAlloc(sizeof(DeclSpec));
    sP->loc = loc;
    return sP;
}

// Returns the specifier record of a storage-class specifier.
DeclSpec *
specStorage(int storage, SrcLoc loc)
{
DeclSpec *sP;

    sP = specNew(loc);
    sP->storage = storage;
    sP->storageLoc = loc;
    return sP;
}

// Returns the specifier record of a type qualifier.
DeclSpec *
specQual(int qual, SrcLoc loc)
{
DeclSpec *sP;

    sP = specNew(loc);
    sP->quals = qual;
    return sP;
}

// Returns the specifier record of the function specifier inline.
// inline is a hint, on a function only, that keeps no code from being
// written.
DeclSpec *
specInline(SrcLoc loc)
{
DeclSpec *sP;

    sP = specNew(loc);
    sP->isInline = 1;
    sP->inlineLoc = loc;
    return sP;
}

// Returns the specifier record of a type-specifier keyword.
DeclSpec *
specWord(int word, SrcLoc loc)
{
DeclSpec *sP;

    sP = specNew(loc);
    sP->words = word;
    if( word == TW_LONG )
    {
        sP->longCount = 1;
    }
    return sP;
}

// Returns the specifier record of a struct, union or enum type.
DeclSpec *
specNamed(Type *typeP, SrcLoc loc)
{
DeclSpec *sP;

    sP = specNew(loc);
    sP->namedP = typeP;
    return sP;
}

// Returns the specifier record of a typedef name, which the lexer has seen
// to be one.
DeclSpec *
specTypedefName(const char *nameP, SrcLoc loc)
{
Symbol *symP;

    symP = symLookup(nameP);
    if( !symP || (symP->kind != SYM_TYPEDEF) )
    {
        return specNamed(typeBasic(TY_INT), loc);
    }
    return specNamed(symP->typeP, loc);
}

// Returns the keyword text of a single TW_ bit, for messages.
static const char *
specWordText(int word)
{
    switch( word )
    {
    case TW_VOID:
        return "void";
    case TW_CHAR:
        return "char";
    case TW_SHORT:
        return "short";
    case TW_INT:
        return "int";
    case TW_LONG:
        return "long";
    case TW_SIGNED:
        return "signed";
    case TW_UNSIGNED:
        return "unsigned";
    case TW_WORD:
        return "__word";
    case TW_FLOAT:
        return "float";
    case TW_DOUBLE:
        return "double";
    case TW_BOOL:
        return "_Bool";
    default:
        return "?";
    }
}

// Folds the specifiers of bP into aP, reporting the combinations C forbids.
DeclSpec *
specMerge(DeclSpec *aP, DeclSpec *bP)
{
int dup;

    if( bP->storage )
    {
        if( aP->storage )
        {
            diagError(bP->storageLoc, "multiple storage classes in declaration specifiers");
        }
        else
        {
            aP->storage = bP->storage;
            aP->storageLoc = bP->storageLoc;
        }
    }
    aP->quals = (aP->quals | bP->quals);
    // A repeated inline counts once, as a repeated qualifier does.
    if( bP->isInline && !aP->isInline )
    {
        aP->isInline = 1;
        aP->inlineLoc = bP->inlineLoc;
    }
    if( bP->words )
    {
        dup = ((aP->words & bP->words) & ~TW_LONG);
        if( dup )
        {
            diagError(bP->loc, "duplicate '%s'", specWordText(dup));
        }
        if( aP->namedP )
        {
            diagError(bP->loc, "two or more data types in declaration specifiers");
        }
        aP->words = (aP->words | bP->words);
        aP->longCount = (aP->longCount + bP->longCount);
    }
    if( bP->namedP )
    {
        if( aP->namedP || aP->words )
        {
            diagError(bP->loc, "two or more data types in declaration specifiers");
        }
        else
        {
            aP->namedP = bP->namedP;
        }
    }
    if( bP->tagRefP )
    {
        aP->tagRefP = bP->tagRefP;
        aP->tagRefOuter = bP->tagRefOuter;
    }
    if( bP->tagDefined )
    {
        aP->tagDefined = 1;
    }
    return aP;
}

// Returns the basic type named by the keyword set of a specifier record.
static Type *
specBasicType(DeclSpec *sP)
{
int words;
int sign;
int size;

    words = sP->words;
    if( words & (TW_FLOAT | TW_DOUBLE) )
    {
        // float, double and long double take no other specifier.
        if( (words & TW_FLOAT) && (words & TW_DOUBLE) )
        {
            diagError(sP->loc, "two or more data types in declaration specifiers");
        }
        if( words & ~(TW_FLOAT | TW_DOUBLE | TW_LONG) )
        {
            diagError(sP->loc, "two or more data types in declaration specifiers");
        }
        if( words & TW_FLOAT )
        {
            if( words & TW_LONG )
            {
                diagError(sP->loc, "both 'long' and 'float' in declaration specifiers");
            }
            return typeBasic(TY_FLOAT);
        }
        if( sP->longCount > 1 )
        {
            diagError(sP->loc, "'long long double' is invalid");
        }
        return typeBasic((words & TW_LONG)?TY_LDOUBLE:TY_DOUBLE);
    }
    if( (words & TW_SIGNED) && (words & TW_UNSIGNED) )
    {
        diagError(sP->loc, "both 'signed' and 'unsigned' in declaration specifiers");
        words = (words & ~TW_SIGNED);
    }
    if( (words & TW_SHORT) && (words & TW_LONG) )
    {
        diagError(sP->loc, "both 'long' and 'short' in declaration specifiers");
        words = (words & ~TW_SHORT);
    }
    if( sP->longCount > 1 )
    {
        diagError(sP->loc, "'long long' is not supported");
    }
    if( words & TW_VOID )
    {
        if( words != TW_VOID )
        {
            diagError(sP->loc, "two or more data types in declaration specifiers");
        }
        return typeBasic(TY_VOID);
    }
    if( words & TW_WORD )
    {
        if( words != TW_WORD )
        {
            diagError(sP->loc, "'__word' cannot be combined with other type specifiers");
        }
        return typeBasic(TY_WORD);
    }
    if( words & TW_BOOL )
    {
        if( words != TW_BOOL )
        {
            diagError(sP->loc, "'_Bool' cannot be combined with other type specifiers");
        }
        return typeBasic(TY_BOOL);
    }
    sign = 0;
    if( words & TW_SIGNED )
    {
        sign = 1;
    }
    if( words & TW_UNSIGNED )
    {
        sign = 2;
    }
    if( words & TW_CHAR )
    {
        if( words & (TW_SHORT | TW_LONG | TW_INT) )
        {
            diagError(sP->loc, "two or more data types in declaration specifiers");
        }
        if( sign == 1 )
        {
            return typeBasic(TY_SCHAR);
        }
        if( sign == 2 )
        {
            return typeBasic(TY_UCHAR);
        }
        return typeBasic(TY_CHAR);
    }
    size = 0;
    if( words & TW_SHORT )
    {
        size = 1;
    }
    if( words & TW_LONG )
    {
        size = 2;
    }
    if( size == 1 )
    {
        return typeBasic((sign == 2)?TY_USHORT:TY_SHORT);
    }
    if( size == 2 )
    {
        return typeBasic((sign == 2)?TY_ULONG:TY_LONG);
    }
    // Plain int, signed, unsigned, and no type at all, C89's implicit int.
    return typeBasic((sign == 2)?TY_UINT:TY_INT);
}

// Returns nonzero when a declaration's specifiers name no type, NULL
// standing for no specifiers at all.
// Notes:
// - That is C89's implicit int, which C99 6.7.2p2 requires a diagnostic for.
// - The declaration is still taken as int, so C89 sources compile.
static int
specImplicitInt(const DeclSpec *specP)
{
    return ( !specP || ((specP->words == 0) && !specP->namedP) );
}

// Returns nonzero when restrict may qualify the type, a pointer to an object
// or incomplete type, or an array of them, since an array's qualifiers are
// its elements' (C99 6.7.3p2).
static int
restrictAllowed(Type *typeP)
{
    while( typeP->kind == TY_ARRAY )
    {
        typeP = typeP->baseP;
    }
    return typeIsObjectPointer(typeP);
}

// Resolves the record's type and pushes it, so the declarators that follow
// can reach it with specTop.
DeclSpec *
specPush(DeclSpec *sP)
{
Type *baseP;

    if( sP->namedP )
    {
        baseP = sP->namedP;
    }
    else
    {
        baseP = specBasicType(sP);
    }
    if( (sP->quals & Q_RESTRICT) && !restrictAllowed(baseP) )
    {
        diagError(sP->loc, "invalid use of 'restrict'");
        sP->quals = (sP->quals & ~Q_RESTRICT);
    }
    sP->typeP = typeQualified(baseP, sP->quals);
    if( gSpecDepth >= MAX_SPEC_DEPTH )
    {
        diagFatal("declarations nested too deeply");
    }
    gSpecStack[gSpecDepth] = sP;
    gSpecDepth++;
    return sP;
}

// Returns the specifiers of the innermost declaration being read.
DeclSpec *
specTop(void)
{
    if( gSpecDepth == 0 )
    {
        return NULL;
    }
    return gSpecStack[gSpecDepth - 1];
}

// Drops the innermost declaration's specifiers.
void
specPop(void)
{
    if( gSpecDepth > 0 )
    {
        gSpecDepth--;
    }
}

// Drops every pushed specifier record, at a point where none can be live,
// between external declarations and after a syntax error.
void
specClear(void)
{
    gSpecDepth = 0;
}

// Declarators

// Returns a declarator naming nameP, with no derivations yet.
Declarator *
declNamed(const char *nameP, SrcLoc loc)
{
Declarator *dP;

    dP = treeAlloc(sizeof(Declarator));
    dP->nameP = nameP;
    dP->loc = loc;
    return dP;
}

// Returns a declarator with no name, for a type name or an unnamed
// parameter.
Declarator *
declAbstract(SrcLoc loc)
{
    return declNamed(NULL, loc);
}

// Adds a derivation at the outer end of the declarator's list.
static Declarator *
declAppend(Declarator *dP, Derive *derP)
{
Derive *lastP;

    if( !dP->firstP )
    {
        dP->firstP = derP;
        return dP;
    }
    for( lastP = dP->firstP; lastP->nextP; lastP = lastP->nextP )
    {
    }
    lastP->nextP = derP;
    return dP;
}

// Returns a new derivation of the kind.
static Derive *
deriveNew(DeriveKind kind, SrcLoc loc)
{
Derive *derP;

    derP = treeAlloc(sizeof(Derive));
    derP->kind = kind;
    derP->loc = loc;
    derP->arrayLen = -1;
    return derP;
}

// Returns the declarator with an array derivation.
// sizeP is the size expression or NULL.
Declarator *
declAddArray(Declarator *dP, Node *sizeP, SrcLoc loc)
{
Derive *derP;
long long value;

    derP = deriveNew(D_ARRAY, loc);
    if( sizeP )
    {
        if( !exprIntConstant(sizeP, &value) )
        {
            diagError(loc, "size of array is not an integer constant expression");
            value = 1;
        }
        else if( value < 0 )
        {
            diagError(loc, "size of array is negative");
            value = 1;
        }
        else if( value == 0 )
        {
            diagError(loc, "size of array is zero");
            value = 1;
        }
        else if( value > 0377777 )
        {
            // 0400000 chars is the whole of a 64K-word memory.
            diagError(loc, "size of array is too large");
            value = 1;
        }
        derP->arrayLen = (long)value;
    }
    return declAppend(dP, derP);
}

// Returns the declarator with a function derivation.
Declarator *
declAddFunction(Declarator *dP, ParamList *paramsP, SrcLoc loc)
{
Derive *derP;

    derP = deriveNew(D_FUNCTION, loc);
    derP->paramsP = paramsP;
    return declAppend(dP, derP);
}

// Returns the declarator with a list of pointer derivations at its outer
// end.
Declarator *
declAddPointers(Declarator *dP, Derive *pointersP)
{
    return declAppend(dP, pointersP);
}

// Returns a pointer derivation added outside the list innerP.
// In "* const * p" the first '*' read is the outermost, so it goes last.
Derive *
derivePointer(int quals, Derive *innerP, SrcLoc loc)
{
Derive *derP;
Derive *lastP;

    derP = deriveNew(D_POINTER, loc);
    derP->quals = quals;
    if( !innerP )
    {
        return derP;
    }
    for( lastP = innerP; lastP->nextP; lastP = lastP->nextP )
    {
    }
    lastP->nextP = derP;
    return innerP;
}

// Returns the type a declarator gives to base type baseP, its derivations
// applied from the outermost in.
static Type *
buildType(Type *baseP, Declarator *dP)
{
Derive *stack[MAX_NEST];
Derive *derP;
int count;
int i;
Type *typeP;
const char *nameP;

    count = 0;
    for( derP = dP?dP->firstP:NULL; derP; derP = derP->nextP )
    {
        if( count >= MAX_NEST )
        {
            diagFatal("declarator nested too deeply");
        }
        stack[count] = derP;
        count++;
    }
    nameP = ( dP && dP->nameP )?dP->nameP:"type name";
    typeP = baseP;
    for( i = (count - 1); i >= 0; i-- )
    {
        derP = stack[i];
        switch( derP->kind )
        {
        case D_POINTER:
            if( (derP->quals & Q_RESTRICT) && (typeP->kind == TY_FUNCTION) )
            {
                diagError(derP->loc, "invalid use of 'restrict'");
                derP->quals = (derP->quals & ~Q_RESTRICT);
            }
            typeP = typeQualified(typePointer(typeP), derP->quals);
            break;
        case D_ARRAY:
            if( typeP->kind == TY_FUNCTION )
            {
                diagError(derP->loc, "declaration of '%s' as array of functions", nameP);
                typeP = typeBasic(TY_INT);
            }
            else if( typeP->kind == TY_VOID )
            {
                diagError(derP->loc, "declaration of '%s' as array of voids", nameP);
                typeP = typeBasic(TY_INT);
            }
            else if( !typeIsComplete(typeP) )
            {
                diagError(derP->loc, "array type has incomplete element type '%s'", typeName(typeP));
                typeP = typeBasic(TY_INT);
            }
            typeP = typeArray(typeP, derP->arrayLen);
            break;
        case D_FUNCTION:
            if( typeP->kind == TY_FUNCTION )
            {
                diagError(derP->loc, "'%s' declared as function returning a function", nameP);
                typeP = typeBasic(TY_INT);
            }
            else if( typeP->kind == TY_ARRAY )
            {
                diagError(derP->loc, "'%s' declared as function returning an array", nameP);
                typeP = typeBasic(TY_INT);
            }
            typeP = typeFunction(typeP, derP->paramsP->firstP, derP->paramsP->isPrototype, derP->paramsP->isVariadic);
            break;
        }
    }
    return typeP;
}

// Returns the type of a type name, a cast's or sizeof's.
Type *
typeFromName(DeclSpec *specP, Declarator *dP)
{
    return buildType(specP->typeP, dP);
}

// Returns a parameter's type after C's adjustments.
// An array becomes a pointer to its element, a function a pointer to it.
static Type *
paramAdjust(Type *typeP)
{
    if( typeP->kind == TY_ARRAY )
    {
        return typeQualified(typePointer(typeP->baseP), 0);
    }
    if( typeP->kind == TY_FUNCTION )
    {
        return typePointer(typeP);
    }
    return typeP;
}

// Returns one parameter of a prototype.
Param *
paramDeclare(DeclSpec *specP, Declarator *dP, SrcLoc loc)
{
Param *pP;

    pP = treeAlloc(sizeof(Param));
    pP->loc = loc;
    pP->nameP = dP?dP->nameP:NULL;
    // Only a named parameter can lack a type, as in "register x".
    if( specImplicitInt(specP) && pP->nameP && !gCheckNoImplicitWarnings )
    {
        diagWarning(loc, "type defaults to 'int' in declaration of '%s'", pP->nameP);
    }
    pP->typeP = paramAdjust(buildType(specP->typeP, dP));
    if( (specP->storage != SC_NONE) && (specP->storage != SC_REGISTER) )
    {
        diagError(specP->storageLoc, "storage class specified for parameter '%s'", pP->nameP?pP->nameP:"unnamed");
    }
    if( specP->isInline )
    {
        diagError(specP->inlineLoc, "parameter '%s' declared 'inline'", pP->nameP?pP->nameP:"unnamed");
    }
    pP->storage = (specP->storage == SC_REGISTER)?SC_REGISTER:SC_NONE;
    return pP;
}

// Returns one name of an old-style identifier list.
// Its type comes later.
Param *
paramIdentifier(const char *nameP, SrcLoc loc)
{
Param *pP;

    pP = treeAlloc(sizeof(Param));
    pP->nameP = nameP;
    pP->loc = loc;
    return pP;
}

// Returns the parameter list with pP added at its end.
Param *
paramAppend(Param *listP, Param *pP)
{
Param *lastP;

    if( !listP )
    {
        return pP;
    }
    for( lastP = listP; lastP->nextP; lastP = lastP->nextP )
    {
    }
    lastP->nextP = pP;
    return listP;
}

// Returns a parameter list.
// "(void)" is the empty prototype.
// void anywhere else, or a name used twice, is reported.
ParamList *
paramsNew(Param *firstP, int isVariadic, int isPrototype)
{
ParamList *listP;
Param *pP;
Param *qP;

    if( isPrototype && firstP && !firstP->nextP && (firstP->typeP->kind == TY_VOID) && !firstP->nameP && (firstP->typeP->quals == 0) )
    {
        firstP = NULL;
    }
    for( pP = firstP; pP; pP = pP->nextP )
    {
        if( pP->typeP && (pP->typeP->kind == TY_VOID) )
        {
            diagError(pP->loc, "'void' must be the only parameter");
            pP->typeP = typeBasic(TY_INT);
        }
        for( qP = firstP; qP != pP; qP = qP->nextP )
        {
            if( pP->nameP && (qP->nameP == pP->nameP) )
            {
                diagError(pP->loc, "redefinition of parameter '%s'", pP->nameP);
            }
        }
    }
    listP = treeAlloc(sizeof(ParamList));
    listP->firstP = firstP;
    listP->isVariadic = isVariadic;
    listP->isPrototype = isPrototype;
    return listP;
}

// Declarations

// Returns the visible declaration of nameP that has linkage, or NULL.
static Symbol *
visibleLinked(const char *nameP)
{
Symbol *symP;

    symP = symLookup(nameP);
    if( symP && (symP->linkage != LINK_NONE) )
    {
        return symP;
    }
    return NULL;
}

// Returns an unbound symbol to stand for a declaration already reported as
// wrong, so reading goes on.
static Symbol *
declStandIn(const char *nameP, SymKind kind, Type *typeP, SrcLoc loc)
{
Symbol *symP;

    symP = symNew(nameP, kind, typeP, loc);
    return symP;
}

// Binds a symbol in the innermost scope unless it is bound there already.
static void
bindOnce(Symbol *symP)
{
    if( symLookupCurrent(symP->nameP) != symP )
    {
        symBind(symP);
    }
}

// Records what one declaration of a function says of inline.
// Notes:
// - A file-scope declaration with extern, or without inline, makes this
//   file's definition an external one (C99 6.7.4p7).
// - One that is all inline, with no extern, leaves it an inline definition,
//   settled at the file's end by checkUnitEnd.
// - Block-scope declarations do not count.
static void
noteInline(Symbol *symP, int storage, int isInline, SrcLoc loc)
{
    if( isInline && (strcmp(symP->nameP, "main") == 0) )
    {
        diagError(loc, "cannot inline function 'main'");
        return;
    }
    if( isInline )
    {
        symP->isInline = 1;
    }
    if( (symLevel() == FILE_SCOPE) && (!isInline || (storage == SC_EXTERN)) )
    {
        symP->externDecl = 1;
    }
}

// Declares a function, isDefinition set when its body follows.
// Every declaration of one name with linkage in a file is one symbol, its
// type the composite of them all.
static Symbol *
declareFunction(const char *nameP, Type *typeP, int storage, SrcLoc loc, int isDefinition, int isInline)
{
Symbol *targetP;
Symbol *visP;
int linkage;

    if( (symLevel() > FILE_SCOPE) && (storage != SC_NONE) && (storage != SC_EXTERN) )
    {
        diagError(loc, "invalid storage class for function '%s'", nameP);
        storage = SC_NONE;
    }
    if( (storage == SC_AUTO) || (storage == SC_REGISTER) )
    {
        diagError(loc, "invalid storage class for function '%s'", nameP);
        storage = SC_NONE;
    }
    visP = visibleLinked(nameP);
    if( storage == SC_STATIC )
    {
        linkage = LINK_INTERNAL;
    }
    else if( visP )
    {
        linkage = visP->linkage;
    }
    else
    {
        linkage = LINK_EXTERNAL;
    }

    targetP = symLookupCurrent(nameP);
    if( targetP && (targetP->linkage == LINK_NONE) )
    {
        diagError(loc, "'%s' redeclared as different kind of symbol", nameP);
        return declStandIn(nameP, SYM_FUNC, typeP, loc);
    }
    if( !targetP )
    {
        targetP = symLookupLinked(nameP);
    }
    if( targetP )
    {
        if( targetP->kind != SYM_FUNC )
        {
            diagError(loc, "'%s' redeclared as different kind of symbol", nameP);
            return declStandIn(nameP, SYM_FUNC, typeP, loc);
        }
        if( !typeCompatible(targetP->typeP, typeP) )
        {
            diagError(loc, "conflicting types for '%s'", nameP);
        }
        else
        {
            targetP->typeP = typeComposite(targetP->typeP, typeP);
        }
        if( (storage == SC_STATIC) && (targetP->linkage == LINK_EXTERNAL) )
        {
            diagError(loc, "static declaration of '%s' follows non-static declaration", nameP);
        }
        if( isDefinition )
        {
            if( targetP->defined )
            {
                diagError(loc, "redefinition of '%s'", nameP);
            }
            targetP->defined = 1;
            targetP->loc = loc;
        }
        bindOnce(targetP);
        noteInline(targetP, storage, isInline, loc);
        return targetP;
    }
    targetP = symNew(nameP, SYM_FUNC, typeP, loc);
    targetP->storage = storage;
    targetP->linkage = linkage;
    targetP->defined = isDefinition;
    symBind(targetP);
    symAddLinked(targetP);
    noteInline(targetP, storage, isInline, loc);
    return targetP;
}

// Notes a file-scope declaration of an object that may be its definition,
// the one with an initializer, else the first not 'extern', which C89
// makes the definition when none is initialized.
// Notes:
// - The symbol's place is its first declaration, so #pragma bank needs this
//   one.
static void
noteDefinition(Symbol *symP, int storage, SrcLoc loc, int hasInit)
{
    if( hasInit || ((storage != SC_EXTERN) && !symP->defLoc.fileP) )
    {
        symP->defLoc = loc;
    }
}

// Merges a declaration of an object with linkage into an earlier one of the
// same name.
// Kind, type, linkage and definition must agree.
static Symbol *
declareMergeObject(Symbol *prevP, const char *nameP, Type *typeP, int storage, SrcLoc loc, int hasInit)
{
    if( prevP->kind != SYM_VAR )
    {
        diagError(loc, "'%s' redeclared as different kind of symbol", nameP);
        return declStandIn(nameP, SYM_VAR, typeP, loc);
    }
    if( !typeCompatible(prevP->typeP, typeP) )
    {
        diagError(loc, "conflicting types for '%s'", nameP);
    }
    else
    {
        prevP->typeP = typeComposite(prevP->typeP, typeP);
    }
    if( (storage == SC_STATIC) && (prevP->linkage == LINK_EXTERNAL) )
    {
        diagError(loc, "static declaration of '%s' follows non-static declaration", nameP);
    }
    if( (storage == SC_NONE) && (symLevel() == FILE_SCOPE) && (prevP->linkage == LINK_INTERNAL) )
    {
        diagError(loc, "non-static declaration of '%s' follows static declaration", nameP);
    }
    if( hasInit && prevP->defined )
    {
        diagError(loc, "redefinition of '%s'", nameP);
    }
    if( (prevP->storage == SC_EXTERN) && (storage != SC_EXTERN) )
    {
        prevP->storage = storage;
    }
    bindOnce(prevP);
    return prevP;
}

// Returns nonzero when an object of the type cannot be modified, because
// it, or an array's elements, is const-qualified.
static int
isConstObject(Type *typeP)
{
    while( typeP->kind == TY_ARRAY )
    {
        typeP = typeP->baseP;
    }
    return ( (typeP->quals & Q_CONST) != 0 );
}

// Declares an object.
static Symbol *
declareObject(const char *nameP, Type *typeP, int storage, SrcLoc loc, int hasInit)
{
Symbol *prevP;
Symbol *symP;
Symbol *visP;
int linkage;

    if( typeP->kind == TY_VOID )
    {
        diagError(loc, "variable or field '%s' declared void", nameP);
        typeP = typeBasic(TY_INT);
    }
    if( symLevel() == FILE_SCOPE )
    {
        if( (storage == SC_AUTO) || (storage == SC_REGISTER) )
        {
            diagError(loc, "file-scope declaration of '%s' specifies '%s'", nameP, (storage == SC_AUTO)?"auto":"register");
            storage = SC_NONE;
        }
        if( (storage == SC_EXTERN) && hasInit )
        {
            diagWarning(loc, "'%s' initialized and declared 'extern'", nameP);
        }
        visP = visibleLinked(nameP);
        if( storage == SC_STATIC )
        {
            linkage = LINK_INTERNAL;
        }
        else if( (storage == SC_EXTERN) && visP )
        {
            linkage = visP->linkage;
        }
        else
        {
            linkage = LINK_EXTERNAL;
        }
        prevP = symLookupCurrent(nameP);
        if( !prevP )
        {
            prevP = symLookupLinked(nameP);
        }
        if( prevP )
        {
            symP = declareMergeObject(prevP, nameP, typeP, storage, loc, hasInit);
        }
        else
        {
            symP = symNew(nameP, SYM_VAR, typeP, loc);
            symP->storage = storage;
            symP->linkage = linkage;
            symBind(symP);
            symAddLinked(symP);
        }
        noteDefinition(symP, storage, loc, hasInit);
        return symP;
    }

    if( storage == SC_EXTERN )
    {
        if( hasInit )
        {
            diagError(loc, "'%s' has both 'extern' and initializer", nameP);
        }
        prevP = symLookupCurrent(nameP);
        if( prevP && (prevP->linkage == LINK_NONE) )
        {
            diagError(loc, "extern declaration of '%s' follows declaration with no linkage", nameP);
            return declStandIn(nameP, SYM_VAR, typeP, loc);
        }
        if( !prevP )
        {
            prevP = symLookupLinked(nameP);
        }
        if( prevP )
        {
            return declareMergeObject(prevP, nameP, typeP, SC_EXTERN, loc, 0);
        }
        symP = symNew(nameP, SYM_VAR, typeP, loc);
        symP->storage = SC_EXTERN;
        symP->linkage = LINK_EXTERNAL;
        symBind(symP);
        symAddLinked(symP);
        return symP;
    }

    prevP = symLookupCurrent(nameP);
    if( prevP )
    {
        if( prevP->kind != SYM_VAR )
        {
            diagError(loc, "'%s' redeclared as different kind of symbol", nameP);
        }
        else
        {
            diagError(loc, "redeclaration of '%s' with no linkage", nameP);
        }
        return declStandIn(nameP, SYM_VAR, typeP, loc);
    }
    if( !hasInit && !typeIsComplete(typeP) )
    {
        diagError(loc, "storage size of '%s' isn't known", nameP);
    }
    if( (storage == SC_STATIC) && gFuncInlineExt && !isConstObject(typeP) )
    {
        diagError(loc, "'%s' is static but declared in inline function '%s' which is not static", nameP, gFuncP->nameP);
    }
    symP = symNew(nameP, SYM_VAR, typeP, loc);
    symP->storage = storage;
    symP->linkage = LINK_NONE;
    symBind(symP);
    return symP;
}

// Takes a declaration between an old-style definition's declarator and its
// body, which gives a parameter its type.
// Returns NULL, since the parameter is bound when the body begins.
static Symbol *
declareOldParam(DeclSpec *specP, Declarator *dP, int hasInit)
{
Param *pP;
Type *typeP;

    typeP = buildType(specP->typeP, dP);
    for( pP = gFuncParamsP->firstP; pP; pP = pP->nextP )
    {
        if( pP->nameP == dP->nameP )
        {
            break;
        }
    }
    if( !pP )
    {
        diagError(dP->loc, "declaration for parameter '%s' but no such parameter", dP->nameP);
        return NULL;
    }
    if( hasInit )
    {
        diagError(dP->loc, "parameter '%s' is initialized", dP->nameP);
    }
    if( pP->typeP )
    {
        diagError(dP->loc, "redefinition of parameter '%s'", dP->nameP);
    }
    if( (specP->storage != SC_NONE) && (specP->storage != SC_REGISTER) )
    {
        diagError(specP->storageLoc, "storage class specified for parameter '%s'", dP->nameP);
    }
    if( specP->isInline )
    {
        diagError(specP->inlineLoc, "parameter '%s' declared 'inline'", dP->nameP);
    }
    if( typeP->kind == TY_VOID )
    {
        diagError(dP->loc, "parameter '%s' declared void", dP->nameP);
        typeP = typeBasic(TY_INT);
    }
    pP->typeP = paramAdjust(typeP);
    pP->storage = (specP->storage == SC_REGISTER)?SC_REGISTER:SC_NONE;
    return NULL;
}

// Declares the name a declarator gives, with the specifiers specP, NULL for
// none, C89's implicit int, and hasInit saying an initializer follows.
// Returns the symbol, or NULL for an old-style parameter's declaration.
Symbol *
declareSymbol(DeclSpec *specP, Declarator *dP, int hasInit)
{
Type *baseP;
Type *typeP;
int storage;
int isInline;
Symbol *prevP;
Symbol *symP;

    // An old-style parameter's declaration included, as gcc words it.
    if( specImplicitInt(specP) && !gCheckNoImplicitWarnings )
    {
        diagWarning(dP->loc, "type defaults to 'int' in declaration of '%s'", dP->nameP);
    }
    if( gOldParams )
    {
        return declareOldParam(specP, dP, hasInit);
    }
    baseP = specP?specP->typeP:typeBasic(TY_INT);
    storage = specP?specP->storage:SC_NONE;
    isInline = ( specP && specP->isInline );
    typeP = buildType(baseP, dP);
    if( isInline && (typeP->kind != TY_FUNCTION) )
    {
        diagError(specP->inlineLoc, "%s '%s' declared 'inline'", (storage == SC_TYPEDEF)?"typedef":"variable", dP->nameP);
        isInline = 0;
    }

    if( storage == SC_TYPEDEF )
    {
        if( isInline )
        {
            diagError(specP->inlineLoc, "typedef '%s' declared 'inline'", dP->nameP);
        }
        if( hasInit )
        {
            diagError(dP->loc, "typedef '%s' is initialized", dP->nameP);
        }
        prevP = symLookupCurrent(dP->nameP);
        if( prevP )
        {
            if( (prevP->kind == SYM_TYPEDEF) && typeCompatible(prevP->typeP, typeP) )
            {
                return prevP;
            }
            if( prevP->kind == SYM_TYPEDEF )
            {
                diagError(dP->loc, "conflicting types for '%s'", dP->nameP);
            }
            else
            {
                diagError(dP->loc, "'%s' redeclared as different kind of symbol", dP->nameP);
            }
            return declStandIn(dP->nameP, SYM_TYPEDEF, typeP, dP->loc);
        }
        symP = symNew(dP->nameP, SYM_TYPEDEF, typeP, dP->loc);
        symP->storage = SC_TYPEDEF;
        symBind(symP);
        dtNoteTag(dP->nameP, typeP, 1);
        return symP;
    }
    if( typeP->kind == TY_FUNCTION )
    {
        return declareFunction(dP->nameP, typeP, storage, dP->loc, 0, isInline);
    }
    return declareObject(dP->nameP, typeP, storage, dP->loc, hasInit);
}

// Checks the declaration of a for statement, whose identifiers may only be
// objects of storage class auto or register (C99 6.8.5p3).
// Returns the declaration's nodes.
Node *
forDeclaration(DeclSpec *specP, Node *itemsP)
{
Node *nP;
Symbol *symP;

    for( nP = itemsP; nP; nP = nP->nextP )
    {
        if( (nP->kind != N_DECL) || !nP->symP )
        {
            continue;
        }
        symP = nP->symP;
        if( (symP->kind != SYM_VAR) || (specP->storage == SC_TYPEDEF) )
        {
            diagError(symP->loc, "declaration of non-variable '%s' in 'for' loop initial declaration", symP->nameP);
        }
        else if( specP->storage == SC_STATIC )
        {
            diagError(symP->loc, "declaration of static variable '%s' in 'for' loop initial declaration", symP->nameP);
        }
        else if( specP->storage == SC_EXTERN )
        {
            diagError(symP->loc, "declaration of 'extern' variable '%s' in 'for' loop initial declaration", symP->nameP);
        }
    }
    return itemsP;
}

// Returns nonzero when the symbol's object lives for the entire run.
static int
hasStaticDuration(Symbol *symP)
{
    return ( (symP->scopeLevel == FILE_SCOPE) || (symP->storage == SC_STATIC) || (symP->storage == SC_EXTERN) || (symP->kind == SYM_FUNC) );
}

static int isAddressConstant(Node *nP);

// Returns nonzero when an lvalue designates an object of static duration,
// or a function, so its address is a constant.
static int
isStaticLvalue(Node *nP)
{
    switch( nP->kind )
    {
    case N_IDENT:
        return hasStaticDuration(nP->symP);
    case N_STRING:
        return 1;
    case N_COMPLIT:
        return nP->op;
    case N_MEMBER:
        return isStaticLvalue(nP->aP);
    case N_DEREF:
        return isAddressConstant(nP->aP);
    default:
        return 0;
    }
}

// Returns nonzero for a constant a static initializer may hold, an
// arithmetic constant or an address constant plus or minus one.
static int
isAddressConstant(Node *nP)
{
    switch( nP->kind )
    {
    case N_CONST:
    case N_STRING:
    case N_FIODEC:
    case N_TYPE340:
        return 1;
    case N_CONV:
    case N_CAST:
        if( (nP->op == CV_DECAY) || (nP->op == CV_FUNC2PTR) )
        {
            return isStaticLvalue(nP->aP);
        }
        return isAddressConstant(nP->aP);
    case N_ADDR:
        return isStaticLvalue(nP->aP);
    case N_ADD:
    case N_SUB:
        return ( typeIsPointer(nP->typeP) && isAddressConstant(nP->aP) && (nP->bP->kind == N_CONST) );
    default:
        return 0;
    }
}

static Node *initBraced(Type *typeP, Node *listP, int isStatic, Type **outTypePP);
static int isT340Element(Type *typeP);
static Node *t340Words(Node *tP, Type *elemP, Node *restP);
static Node *initType340(Type *typeP, Node *tP, Type **outTypePP);

// Initializes a scalar from one expression, or from a braced one.
static Node *
initScalar(Type *typeP, Node *eP, int isStatic)
{
Node *cP;

    if( eP->kind == N_INITLIST )
    {
        if( !eP->aP )
        {
            diagError(eP->loc, "empty scalar initializer");
            return errNode(eP->loc);
        }
        if( (eP->aP->kind == N_TYPE340) && !typeIsPointer(typeP) )
        {
            // In braces it is an element, spliced as in an array's list.
            // A pointer takes its block's address, as unbraced.
            if( !isT340Element(typeP) )
            {
                return initType340(typeP, eP->aP, NULL);
            }
            eP->aP = t340Words(eP->aP, typeP, eP->aP->nextP);
        }
        if( eP->aP->nextP )
        {
            diagWarning(eP->loc, "excess elements in scalar initializer");
        }
        return initScalar(typeP, eP->aP, isStatic);
    }
    if( eP->kind == N_DESIGINIT )
    {
        diagError(eP->loc, "designator in the initializer of scalar type '%s'", typeName(typeP));
        return errNode(eP->loc);
    }
    cP = convAssign(eP, typeP, eP->loc, "initialization");
    if( isErr(cP) )
    {
        return cP;
    }
    if( isStatic && !isAddressConstant(cP) )
    {
        diagError(eP->loc, "initializer element is not constant");
        return errNode(eP->loc);
    }
    // A -0 is stored as it is, since memory keeps the bits.
    return cP;
}

// Initializes a character array from a string literal.
// The literal's terminating zero is dropped when the array has room only for
// the rest.
static Node *
initString(Type *typeP, Node *strP, Type **outTypePP)
{
    if( (typeP->arrayLen >= 0) && (strP->strP->len > typeP->arrayLen) )
    {
        diagError(strP->loc, "initializer-string for array of chars is too long");
    }
    if( (typeP->arrayLen < 0) && outTypePP )
    {
        *outTypePP = typeArray(typeP->baseP, strP->strP->len + 1);
        typeP = *outTypePP;
    }
    strP->typeP = typeP;
    return strP;
}

// Returns nonzero for an array whose elements are a character type.
static int
isCharArray(Type *typeP)
{
    return ( (typeP->kind == TY_ARRAY) && typeIsCharacter(typeP->baseP) );
}

// Returns nonzero for a one-word integer type, int, unsigned, short or
// __word, qualified or not.
// These are the elements a __type340 literal's words initialize.
static int
isT340Element(Type *typeP)
{
    switch( typeUnqualified(typeP)->kind )
    {
    case TY_SHORT:
    case TY_USHORT:
    case TY_INT:
    case TY_UINT:
    case TY_WORD:
        return 1;
    default:
        return 0;
    }
}

// Returns a __type340 literal's words as constants of the element type
// elemP, chained by nextP, the last one followed by restP.
// Notes:
// - Each keeps its 18 bits, so an unsigned element holds the word an int
//   one does, not the int's value converted.
static Node *
t340Words(Node *tP, Type *elemP, Node *restP)
{
unsigned int *wordsP;
Node *headP;
Node *cP;
int count;
int i;

    count = t340Pack(tP->strP->charsP, tP->strP->len, NULL, NULL);
    wordsP = treeAlloc((size_t)count * sizeof(unsigned int));
    t340Pack(tP->strP->charsP, tP->strP->len, wordsP, NULL);
    headP = restP;
    for( i = (count - 1); i >= 0; i-- )
    {
        cP = treeConst(tP->loc, typeUnqualified(elemP), (TaBits)(wordsP[i] & 0777777));
        cP->nextP = headP;
        headP = cP;
    }
    return headP;
}

// Initializes typeP from a __type340 literal standing for the entire
// object.
// An array of one-word integers takes it as a char array takes a string.
// Notes:
// - An unknown size becomes its count of words, and a larger array has its
//   other elements 0.
// - A smaller one is refused, since its words have no terminator to drop.
// - Any other type but a pointer, which its value initializes, is refused.
static Node *
initType340(Type *typeP, Node *tP, Type **outTypePP)
{
Node *listP;
long count;

    if( (typeP->kind != TY_ARRAY) || !isT340Element(typeP->baseP) )
    {
        diagError(tP->loc, "__type340 text initializes int, unsigned, short or __word elements or a pointer, not '%s'", typeName(typeP));
        return errNode(tP->loc);
    }
    count = tP->typeP->arrayLen;
    if( (typeP->arrayLen >= 0) && (count > typeP->arrayLen) )
    {
        diagError(tP->loc, "__type340 text of %ld words is too long for '%s'", count, typeName(typeP));
        return errNode(tP->loc);
    }
    if( (typeP->arrayLen < 0) && outTypePP )
    {
        *outTypePP = typeArray(typeP->baseP, count);
        typeP = *outTypePP;
    }
    listP = treeNew(N_INITLIST, tP->loc);
    listP->typeP = typeP;
    listP->aP = t340Words(tP, typeP->baseP, NULL);
    return listP;
}

// Takes the next element from the cursor *curPP, detaching it.
static Node *
initTake(Node **curPP)
{
Node *eP;

    eP = *curPP;
    *curPP = eP->nextP;
    eP->nextP = NULL;
    return eP;
}

// The walk through an object's initializer (C99 6.7.8).
// The checked list of an aggregate holds its elements in member or index
// order, an INIT_GAP list for each subobject a designator skipped, so the
// code and data writers read it in order.
// A union's list names its member.
// A designator belongs to the innermost braces the source wrote.
// A level whose braces are elided stops at one and leaves it to the level
// around it.

// The name of the subobject the walk is at, for the warning that one is
// initialized twice.
// It is the object's name and then a member or an index for each level
// below it, or the levels alone in a compound literal.
static char gInitPath[512];
static size_t gInitPathLen = 0;

// Starts the subobjects' names at an object's name, "" for a compound
// literal.
static void
initPathStart(const char *nameP)
{
    snprintf(gInitPath, sizeof(gInitPath), "%s", nameP);
    gInitPathLen = strlen(gInitPath);
}

// Returns the nth named member of a struct or union, or NULL past its last.
// An unnamed bit-field is no subobject of the walk (C99 6.7.8p9).
static Member *
initMember(Type *typeP, long n)
{
Member *mP;

    for( mP = typeNamedMember(typeP->tagP->membersP); mP && (n > 0); mP = typeNamedMember(mP->nextP) )
    {
        n--;
    }
    return mP;
}

// Adds the subobject at pos of an aggregate of typeP to the name.
// Returns the length to restore.
static size_t
initPathPush(Type *typeP, long pos)
{
size_t oldLen;
Member *mP;

    oldLen = gInitPathLen;
    if( typeP->kind == TY_ARRAY )
    {
        snprintf(gInitPath + oldLen, sizeof(gInitPath) - oldLen, "[%ld]", pos);
    }
    else
    {
        mP = initMember(typeP, pos);
        snprintf(gInitPath + oldLen, sizeof(gInitPath) - oldLen, ".%s", (mP && mP->nameP)?mP->nameP:"?");
    }
    gInitPathLen = strlen(gInitPath);
    return oldLen;
}

// Drops the levels added since the name was len long.
static void
initPathPop(size_t len)
{
    gInitPathLen = len;
    gInitPath[len] = '\0';
}

// Warns that the subobject the walk is at is initialized a second time.
// The last initializer is the one kept (C99 6.7.8p19).
static void
initTwice(SrcLoc loc)
{
    if( (gInitPath[0] == '.') || (gInitPath[0] == '[') )
    {
        diagWarning(loc, "the compound literal's '%s' is initialized twice; the last initializer is kept", gInitPath);
        return;
    }
    diagWarning(loc, "'%s' is initialized twice; the last initializer is kept", gInitPath);
}

// Returns the number of subobjects an aggregate's initializer walks, an
// array's length, -1 when it is unknown, a struct's named members, or one
// for a union.
static long
initLimit(Type *typeP)
{
Member *mP;
long count;

    if( typeP->kind == TY_ARRAY )
    {
        return typeP->arrayLen;
    }
    if( typeP->kind == TY_UNION )
    {
        return 1;
    }
    count = 0;
    for( mP = typeNamedMember(typeP->tagP->membersP); mP; mP = typeNamedMember(mP->nextP) )
    {
        count++;
    }
    return count;
}

// Returns the type of the subobject at pos of an aggregate of typeP.
static Type *
initSubType(Type *typeP, long pos)
{
    if( typeP->kind == TY_ARRAY )
    {
        return typeP->baseP;
    }
    return initMember(typeP, pos)->typeP;
}

// Returns nonzero for an array, struct or union, whose initializer is a
// list.
static int
isAggregateType(Type *typeP)
{
    return ( (typeP->kind == TY_ARRAY) || typeIsStructOrUnion(typeP) );
}

// Returns the stand-in for a subobject of typeP no initializer reaches.
static Node *
initGap(Type *typeP, SrcLoc loc)
{
Node *nP;

    nP = treeNew(N_INITLIST, loc);
    nP->typeP = typeUnqualified(typeP);
    nP->op = INIT_GAP;
    return nP;
}

// Returns nonzero for the stand-in for a subobject nothing initialized yet.
static int
isInitGap(Node *nP)
{
    return ( (nP->kind == N_INITLIST) && (nP->op == INIT_GAP) );
}

// Returns the element of listP, the checked list of an aggregate of typeP,
// at pos, or NULL when the list does not reach it yet.
// A union's is its one element, whichever member it initializes.
static Node *
initSlotGet(Node *listP, Type *typeP, long pos)
{
Node *eP;

    if( typeP->kind == TY_UNION )
    {
        return listP->aP;
    }
    for( eP = listP->aP; eP && (pos > 0); eP = eP->nextP )
    {
        pos--;
    }
    return eP;
}

// Puts nP into listP, the checked list of an aggregate of typeP, at pos,
// in place of what was there.
// A list too short to reach pos is filled with gaps first.
static void
initSlotSet(Node *listP, Type *typeP, long pos, Node *nP)
{
Node **linkPP;
long i;

    if( typeP->kind == TY_UNION )
    {
        nP->nextP = NULL;
        listP->aP = nP;
        listP->memberP = initMember(typeP, pos);
        return;
    }
    linkPP = &listP->aP;
    for( i = 0; i < pos; i++ )
    {
        if( !*linkPP )
        {
            *linkPP = initGap(initSubType(typeP, i), listP->loc);
        }
        linkPP = &(*linkPP)->nextP;
    }
    if( *linkPP != nP )
    {
        nP->nextP = (*linkPP)?(*linkPP)->nextP:NULL;
        *linkPP = nP;
    }
}

// Finds the subobject of an aggregate of typeP that the designator dP
// names, its position stored in *posP.
// Returns 0 for a designator that does not fit the type, refused by name.
static int
initDesignate(Type *typeP, Node *dP, long *posP)
{
long long value;
Member *mP;
long pos;

    if( dP->kind == N_DESIGMEMBER )
    {
        if( !typeIsStructOrUnion(typeP) )
        {
            diagError(dP->loc, "member designator '.%s' in the initializer of '%s', which is not a struct or union", dP->nameP, typeName(typeP));
            return 0;
        }
        pos = 0;
        for( mP = typeNamedMember(typeP->tagP->membersP); mP; mP = typeNamedMember(mP->nextP) )
        {
            if( mP->nameP == dP->nameP )
            {
                break;
            }
            pos++;
        }
        if( !mP )
        {
            diagError(dP->loc, "'%s' has no member named '%s'", typeName(typeUnqualified(typeP)), dP->nameP);
            return 0;
        }
        *posP = pos;
        return 1;
    }
    if( typeP->kind != TY_ARRAY )
    {
        if( exprIntConstant(dP->aP, &value) )
        {
            diagError(dP->loc, "index designator [%lld] in the initializer of '%s', which is not an array", value, typeName(typeP));
        }
        else
        {
            diagError(dP->loc, "index designator in the initializer of '%s', which is not an array", typeName(typeP));
        }
        return 0;
    }
    if( !exprIntConstant(dP->aP, &value) )
    {
        diagError(dP->loc, "index designator is not an integer constant expression");
        return 0;
    }
    // An array of unknown size is held to the 64K words of the machine.
    if( (value < 0) || ((typeP->arrayLen >= 0) && (value >= typeP->arrayLen)) || (value > 0177777) )
    {
        diagError(dP->loc, "index designator [%lld] is outside the bounds of '%s'", value, typeName(typeP));
        return 0;
    }
    *posP = (long)value;
    return 1;
}

static Node *initBraced(Type *typeP, Node *listP, int isStatic, Type **outTypePP);
static void initWalk(Node *listP, Type *typeP, Node **curPP, int isStatic, Node *chainP, int isOwner);

// Initializes the subobject at pos of listP, the checked list of an
// aggregate of typeP, from the element at the cursor, or with chainP from
// the rest of a designator chain and then the element.
// Notes:
// - A braced list, a string for a character array, a struct value or a
//   scalar replaces what the subobject held.
// - Elements whose braces are elided, and a chain, go on into what an
//   aggregate subobject already holds.
static void
initSlot(Node *listP, Type *typeP, long pos, Node **curPP, int isStatic, Node *chainP)
{
Type *subP;
Node *oldP;
Node *eP;
Node *newP;
size_t pathLen;
long unused;
int elide;

    subP = initSubType(typeP, pos);
    eP = *curPP;
    if( chainP && !isAggregateType(subP) )
    {
        // Refused by initDesignate, which names the designator.
        initDesignate(subP, chainP, &unused);
        initTake(curPP);
        return;
    }
    if( !chainP && (eP->kind == N_TYPE340) && isT340Element(subP) )
    {
        // Its words take the elements from here on, as if written there
        // one by one.
        // Brace elision does not descend into it.
        initTake(curPP);
        *curPP = t340Words(eP, subP, *curPP);
        eP = *curPP;
    }
    oldP = initSlotGet(listP, typeP, pos);
    if( (typeP->kind == TY_UNION) && oldP && (listP->memberP != initMember(typeP, pos)) )
    {
        // Another member was initialized, so the union is initialized
        // again.
        initTwice(eP->loc);
        oldP = NULL;
    }
    pathLen = initPathPush(typeP, pos);
    elide = 0;
    if( chainP )
    {
        elide = 1;
    }
    else if( (eP->kind != N_INITLIST) && isAggregateType(subP) )
    {
        elide = 1;
        if( (subP->kind == TY_ARRAY) && isCharArray(subP) && (eP->kind == N_STRING) )
        {
            elide = 0;
        }
        if( eP->kind == N_TYPE340 )
        {
            // The entire subobject's, or refused.
            elide = 0;
        }
        if( typeIsStructOrUnion(subP) && !isErr(eP) && typeIsStructOrUnion(eP->typeP) && (typeUnqualified(eP->typeP)->tagP == subP->tagP) )
        {
            elide = 0;
        }
    }
    if( elide )
    {
        if( oldP && (oldP->kind == N_INITLIST) )
        {
            newP = oldP;
            newP->op = 0;
        }
        else
        {
            if( oldP )
            {
                // A string or a struct value, replaced element by element.
                initTwice(eP->loc);
            }
            newP = treeNew(N_INITLIST, eP->loc);
            newP->typeP = subP;
        }
        initSlotSet(listP, typeP, pos, newP);
        initWalk(newP, subP, curPP, isStatic, chainP, 0);
        initPathPop(pathLen);
        return;
    }
    if( oldP && !isInitGap(oldP) )
    {
        initTwice(eP->loc);
    }
    initTake(curPP);
    if( eP->kind == N_INITLIST )
    {
        newP = initBraced(subP, eP, isStatic, NULL);
    }
    else if( (eP->kind == N_TYPE340) && !typeIsPointer(subP) )
    {
        // Not a one-word integer, which took its words above, nor a
        // pointer, which takes its block's address below.
        newP = initType340(subP, eP, NULL);
    }
    else if( subP->kind == TY_ARRAY )
    {
        newP = initString(subP, eP, NULL);
    }
    else if( typeIsStructOrUnion(subP) )
    {
        newP = convAssign(eP, subP, eP->loc, "initialization");
        if( isStatic && !isErr(newP) )
        {
            diagError(eP->loc, "initializer element is not constant");
        }
    }
    else
    {
        newP = initScalar(subP, eP, isStatic);
    }
    initSlotSet(listP, typeP, pos, newP);
    initPathPop(pathLen);
}

// Walks the elements at the cursor into listP, the checked list of an
// aggregate of typeP, from its first subobject, or from where chainP, the
// rest of a designator chain, puts the walk, and on in order from there.
// Notes:
// - With isOwner the list's braces are written in the source, so a
//   designator at the cursor is this level's.
// - A level whose braces are elided stops at a designator, as it stops once
//   its subobjects are all initialized.
static void
initWalk(Node *listP, Type *typeP, Node **curPP, int isStatic, Node *chainP, int isOwner)
{
Node *eP;
long limit;
long pos;

    limit = initLimit(typeP);
    pos = 0;
    if( chainP )
    {
        if( !initDesignate(typeP, chainP, &pos) )
        {
            initTake(curPP);
            return;
        }
        initSlot(listP, typeP, pos, curPP, isStatic, chainP->nextP);
        pos++;
    }
    while( *curPP )
    {
        eP = *curPP;
        if( eP->kind == N_DESIGINIT )
        {
            if( !isOwner )
            {
                return;
            }
            // The element's initializer takes its place at the cursor, so
            // the elements after it follow it.
            initTake(curPP);
            eP->bP->nextP = *curPP;
            *curPP = eP->bP;
            if( !initDesignate(typeP, eP->aP, &pos) )
            {
                initTake(curPP);
                continue;
            }
            initSlot(listP, typeP, pos, curPP, isStatic, eP->aP->nextP);
            pos++;
            continue;
        }
        if( (limit >= 0) && (pos >= limit) )
        {
            return;
        }
        initSlot(listP, typeP, pos, curPP, isStatic, NULL);
        pos++;
    }
}

// Initializes an object of typeP from a braced list.
// An array of unknown size takes its size from the last element the list
// reaches, stored through outTypePP.
static Node *
initBraced(Type *typeP, Node *listP, int isStatic, Type **outTypePP)
{
Node *curP;
Node *resultP;
Node *eP;
long count;

    if( typeIsScalar(typeP) )
    {
        return initScalar(typeP, listP, isStatic);
    }
    if( !typeIsComplete(typeP) && (typeP->kind != TY_ARRAY) )
    {
        diagError(listP->loc, "variable has incomplete type '%s'", typeName(typeP));
        return errNode(listP->loc);
    }
    curP = listP->aP;
    if( isCharArray(typeP) && curP && (curP->kind == N_STRING) && !curP->nextP )
    {
        return initString(typeP, curP, outTypePP);
    }
    resultP = treeNew(N_INITLIST, curP?curP->loc:(SrcLoc){ NULL, 0 });
    resultP->typeP = typeP;
    initWalk(resultP, typeP, &curP, isStatic, NULL, 1);
    if( (typeP->kind == TY_ARRAY) && (typeP->arrayLen < 0) && outTypePP )
    {
        count = 0;
        for( eP = resultP->aP; eP; eP = eP->nextP )
        {
            count++;
        }
        *outTypePP = typeArray(typeP->baseP, count);
        resultP->typeP = *outTypePP;
    }
    if( curP )
    {
        diagWarning(curP->loc, "excess elements in initializer");
    }
    return resultP;
}

// Returns the checked initializer of an object of typeP.
// *outTypePP is set when an array's size comes from it.
static Node *
initCheck(Type *typeP, Node *initP, int isStatic, Type **outTypePP)
{
    if( initP->kind == N_INITLIST )
    {
        return initBraced(typeP, initP, isStatic, outTypePP);
    }
    if( typeP->kind == TY_ARRAY )
    {
        if( isCharArray(typeP) && (initP->kind == N_STRING) )
        {
            return initString(typeP, initP, outTypePP);
        }
        if( initP->kind == N_TYPE340 )
        {
            return initType340(typeP, initP, outTypePP);
        }
        if( !isErr(initP) )
        {
            diagError(initP->loc, "invalid initializer");
        }
        return errNode(initP->loc);
    }
    if( typeIsStructOrUnion(typeP) )
    {
        initP = convAssign(initP, typeP, initP->loc, "initialization");
        if( isStatic && !isErr(initP) )
        {
            diagError(initP->loc, "initializer element is not constant");
        }
        return initP;
    }
    return initScalar(typeP, initP, isStatic);
}

// Returns the N_DECL node of a declared symbol, with its checked
// initializer.
Node *
declInit(Symbol *symP, Node *initP, SrcLoc loc)
{
Node *nP;
Type *outTypeP;
Node *checkedP;

    if( !symP )
    {
        return NULL;
    }
    nP = treeNew(N_DECL, symP->loc);
    nP->symP = symP;
    if( !initP )
    {
        return nP;
    }
    if( symP->kind == SYM_TYPEDEF )
    {
        return nP;
    }
    if( symP->kind == SYM_FUNC )
    {
        diagError(loc, "function '%s' is initialized like a variable", symP->nameP);
        return nP;
    }
    outTypeP = NULL;
    initPathStart(symP->nameP);
    checkedP = initCheck(symP->typeP, initP, hasStaticDuration(symP), &outTypeP);
    if( outTypeP )
    {
        symP->typeP = outTypeP;
    }
    if( (symP->scopeLevel > FILE_SCOPE) && !typeIsComplete(symP->typeP) )
    {
        diagError(symP->loc, "storage size of '%s' isn't known", symP->nameP);
    }
    nP->aP = checkedP;
    symP->defined = 1;
    symP->initP = checkedP;
    return nP;
}

// Checks a declaration with no declarators.
// "struct S;" declares a new incomplete struct in this scope even when an
// outer one is visible.
Node *
declEmpty(DeclSpec *specP, SrcLoc loc)
{
Tag *tagP;

    if( specP->tagRefP && !specP->tagDefined )
    {
        if( specP->tagRefOuter && (specP->storage == SC_NONE) && (specP->quals == 0) )
        {
            tagP = typeNewTag(specP->tagRefP->kind, specP->tagRefP->nameP, loc, symLevel());
            symBindTag(tagP);
        }
        return NULL;
    }
    if( !specP->tagDefined )
    {
        diagWarning(loc, "useless type name in empty declaration");
    }
    else if( specP->storage != SC_NONE )
    {
        diagWarning(specP->storageLoc, "useless storage class specifier in empty declaration");
    }
    return NULL;
}

// Struct, union and enum tags

// Begins reading the body of a tag.
// A forward-declared tag in this scope is completed.
// Any other tag of the name here is a redefinition.
Tag *
tagBegin(TypeKind kind, const char *nameP, SrcLoc loc)
{
Tag *tagP;

    tagP = NULL;
    if( nameP )
    {
        tagP = symLookupTagCurrent(nameP);
        if( tagP && (tagP->kind != kind) )
        {
            diagError(loc, "'%s' defined as wrong kind of tag", nameP);
            tagP = typeNewTag(kind, nameP, loc, symLevel());
        }
        else if( tagP && (tagP->complete || tagP->defining) )
        {
            diagError(loc, "redefinition of '%s'", typeName(tagP->typeP));
            tagP = typeNewTag(kind, nameP, loc, symLevel());
        }
        else if( !tagP )
        {
            tagP = typeNewTag(kind, nameP, loc, symLevel());
            symBindTag(tagP);
        }
    }
    else
    {
        tagP = typeNewTag(kind, NULL, loc, symLevel());
    }
    tagP->defining = 1;
    tagP->loc = loc;
    if( gTagDepth >= MAX_NEST )
    {
        diagFatal("struct definitions nested too deeply");
    }
    gTagStack[gTagDepth] = tagP;
    gTagSpecDepth[gTagDepth] = gSpecDepth;
    gEnumNext[gTagDepth] = 0;
    gTagDepth++;
    return tagP;
}

// Finishes a tag's body, laying out a struct or union or completing an
// enum.
// Returns the specifier naming it.
DeclSpec *
tagEnd(Tag *tagP, SrcLoc loc)
{
Node *nP;
DeclSpec *specP;

    if( gTagDepth > 0 )
    {
        gTagDepth--;
        gSpecDepth = gTagSpecDepth[gTagDepth];
    }
    if( tagP->kind == TY_ENUM )
    {
        tagP->complete = 1;
        tagP->size = CHARS_PER_WORD;
    }
    else
    {
        if( !tagP->membersP )
        {
            diagError(loc, "%s has no members", (tagP->kind == TY_STRUCT)?"struct":"union");
        }
        typeLayoutTag(tagP);
        dtNoteTag(tagP->nameP, tagP->typeP, 0);
    }
    tagP->defining = 0;
    nP = treeNew(N_TAGDEF, loc);
    nP->tagP = tagP;
    checkAddPending(nP);
    specP = specNamed(tagP->typeP, loc);
    specP->tagDefined = 1;
    return specP;
}

// Returns the specifier for a tag named without a body, the visible one or
// a new incomplete one in this scope.
DeclSpec *
tagReference(TypeKind kind, const char *nameP, SrcLoc loc)
{
Tag *tagP;
DeclSpec *specP;
int outer;

    tagP = symLookupTag(nameP);
    outer = 0;
    if( tagP )
    {
        if( tagP->kind != kind )
        {
            diagError(loc, "'%s' defined as wrong kind of tag", nameP);
        }
        outer = ( symLookupTagCurrent(nameP) != tagP );
    }
    else
    {
        tagP = typeNewTag(kind, nameP, loc, symLevel());
        if( kind == TY_ENUM )
        {
            tagP->size = CHARS_PER_WORD;
        }
        symBindTag(tagP);
    }
    specP = specNamed(tagP->typeP, loc);
    specP->tagRefP = tagP;
    specP->tagRefOuter = outer;
    return specP;
}

// Appends a member to the tag's list, in declaration order.
static void
memberAppend(Tag *tagP, Member *newP)
{
Member *mP;

    if( !tagP->membersP )
    {
        tagP->membersP = newP;
        return;
    }
    for( mP = tagP->membersP; mP->nextP; mP = mP->nextP )
    {
    }
    mP->nextP = newP;
}

// Checks a bit-field's type and width, widthP its width's expression and
// nameP its name, NULL for an unnamed one.
// Returns its width, or -1, reported, for a field refused.
static int
fieldWidth(Type *typeP, Node *widthP, const char *nameP, SrcLoc loc)
{
long long value;
char what[300];
int max;

    if( nameP )
    {
        snprintf(what, sizeof(what), "bit-field '%s'", nameP);
    }
    else
    {
        snprintf(what, sizeof(what), "unnamed bit-field");
    }
    max = typeFieldMaxWidth(typeP);
    if( max == 0 )
    {
        diagError(loc, "%s has invalid type '%s'", what, typeName(typeP));
        return -1;
    }
    if( isErr(widthP) )
    {
        return -1;
    }
    if( !exprIntConstant(widthP, &value) )
    {
        diagError(loc, "%s width not an integer constant", what);
        return -1;
    }
    if( value < 0 )
    {
        diagError(loc, "negative width in %s", what);
        return -1;
    }
    if( value > max )
    {
        diagError(loc, "width of %s exceeds its type", what);
        return -1;
    }
    if( (value == 0) && nameP )
    {
        diagError(loc, "zero width for %s", what);
        return -1;
    }
    return (int)value;
}

// Adds a member to the struct or union being defined.
// widthP, when not NULL, makes it a bit-field of that width, and an unnamed
// field, dP NULL, is kept for its place.
// Notes:
// - A named field refused becomes an ordinary member, so reading goes on.
void
memberDeclare(DeclSpec *specP, Declarator *dP, Node *widthP, SrcLoc loc)
{
Tag *tagP;
Type *typeP;
Member *mP;
Member *newP;
int width;

    if( gTagDepth == 0 )
    {
        return;
    }
    tagP = gTagStack[gTagDepth - 1];
    width = -1;
    if( !dP )
    {
        // An unnamed field's type is the specifiers'.
        typeP = specP->typeP;
        if( widthP && ((width = fieldWidth(typeP, widthP, NULL, loc)) >= 0) )
        {
            newP = treeAlloc(sizeof(Member));
            newP->typeP = typeP;
            newP->isField = 1;
            newP->bitWidth = width;
            newP->loc = loc;
            memberAppend(tagP, newP);
        }
        return;
    }
    typeP = buildType(specP->typeP, dP);
    if( widthP )
    {
        width = fieldWidth(typeP, widthP, dP->nameP, loc);
    }
    if( typeP->kind == TY_FUNCTION )
    {
        diagError(dP->loc, "field '%s' declared as a function", dP->nameP);
        typeP = typePointer(typeP);
    }
    else if( !typeIsComplete(typeP) )
    {
        diagError(dP->loc, "field '%s' has incomplete type", dP->nameP);
        typeP = typeBasic(TY_INT);
    }
    for( mP = tagP->membersP; mP; mP = mP->nextP )
    {
        if( mP->nameP == dP->nameP )
        {
            diagError(dP->loc, "duplicate member '%s'", dP->nameP);
            return;
        }
    }
    newP = treeAlloc(sizeof(Member));
    newP->nameP = dP->nameP;
    newP->typeP = typeP;
    newP->loc = dP->loc;
    if( width >= 0 )
    {
        newP->isField = 1;
        newP->bitWidth = width;
    }
    memberAppend(tagP, newP);
}

// Declares an enumeration constant of the enum being defined, an int whose
// value is given or one more than the last.
void
enumConstant(const char *nameP, Node *valueP, SrcLoc loc)
{
long long value;
Symbol *symP;
Node *nP;
int depth;

    depth = (gTagDepth - 1);
    if( depth < 0 )
    {
        return;
    }
    if( valueP )
    {
        if( !exprIntConstant(valueP, &value) )
        {
            diagError(loc, "enumerator value for '%s' is not an integer constant", nameP);
            value = gEnumNext[depth];
        }
        else if( (value > taMaxValue(TA_S18)) || (value < -taMaxValue(TA_S18)) )
        {
            diagError(loc, "enumerator value for '%s' is out of range of 'int'", nameP);
            value = 0;
        }
    }
    else
    {
        value = gEnumNext[depth];
        if( value > taMaxValue(TA_S18) )
        {
            diagError(loc, "overflow in enumeration values");
            value = 0;
        }
    }
    gEnumNext[depth] = (value + 1);
    if( symLookupCurrent(nameP) )
    {
        diagError(loc, "redeclaration of '%s'", nameP);
        return;
    }
    symP = symNew(nameP, SYM_ENUMCONST, typeBasic(TY_INT), loc);
    if( !taFromValue(TA_S18, value, &symP->enumBits) )
    {
        symP->enumBits = 0;
    }
    symBind(symP);
    nP = treeNew(N_DECL, loc);
    nP->symP = symP;
    checkAddPending(nP);
}

// Returns an initializer list, unchecked until the object it initializes is
// known.
Node *
initList(Node *elementsP, SrcLoc loc)
{
Node *nP;

    nP = treeNew(N_INITLIST, loc);
    nP->aP = elementsP;
    return nP;
}

// C99's designators (6.7.8).
// Each is kept as parsed, its name or index unchecked, until the walk
// through the object it initializes reaches it.

// Returns a member designator, ".name".
Node *
desigMember(const char *nameP, SrcLoc loc)
{
Node *nP;

    nP = treeNew(N_DESIGMEMBER, loc);
    nP->nameP = nameP;
    return nP;
}

// Returns an index designator, "[constant]".
Node *
desigIndex(Node *indexP, SrcLoc loc)
{
Node *nP;

    nP = treeNew(N_DESIGINDEX, loc);
    nP->aP = indexP;
    return nP;
}

// Refuses gcc's range designator, "[low ... high]", by name, since it is not
// C99.
// Its low index stands in for it, so the rest of the list is still checked.
Node *
desigRange(Node *lowP, Node *highP, SrcLoc loc)
{
    (void)highP;
    diagError(loc, "range designators are not supported");
    return desigIndex(lowP, loc);
}

// Returns a designated element of an initializer list, its designators in
// order and the initializer they place.
Node *
initDesignated(Node *designatorsP, Node *initP, SrcLoc loc)
{
Node *nP;

    nP = treeNew(N_DESIGINIT, loc);
    nP->aP = designatorsP;
    nP->bP = initP;
    return nP;
}

// Returns a compound literal, "( type-name ) { ... }" (C99 6.5.2.5), an
// unnamed object of the type, initialized as a declared object is.
Node *
exprCompoundLiteral(Type *typeP, Node *listP, SrcLoc loc)
{
Node *nP;
Node *checkedP;
Node *identP;
Node *declP;
Type *outTypeP;
Symbol *symP;
char name[32];
int isStatic;

    if( typeP->kind == TY_FUNCTION )
    {
        diagError(loc, "compound literal has function type '%s'", typeName(typeP));
        return errNode(loc);
    }
    if( !typeIsComplete(typeP) && (typeP->kind != TY_ARRAY) )
    {
        diagError(loc, "compound literal has incomplete type '%s'", typeName(typeP));
        return errNode(loc);
    }
    // At file scope it has static storage, so its initializer must be
    // constant.
    isStatic = ( symLevel() == FILE_SCOPE );
    outTypeP = NULL;
    initPathStart("");
    checkedP = initBraced(typeP, listP, isStatic, &outTypeP);
    // An array of unknown size takes its size from the list.
    if( outTypeP )
    {
        typeP = outTypeP;
    }
    if( isErr(checkedP) )
    {
        return checkedP;
    }
    // The object is a symbol bound in no scope, held in the node's symP
    // and, as an identifier of it, in bP.
    // At file scope it is a static object of the file, __cl<k>, declared
    // by an N_DECL put before the declaration the literal is in, so the
    // data writer places it as any static.
    // In a function its words are a block of the frame, initialized where
    // the expression is evaluated, by gen.c's lowerComplits.
    if( isStatic )
    {
        gComplitCount++;
        snprintf(name, sizeof(name), "__cl%d", gComplitCount);
        symP = symNew(symIntern(name, (int)strlen(name)), SYM_VAR, typeP, loc);
        symP->storage = SC_STATIC;
        symP->linkage = LINK_INTERNAL;
        symP->defLoc = loc;
    }
    else
    {
        symP = symNew("compound literal", SYM_VAR, typeP, loc);
    }
    symP->isComplit = 1;
    symP->used = 1;
    symP->defined = 1;
    symP->initP = checkedP;
    identP = treeNew(N_IDENT, loc);
    identP->symP = symP;
    identP->typeP = typeP;
    identP->isLvalue = 1;
    if( isStatic )
    {
        declP = treeNew(N_DECL, loc);
        declP->symP = symP;
        declP->aP = checkedP;
        checkAddPending(declP);
    }
    nP = treeNew(N_COMPLIT, loc);
    nP->typeP = typeP;
    nP->aP = checkedP;
    nP->bP = identP;
    nP->symP = symP;
    nP->op = isStatic;
    nP->isLvalue = 1;
    return nP;
}

// Functions

// Begins a function definition by declaring the function, opening its scope
// and, for a prototype, binding its parameters.
// functionParamsDone binds old-style ones once their declarations are read.
Symbol *
functionBegin(DeclSpec *specP, Declarator *dP, SrcLoc loc)
{
Type *baseP;
Type *typeP;
int storage;
Symbol *symP;
Symbol *paramSymP;
Param *pP;
int index;

    baseP = specP?specP->typeP:typeBasic(TY_INT);
    storage = specP?specP->storage:SC_NONE;
    if( specImplicitInt(specP) && !gCheckNoImplicitWarnings )
    {
        diagWarning(loc, "return type defaults to 'int'");
    }
    if( specP )
    {
        specPop();
    }
    typeP = buildType(baseP, dP);
    if( storage == SC_TYPEDEF )
    {
        diagError(loc, "function definition declared 'typedef'");
        storage = SC_NONE;
    }
    if( (typeP->kind != TY_FUNCTION) || !dP->firstP || (dP->firstP->kind != D_FUNCTION) )
    {
        diagError(loc, "'%s' is not a function, but is followed by a body", dP->nameP);
        typeP = typeFunction(typeBasic(TY_INT), NULL, 1, 0);
        gFuncParamsP = paramsNew(NULL, 0, 1);
    }
    else
    {
        gFuncParamsP = dP->firstP->paramsP;
    }
    symP = declareFunction(dP->nameP, typeP, storage, loc, 1, specP && specP->isInline);
    gFuncP = symP;
    gFuncTypeP = typeP;
    // So far an inline definition with external linkage, so C99 6.7.4p3's
    // limits apply to its body.
    gFuncInlineExt = ( symP->isInline && !symP->externDecl && (symP->linkage == LINK_EXTERNAL) );
    gFuncPendingP = gPendingP;
    gPendingP = NULL;
    gLabelsP = NULL;
    gLoopDepth = 0;
    gBreakDepth = 0;
    gSwitchP = NULL;
    gBodyNext = 1;

    symPushScope();
    if( !gFuncParamsP->isPrototype )
    {
        gOldParams = 1;
        return symP;
    }
    gOldParams = 0;
    index = 1;
    for( pP = gFuncParamsP->firstP; pP; pP = pP->nextP )
    {
        if( !pP->nameP )
        {
            diagError(pP->loc, "parameter name omitted");
        }
        else
        {
            if( !typeIsComplete(pP->typeP) )
            {
                diagError(pP->loc, "parameter %d ('%s') has incomplete type", index, pP->nameP);
            }
            paramSymP = symNew(pP->nameP, SYM_VAR, pP->typeP, pP->loc);
            paramSymP->isParam = 1;
            paramSymP->paramIndex = index;
            paramSymP->storage = pP->storage;
            symBind(paramSymP);
        }
        index++;
    }
    return symP;
}

// Gives each undeclared parameter C89's implicit int and binds them all,
// once the old-style parameter declarations are read.
void
functionParamsDone(void)
{
Param *pP;
Symbol *paramSymP;
int index;

    if( !gOldParams )
    {
        return;
    }
    gOldParams = 0;
    index = 1;
    for( pP = gFuncParamsP->firstP; pP; pP = pP->nextP )
    {
        if( !pP->typeP )
        {
            if( !gCheckNoImplicitWarnings )
            {
                diagWarning(pP->loc, "type of '%s' defaults to 'int'", pP->nameP);
            }
            pP->typeP = typeBasic(TY_INT);
        }
        paramSymP = symNew(pP->nameP, SYM_VAR, pP->typeP, pP->loc);
        paramSymP->isParam = 1;
        paramSymP->paramIndex = index;
        index++;
        paramSymP->storage = pP->storage;
        symBind(paramSymP);
    }
}

// Whether control can fall off a function's end is found by a walk of its
// statements, so -fsyntax-only warns too.
// A statement "completes" when control can leave it at its end.
// A return, a goto, a break and a continue do not, nor a call of exit, nor
// a loop whose test is absent or a nonzero constant and which no break of
// its own leaves.
// The walk errs toward "completes", so where it cannot tell, it warns.

static int stmtCompletes(Node *nP);

// Set by checkStmtCompletes alone.
// It says which calls never return, in place of isExitCall's three.
static int (*gNoReturnCallP)(Node *eP) = NULL;

// Returns nonzero when condP is an integer constant, its value in *valueP.
static int
condConstant(Node *condP, long long *valueP)
{
    if( isErr(condP) || (condP->kind != N_CONST) || !typeIsInteger(condP->typeP) )
    {
        return 0;
    }
    *valueP = taToValue(typeTaKind(condP->typeP), condP->bits);
    return 1;
}

// Returns nonzero when a loop's test is always true, absent from a for or
// an integer constant other than 0.
static int
condAlwaysTrue(Node *condP)
{
long long value;

    if( !condP )
    {
        return 1;
    }
    return ( condConstant(condP, &value) && (value != 0) );
}

// Returns nonzero when the expression statement's value is a call of exit,
// _Exit or abort, none of which returns.
static int
isExitCall(Node *eP)
{
const char *nameP;

    while( eP && ((eP->kind == N_CONV) || (eP->kind == N_CAST)) )
    {
        eP = eP->aP;
    }
    if( !eP || (eP->kind != N_CALL) )
    {
        return 0;
    }
    eP = eP->aP;
    while( eP && ((eP->kind == N_CONV) || (eP->kind == N_CAST)) )
    {
        eP = eP->aP;
    }
    if( !eP || (eP->kind != N_IDENT) || !eP->symP )
    {
        return 0;
    }
    nameP = eP->symP->nameP;
    return ( (strcmp(nameP, "exit") == 0) || (strcmp(nameP, "_Exit") == 0) || (strcmp(nameP, "abort") == 0) );
}

// Returns nonzero when the statement holds a jump of the kind, N_BREAK or
// N_CONTINUE, that leaves the statement itself.
// Notes:
// - A jump that a loop inside it takes, or for a break a switch, does not
//   count.
// - nP is one statement, and its nextP is not followed.
static int
stmtHasJump(Node *nP, NodeKind kind)
{
Node *itemP;

    if( !nP )
    {
        return 0;
    }
    switch( nP->kind )
    {
    case N_BREAK:
    case N_CONTINUE:
        return ( nP->kind == kind );
    case N_COMPOUND:
        for( itemP = nP->aP; itemP; itemP = itemP->nextP )
        {
            if( stmtHasJump(itemP, kind) )
            {
                return 1;
            }
        }
        return 0;
    case N_IF:
        return ( stmtHasJump(nP->bP, kind) || stmtHasJump(nP->cP, kind) );
    case N_SWITCH:
        // A break in a switch is the switch's.
        // A continue goes through it.
        return ( (kind == N_CONTINUE) && stmtHasJump(nP->bP, kind) );
    case N_CASE:
    case N_DEFAULT:
    case N_LABEL:
        return stmtHasJump(nP->aP, kind);
    default:
        // N_WHILE, N_DO and N_FOR take both kinds for their own.
        return 0;
    }
}

// Returns nonzero when the statement holds a label, a case or a default, by
// which control may enter it other than at its start.
static int
stmtHasLabel(Node *nP)
{
Node *itemP;

    if( !nP )
    {
        return 0;
    }
    switch( nP->kind )
    {
    case N_CASE:
    case N_DEFAULT:
    case N_LABEL:
        return 1;
    case N_COMPOUND:
        for( itemP = nP->aP; itemP; itemP = itemP->nextP )
        {
            if( stmtHasLabel(itemP) )
            {
                return 1;
            }
        }
        return 0;
    case N_IF:
        return ( stmtHasLabel(nP->bP) || stmtHasLabel(nP->cP) );
    case N_WHILE:
    case N_DO:
    case N_SWITCH:
        return stmtHasLabel(nP->bP);
    case N_FOR:
        return stmtHasLabel(nP->dP);
    default:
        return 0;
    }
}

// Returns nonzero when the switch body holds a default of this switch, not
// of a nested switch.
static int
switchHasDefault(Node *nP)
{
Node *itemP;

    if( !nP )
    {
        return 0;
    }
    switch( nP->kind )
    {
    case N_DEFAULT:
        return 1;
    case N_CASE:
    case N_LABEL:
        return switchHasDefault(nP->aP);
    case N_COMPOUND:
        for( itemP = nP->aP; itemP; itemP = itemP->nextP )
        {
            if( switchHasDefault(itemP) )
            {
                return 1;
            }
        }
        return 0;
    case N_IF:
        return ( switchHasDefault(nP->bP) || switchHasDefault(nP->cP) );
    case N_WHILE:
    case N_DO:
        return switchHasDefault(nP->bP);
    case N_FOR:
        return switchHasDefault(nP->dP);
    default:
        return 0;
    }
}

// Returns nonzero when control can reach the end of a list of block items,
// live saying whether it reaches the first.
// Notes:
// - An item is reached when the one before it completes or it is labeled.
// - An item not reached that holds a label is taken as reached, since a
//   goto or a case may enter it.
static int
listCompletes(Node *firstP, int live)
{
Node *itemP;

    for( itemP = firstP; itemP; itemP = itemP->nextP )
    {
        if( !live && stmtHasLabel(itemP) )
        {
            live = 1;
        }
        if( live )
        {
            live = stmtCompletes(itemP);
        }
    }
    return live;
}

// Returns nonzero when control can leave the statement at its end, taking
// it as entered at its start.
// nP is one statement, and its nextP is not followed.
static int
stmtCompletes(Node *nP)
{
long long value;
Node *deadP;

    if( !nP )
    {
        return 1;
    }
    switch( nP->kind )
    {
    case N_COMPOUND:
        return listCompletes(nP->aP, 1);
    case N_IF:
        // A constant test takes one arm, unless a label lets the other in.
        if( condConstant(nP->aP, &value) )
        {
            deadP = (value != 0)?nP->cP:nP->bP;
            if( !stmtHasLabel(deadP) )
            {
                return stmtCompletes((value != 0)?nP->bP:nP->cP);
            }
        }
        return ( stmtCompletes(nP->bP) || stmtCompletes(nP->cP) );
    case N_WHILE:
        return ( !condAlwaysTrue(nP->aP) || stmtHasJump(nP->bP, N_BREAK) );
    case N_FOR:
        return ( !condAlwaysTrue(nP->bP) || stmtHasJump(nP->dP, N_BREAK) );
    case N_DO:
        if( stmtHasJump(nP->bP, N_BREAK) )
        {
            return 1;
        }
        if( condAlwaysTrue(nP->aP) )
        {
            return 0;
        }
        // The test is reached by the body's end or by a continue.
        return ( stmtCompletes(nP->bP) || stmtHasJump(nP->bP, N_CONTINUE) );
    case N_SWITCH:
        // With no default, a value no case matches leaves immediately.
        if( stmtHasJump(nP->bP, N_BREAK) || !switchHasDefault(nP->bP) )
        {
            return 1;
        }
        // Control enters the body only at its labels.
        if( nP->bP && (nP->bP->kind == N_COMPOUND) )
        {
            return listCompletes(nP->bP->aP, 0);
        }
        return stmtCompletes(nP->bP);
    case N_CASE:
    case N_DEFAULT:
    case N_LABEL:
        return stmtCompletes(nP->aP);
    case N_GOTO:
    case N_BREAK:
    case N_CONTINUE:
    case N_RETURN:
        return 0;
    case N_EXPRSTMT:
        return !(gNoReturnCallP?gNoReturnCallP(nP->aP):isExitCall(nP->aP));
    default:
        return 1;
    }
}

// Returns nonzero when control can leave the statement at its end, an
// expression statement that noReturnCallP finds a call that never returns
// taken as not completing.
// Notes:
// - callgraph.c asks it of each function's body.
// - The function-end warning keeps its fixed test of exit, _Exit and abort.
int
checkStmtCompletes(Node *nP, int (*noReturnCallP)(Node *eP))
{
int completes;

    gNoReturnCallP = noReturnCallP;
    completes = stmtCompletes(nP);
    gNoReturnCallP = NULL;
    return completes;
}

// Notes where the compound statement just read closes, for a function
// body's "control reaches end" warning.
void
checkBraceClose(SrcLoc loc)
{
    gCloseLoc = loc;
}

// Returns nonzero when typeP is a pointer to a pointer to a plain char, any
// of the three qualified, an array of pointers counting as the pointer it
// is adjusted to.
static int
isCharPtrPtr(Type *typeP)
{
    if( !typeP || ((typeP->kind != TY_POINTER) && (typeP->kind != TY_ARRAY)) )
    {
        return 0;
    }
    typeP = typeP->baseP;
    if( !typeP || (typeP->kind != TY_POINTER) )
    {
        return 0;
    }
    return ( typeP->baseP && (typeP->baseP->kind == TY_CHAR) );
}

// Checks a definition of the program's main, which takes no parameters or
// (int, char **), and records the count for the back end.
// The back end gives a main with two parameters its command line.
static void
checkMainParams(Symbol *symP)
{
Param *pP;
int count;

    if( (strcmp(symP->nameP, "main") != 0) || (symP->linkage != LINK_EXTERNAL) || !gFuncParamsP )
    {
        return;
    }
    count = 0;
    for( pP = gFuncParamsP->firstP; pP; pP = pP->nextP )
    {
        count++;
    }
    pP = gFuncParamsP->firstP;
    if( gFuncParamsP->isVariadic
        || ((count != 0) && ((count != 2) || !pP->typeP || (pP->typeP->kind != TY_INT) || !isCharPtrPtr(pP->nextP->typeP))) )
    {
        diagError(symP->loc, "'main' takes no parameters, or (int, char **)");
        count = 0;
    }
    gCheckMainParams = count;
}

// Finishes a function definition, reporting labels used and never defined,
// and closes its scope.
// Returns the tag definitions read in its specifiers, then the N_FUNCDEF.
Node *
functionEnd(Symbol *symP, Node *bodyP)
{
Node *nP;
Label *labelP;

    checkMainParams(symP);
    setjmpRefuseRest();
    for( labelP = gLabelsP; labelP; labelP = labelP->nextP )
    {
        if( labelP->used && !labelP->defined )
        {
            diagError(labelP->useLoc, "label '%s' used but not defined", labelP->nameP);
        }
    }
    // main is exempt, since it returns what AC holds.
    if( !gCheckNoImplicitWarnings && gFuncTypeP && gFuncTypeP->baseP && (gFuncTypeP->baseP->kind != TY_VOID)
        && (strcmp(symP->nameP, "main") != 0) && stmtCompletes(bodyP) )
    {
        diagWarning(gCloseLoc, "control reaches end of non-void function");
    }
    symPopScope();
    nP = treeNew(N_FUNCDEF, symP->loc);
    nP->symP = symP;
    nP->aP = bodyP;
    nP->typeP = gFuncTypeP;
    nP = treeAppend(gFuncPendingP, nP);
    gFuncPendingP = NULL;
    gFuncP = NULL;
    gFuncInlineExt = 0;
    gFuncTypeP = NULL;
    gLabelsP = NULL;
    return nP;
}

// Finishes a translation unit, giving an array of unknown size one element,
// as C says, and reporting an object of incomplete type or a static
// function used but not defined.
Node *
checkUnitEnd(Node *itemsP)
{
Node *nP;
Symbol *symP;

    placedNone();
    itemsP = treeAppend(itemsP, checkTakePending(NULL));
    for( nP = itemsP; nP; nP = nP->nextP )
    {
        if( (nP->kind != N_DECL) || nP->symP->endChecked )
        {
            continue;
        }
        symP = nP->symP;
        symP->endChecked = 1;
        if( (symP->kind == SYM_VAR) && (symP->storage != SC_EXTERN) )
        {
            if( (symP->typeP->kind == TY_ARRAY) && (symP->typeP->arrayLen < 0) )
            {
                diagWarning(symP->loc, "array '%s' assumed to have one element", symP->nameP);
                symP->typeP = typeArray(symP->typeP->baseP, 1);
            }
            else if( !typeIsComplete(symP->typeP) )
            {
                diagError(symP->loc, "storage size of '%s' isn't known", symP->nameP);
            }
        }
        if( (symP->kind == SYM_FUNC) && (symP->linkage == LINK_INTERNAL) && symP->used && !symP->defined )
        {
            diagWarning(symP->loc, "'%s' used but never defined", symP->nameP);
        }
    }
    for( nP = itemsP; nP; nP = nP->nextP )
    {
        if( ((nP->kind != N_DECL) && (nP->kind != N_FUNCDEF)) || !nP->symP || (nP->symP->kind != SYM_FUNC) )
        {
            continue;
        }
        symP = nP->symP;
        if( !symP->isInline || symP->inlineChecked )
        {
            continue;
        }
        symP->inlineChecked = 1;
        if( !symP->defined )
        {
            diagWarning(symP->loc, "inline function '%s' declared but never defined", symP->nameP);
        }
        else if( !symP->externDecl && (symP->linkage == LINK_EXTERNAL) )
        {
            // An inline definition, local to this file, which its calls may
            // use.
            // The external definition is another file's (C99 6.7.4p7).
            symP->inlineDef = 1;
        }
    }
    return itemsP;
}

// Statements

// Opens a block.
// A function's body shares the scope of its parameters.
void
blockBegin(void)
{
    if( gBlockDepth >= (int)sizeof(gBlockOwnsScope) )
    {
        diagFatal("blocks nested too deeply");
    }
    if( gBodyNext )
    {
        gBodyNext = 0;
        gBlockOwnsScope[gBlockDepth] = 0;
    }
    else
    {
        symPushScope();
        gBlockOwnsScope[gBlockDepth] = 1;
    }
    gBlockDepth++;
}

// Closes a block.
void
blockEnd(void)
{
    if( gBlockDepth > 0 )
    {
        gBlockDepth--;
        if( gBlockOwnsScope[gBlockDepth] )
        {
            symPopScope();
        }
    }
}

// Returns the node of a compound statement.
Node *
stmtCompound(Node *itemsP, SrcLoc loc)
{
Node *nP;

    nP = treeNew(N_COMPOUND, loc);
    nP->aP = itemsP;
    return nP;
}

// Returns the node of an expression statement, whose value is discarded.
Node *
stmtExpr(Node *exprP, SrcLoc loc)
{
Node *nP;

    setjmpAllowStmt(exprP);
    nP = treeNew(N_EXPRSTMT, loc);
    nP->aP = exprP;
    return nP;
}

// Returns the node of the null statement.
Node *
stmtNull(SrcLoc loc)
{
    return treeNew(N_NULLSTMT, loc);
}

// The am1 directives an __asm line may not hold.
// Each line must be one machine word, since banks.c measures a function's
// code word by word, and the block must not move the location or open a
// scope.
static const char *const gAsmDirectives[] =
{
    "text", "ascii", "type340", "table", "var", "bank", "thisbank", "loc",
    "local", "addloc", "addlocal", "priv", "private", "endloc", "endlocal",
    "assert", "start", "stop", "constants", "variables", NULL
};

// Returns nonzero when c may start a C name.
static int
asmNameStart(unsigned int c)
{
    return ( ((c >= 'a') && (c <= 'z')) || ((c >= 'A') && (c <= 'Z')) || (c == '_') );
}

// Returns nonzero when c may continue a C name.
static int
asmNameChar(unsigned int c)
{
    return ( asmNameStart(c) || ((c >= '0') && (c <= '9')) );
}

// Returns the object a %name in an __asm text names, as an N_IDENT node.
// Returns NULL, with the error given, for anything else.
static Node *
asmName(const char *nameP, SrcLoc loc)
{
Symbol *symP;
Node *nP;

    nameP = symIntern(nameP, (int)strlen(nameP));
    symP = symLookup(nameP);
    if( !symP )
    {
        diagError(loc, "'%s' undeclared", nameP);
        return NULL;
    }
    if( symP->kind == SYM_FUNC )
    {
        diagError(loc, "__asm: '%s' is a function; %%name names an object", nameP);
        return NULL;
    }
    if( symP->kind != SYM_VAR )
    {
        diagError(loc, "__asm: '%s' is not an object", nameP);
        return NULL;
    }
    symP->used = 1;
    nP = treeNew(N_IDENT, loc);
    nP->symP = symP;
    nP->typeP = symP->typeP;
    nP->isLvalue = 1;
    return nP;
}

// Checks one statement of an __asm text, %names already marked, which must
// be one machine word or none, such as a label, a comment or nothing.
// number is its line in the text, for the messages.
static void
asmCheckLine(const char *lineP, size_t len, int number, SrcLoc loc)
{
AsmLine line;
size_t word;
int i;

    treeAsmLine(lineP, len, &line);
    if( line.codeLen == 0 )
    {
        return;
    }
    if( line.codeP[0] == '#' )
    {
        diagError(loc, "__asm line %d: a preprocessor line is not allowed", number);
        return;
    }
    for( word = 0; (word < line.codeLen) && asmNameChar((unsigned char)line.codeP[word]); word++ )
    {
    }
    for( i = 0; gAsmDirectives[i]; i++ )
    {
        if( (strlen(gAsmDirectives[i]) == word) && (strncmp(line.codeP, gAsmDirectives[i], word) == 0) )
        {
            diagError(loc, "__asm line %d: '%s' is an am1 directive; each line must be one machine word", number,
                      gAsmDirectives[i]);
            return;
        }
    }
    for( word = 0; (word + 1) < line.codeLen; word++ )
    {
        if( (line.codeP[word] == '%') && (line.codeP[word + 1] == '%') )
        {
            diagError(loc, "__asm line %d: an am1 %%%% directive is not allowed", number);
            return;
        }
    }
    if( line.codeP[line.codeLen - 1] == '/' )
    {
        diagError(loc, "__asm line %d: an origin ('/') is not allowed", number);
    }
}

// Returns the node of __asm("..."), am1 lines emitted where the statement
// stands, or NULL when its text is wrong, reported.
// Each line is checked here, so the generator writes only good text.
static Node *
asmNode(StrLit *strP, SrcLoc loc)
{
char *textP;
char *nameP;
Node *listP;
Node *identP;
Node *nP;
unsigned int c;
size_t n;
size_t start;
int i;
int j;
int number;
int bad;
int inComment;

    // Each %name is looked up in scope and marked '\001' in the text kept
    // for the generator, its N_IDENT node added to aP in order.
    // %% is am1's %.
    textP = treeAlloc(strP->len + 1);
    nameP = treeAlloc(strP->len + 1);
    listP = NULL;
    n = 0;
    bad = 0;
    for( i = 0; i < strP->len; i++ )
    {
        c = strP->charsP[i];
        if( (c > 0176) || ((c < 040) && (c != '\n') && (c != '\t')) || (c == '\001') )
        {
            diagError(loc, "__asm: '\\%03o' is not a character am1 reads", c);
            bad = 1;
            continue;
        }
        if( c != '%' )
        {
            textP[n++] = (char)c;
            continue;
        }
        if( ((i + 1) < strP->len) && (strP->charsP[i + 1] == '%') )
        {
            textP[n++] = '%';
            i++;
            continue;
        }
        if( ((i + 1) >= strP->len) || !asmNameStart(strP->charsP[i + 1]) )
        {
            diagError(loc, "__asm: '%%' must be followed by a name, or by '%%%%' for am1's own");
            bad = 1;
            continue;
        }
        for( j = 0; ((i + 1) < strP->len) && asmNameChar(strP->charsP[i + 1]); j++, i++ )
        {
            nameP[j] = (char)strP->charsP[i + 1];
        }
        nameP[j] = '\0';
        identP = asmName(nameP, loc);
        if( !identP )
        {
            bad = 1;
            continue;
        }
        listP = treeAppend(listP, identP);
        textP[n++] = '\001';
    }
    textP[n] = '\0';
    // Each statement is checked alone.
    // A line's end ends one, and so does a ';' before the line's "//"
    // comment, as in am1.
    // The ';' becomes a line's end in the text kept, so the generator and
    // banks.c see one statement a line.
    // number counts the text's lines, for the messages.
    number = 1;
    start = 0;
    inComment = 0;
    for( i = 0; ; i++ )
    {
        if( (textP[i] == '/') && (textP[i + 1] == '/') )
        {
            inComment = 1;
        }
        if( (textP[i] == ';') && !inComment )
        {
            asmCheckLine(textP + start, (size_t)i - start, number, loc);
            textP[i] = '\n';
            start = (size_t)i + 1;
            continue;
        }
        if( (textP[i] == '\n') || (textP[i] == '\0') )
        {
            asmCheckLine(textP + start, (size_t)i - start, number, loc);
            if( textP[i] == '\0' )
            {
                break;
            }
            number++;
            start = (size_t)i + 1;
            inComment = 0;
        }
    }
    if( bad )
    {
        return NULL;
    }
    nP = treeNew(N_ASM, loc);
    nP->strP = strP;
    nP->nameP = textP;
    nP->aP = listP;
    return nP;
}

// Returns the node of the statement __asm("..."), or a null statement's when
// its text is wrong.
Node *
stmtAsm(StrLit *strP, SrcLoc loc)
{
Node *nP;

    nP = asmNode(strP, loc);
    return ( nP?nP:stmtNull(loc) );
}

// Returns the node of an __asm outside a function, placed at the address the
// #pragma address before it gives, or NULL when it is wrong, reported.
Node *
asmAtFileScope(StrLit *strP, SrcLoc loc)
{
Node *nP;

    nP = asmNode(strP, loc);
    placedTake(loc, nP);
    return nP;
}

static Node *rvalue(Node *nP);

// Checks a controlling expression, a value of scalar type tested against
// zero.
static Node *
checkCondition(Node *condP)
{
Node *rP;

    rP = rvalue(condP);
    if( isErr(rP) )
    {
        return rP;
    }
    setjmpAllowTest(rP);
    if( !typeIsScalar(rP->typeP) )
    {
        diagError(rP->loc, "used %s type value where scalar is required", typeIsStructOrUnion(rP->typeP)?"struct":"non-scalar");
        return errNode(rP->loc);
    }
    return rP;
}

// Returns the node of an if statement.
Node *
stmtIf(Node *condP, Node *thenP, Node *elseP, SrcLoc loc)
{
Node *nP;

    nP = treeNew(N_IF, loc);
    nP->aP = checkCondition(condP);
    nP->bP = thenP;
    nP->cP = elseP;
    return nP;
}

// Enters a loop's body, giving break and continue a target.
void
loopBegin(void)
{
    gLoopDepth++;
    gBreakDepth++;
}

// Leaves a loop's body.
static void
loopEnd(void)
{
    gLoopDepth--;
    gBreakDepth--;
}

// Returns the node of a while statement.
Node *
stmtWhile(Node *condP, Node *bodyP, SrcLoc loc)
{
Node *nP;

    loopEnd();
    nP = treeNew(N_WHILE, loc);
    nP->aP = checkCondition(condP);
    nP->bP = bodyP;
    return nP;
}

// Returns the node of a do statement.
Node *
stmtDo(Node *bodyP, Node *condP, SrcLoc loc)
{
Node *nP;

    loopEnd();
    nP = treeNew(N_DO, loc);
    nP->aP = checkCondition(condP);
    nP->bP = bodyP;
    return nP;
}

// Returns the node of a for statement.
// Any of its three expressions may be absent.
Node *
stmtFor(Node *initP, Node *condP, Node *stepP, Node *bodyP, SrcLoc loc)
{
Node *nP;

    loopEnd();
    nP = treeNew(N_FOR, loc);
    nP->aP = initP;
    nP->bP = condP?checkCondition(condP):NULL;
    nP->cP = stepP;
    nP->dP = bodyP;
    return nP;
}

// Returns the node of a for statement whose first clause is a declaration,
// as the block C99 makes of it (6.8.5p3).
// Notes:
// - The block holds the declaration and a for with no first clause, so
//   nothing past the checks sees anything new.
// - The grammar opened its scope before the declaration and closes it after
//   the body.
Node *
stmtForDecl(Node *declsP, Node *condP, Node *stepP, Node *bodyP, SrcLoc loc)
{
Node *forP;

    forP = stmtFor(NULL, condP, stepP, bodyP, loc);
    return stmtCompound(treeAppend(declsP, forP), loc);
}

// Enters a switch.
// Its controlling expression, promoted, is the type each case value
// converts to.
Node *
switchBegin(Node *exprP, SrcLoc loc)
{
Node *nP;
SwitchCtx *ctxP;
Type *typeP;

    nP = treeNew(N_SWITCH, loc);
    typeP = typeBasic(TY_INT);
    if( !isErr(exprP) )
    {
        if( !typeIsIntArith(exprP->typeP) )
        {
            diagError(exprP->loc, "switch quantity not an integer");
            exprP = errNode(exprP->loc);
        }
        else
        {
            typeP = typePromote(exprP->typeP);
            exprP = convAssign(exprP, typeP, exprP->loc, "switch");
            setjmpAllowTest(exprP);
        }
    }
    nP->aP = exprP;
    nP->typeP = typeP;
    ctxP = treeAlloc(sizeof(SwitchCtx));
    ctxP->typeP = typeP;
    ctxP->outerP = gSwitchP;
    gSwitchP = ctxP;
    gBreakDepth++;
    return nP;
}

// Finishes a switch statement.
Node *
stmtSwitch(Node *switchP, Node *bodyP)
{
    if( gSwitchP )
    {
        gSwitchP = gSwitchP->outerP;
    }
    gBreakDepth--;
    switchP->bP = bodyP;
    return switchP;
}

// Returns the node of a case label, an integer constant converted to the
// switch's type and unique within it.
Node *
stmtCase(Node *valueP, Node *stmtP, SrcLoc loc)
{
Node *nP;
Node *convP;
SwitchCase *caseP;
long long value;

    nP = treeNew(N_CASE, loc);
    nP->aP = stmtP;
    nP->typeP = typeBasic(TY_INT);
    if( !gSwitchP )
    {
        diagError(loc, "case label not within a switch statement");
        return nP;
    }
    if( isErr(valueP) )
    {
        return nP;
    }
    if( !typeIsInteger(valueP->typeP) || (valueP->kind != N_CONST) )
    {
        diagError(valueP->loc, "case label does not reduce to an integer constant");
        return nP;
    }
    convP = convAssign(valueP, gSwitchP->typeP, valueP->loc, "case label");
    if( isErr(convP) || (convP->kind != N_CONST) )
    {
        return nP;
    }
    nP->typeP = gSwitchP->typeP;
    nP->bits = taNormalize(typeTaKind(nP->typeP), convP->bits);
    value = taToValue(typeTaKind(nP->typeP), nP->bits);
    for( caseP = gSwitchP->casesP; caseP; caseP = caseP->nextP )
    {
        if( caseP->value == value )
        {
            diagError(valueP->loc, "duplicate case value");
            return nP;
        }
    }
    caseP = treeAlloc(sizeof(SwitchCase));
    caseP->value = value;
    caseP->nextP = gSwitchP->casesP;
    gSwitchP->casesP = caseP;
    return nP;
}

// Returns the node of a default label.
Node *
stmtDefault(Node *stmtP, SrcLoc loc)
{
Node *nP;

    nP = treeNew(N_DEFAULT, loc);
    nP->aP = stmtP;
    if( !gSwitchP )
    {
        diagError(loc, "'default' label not within a switch statement");
    }
    else if( gSwitchP->hasDefault )
    {
        diagError(loc, "multiple default labels in one switch");
    }
    else
    {
        gSwitchP->hasDefault = 1;
    }
    return nP;
}

// Returns the function's label of the name, created on first mention.
static Label *
labelFind(const char *nameP)
{
Label *labelP;

    for( labelP = gLabelsP; labelP; labelP = labelP->nextP )
    {
        if( labelP->nameP == nameP )
        {
            return labelP;
        }
    }
    labelP = treeAlloc(sizeof(Label));
    labelP->nameP = nameP;
    labelP->nextP = gLabelsP;
    gLabelsP = labelP;
    return labelP;
}

// Returns the node of a labeled statement.
Node *
stmtLabel(const char *nameP, Node *stmtP, SrcLoc loc)
{
Node *nP;
Label *labelP;

    labelP = labelFind(nameP);
    if( labelP->defined )
    {
        diagError(loc, "duplicate label '%s'", nameP);
    }
    labelP->defined = 1;
    nP = treeNew(N_LABEL, loc);
    nP->nameP = nameP;
    nP->aP = stmtP;
    return nP;
}

// Returns the node of a goto statement.
// Its label may come later in the function.
Node *
stmtGoto(const char *nameP, SrcLoc loc)
{
Node *nP;
Label *labelP;

    labelP = labelFind(nameP);
    if( !labelP->used )
    {
        labelP->used = 1;
        labelP->useLoc = loc;
    }
    nP = treeNew(N_GOTO, loc);
    nP->nameP = nameP;
    return nP;
}

// Returns the node of a break statement.
Node *
stmtBreak(SrcLoc loc)
{
    if( gBreakDepth <= 0 )
    {
        diagError(loc, "break statement not within loop or switch");
    }
    return treeNew(N_BREAK, loc);
}

// Returns the node of a continue statement.
Node *
stmtContinue(SrcLoc loc)
{
    if( gLoopDepth <= 0 )
    {
        diagError(loc, "continue statement not within a loop");
    }
    return treeNew(N_CONTINUE, loc);
}

// Returns nonzero when the lvalue nP designates an automatic or a
// parameter, a variable of the frame, or part of one, through members and
// subscripts, or an automatic compound literal.
static int
isFrameLvalue(Node *nP)
{
Node *sumP;

    for( ;; )
    {
        if( nP->kind == N_MEMBER )
        {
            nP = nP->aP;
        }
        else if( (nP->kind == N_DEREF) && nP->aP )
        {
            // a[i] is *(a + i), the array's object when a decays.
            sumP = nP->aP;
            if( ((sumP->kind == N_ADD) || (sumP->kind == N_SUB)) && sumP->aP && sumP->bP )
            {
                sumP = typeIsPointer(sumP->aP->typeP)?sumP->aP:sumP->bP;
            }
            if( !(((sumP->kind == N_CONV) || (sumP->kind == N_CAST)) && (sumP->op == CV_DECAY)) )
            {
                return 0;
            }
            nP = sumP->aP;
        }
        else
        {
            break;
        }
    }
    if( nP->kind == N_COMPLIT )
    {
        return !nP->op;
    }
    return ( (nP->kind == N_IDENT) && nP->symP && (nP->symP->kind == SYM_VAR) && !hasStaticDuration(nP->symP) );
}

// Returns nonzero when a returned pointer value is the address of an
// automatic or a parameter, &x or an array of the frame decayed.
// Notes:
// - It looks through conversions and casts, a constant or variable added or
//   subtracted, and either arm of a conditional.
// - An address first stored elsewhere is not followed.
static int
isFrameAddress(Node *nP)
{
    while( nP && ((nP->kind == N_CONV) || (nP->kind == N_CAST)) && (nP->op != CV_DECAY)
           && ((nP->op == CV_NONE) || (nP->op == CV_PTR) || (nP->op == CV_BYTE2WORD) || (nP->op == CV_WORD2BYTE)) )
    {
        nP = nP->aP;
    }
    if( !nP || isErr(nP) )
    {
        return 0;
    }
    switch( nP->kind )
    {
    case N_ADDR:
        return ( nP->aP && isFrameLvalue(nP->aP) );
    case N_CONV:
    case N_CAST:
        return ( (nP->op == CV_DECAY) && nP->aP && isFrameLvalue(nP->aP) );
    case N_ADD:
    case N_SUB:
        if( !typeIsPointer(nP->typeP) )
        {
            return 0;
        }
        return ( typeIsPointer(nP->aP->typeP)?isFrameAddress(nP->aP):isFrameAddress(nP->bP) );
    case N_COND:
        return ( isFrameAddress(nP->bP) || isFrameAddress(nP->cP) );
    default:
        return 0;
    }
}

// Returns the node of a return statement, its value converted to the
// function's result type.
Node *
stmtReturn(Node *exprP, SrcLoc loc)
{
Node *nP;
Type *resultP;

    nP = treeNew(N_RETURN, loc);
    resultP = gFuncTypeP?gFuncTypeP->baseP:typeBasic(TY_INT);
    if( exprP )
    {
        if( resultP->kind == TY_VOID )
        {
            if( !isErr(exprP) && (exprP->typeP->kind != TY_VOID) )
            {
                diagError(loc, "'return' with a value, in function returning void");
            }
            nP->aP = exprP;
        }
        else
        {
            nP->aP = convAssign(exprP, resultP, loc, "return");
            if( typeIsPointer(resultP) && !gCheckNoLocalWarnings && isFrameAddress(nP->aP) )
            {
                diagWarning(loc, "function returns address of local variable");
            }
        }
    }
    else if( resultP->kind != TY_VOID )
    {
        diagWarning(loc, "'return' with no value, in function returning non-void");
    }
    return nP;
}

// Expressions

// Returns the bit-field nP designates, or NULL when it is not one.
static Member *
fieldOf(Node *nP)
{
    if( (nP->kind == N_MEMBER) && nP->memberP && nP->memberP->isField )
    {
        return nP->memberP;
    }
    return NULL;
}

// Returns nonzero when nP's value is an unsigned bit-field's of 17 bits or
// fewer, the field, or an assignment or step of one, whose value is the
// field's as stored.
// Notes:
// - An 18-bit field fills its word, and its value is the member's unsigned
//   int.
static int
isUnsignedFieldValue(Node *nP)
{
Node *lvP;
Member *mP;

    switch( nP->kind )
    {
    case N_ASSIGN:
    case N_OPASSIGN:
    case N_PREINC:
    case N_PREDEC:
    case N_POSTINC:
    case N_POSTDEC:
        lvP = nP->aP;
        break;
    default:
        lvP = nP;
        break;
    }
    mP = fieldOf(lvP);
    return ( mP && (mP->bitWidth < BITS_PER_WORD) && (typeUnqualified(lvP->typeP)->kind == TY_UINT) );
}

static Node *t340Address(Node *tP, Type *typeP);

// Returns the value of an expression, an array becoming a pointer to its
// first element, a function a pointer to it, and qualifiers dropping from
// the type.
// Notes:
// - An unsigned bit-field's value of 17 bits or fewer is an int, which
//   holds all its values (C99 6.3.1.1).
static Node *
rvalue(Node *nP)
{
Node *convP;
Type *typeP;

    if( isErr(nP) )
    {
        return nP;
    }
    if( isUnsignedFieldValue(nP) )
    {
        convP = treeNew(N_CONV, nP->loc);
        convP->op = CV_INT;
        convP->typeP = typeBasic(TY_INT);
        convP->aP = nP;
        return convP;
    }
    typeP = nP->typeP;
    if( (nP->kind == N_TYPE340) && (typeP->kind == TY_ARRAY) )
    {
        return t340Address(nP, typePointer(typeP->baseP));
    }
    if( typeP->kind == TY_ARRAY )
    {
        convP = treeNew(N_CONV, nP->loc);
        convP->op = CV_DECAY;
        convP->typeP = typePointer(typeP->baseP);
        convP->aP = nP;
        return convP;
    }
    if( typeP->kind == TY_FUNCTION )
    {
        convP = treeNew(N_CONV, nP->loc);
        convP->op = CV_FUNC2PTR;
        convP->typeP = typePointer(typeP);
        convP->aP = nP;
        return convP;
    }
    if( nP->isLvalue && typeIsStructOrUnion(typeP) && !typeIsComplete(typeP) )
    {
        diagError(nP->loc, "invalid use of undefined type '%s'", typeName(typeP));
        return errNode(nP->loc);
    }
    if( typeP->quals )
    {
        nP->typeP = typeUnqualified(typeP);
    }
    return nP;
}

// Returns the conversion kind between two pointer types.
static ConvKind
pointerConv(Type *fromP, Type *toP)
{
int fromByte;
int toByte;

    fromByte = typeIsByteAddressed(fromP);
    toByte = typeIsByteAddressed(toP);
    if( fromByte && !toByte )
    {
        return CV_BYTE2WORD;
    }
    if( !fromByte && toByte )
    {
        return CV_WORD2BYTE;
    }
    return CV_PTR;
}

// Returns a constant integer's pattern as a pointer, its word as gen.c's
// CV_INT2PTR leaves it.
// That is a long's low word, and for a signed type a -0 made null.
static TaBits
convFoldInt2Ptr(Type *fromP, TaBits bits)
{
TaKind kind;

    kind = typeTaKind(fromP);
    bits = taConvert(kind, bits, TA_W18);
    return ( taIsSigned(kind)?taNormalize(TA_S18, bits):bits );
}

// Reports a floating error condition met while folding, as an error under
// -fpcheck, since the program would stop there, else as a warning.
static void
floatCondition(SrcLoc loc, const char *textP, Type *fromP, Type *toP)
{
    if( gGenFpCheck )
    {
        diagError(loc, textP, typeName(fromP), typeName(toP));
    }
    else
    {
        diagWarning(loc, textP, typeName(fromP), typeName(toP));
    }
}

// Returns a constant converted between an arithmetic type and a floating
// one.
// Notes:
// - An integer becomes a double exactly.
// - A float keeps 27 bits, rounded.
// - A floating value becomes an integer truncated toward zero, the largest
//   value with the sign when out of range.
static Node *
foldFloatConv(Node *nP, Type *fromP, Type *toP)
{
TaBits bits;
TaStatus status;

    bits = nP->bits;
    status = TA_OK;
    if( !typeIsFloating(fromP) )
    {
        bits = taFloatFromInt(typeTaKind(fromP), bits);
    }
    if( toP->kind == TY_FLOAT )
    {
        bits = taFloatToFloat(bits, &status);
    }
    else if( !typeIsFloating(toP) )
    {
        bits = taFloatToInt(bits, typeTaKind(toP), &status);
    }
    if( status == TA_OVERFLOW )
    {
        floatCondition(nP->loc, "overflow in conversion from '%s' to '%s'", fromP, toP);
    }
    return treeConst(nP->loc, toP, bits);
}

static Node *convertTo(Node *nP, Type *toP, int isCast);

// Returns a scalar converted to _Bool (C99 6.3.1.2), 0 when it compares
// equal to 0, 1 otherwise, so it is the test nP != 0.
static Node *
convertToBool(Node *nP, Type *fromP, Type *toP, int isCast)
{
Node *testP;
Node *convP;

    // A __word, which has no comparisons, is tested as the int of its bits.
    if( fromP->kind == TY_WORD )
    {
        nP = convertTo(nP, typeBasic(TY_INT), 0);
    }
    // Every scalar type already has the test.
    // A -0 is 0, a long tests both words, a floating value tests against
    // 0.0, a pointer against the null pointer, and a constant is folded.
    // The test's int, 0 or 1, is the _Bool's bits, so the conversion around
    // it, CV_NONE, writes no code.
    testP = exprBinary(N_NE, nP, treeConst(nP->loc, typeBasic(TY_INT), 0), nP->loc);
    if( isErr(testP) )
    {
        return testP;
    }
    if( testP->kind == N_CONST )
    {
        return treeConst(nP->loc, toP, testP->bits);
    }
    convP = treeNew(isCast?N_CAST:N_CONV, nP->loc);
    convP->op = CV_NONE;
    convP->typeP = toP;
    convP->aP = testP;
    return convP;
}

// Returns nonzero when nP, of the signed integer type fromP, is a ~ result
// whose conversion to toP, an unsigned integer type, C makes by value.
// Such a result is a ~ node, or a constant folded from one.
// Notes:
// - By value, a ones' complement ~F as an unsigned is its bits plus 1, so
//   the usual x &= ~F keeps F's lowest bit and clears the bits below it.
static int
isComplementToUnsigned(Node *nP, Type *fromP, Type *toP)
{
    if( !typeIsInteger(fromP) || !taIsSigned(typeTaKind(fromP)) )
    {
        return 0;
    }
    if( (toP->kind != TY_CHAR) && (toP->kind != TY_UCHAR) && (toP->kind != TY_USHORT) && (toP->kind != TY_UINT) && (toP->kind != TY_ULONG) )
    {
        return 0;
    }
    return ( (nP->kind == N_COMPL) || ((nP->kind == N_CONST) && (nP->op == CONST_COMPL)) );
}

// Returns nP, a ~ result of the signed type fromP, converted to the unsigned
// toP by its bits, as #pragma complement(bits) asks.
// Notes:
// - A long's bits go to an unsigned long as they are, as a rotate's do, and
//   an int is first widened by value, which copies its sign into the high
//   word.
// - A one-word or char type takes them through __word, whose conversions
//   keep the bits, a long first narrowed to int by value.
static Node *
complementByBits(Node *nP, Type *fromP, Type *toP, int isCast)
{
Node *convP;

    if( toP->kind == TY_ULONG )
    {
        if( fromP->kind != TY_LONG )
        {
            nP = convertTo(nP, typeBasic(TY_LONG), 0);
        }
        if( nP->kind == N_CONST )
        {
            return treeConst(nP->loc, toP, nP->bits);
        }
        convP = treeNew(isCast?N_CAST:N_CONV, nP->loc);
        convP->op = CV_NONE;
        convP->typeP = toP;
        convP->aP = nP;
        return convP;
    }
    if( fromP->kind == TY_LONG )
    {
        nP = convertTo(nP, typeBasic(TY_INT), 0);
    }
    nP = convertTo(nP, typeBasic(TY_WORD), 0);
    return convertTo(nP, toP, isCast);
}

// Returns 0 when textP, a #pragma line's text after "pragma", is another
// pragma, 1 when it is complement(bits), and -1 when it is complement
// written any other way.
static int
complementPragmaText(const char *textP)
{
const char *pP;

    if( (strncmp(textP, "complement", 10) != 0) || ((textP[10] != '(') && (textP[10] != ' ') && (textP[10] != '\t') && (textP[10] != '\n') && (textP[10] != '\0')) )
    {
        return 0;
    }
    pP = (textP + 10);
    while( (*pP == ' ') || (*pP == '\t') )
    {
        pP++;
    }
    if( strncmp(pP, "(bits)", 6) != 0 )
    {
        return -1;
    }
    pP += 6;
    while( (*pP == ' ') || (*pP == '\t') )
    {
        pP++;
    }
    return ( ((*pP == '\n') || (*pP == '\0'))?1:-1 );
}

// Takes a #pragma line's text after "pragma" when it is complement, which
// the scan of the program's files has already acted on, its error at loc.
// Returns 1 when the pragma is complement, else 0.
int
checkComplementPragma(SrcLoc loc, const char *textP)
{
int form;

    form = complementPragmaText(textP);
    if( form < 0 )
    {
        diagError(loc, "#pragma complement takes (bits) alone");
    }
    return ( form != 0 );
}

// Sets #pragma complement(bits) when the preprocessed text [textP, textP +
// len) of one of the program's files holds it, before any is checked.
// A line is taken as the lexer takes a #pragma, from its start.
void
checkComplementScan(const char *textP, size_t len)
{
const char *pP;
const char *endP;
const char *lineEndP;
char line[128];
size_t n;

    pP = textP;
    endP = (textP + len);
    while( pP < endP )
    {
        lineEndP = memchr(pP, '\n', (size_t)(endP - pP));
        if( !lineEndP )
        {
            lineEndP = endP;
        }
        while( (pP < lineEndP) && ((*pP == ' ') || (*pP == '\t')) )
        {
            pP++;
        }
        if( (pP < lineEndP) && (*pP == '#') )
        {
            // The line is copied so its text ends as the lexer's does.
            n = (size_t)(lineEndP - pP);
            if( n >= sizeof(line) )
            {
                n = (sizeof(line) - 1);
            }
            memcpy(line, pP, n);
            line[n] = '\0';
            pP = (line + 1);
            while( (*pP == ' ') || (*pP == '\t') )
            {
                pP++;
            }
            if( strncmp(pP, "pragma", 6) == 0 )
            {
                pP += 6;
                while( (*pP == ' ') || (*pP == '\t') )
                {
                    pP++;
                }
                if( complementPragmaText(pP) == 1 )
                {
                    gComplementBits = 1;
                }
            }
        }
        pP = (lineEndP + 1);
    }
}

// Says whether the file checked next is one of the program's files, which
// #pragma complement(bits) and its warning reach.
void
checkProgramFile(int programFile)
{
    gProgramFile = programFile;
}

// Returns nP converted to toP, a conversion C allows, as the caller has
// checked, its constant operands folded.
// A conversion that changes nothing is omitted.
static Node *
convertTo(Node *nP, Type *toP, int isCast)
{
Type *fromP;
ConvKind kind;
Node *convP;

    if( isErr(nP) )
    {
        return nP;
    }
    fromP = typeUnqualified(nP->typeP);
    toP = typeUnqualified(toP);
    if( (toP->kind == TY_BOOL) && (fromP->kind != TY_BOOL) && typeIsScalar(fromP) )
    {
        return convertToBool(nP, fromP, toP, isCast);
    }
    if( toP->kind == TY_VOID )
    {
        kind = CV_VOID;
    }
    else if( typeIsInteger(fromP) && typeIsInteger(toP) )
    {
        if( (fromP->kind == toP->kind) && ((fromP->kind != TY_ENUM) || (fromP->tagP == toP->tagP)) && !isCast )
        {
            return nP;
        }
        // __rcl's and __rcr's long into an unsigned long keeps its bits, as
        // an alias's rotate of an unsigned long does.
        // The rotate is made of that type, nothing converted.
        if( ((nP->kind == N_ROTL) || (nP->kind == N_ROTR)) && (fromP->kind == TY_LONG) && (toP->kind == TY_ULONG) )
        {
            nP->typeP = toP;
            return nP;
        }
        if( gProgramFile && isComplementToUnsigned(nP, fromP, toP) )
        {
            if( gComplementBits )
            {
                return complementByBits(nP, fromP, toP, isCast);
            }
            // A -0, ~0, is also warned of, since by value it becomes 0, not
            // all ones.
            if( (nP->kind == N_CONST) && ((taToValue(typeTaKind(fromP), nP->bits) < 0) || taIsNegZero(typeTaKind(fromP), nP->bits)) )
            {
                diagWarning(nP->loc, "'~' of a signed constant converted to 'unsigned' by its value (its bits plus 1); write the constant unsigned or use #pragma complement(bits)");
            }
        }
        kind = CV_INT;
        if( nP->kind == N_CONST )
        {
            convP = treeConst(nP->loc, toP, taConvert(typeTaKind(fromP), nP->bits, typeTaKind(toP)));
            if( ((toP->kind == TY_UINT) || (toP->kind == TY_ULONG)) && taIsSigned(typeTaKind(fromP)) && (taToValue(typeTaKind(fromP), nP->bits) < 0) )
            {
                convP->op = CONST_NEG;
            }
            return convP;
        }
    }
    else if( (typeIsFloating(fromP) && typeIsArithmetic(toP)) || (typeIsArithmetic(fromP) && typeIsFloating(toP)) )
    {
        // A cast to float rounds even a float, whose value may hold more.
        // A cast between equal types otherwise changes nothing.
        if( (fromP->kind == toP->kind) && (!isCast || (toP->kind != TY_FLOAT)) )
        {
            return nP;
        }
        if( typeIsFloating(fromP) )
        {
            kind = typeIsFloating(toP)?CV_F2F:CV_F2I;
        }
        else
        {
            kind = CV_I2F;
        }
        if( nP->kind == N_CONST )
        {
            return foldFloatConv(nP, fromP, toP);
        }
    }
    else if( typeIsPointer(fromP) && typeIsPointer(toP) )
    {
        kind = pointerConv(fromP, toP);
        if( nP->kind == N_CONST )
        {
            return treeConst(nP->loc, toP, layoutPtrConvBits(kind, nP->bits));
        }
        if( (kind == CV_PTR) && typeCompatible(fromP, toP) && !isCast )
        {
            return nP;
        }
    }
    else if( typeIsInteger(fromP) && typeIsPointer(toP) )
    {
        kind = CV_INT2PTR;
        if( fromP->kind == TY_SCHAR )
        {
            // Its nine bits are widened by their sign first.
            nP = convertTo(nP, typeBasic(TY_INT), 0);
            fromP = nP->typeP;
        }
        if( nP->kind == N_CONST )
        {
            return treeConst(nP->loc, toP, convFoldInt2Ptr(fromP, nP->bits));
        }
    }
    else if( typeIsPointer(fromP) && typeIsInteger(toP) )
    {
        kind = CV_PTR2INT;
        if( nP->kind == N_CONST )
        {
            return treeConst(nP->loc, toP, taConvert(typeTaKind(fromP), nP->bits, typeTaKind(toP)));
        }
    }
    else
    {
        if( !isCast )
        {
            return nP;
        }
        kind = CV_NONE;
    }
    convP = treeNew(isCast?N_CAST:N_CONV, nP->loc);
    convP->op = kind;
    convP->typeP = toP;
    convP->aP = nP;
    return convP;
}

// Returns nonzero for a null pointer constant, an integer constant
// expression of value 0 or one cast to void *.
static int
isNullConstant(Node *nP)
{
    if( nP->kind != N_CONST )
    {
        return 0;
    }
    if( typeIsInteger(nP->typeP) && (nP->typeP->kind != TY_WORD) )
    {
        return ( taToValue(typeTaKind(nP->typeP), nP->bits) == 0 );
    }
    return ( typeIsVoidPointer(nP->typeP) && (nP->bits == 0) );
}

// Returns nP converted as by assignment to an object of type toP, with the
// conversions C applies without a cast and the errors for the rest.
// contextP names the assignment in messages, "initialization" or "return".
static Node *
convAssign(Node *nP, Type *toP, SrcLoc loc, const char *contextP)
{
Type *fromP;
Type *toTargetP;
Type *fromTargetP;
int ok;

    nP = rvalue(nP);
    if( isErr(nP) )
    {
        return nP;
    }
    fromP = nP->typeP;
    toP = typeUnqualified(toP);
    // A _Bool takes a pointer too (C99 6.5.16.1p1).
    if( (toP->kind == TY_BOOL) && typeIsScalar(fromP) )
    {
        return convertTo(nP, toP, 0);
    }
    if( typeIsInteger(toP) )
    {
        if( typeIsInteger(fromP) )
        {
            return convertTo(nP, toP, 0);
        }
        if( typeIsFloating(fromP) && (toP->kind != TY_WORD) )
        {
            return convertTo(nP, toP, 0);
        }
        if( typeIsPointer(fromP) )
        {
            diagError(loc, "%s to '%s' from '%s' makes integer from pointer without a cast", contextP, typeName(toP), typeName(fromP));
            return errNode(loc);
        }
    }
    else if( typeIsFloating(toP) )
    {
        if( typeIsArithmetic(fromP) )
        {
            return convertTo(nP, toP, 0);
        }
    }
    else if( typeIsStructOrUnion(toP) )
    {
        if( typeIsStructOrUnion(fromP) && (fromP->tagP == toP->tagP) )
        {
            return nP;
        }
    }
    else if( typeIsPointer(toP) )
    {
        if( isNullConstant(nP) )
        {
            return convertTo(nP, toP, 0);
        }
        if( typeIsInteger(fromP) )
        {
            diagError(loc, "%s to '%s' from '%s' makes pointer from integer without a cast", contextP, typeName(toP), typeName(fromP));
            return errNode(loc);
        }
        if( typeIsPointer(fromP) )
        {
            toTargetP = toP->baseP;
            fromTargetP = fromP->baseP;
            ok = 0;
            if( ((toTargetP->kind == TY_VOID) && (fromTargetP->kind != TY_FUNCTION)) || ((fromTargetP->kind == TY_VOID) && (toTargetP->kind != TY_FUNCTION)) )
            {
                ok = 1;
            }
            else if( typeCompatible(typeUnqualified(toTargetP), typeUnqualified(fromTargetP)) )
            {
                ok = 1;
            }
            if( !ok )
            {
                diagError(loc, "%s to '%s' from incompatible pointer type '%s'", contextP, typeName(toP), typeName(fromP));
                return errNode(loc);
            }
            if( fromTargetP->quals & ~toTargetP->quals )
            {
                diagWarning(loc, "%s to '%s' from '%s' discards qualifiers from pointer target type", contextP, typeName(toP), typeName(fromP));
            }
            return convertTo(nP, toP, 0);
        }
    }
    diagError(loc, "incompatible types in %s to '%s' from '%s'", contextP, typeName(toP), typeName(fromP));
    return errNode(loc);
}

// Applies the default argument promotions, the integer promotions and float
// to double.
static Node *
defaultPromote(Node *nP)
{
    nP = rvalue(nP);
    if( isErr(nP) )
    {
        return nP;
    }
    if( nP->typeP->kind == TY_FLOAT )
    {
        return convertTo(nP, typeBasic(TY_DOUBLE), 0);
    }
    if( typeIsInteger(nP->typeP) )
    {
        return convertTo(nP, typePromote(nP->typeP), 0);
    }
    return nP;
}

// The rotates <pdp1/rotate.h> declares, each name, which way it turns, and
// the type of its value and its result.
// The count is an int.
static const struct
{
    const char *nameP;
    NodeKind kind;
    TypeKind typeKind;
} gRotates[] =
{
    { "__ral", N_ROTL, TY_WORD },
    { "__rar", N_ROTR, TY_WORD },
    { "__rcl", N_ROTL, TY_LONG },
    { "__rcr", N_ROTR, TY_LONG },
    { "__ral9", N_ROTL, TY_UCHAR },
    { "__rar9", N_ROTR, TY_UCHAR }
};

// Returns a rotate of valueP by countP, an int, the width typeP's.
// Notes:
// - Under -fcontrol-rotate-reversed it turns the other way, except in
//   Lib/rotate.c's routines for a count not constant, __c1_rot9, 18 and 36.
// - A reversed rotate calls one with its count's sign changed, and
//   reversing their turns also would turn it back.
static Node *
rotateNode(NodeKind kind, Node *valueP, Node *countP, Type *typeP, SrcLoc loc)
{
Node *nP;

    if( gCheckRotateReversed && !(gFuncP && (strncmp(gFuncP->nameP, "__c1_rot", 8) == 0)) )
    {
        kind = (kind == N_ROTL)?N_ROTR:N_ROTL;
    }
    nP = treeNew(kind, loc);
    nP->aP = valueP;
    nP->bP = countP;
    nP->typeP = typeP;
    return nP;
}

// Returns callP, a checked direct call of symP with count arguments, as the
// rotate it names when symP is one of <pdp1/rotate.h>'s, declared as the
// header declares it, and any other call as it is.
// Notes:
// - The header's names are the implementation's, with C's __, so one
//   declared otherwise is refused rather than called as a function the
//   library does not have.
static Node *
callRotate(Node *callP, Symbol *symP, int count, SrcLoc loc)
{
Type *fnTypeP;
Param *pP;
Node *valueP;
Node *countP;
int i;
int n;

    n = (int)(sizeof(gRotates) / sizeof(gRotates[0]));
    for( i = 0; i < n; i++ )
    {
        if( strcmp(symP->nameP, gRotates[i].nameP) == 0 )
        {
            break;
        }
    }
    if( i == n )
    {
        return callP;
    }
    fnTypeP = symP->typeP;
    pP = fnTypeP->paramsP;
    if( !fnTypeP->isPrototype || fnTypeP->isVariadic || (fnTypeP->paramCount != 2)
        || (typeUnqualified(fnTypeP->baseP)->kind != gRotates[i].typeKind)
        || (typeUnqualified(pP->typeP)->kind != gRotates[i].typeKind)
        || (typeUnqualified(pP->nextP->typeP)->kind != TY_INT) )
    {
        diagError(loc, "'%s' is not declared as <pdp1/rotate.h> declares it", symP->nameP);
        return errNode(loc);
    }
    // A wrong count is already reported by the call's checks.
    if( count != 2 )
    {
        return errNode(loc);
    }
    valueP = callP->bP;
    countP = valueP->nextP;
    if( isErr(valueP) || isErr(countP) )
    {
        return errNode(loc);
    }
    valueP->nextP = NULL;
    return rotateNode(gRotates[i].kind, valueP, countP, callP->typeP, loc);
}

// setjmp's places (C99 7.13.1.1)

// Each name of <setjmp.h>'s __setjmp in the function being checked, setjmp's
// macro's expansion, and whether a statement has found it in a place C99
// allows.
// The rest are refused when the function ends.
typedef struct SetjmpUse
{
    Node *identP;
    int ok;
    struct SetjmpUse *nextP;
} SetjmpUse;

#define SETJMP_PLACES "the whole test of an if, switch or loop, '!' of it or its comparison with an integer constant as that test, or a statement of its own"

// Returns nonzero for <setjmp.h>'s __setjmp, which is setjmp.
static int
isSetjmpSym(const Symbol *symP)
{
    return ( (symP->kind == SYM_FUNC) && (symP->linkage != LINK_INTERNAL) && (strcmp(symP->nameP, "__setjmp") == 0) );
}

// Returns nP without its implicit integer conversions.
static Node *
setjmpStrip(Node *nP)
{
    while( nP && (nP->kind == N_CONV) && ((nP->op == CV_INT) || (nP->op == CV_NONE)) )
    {
        nP = nP->aP;
    }
    return nP;
}

// Marks the name of a direct call of setjmp as in a place C99 allows, when
// nP, its conversions aside, is one.
// Returns nonzero when it was one.
static int
setjmpAllowCall(Node *nP)
{
Node *fP;
SetjmpUse *uP;

    nP = setjmpStrip(nP);
    if( !nP || (nP->kind != N_CALL) )
    {
        return 0;
    }
    fP = nP->aP;
    if( !fP || (fP->kind != N_CONV) || (fP->op != CV_FUNC2PTR) || !fP->aP || (fP->aP->kind != N_IDENT) )
    {
        return 0;
    }
    for( uP = gSetjmpsP; uP; uP = uP->nextP )
    {
        if( uP->identP == fP->aP )
        {
            uP->ok = 1;
            return 1;
        }
    }
    return 0;
}

// Allows setjmp in a controlling expression as the entire expression, the
// operand of '!' that is the entire expression, or one operand of a
// comparison with an integer constant that is the entire expression.
static void
setjmpAllowTest(Node *condP)
{
long long value;
Node *aP;
Node *bP;

    condP = setjmpStrip(condP);
    if( !condP || setjmpAllowCall(condP) )
    {
        return;
    }
    switch( condP->kind )
    {
    case N_NOT:
        setjmpAllowCall(condP->aP);
        break;
    case N_EQ:
    case N_NE:
    case N_LT:
    case N_GT:
    case N_LE:
    case N_GE:
        aP = setjmpStrip(condP->aP);
        bP = setjmpStrip(condP->bP);
        if( aP && bP && !isErr(aP) && !isErr(bP) )
        {
            if( exprIntConstant(bP, &value) )
            {
                setjmpAllowCall(aP);
            }
            else if( exprIntConstant(aP, &value) )
            {
                setjmpAllowCall(bP);
            }
        }
        break;
    default:
        break;
    }
}

// Allows setjmp as an entire expression statement, cast to void or not.
static void
setjmpAllowStmt(Node *exprP)
{
    if( exprP && (exprP->kind == N_CAST) && (exprP->op == CV_VOID) )
    {
        exprP = exprP->aP;
    }
    setjmpAllowCall(exprP);
}

// Refuses, at the function's end, every setjmp no statement allowed, at its
// line.
static void
setjmpRefuseRest(void)
{
SetjmpUse *uP;
SetjmpUse *nextP;
SetjmpUse *inOrderP;

    // The list was built last first, so it is reversed to report in line
    // order.
    inOrderP = NULL;
    for( uP = gSetjmpsP; uP; uP = nextP )
    {
        nextP = uP->nextP;
        uP->nextP = inOrderP;
        inOrderP = uP;
    }
    for( uP = inOrderP; uP; uP = uP->nextP )
    {
        if( !uP->ok )
        {
            diagError(uP->identP->loc, "'setjmp' may be only " SETJMP_PLACES);
        }
    }
    gSetjmpsP = NULL;
}

// Returns the node of a name used in an expression.
Node *
exprIdent(const char *nameP, SrcLoc loc)
{
Symbol *symP;
Node *nP;
SetjmpUse *uP;

    symP = symLookup(nameP);
    if( !symP )
    {
        diagError(loc, "'%s' undeclared", nameP);
        return errNode(loc);
    }
    symP->used = 1;
    if( symP->kind == SYM_ENUMCONST )
    {
        return treeConst(loc, typeBasic(TY_INT), symP->enumBits);
    }
    if( gFuncInlineExt && (symP->linkage == LINK_INTERNAL) )
    {
        diagError(loc, "'%s' is static but used in inline function '%s' which is not static", nameP, gFuncP->nameP);
    }
    nP = treeNew(N_IDENT, loc);
    nP->symP = symP;
    nP->typeP = symP->typeP;
    nP->isLvalue = (symP->kind == SYM_VAR);
    if( isSetjmpSym(symP) )
    {
        // Outside a function no place is one C99 allows.
        if( !gFuncP )
        {
            diagError(loc, "'setjmp' may be only " SETJMP_PLACES);
            return errNode(loc);
        }
        uP = treeAlloc(sizeof(SetjmpUse));
        uP->identP = nP;
        uP->ok = 0;
        uP->nextP = gSetjmpsP;
        gSetjmpsP = uP;
    }
    return nP;
}

// Returns the node of a string literal, an lvalue array of char, its length
// counting the terminating zero.
Node *
exprString(StrLit *strP, SrcLoc loc)
{
Node *nP;

    nP = treeNew(N_STRING, loc);
    nP->strP = strP;
    nP->typeP = typeArray(typeBasic(TY_CHAR), strP->len + 1);
    nP->isLvalue = 1;
    return nP;
}

// Returns the node of __fiodec("..."), the text packed three FIODEC codes a
// word by fiodec.c, given as a word pointer to the block.
// Notes:
// - A character with no code is an error here, so the generator packs only
//   good text.
Node *
exprFiodec(StrLit *strP, SrcLoc loc)
{
Node *nP;
int bad;
unsigned int c;

    bad = fiodecBadChar(strP->charsP, strP->len);
    if( bad >= 0 )
    {
        c = strP->charsP[bad];
        if( (c >= 040) && (c < 0177) )
        {
            diagError(loc, "'%c' has no FIODEC code", (int)c);
        }
        else
        {
            diagError(loc, "'\\%03o' has no FIODEC code", c);
        }
        return errNode(loc);
    }
    nP = treeNew(N_FIODEC, loc);
    nP->strP = strP;
    nP->typeP = typePointer(typeQualified(typeBasic(TY_WORD), Q_CONST));
    return nP;
}

// Returns the node of __type340("..."), Type 340 text packed by am1's rules
// in t340lit.c, an lvalue const int array of its words, as a string literal
// is a char array.
// Notes:
// - The words are packed here for their count, an unknown escape warned of
//   here alone, and packed again where they are written.
// - The lexer keeps the literal's text as written, so argP is a string
//   literal with its escapes unread.
Node *
exprType340(Node *argP, SrcLoc loc)
{
Node *nP;
int count;

    if( isErr(argP) )
    {
        return errNode(loc);
    }
    if( argP->kind != N_STRING )
    {
        diagError(loc, "__type340's argument must be a string literal");
        return errNode(loc);
    }
    count = t340Pack(argP->strP->charsP, argP->strP->len, NULL, &loc);
    nP = treeNew(N_TYPE340, loc);
    nP->strP = argP->strP;
    nP->typeP = typeArray(typeQualified(typeBasic(TY_INT), Q_CONST), count);
    nP->isLvalue = 1;
    return nP;
}

// Returns a __type340 literal's value, the address of its words' block, a
// constant as __fiodec's is, of pointer type typeP.
static Node *
t340Address(Node *tP, Type *typeP)
{
Node *nP;

    nP = treeNew(N_TYPE340, tP->loc);
    nP->strP = tP->strP;
    nP->typeP = typeP;
    return nP;
}

// Returns a floating constant from its text as the lexer matched it, a
// double, a float with the suffix f or F, or a long double with l or L.
// Notes:
// - taFloatRead rounds its value once to its type.
// - Past the range it is the largest value, below it zero, each with a
//   warning.
Node *
exprFloat(const char *textP, SrcLoc loc)
{
Type *typeP;
TaBits bits;
TaStatus status;
int count;
char suffix;

    suffix = textP[strlen(textP) - 1];
    typeP = typeBasic(TY_DOUBLE);
    if( (suffix == 'f') || (suffix == 'F') )
    {
        typeP = typeBasic(TY_FLOAT);
    }
    else if( (suffix == 'l') || (suffix == 'L') )
    {
        typeP = typeBasic(TY_LDOUBLE);
    }
    status = taFloatRead(textP, typeTaKind(typeP), &bits, &count);
    if( status == TA_OVERFLOW )
    {
        diagWarning(loc, "floating constant exceeds range of '%s'", typeName(typeP));
    }
    else if( status == TA_UNDERFLOW )
    {
        diagWarning(loc, "floating constant truncated to zero");
    }
    return treeConst(loc, typeP, bits);
}

// Returns *pointerP, the object or function it points to.
static Node *
makeDeref(Node *pointerP, SrcLoc loc)
{
Node *nP;
Type *targetP;

    targetP = pointerP->typeP->baseP;
    if( targetP->kind == TY_VOID )
    {
        diagError(loc, "dereferencing 'void *' pointer");
        return errNode(loc);
    }
    nP = treeNew(N_DEREF, loc);
    nP->aP = pointerP;
    nP->typeP = targetP;
    nP->isLvalue = (targetP->kind != TY_FUNCTION);
    return nP;
}

// Checks that a pointer operand of + or - points to a complete object type.
// Returns nonzero when it passes.
static int
checkPointerArith(Type *pointerP, SrcLoc loc)
{
Type *targetP;

    targetP = pointerP->baseP;
    if( targetP->kind == TY_FUNCTION )
    {
        diagError(loc, "arithmetic on a pointer to a function");
        return 0;
    }
    if( targetP->kind == TY_VOID )
    {
        diagError(loc, "arithmetic on a pointer to void");
        return 0;
    }
    if( !typeIsComplete(targetP) )
    {
        diagError(loc, "arithmetic on a pointer to an incomplete type");
        return 0;
    }
    return 1;
}

// Returns pointerP + intP, or - with kind N_SUB, the pointer moved by intP
// elements.
// The integer is promoted, and the code generator scales it.
static Node *
makePointerArith(NodeKind kind, Node *pointerP, Node *intP, SrcLoc loc)
{
Node *nP;

    if( !checkPointerArith(pointerP->typeP, loc) )
    {
        return errNode(loc);
    }
    nP = treeNew(kind, loc);
    nP->aP = pointerP;
    nP->bP = convertTo(intP, typePromote(intP->typeP), 0);
    nP->typeP = pointerP->typeP;
    return nP;
}

// Returns arrayP[indexP], which C defines as *(arrayP + indexP).
Node *
exprIndex(Node *arrayP, Node *indexP, SrcLoc loc)
{
Node *aP;
Node *iP;
Node *sumP;

    aP = rvalue(arrayP);
    iP = rvalue(indexP);
    if( isErr(aP) || isErr(iP) )
    {
        return errNode(loc);
    }
    if( typeIsPointer(aP->typeP) && typeIsIntArith(iP->typeP) )
    {
        sumP = makePointerArith(N_ADD, aP, iP, loc);
    }
    else if( typeIsIntArith(aP->typeP) && typeIsPointer(iP->typeP) )
    {
        sumP = makePointerArith(N_ADD, iP, aP, loc);
    }
    else
    {
        diagError(loc, "subscripted value is neither array nor pointer");
        return errNode(loc);
    }
    if( isErr(sumP) )
    {
        return sumP;
    }
    return makeDeref(sumP, loc);
}

// Returns a function call, its arguments checked against a prototype, or
// given the default promotions without one.
Node *
exprCall(Node *fnP, Node *argsP, SrcLoc loc)
{
Node *fP;
Node *nP;
Node *argP;
Node *nextP;
Node *args[MAX_ARGS];
Type *fnTypeP;
Param *pP;
const char *nameP;
char context[128];
int count;
int i;

    count = 0;
    for( argP = argsP; argP; argP = nextP )
    {
        nextP = argP->nextP;
        argP->nextP = NULL;
        if( count >= MAX_ARGS )
        {
            diagError(loc, "too many arguments in call");
            return errNode(loc);
        }
        args[count] = argP;
        count++;
    }
    if( isErr(fnP) )
    {
        return errNode(loc);
    }
    nameP = ( (fnP->kind == N_IDENT) && fnP->symP )?fnP->symP->nameP:"function";
    fP = rvalue(fnP);
    if( !typeIsFunctionPointer(fP->typeP) )
    {
        diagError(loc, "called object is not a function or function pointer");
        return errNode(loc);
    }
    fnTypeP = fP->typeP->baseP;
    if( fnTypeP->isPrototype )
    {
        if( count < fnTypeP->paramCount )
        {
            diagError(loc, "too few arguments to function '%s'", nameP);
        }
        else if( (count > fnTypeP->paramCount) && !fnTypeP->isVariadic )
        {
            diagError(loc, "too many arguments to function '%s'", nameP);
        }
    }
    pP = fnTypeP->isPrototype?fnTypeP->paramsP:NULL;
    nP = treeNew(N_CALL, loc);
    nP->aP = fP;
    for( i = 0; i < count; i++ )
    {
        if( pP )
        {
            snprintf(context, sizeof(context), "passing argument %d of '%s'", (i + 1), nameP);
            argP = convAssign(args[i], pP->typeP, args[i]->loc, context);
            pP = pP->nextP;
        }
        else
        {
            argP = defaultPromote(args[i]);
        }
        nP->bP = treeAppend(nP->bP, argP);
    }
    nP->typeP = typeUnqualified(fnTypeP->baseP);
    if( typeIsStructOrUnion(nP->typeP) && !typeIsComplete(nP->typeP) )
    {
        diagError(loc, "invalid use of undefined type '%s'", typeName(nP->typeP));
        return errNode(loc);
    }
    if( (fnP->kind == N_IDENT) && fnP->symP && (fnP->symP->kind == SYM_FUNC) )
    {
        return callRotate(nP, fnP->symP, count, loc);
    }
    return nP;
}

// Returns __dpy(x, y) or __dpyi(x, y), the Type 30's dpy with its wait,
// wait set, or without, with an optional third argument, the intensity
// level 0 to 7.
// Notes:
// - __dpy's value is the light pen's hit, 1 or 0.
// - __dpyi's is void, since a dpy that does not wait sees no hit.
Node *
exprDpy(Node *argsP, int wait, SrcLoc loc)
{
Node *nP;
Node *argP;
Node *nextP;
Node *args[3];
const char *nameP;
char context[64];
long long level;
int count;
int failed;
int i;

    nameP = wait?"__dpy":"__dpyi";
    count = 0;
    failed = 0;
    for( argP = argsP; argP; argP = nextP )
    {
        nextP = argP->nextP;
        argP->nextP = NULL;
        if( count < 3 )
        {
            args[count] = argP;
        }
        count++;
    }
    if( (count < 2) || (count > 3) )
    {
        diagError(loc, "'%s' takes two or three arguments", nameP);
        return errNode(loc);
    }
    // op holds the level, 4, a plain dpy's, when none is given.
    // x and y become int.
    nP = treeNew(wait?N_DPY:N_DPYI, loc);
    nP->op = 4;
    for( i = 0; i < count; i++ )
    {
        if( isErr(args[i]) )
        {
            failed = 1;
            continue;
        }
        args[i] = rvalue(args[i]);
        if( !typeIsInteger(args[i]->typeP) )
        {
            diagError(args[i]->loc, "argument %d of '%s' is not an integer", (i + 1), nameP);
            failed = 1;
            continue;
        }
        if( i == 2 )
        {
            if( !exprIntConstant(args[i], &level) || (level < 0) || (level > 7) )
            {
                diagError(args[i]->loc, "the level of '%s' must be a constant from 0 to 7", nameP);
                failed = 1;
                continue;
            }
            nP->op = (int)level;
            continue;
        }
        snprintf(context, sizeof(context), "passing argument %d of '%s'", (i + 1), nameP);
        args[i] = convAssign(args[i], typeBasic(TY_INT), args[i]->loc, context);
    }
    if( failed )
    {
        return errNode(loc);
    }
    nP->aP = args[0];
    nP->bP = args[1];
    nP->typeP = typeBasic(wait?TY_INT:TY_VOID);
    return nP;
}

// Returns __sbs(k) or __sbs(k, n), the sequence break system's instruction
// k, SBS_ON to SBS_DISABLE, on channel n, of type void.
// Notes:
// - These are <pdp1/sbs.h>'s operations, and an error in a channel names the
//   one the program wrote.
// - callgraph.c checks each against the program's handlers later, once every
//   #pragma interrupt is known.
Node *
exprSbs(Node *argsP, SrcLoc loc)
{
static const char *const namesPP[] = { "sbs_on", "sbs_off", "sbs_clear", "sbs_request_on", "sbs_enable", "sbs_disable" };
Node *nP;
Node *channelP;
long long k;
long long channel;

    if( !argsP || (argsP->nextP && argsP->nextP->nextP) )
    {
        diagError(loc, "'__sbs' takes one or two arguments");
        return errNode(loc);
    }
    channelP = argsP->nextP;
    argsP->nextP = NULL;
    if( isErr(argsP) || (channelP && isErr(channelP)) )
    {
        return errNode(loc);
    }
    argsP = rvalue(argsP);
    if( !typeIsInteger(argsP->typeP) || !exprIntConstant(argsP, &k) || (k < SBS_ON) || (k > SBS_DISABLE) )
    {
        diagError(argsP->loc, "the argument of '__sbs' must be a constant from 0 to 5");
        return errNode(loc);
    }
    if( channelP && (k < SBS_REQUEST) )
    {
        diagError(channelP->loc, "'__sbs(%d)' takes no channel", (int)k);
        return errNode(loc);
    }
    if( !channelP && (k > SBS_REQUEST) )
    {
        diagError(loc, "'__sbs(%d)' needs a channel", (int)k);
        return errNode(loc);
    }
    channel = -1;
    if( channelP )
    {
        channelP = rvalue(channelP);
        if( !typeIsInteger(channelP->typeP) || !exprIntConstant(channelP, &channel) || (channel < 0)
            || (channel >= SBS_CHANNELS) )
        {
            diagError(channelP->loc, "the channel of %s() must be a constant from 0 to 15", namesPP[k]);
            return errNode(loc);
        }
    }
    nP = treeNew(N_SBS, loc);
    nP->op = SBS_OP((int)k, (int)channel);
    nP->typeP = typeBasic(TY_VOID);
    return nP;
}

// Returns gcc's name for the rotate of kind.
static const char *
rotateAliasName(NodeKind kind)
{
    return ( (kind == N_ROTL)?"__builtin_stdc_rotate_left":"__builtin_stdc_rotate_right" );
}

// Returns gcc's __builtin_stdc_rotate_left(x, n) or
// __builtin_stdc_rotate_right(x, n), aliases of the rotates, the result of
// x's type, n any integer, a negative constant warned of as gcc warns.
Node *
exprRotate(Node *argsP, NodeKind kind, SrcLoc loc)
{
Node *args[2];
Node *argP;
Node *nextP;
Node *countP;
Type *typeP;
Type *countTypeP;
const char *nameP;
long long value;
int width;
int count;
int failed;
int i;

    nameP = rotateAliasName(kind);
    count = 0;
    for( argP = argsP; argP; argP = nextP )
    {
        nextP = argP->nextP;
        argP->nextP = NULL;
        if( count < 2 )
        {
            args[count] = argP;
        }
        count++;
    }
    if( count != 2 )
    {
        diagError(loc, "wrong number of arguments to '%s'", nameP);
        return errNode(loc);
    }
    failed = 0;
    for( i = 0; i < 2; i++ )
    {
        if( isErr(args[i]) )
        {
            failed = 1;
            continue;
        }
        args[i] = rvalue(args[i]);
        if( !typeIsInteger(args[i]->typeP) )
        {
            diagError(args[i]->loc, "'%s' operand not an integral type", nameP);
            failed = 1;
        }
    }
    if( failed )
    {
        return errNode(loc);
    }
    // x must be of an unsigned type, refused otherwise in gcc's words so a
    // source builds alike on both.
    // The type chooses the width, an unsigned char 9 bits, an unsigned
    // short, unsigned or __word 18, an unsigned long 36.
    typeP = typeUnqualified(args[0]->typeP);
    switch( typeP->kind )
    {
    case TY_BOOL:
        diagError(loc, "argument 1 in call to function '%s' has boolean type", nameP);
        return errNode(loc);
    case TY_CHAR:
        diagError(loc, "argument 1 in call to function '%s' has 'char' type", nameP);
        return errNode(loc);
    case TY_ENUM:
        diagError(loc, "argument 1 in call to function '%s' has enumerated type", nameP);
        return errNode(loc);
    case TY_UCHAR:
        width = 9;
        break;
    case TY_ULONG:
        width = 36;
        break;
    default:
        if( !typeIsUnsigned(typeP) )
        {
            diagError(loc, "argument 1 in call to function '%s' has signed type", nameP);
            return errNode(loc);
        }
        width = 18;
        break;
    }
    countP = args[1];
    if( exprIntConstant(countP, &value) && (value < 0) )
    {
        diagWarning(loc, "rotate count is negative");
    }
    // An n whose values an int cannot hold, an unsigned's 18 bits or a
    // long, is first taken modulo the width in its type, so its rotate stays
    // the right way.
    countTypeP = typeUnqualified(countP->typeP);
    switch( countTypeP->kind )
    {
    case TY_USHORT:
    case TY_UINT:
    case TY_WORD:
        countP = exprBinary(N_MOD, convertTo(countP, typeBasic(TY_UINT), 0), treeConst(loc, typeBasic(TY_INT), width), loc);
        break;
    case TY_LONG:
    case TY_ULONG:
        countP = exprBinary(N_MOD, countP, treeConst(loc, typeBasic(TY_INT), width), loc);
        break;
    default:
        break;
    }
    countP = convertTo(countP, typeBasic(TY_INT), 0);
    return rotateNode(kind, args[0], countP, typeP, loc);
}

// Refuses gcc's rotates named without a call, since they have no address.
Node *
exprRotateName(NodeKind kind, SrcLoc loc)
{
    diagError(loc, "cannot take address of '%s'", rotateAliasName(kind));
    return errNode(loc);
}

// Returns objP.name, or objP->name when arrow is set.
Node *
exprMember(Node *objP, const char *nameP, int arrow, SrcLoc loc)
{
Node *nP;
Type *typeP;
Member *mP;

    if( isErr(objP) )
    {
        return errNode(loc);
    }
    if( arrow )
    {
        objP = rvalue(objP);
        if( !typeIsPointer(objP->typeP) || !typeIsStructOrUnion(objP->typeP->baseP) )
        {
            diagError(loc, "invalid type argument of '->' (have '%s')", typeName(objP->typeP));
            return errNode(loc);
        }
        objP = makeDeref(objP, loc);
    }
    typeP = objP->typeP;
    if( !typeIsStructOrUnion(typeP) )
    {
        diagError(loc, "request for member '%s' in something not a structure or union", nameP);
        return errNode(loc);
    }
    if( !typeIsComplete(typeP) )
    {
        diagError(loc, "invalid use of undefined type '%s'", typeName(typeP));
        return errNode(loc);
    }
    for( mP = typeP->tagP->membersP; mP; mP = mP->nextP )
    {
        if( mP->nameP == nameP )
        {
            break;
        }
    }
    if( !mP )
    {
        diagError(loc, "'%s' has no member named '%s'", typeName(typeUnqualified(typeP)), nameP);
        return errNode(loc);
    }
    nP = treeNew(N_MEMBER, loc);
    nP->aP = objP;
    nP->memberP = mP;
    nP->typeP = typeQualified(mP->typeP, typeP->quals);
    nP->isLvalue = objP->isLvalue;
    return nP;
}

// Returns nonzero when the struct or union has a const member, at any
// depth.
static int
hasConstMember(Type *typeP)
{
Member *mP;

    if( !typeIsStructOrUnion(typeP) || !typeP->tagP->complete )
    {
        return 0;
    }
    for( mP = typeP->tagP->membersP; mP; mP = mP->nextP )
    {
        if( (mP->typeP->quals & Q_CONST) || hasConstMember(mP->typeP) )
        {
            return 1;
        }
    }
    return 0;
}

// Checks that nP is a modifiable lvalue, the operand of what, such as an
// assignment or an increment.
// Returns nonzero when it is.
static int
checkModifiable(Node *nP, const char *whatP, SrcLoc loc)
{
    if( isErr(nP) )
    {
        return 0;
    }
    if( !nP->isLvalue )
    {
        diagError(loc, "lvalue required as %s operand", whatP);
        return 0;
    }
    if( nP->typeP->kind == TY_ARRAY )
    {
        diagError(loc, "%s to expression with array type", whatP);
        return 0;
    }
    if( (nP->typeP->quals & Q_CONST) || hasConstMember(nP->typeP) )
    {
        if( nP->kind == N_IDENT )
        {
            diagError(loc, "%s of read-only variable '%s'", whatP, nP->symP->nameP);
        }
        else
        {
            diagError(loc, "%s of read-only location", whatP);
        }
        return 0;
    }
    if( !typeIsComplete(nP->typeP) )
    {
        diagError(loc, "%s of an object of incomplete type", whatP);
        return 0;
    }
    return 1;
}

// Returns ++ or --, before or after the operand.
Node *
exprIncDec(NodeKind kind, Node *opP, SrcLoc loc)
{
Node *nP;
const char *whatP;

    whatP = ( (kind == N_PREINC) || (kind == N_POSTINC) )?"increment":"decrement";
    if( !checkModifiable(opP, whatP, loc) )
    {
        return errNode(loc);
    }
    if( typeIsPointer(opP->typeP) )
    {
        if( !checkPointerArith(opP->typeP, loc) )
        {
            return errNode(loc);
        }
    }
    else if( !typeIsArithmetic(opP->typeP) )
    {
        diagError(loc, "wrong type argument to %s", whatP);
        return errNode(loc);
    }
    nP = treeNew(kind, loc);
    nP->aP = opP;
    nP->typeP = typeUnqualified(opP->typeP);
    return nP;
}

// Marks the variable an lvalue is part of as having its address taken.
static void
markAddressTaken(Node *nP)
{
    while( nP && (nP->kind == N_MEMBER) )
    {
        nP = nP->aP;
    }
    if( nP && (nP->kind == N_IDENT) )
    {
        nP->symP->addressTaken = 1;
    }
}

// Returns the truth value of a constant, nonzero for bits other than 0 and
// -0.
static int
constTruth(Node *nP)
{
    if( typeIsPointer(nP->typeP) )
    {
        return ( nP->bits != 0 );
    }
    if( typeIsFloating(nP->typeP) )
    {
        return !taFloatIsZero(nP->bits);
    }
    return ( taToValue(typeTaKind(nP->typeP), nP->bits) != 0 );
}

// Stores in *offsetP the offset in chars of lvalue nP from a null pointer
// constant, through ->, . and constant subscripts, offsetof's classic form.
// Returns 1 when nP has such an offset, else 0, a negative offset included.
static int
nullOffset(Node *nP, long long *offsetP)
{
Node *pP;
long long index;
int size;

    if( nP->kind == N_MEMBER )
    {
        if( !nullOffset(nP->aP, offsetP) )
        {
            return 0;
        }
        *offsetP += nP->memberP->offset;
        return 1;
    }
    if( nP->kind != N_DEREF )
    {
        return 0;
    }
    pP = nP->aP;
    *offsetP = 0;
    // A subscript's constant index, then the array or pointer indexed.
    if( (pP->kind == N_ADD) || (pP->kind == N_SUB) )
    {
        if( !exprIntConstant(pP->bP, &index) || isErr(pP->bP) )
        {
            return 0;
        }
        size = typeSize(pP->typeP->baseP);
        *offsetP = ( (pP->kind == N_ADD)?index:-index ) * size;
        pP = pP->aP;
    }
    if( (pP->kind == N_CONV) && (pP->op == CV_DECAY) )
    {
        if( !nullOffset(pP->aP, &index) )
        {
            return 0;
        }
        *offsetP += index;
        return ( *offsetP >= 0 );
    }
    if( (pP->kind == N_CONST) && typeIsPointer(pP->typeP) && (pP->bits == 0) )
    {
        return ( *offsetP >= 0 );
    }
    return 0;
}

// Returns the node of a unary operator, &, *, -, ~ or !.
Node *
exprUnary(NodeKind kind, Node *opP, SrcLoc loc)
{
Node *nP;
Node *oP;
Type *typeP;
TaBits bits;
long long offset;

    if( isErr(opP) )
    {
        return errNode(loc);
    }
    if( kind == N_ADDR )
    {
        if( (opP->kind == N_TYPE340) && (opP->typeP->kind == TY_ARRAY) )
        {
            return t340Address(opP, typePointer(opP->typeP));
        }
        if( (opP->typeP->kind != TY_FUNCTION) && !opP->isLvalue )
        {
            diagError(loc, "lvalue required as unary '&' operand");
            return errNode(loc);
        }
        if( (opP->kind == N_IDENT) && (opP->symP->storage == SC_REGISTER) )
        {
            diagError(loc, "address of register variable '%s' requested", opP->symP->nameP);
            return errNode(loc);
        }
        if( fieldOf(opP) )
        {
            // A field has no address (C89 3.3.3.2).
            diagError(loc, "cannot take address of bit-field '%s'", opP->memberP->nameP);
            return errNode(loc);
        }
        typeP = typePointer(opP->typeP);
        // offsetof's classic form, &((T *)0)->m, is an address constant,
        // so the casts around it fold to an integer constant.
        if( nullOffset(opP, &offset) && (offset <= 0377777) )
        {
            if( typeIsByteAddressed(typeP) )
            {
                return treeConst(loc, typeP, (TaBits)offset);
            }
            if( (offset & 1) == 0 )
            {
                return treeConst(loc, typeP, (TaBits)(offset >> 1));
            }
        }
        markAddressTaken(opP);
        nP = treeNew(N_ADDR, loc);
        nP->aP = opP;
        nP->typeP = typeP;
        return nP;
    }
    oP = rvalue(opP);
    if( isErr(oP) )
    {
        return oP;
    }
    typeP = oP->typeP;
    switch( kind )
    {
    case N_DEREF:
        if( !typeIsPointer(typeP) )
        {
            diagError(loc, "invalid type argument of unary '*' (have '%s')", typeName(typeP));
            return errNode(loc);
        }
        return makeDeref(oP, loc);
    case N_NEG:
        if( !typeIsArithmetic(typeP) )
        {
            diagError(loc, "wrong type argument to unary minus");
            return errNode(loc);
        }
        break;
    case N_COMPL:
        if( !typeIsInteger(typeP) )
        {
            diagError(loc, "wrong type argument to bit-complement");
            return errNode(loc);
        }
        break;
    default:
        if( !typeIsScalar(typeP) )
        {
            diagError(loc, "wrong type argument to unary exclamation mark");
            return errNode(loc);
        }
        if( oP->kind == N_CONST )
        {
            return treeConst(loc, typeBasic(TY_INT), constTruth(oP)?0:1);
        }
        nP = treeNew(N_NOT, loc);
        nP->aP = oP;
        nP->typeP = typeBasic(TY_INT);
        return nP;
    }
    oP = convertTo(oP, typePromote(typeP), 0);
    if( (oP->kind == N_CONST) && typeIsFloating(oP->typeP) )
    {
        return treeConst(loc, oP->typeP, taFloatNeg(oP->bits));
    }
    if( oP->kind == N_CONST )
    {
        bits = taUnary((kind == N_NEG)?TA_NEG:TA_COMPL, typeTaKind(oP->typeP), oP->bits);
        if( kind == N_NEG )
        {
            // Unary minus is arithmetic, which never gives -0.
            // ~ keeps it.
            bits = taNormalize(typeTaKind(oP->typeP), bits);
        }
        nP = treeConst(loc, oP->typeP, bits);
        if( kind == N_COMPL )
        {
            nP->op = CONST_COMPL;
        }
        return nP;
    }
    nP = treeNew(kind, loc);
    nP->aP = oP;
    nP->typeP = oP->typeP;
    return nP;
}

// Returns unary +, the promoted operand, never an lvalue.
Node *
exprUnaryPlus(Node *opP, SrcLoc loc)
{
Node *oP;
Node *nP;

    oP = rvalue(opP);
    if( isErr(oP) )
    {
        return oP;
    }
    if( !typeIsArithmetic(oP->typeP) )
    {
        diagError(loc, "wrong type argument to unary plus");
        return errNode(loc);
    }
    oP = convertTo(oP, typePromote(oP->typeP), 0);
    if( (oP->kind == N_CONST) || !oP->isLvalue )
    {
        return oP;
    }
    nP = treeNew(N_CONV, loc);
    nP->op = CV_NONE;
    nP->typeP = oP->typeP;
    nP->aP = oP;
    return nP;
}

// Returns the size of a type as sizeof gives it, after checking sizeof may
// apply.
static Node *
sizeofType(Type *typeP, SrcLoc loc)
{
TaBits bits;

    if( typeP->kind == TY_FUNCTION )
    {
        diagError(loc, "invalid application of 'sizeof' to a function type");
        return errNode(loc);
    }
    if( typeP->kind == TY_VOID )
    {
        diagError(loc, "invalid application of 'sizeof' to a void type");
        return errNode(loc);
    }
    if( !typeIsComplete(typeP) )
    {
        diagError(loc, "invalid application of 'sizeof' to incomplete type '%s'", typeName(typeP));
        return errNode(loc);
    }
    if( !taFromValue(TA_U18, typeSize(typeP), &bits) )
    {
        bits = 0;
    }
    return treeConst(loc, typeBasic(TY_UINT), bits);
}

// Returns sizeof applied to an expression, which is not evaluated.
Node *
exprSizeofExpr(Node *opP, SrcLoc loc)
{
    if( isErr(opP) )
    {
        return errNode(loc);
    }
    if( fieldOf(opP) )
    {
        // A field's size in chars is not a whole number (C89 3.3.3.4).
        diagError(loc, "'sizeof' applied to a bit-field");
        return errNode(loc);
    }
    return sizeofType(opP->typeP, loc);
}

// Returns sizeof applied to a type name.
Node *
exprSizeofType(Type *typeP, SrcLoc loc)
{
    return sizeofType(typeP, loc);
}

// Returns an explicit cast.
Node *
exprCast(Type *typeP, Node *opP, SrcLoc loc)
{
Node *oP;
Node *nP;

    oP = rvalue(opP);
    if( isErr(oP) )
    {
        return oP;
    }
    if( typeP->kind == TY_VOID )
    {
        return convertTo(oP, typeP, 1);
    }
    if( !typeIsScalar(typeP) )
    {
        diagError(loc, "conversion to non-scalar type requested");
        return errNode(loc);
    }
    if( !typeIsScalar(oP->typeP) )
    {
        diagError(loc, "invalid cast from '%s' to '%s'", typeName(oP->typeP), typeName(typeP));
        return errNode(loc);
    }
    // A floating value converts only to and from the arithmetic types, not
    // a pointer and not the raw bits of a __word.
    if( (typeIsFloating(typeP) && !typeIsArithmetic(oP->typeP)) || (typeIsFloating(oP->typeP) && !typeIsArithmetic(typeP)) )
    {
        diagError(loc, "invalid cast from '%s' to '%s'", typeName(oP->typeP), typeName(typeP));
        return errNode(loc);
    }
    // A function's address is its entry's word address, not an object's,
    // so reading through it, or calling an object's address, would go
    // wrong.
    // A null pointer converts freely.
    if( typeIsPointer(typeP) && typeIsPointer(oP->typeP) && (typeIsFunctionPointer(typeP) != typeIsFunctionPointer(oP->typeP)) && !isNullConstant(oP) )
    {
        diagError(loc, "conversion between a function pointer and an object pointer is not supported");
        return errNode(loc);
    }
    nP = convertTo(oP, typeP, 1);
    nP->loc = loc;
    return nP;
}

// Reports invalid operands of a binary operator.
// Returns an error node.
static Node *
badOperands(NodeKind kind, Node *aP, Node *bP, SrcLoc loc)
{
    diagError(loc, "invalid operands to binary %s (have '%s' and '%s')", opSpelling(kind), typeName(aP->typeP), typeName(bP->typeP));
    return errNode(loc);
}

// Returns the TaOp of an arithmetic or bitwise node kind.
static TaOp
taOpOf(NodeKind kind)
{
    switch( kind )
    {
    case N_MUL:
        return TA_MUL;
    case N_DIV:
        return TA_DIV;
    case N_MOD:
        return TA_MOD;
    case N_ADD:
        return TA_ADD;
    case N_SUB:
        return TA_SUB;
    case N_SHL:
        return TA_SHL;
    case N_SHR:
        return TA_SHR;
    case N_BAND:
        return TA_AND;
    case N_BXOR:
        return TA_XOR;
    default:
        return TA_OR;
    }
}

// Returns a binary node of the kind and result type over two converted
// operands.
static Node *
makeBinary(NodeKind kind, Type *typeP, Node *aP, Node *bP, SrcLoc loc)
{
Node *nP;

    nP = treeNew(kind, loc);
    nP->aP = aP;
    nP->bP = bP;
    nP->typeP = typeP;
    return nP;
}

// Returns a floating +, -, * or / over operands of a common floating type,
// folded at double's precision when both are constants, a float result
// included.
// Notes:
// - A division by a constant zero is left to the run-time, as an integer
//   one is.
static Node *
foldFloat(NodeKind kind, Type *typeP, Node *aP, Node *bP, SrcLoc loc)
{
TaBits bits;
TaStatus status;

    if( (kind == N_DIV) && (bP->kind == N_CONST) && taFloatIsZero(bP->bits) )
    {
        diagWarning(loc, "division by zero");
        return makeBinary(kind, typeP, aP, bP, loc);
    }
    if( (aP->kind == N_CONST) && (bP->kind == N_CONST) )
    {
        bits = taFloatBinary(taOpOf(kind), aP->bits, bP->bits, &status);
        if( status == TA_OVERFLOW )
        {
            floatCondition(loc, "floating-point overflow in expression", typeP, typeP);
        }
        return treeConst(loc, typeP, bits);
    }
    return makeBinary(kind, typeP, aP, bP, loc);
}

// Returns nonzero when nP is volatile, by the node's type, an identifier's
// object, or what a dereference reads.
static int
idiomVolatile(const Node *nP)
{
    if( nP->typeP && (nP->typeP->quals & Q_VOLATILE) )
    {
        return 1;
    }
    return ( (nP->kind == N_IDENT) && nP->symP && nP->symP->typeP && (nP->symP->typeP->quals & Q_VOLATILE) );
}

// Returns nonzero when aP and bP are one expression read twice to the same
// value.
// Notes:
// - They must have the same kinds, types, constants, objects and members,
//   be made only of identifiers, constants, conversions, members,
//   address-of, dereferences and + or -, and hold nothing volatile.
// - A call, an assignment or an increment is refused, so reading the
//   operand once, as the rotate does, changes nothing.
static int
idiomSame(const Node *aP, const Node *bP)
{
    if( !aP || !bP )
    {
        return ( aP == bP );
    }
    if( (aP->kind != bP->kind) || (aP->op != bP->op) || ((aP->typeP == NULL) != (bP->typeP == NULL)) || idiomVolatile(aP) || idiomVolatile(bP) )
    {
        return 0;
    }
    if( aP->typeP && !typeCompatible(typeUnqualified(aP->typeP), typeUnqualified(bP->typeP)) )
    {
        return 0;
    }
    switch( (int)aP->kind )
    {
    case N_CONST:
        return ( (aP->bits == bP->bits) && !aP->nameP && !bP->nameP );
    case N_IDENT:
        return ( aP->symP == bP->symP );
    case N_MEMBER:
        return ( (aP->memberP == bP->memberP) && idiomSame(aP->aP, bP->aP) );
    case N_CONV:
    case N_CAST:
    case N_ADDR:
    case N_DEREF:
        return idiomSame(aP->aP, bP->aP);
    case N_ADD:
    case N_SUB:
        return ( idiomSame(aP->aP, bP->aP) && idiomSame(aP->bP, bP->bP) );
    default:
        return 0;
    }
}

// Returns the count of a shift whose count is a constant, or -1.
static long long
idiomCount(const Node *nP)
{
    if( !nP->bP || (nP->bP->kind != N_CONST) || nP->bP->nameP )
    {
        return -1;
    }
    return taToValue(typeTaKind(nP->bP->typeP), nP->bP->bits);
}

// Returns the rotate that (x << n) op (x >> (W - n)) equals, op |, ^ or +,
// either order, on an unsigned, a __word or an unsigned long of width W,
// the counts constants from 1 to W - 1, above -O0, else NULL.
// Notes:
// - An int's shifts are sal and sar, so its idiom is no rotate.
static Node *
rotateIdiom(NodeKind kind, Type *typeP, Node *aP, Node *bP, SrcLoc loc)
{
Node *leftP;
Node *rightP;
Type *uP;
long long n;
long long m;
int width;

    if( !gCheckRotateIdiom || (gGenOpt == OPT_O0) || ((kind != N_BOR) && (kind != N_BXOR) && (kind != N_ADD)) )
    {
        return NULL;
    }
    uP = typeUnqualified(typeP);
    if( (uP->kind != TY_UINT) && (uP->kind != TY_WORD) && (uP->kind != TY_ULONG) )
    {
        return NULL;
    }
    width = ( (uP->kind == TY_ULONG)?36:18 );
    if( (aP->kind == N_SHL) && (bP->kind == N_SHR) )
    {
        leftP = aP;
        rightP = bP;
    }
    else if( (aP->kind == N_SHR) && (bP->kind == N_SHL) )
    {
        leftP = bP;
        rightP = aP;
    }
    else
    {
        return NULL;
    }
    if( (typeUnqualified(leftP->typeP)->kind != uP->kind) || (typeUnqualified(rightP->typeP)->kind != uP->kind) )
    {
        return NULL;
    }
    n = idiomCount(leftP);
    m = idiomCount(rightP);
    if( (n < 1) || (m < 1) || ((n + m) != width) || !idiomSame(leftP->aP, rightP->aP) )
    {
        return NULL;
    }
    return rotateNode(N_ROTL, leftP->aP, treeConst(loc, typeBasic(TY_INT), (TaBits)n), uP, loc);
}

// Returns an arithmetic or bitwise operator over operands already of a
// common type, folded when both are constants.
static Node *
foldArith(NodeKind kind, Type *typeP, Node *aP, Node *bP, SrcLoc loc)
{
TaBits bits;
TaStatus status;
Node *rotP;

    if( typeIsFloating(typeP) )
    {
        return foldFloat(kind, typeP, aP, bP, loc);
    }
    if( ((kind == N_DIV) || (kind == N_MOD)) && (bP->kind == N_CONST) && (taToValue(typeTaKind(typeP), bP->bits) == 0) )
    {
        diagWarning(loc, "division by zero");
        return makeBinary(kind, typeP, aP, bP, loc);
    }
    if( (aP->kind == N_CONST) && (bP->kind == N_CONST) )
    {
        bits = taBinary(taOpOf(kind), typeTaKind(typeP), aP->bits, bP->bits, &status);
        if( status == TA_DIVZERO )
        {
            diagWarning(loc, "division by zero");
            return makeBinary(kind, typeP, aP, bP, loc);
        }
        if( status == TA_OVERFLOW )
        {
            diagWarning(loc, "integer overflow in expression");
        }
        if( (kind != N_BAND) && (kind != N_BOR) && (kind != N_BXOR) )
        {
            // The arithmetic operators never give -0, as the generated code
            // has them.
            // The bitwise ones keep it.
            bits = taNormalize(typeTaKind(typeP), bits);
        }
        return treeConst(loc, typeP, bits);
    }
    rotP = rotateIdiom(kind, typeP, aP, bP, loc);
    if( rotP )
    {
        return rotP;
    }
    return makeBinary(kind, typeP, aP, bP, loc);
}

// Returns a shift, each operand promoted separately, the result of the left
// one's type.
static Node *
makeShift(NodeKind kind, Node *aP, Node *bP, SrcLoc loc)
{
Type *typeP;
long long count;

    typeP = typePromote(aP->typeP);
    aP = convertTo(aP, typeP, 0);
    bP = convertTo(bP, typePromote(bP->typeP), 0);
    if( bP->kind == N_CONST )
    {
        count = taToValue(typeTaKind(bP->typeP), bP->bits);
        if( count < 0 )
        {
            diagWarning(loc, "%s shift count is negative", (kind == N_SHL)?"left":"right");
        }
        else if( count >= typeBits(typeP) )
        {
            diagWarning(loc, "%s shift count >= width of type", (kind == N_SHL)?"left":"right");
        }
        if( aP->kind == N_CONST )
        {
            return treeConst(loc, typeP, taShift(taOpOf(kind), typeTaKind(typeP), aP->bits, count));
        }
    }
    return makeBinary(kind, typeP, aP, bP, loc);
}

// Returns a relational or equality comparison over operands of a common
// type, folded when both are constants.
// The result is int.
static Node *
makeCompare(NodeKind kind, Type *typeP, Node *aP, Node *bP, SrcLoc loc)
{
TaBits a;
TaBits b;
int cmp;
int result;

    if( (aP->kind == N_CONST) && (bP->kind == N_CONST) )
    {
        if( typeIsPointer(typeP) )
        {
            // In the order of gen.c's difference, whose sign is the
            // compare's, so a word with its top bit set is the lower.
            a = (aP->bits ^ 0400000);
            b = (bP->bits ^ 0400000);
            cmp = (a < b)?-1:((a > b)?1:0);
        }
        else if( typeIsFloating(typeP) )
        {
            cmp = taFloatCompare(aP->bits, bP->bits);
        }
        else
        {
            cmp = taCompare(typeTaKind(typeP), aP->bits, bP->bits);
        }
        switch( kind )
        {
        case N_LT:
            result = (cmp < 0);
            break;
        case N_GT:
            result = (cmp > 0);
            break;
        case N_LE:
            result = (cmp <= 0);
            break;
        case N_GE:
            result = (cmp >= 0);
            break;
        case N_EQ:
            result = (cmp == 0);
            break;
        default:
            result = (cmp != 0);
            break;
        }
        return treeConst(loc, typeBasic(TY_INT), (TaBits)result);
    }
    return makeBinary(kind, typeBasic(TY_INT), aP, bP, loc);
}

// Returns == or != between compatible pointers, a pointer and a null
// constant, or an object pointer and void *.
// Both end as the same pointer type.
static Node *
comparePointers(NodeKind kind, Node *aP, Node *bP, SrcLoc loc)
{
Type *taP;
Type *tbP;

    taP = aP->typeP;
    tbP = bP->typeP;
    if( typeIsPointer(taP) && isNullConstant(bP) )
    {
        return makeCompare(kind, taP, aP, convertTo(bP, taP, 0), loc);
    }
    if( typeIsPointer(tbP) && isNullConstant(aP) )
    {
        return makeCompare(kind, tbP, convertTo(aP, tbP, 0), bP, loc);
    }
    if( !typeIsPointer(taP) || !typeIsPointer(tbP) )
    {
        diagError(loc, "comparison between pointer and integer");
        return errNode(loc);
    }
    if( typeCompatible(typeUnqualified(taP->baseP), typeUnqualified(tbP->baseP)) )
    {
        return makeCompare(kind, taP, aP, convertTo(bP, taP, 0), loc);
    }
    if( typeIsVoidPointer(taP) && !typeIsFunctionPointer(tbP) )
    {
        return makeCompare(kind, taP, aP, convertTo(bP, taP, 0), loc);
    }
    if( typeIsVoidPointer(tbP) && !typeIsFunctionPointer(taP) )
    {
        return makeCompare(kind, tbP, convertTo(aP, tbP, 0), bP, loc);
    }
    diagError(loc, "comparison of distinct pointer types lacks a cast");
    return errNode(loc);
}

// Returns && or ||, folded when both operands are constants.
static Node *
makeLogical(NodeKind kind, Node *aP, Node *bP, SrcLoc loc)
{
int result;

    if( !typeIsScalar(aP->typeP) || !typeIsScalar(bP->typeP) )
    {
        return badOperands(kind, aP, bP, loc);
    }
    if( (aP->kind == N_CONST) && (bP->kind == N_CONST) )
    {
        if( kind == N_LAND )
        {
            result = ( constTruth(aP) && constTruth(bP) );
        }
        else
        {
            result = ( constTruth(aP) || constTruth(bP) );
        }
        return treeConst(loc, typeBasic(TY_INT), (TaBits)result);
    }
    return makeBinary(kind, typeBasic(TY_INT), aP, bP, loc);
}

// Warns when kind, == or != in the unsigned type typeP, compares a signed
// value with a constant whose top bit is set.
// Notes:
// - C converts the signed value by its value, so a negative one becomes its
//   bits plus 1.
//   An int set from 0707070 is then not equal to 0707070.
// - A cast to unsigned is that same conversion, so it is looked through.
// - (unsigned)-1 is meant by its value and compares as intended, so a
//   constant converted from a negative one is not warned of.
static void
warnSignedCompare(NodeKind kind, Type *typeP, Node *aP, Node *bP, SrcLoc loc)
{
Node *constP;
Node *valueP;
Type *signedP;
Type *fromP;
TaBits topBit;

    if( !gProgramFile || ((typeP->kind != TY_UINT) && (typeP->kind != TY_ULONG)) )
    {
        return;
    }
    constP = (bP->kind == N_CONST)?bP:aP;
    valueP = (bP->kind == N_CONST)?aP:bP;
    if( (constP->kind != N_CONST) || (constP->op == CONST_NEG) || (valueP->kind == N_CONST) )
    {
        return;
    }
    // A signed constant is converted as the value is, so the two still match.
    if( taIsSigned(typeTaKind(typeUnqualified(constP->typeP))) )
    {
        return;
    }
    // A narrower unsigned is compared by a value with no top bit to match.
    // A long cast to unsigned is cut to its low word on purpose, and a
    // positive one's may well match.
    if( ((valueP->kind == N_CAST) || (valueP->kind == N_CONV)) && (valueP->op == CV_INT) && (typeTaKind(typeUnqualified(valueP->typeP)) == typeTaKind(typeP))
        && (typeSize(valueP->aP->typeP) <= typeSize(typeP)) )
    {
        valueP = valueP->aP;
    }
    fromP = typeUnqualified(valueP->typeP);
    topBit = ((TaBits)1 << (taWidth(typeTaKind(typeP)) - 1));
    if( !taIsSigned(typeTaKind(fromP)) || !(constP->bits & topBit) )
    {
        return;
    }
    signedP = typeBasic((typeP->kind == TY_ULONG)?TY_LONG:TY_INT);
    diagWarning(loc, "a negative '%s' is converted to '%s' by its value (its bits plus 1), with or without a cast, so '%s' may not match this constant; cast the constant to '%s' or declare the other operand unsigned",
        typeName(fromP), typeName(typeP), (kind == N_EQ)?"==":"!=", typeName(signedP));
}

// Returns a binary operator other than assignment and comma.
Node *
exprBinary(NodeKind kind, Node *aP, Node *bP, SrcLoc loc)
{
Type *taP;
Type *tbP;
Type *typeP;

    aP = rvalue(aP);
    bP = rvalue(bP);
    if( isErr(aP) || isErr(bP) )
    {
        return errNode(loc);
    }
    if( (kind == N_LAND) || (kind == N_LOR) )
    {
        return makeLogical(kind, aP, bP, loc);
    }
    taP = aP->typeP;
    tbP = bP->typeP;
    switch( kind )
    {
    case N_MUL:
    case N_DIV:
    case N_MOD:
        if( !typeIsArithmetic(taP) || !typeIsArithmetic(tbP) )
        {
            return badOperands(kind, aP, bP, loc);
        }
        if( (kind == N_MOD) && (typeIsFloating(taP) || typeIsFloating(tbP)) )
        {
            return badOperands(kind, aP, bP, loc);
        }
        typeP = typeUsualArith(taP, tbP);
        return foldArith(kind, typeP, convertTo(aP, typeP, 0), convertTo(bP, typeP, 0), loc);
    case N_ADD:
        if( typeIsArithmetic(taP) && typeIsArithmetic(tbP) )
        {
            typeP = typeUsualArith(taP, tbP);
            return foldArith(kind, typeP, convertTo(aP, typeP, 0), convertTo(bP, typeP, 0), loc);
        }
        if( typeIsPointer(taP) && typeIsIntArith(tbP) )
        {
            return makePointerArith(N_ADD, aP, bP, loc);
        }
        if( typeIsIntArith(taP) && typeIsPointer(tbP) )
        {
            return makePointerArith(N_ADD, bP, aP, loc);
        }
        return badOperands(kind, aP, bP, loc);
    case N_SUB:
        if( typeIsArithmetic(taP) && typeIsArithmetic(tbP) )
        {
            typeP = typeUsualArith(taP, tbP);
            return foldArith(kind, typeP, convertTo(aP, typeP, 0), convertTo(bP, typeP, 0), loc);
        }
        if( typeIsPointer(taP) && typeIsIntArith(tbP) )
        {
            return makePointerArith(N_SUB, aP, bP, loc);
        }
        if( typeIsPointer(taP) && typeIsPointer(tbP) )
        {
            if( !typeCompatible(typeUnqualified(taP->baseP), typeUnqualified(tbP->baseP)) )
            {
                diagError(loc, "invalid operands to binary - (have '%s' and '%s')", typeName(taP), typeName(tbP));
                return errNode(loc);
            }
            if( !checkPointerArith(taP, loc) )
            {
                return errNode(loc);
            }
            // The difference counts elements, and ptrdiff_t is int.
            return makeBinary(N_SUB, typeBasic(TY_INT), aP, bP, loc);
        }
        return badOperands(kind, aP, bP, loc);
    case N_SHL:
    case N_SHR:
        if( !typeIsInteger(taP) || !typeIsIntArith(tbP) )
        {
            return badOperands(kind, aP, bP, loc);
        }
        return makeShift(kind, aP, bP, loc);
    case N_BAND:
    case N_BXOR:
    case N_BOR:
        if( !typeIsInteger(taP) || !typeIsInteger(tbP) )
        {
            return badOperands(kind, aP, bP, loc);
        }
        typeP = typeUsualArith(taP, tbP);
        return foldArith(kind, typeP, convertTo(aP, typeP, 0), convertTo(bP, typeP, 0), loc);
    case N_LT:
    case N_GT:
    case N_LE:
    case N_GE:
        if( typeIsArithmetic(taP) && typeIsArithmetic(tbP) )
        {
            typeP = typeUsualArith(taP, tbP);
            return makeCompare(kind, typeP, convertTo(aP, typeP, 0), convertTo(bP, typeP, 0), loc);
        }
        if( typeIsObjectPointer(taP) && typeIsObjectPointer(tbP) )
        {
            if( !typeCompatible(typeUnqualified(taP->baseP), typeUnqualified(tbP->baseP)) )
            {
                diagError(loc, "comparison of distinct pointer types lacks a cast");
                return errNode(loc);
            }
            return makeCompare(kind, taP, aP, convertTo(bP, taP, 0), loc);
        }
        if( typeIsPointer(taP) || typeIsPointer(tbP) )
        {
            diagError(loc, "comparison between pointer and integer");
            return errNode(loc);
        }
        return badOperands(kind, aP, bP, loc);
    case N_EQ:
    case N_NE:
        if( (typeIsInteger(taP) && typeIsInteger(tbP)) || (typeIsArithmetic(taP) && typeIsArithmetic(tbP)) )
        {
            typeP = typeUsualArith(taP, tbP);
            warnSignedCompare(kind, typeP, aP, bP, loc);
            return makeCompare(kind, typeP, convertTo(aP, typeP, 0), convertTo(bP, typeP, 0), loc);
        }
        if( typeIsPointer(taP) || typeIsPointer(tbP) )
        {
            return comparePointers(kind, aP, bP, loc);
        }
        return badOperands(kind, aP, bP, loc);
    default:
        return badOperands(kind, aP, bP, loc);
    }
}

// Returns the conditional operator.
Node *
exprCond(Node *condP, Node *aP, Node *bP, SrcLoc loc)
{
Node *cP;
Node *nP;
Type *taP;
Type *tbP;
Type *typeP;

    cP = rvalue(condP);
    aP = rvalue(aP);
    bP = rvalue(bP);
    if( isErr(cP) || isErr(aP) || isErr(bP) )
    {
        return errNode(loc);
    }
    cP = checkCondition(cP);
    if( isErr(cP) )
    {
        return cP;
    }
    taP = aP->typeP;
    tbP = bP->typeP;
    if( (typeIsInteger(taP) && typeIsInteger(tbP)) || (typeIsArithmetic(taP) && typeIsArithmetic(tbP)) )
    {
        typeP = typeUsualArith(taP, tbP);
        aP = convertTo(aP, typeP, 0);
        bP = convertTo(bP, typeP, 0);
    }
    else if( typeIsStructOrUnion(taP) && typeIsStructOrUnion(tbP) && (taP->tagP == tbP->tagP) )
    {
        typeP = taP;
    }
    else if( (taP->kind == TY_VOID) && (tbP->kind == TY_VOID) )
    {
        typeP = taP;
    }
    else if( typeIsPointer(taP) && isNullConstant(bP) )
    {
        typeP = taP;
        bP = convertTo(bP, typeP, 0);
    }
    else if( typeIsPointer(tbP) && isNullConstant(aP) )
    {
        typeP = tbP;
        aP = convertTo(aP, typeP, 0);
    }
    else if( typeIsPointer(taP) && typeIsPointer(tbP) && typeCompatible(typeUnqualified(taP->baseP), typeUnqualified(tbP->baseP)) )
    {
        typeP = typePointer(typeQualified(typeComposite(typeUnqualified(taP->baseP), typeUnqualified(tbP->baseP)), (taP->baseP->quals | tbP->baseP->quals)));
        aP = convertTo(aP, typeP, 0);
        bP = convertTo(bP, typeP, 0);
    }
    else if( typeIsPointer(taP) && typeIsPointer(tbP) && ((typeIsVoidPointer(taP) && !typeIsFunctionPointer(tbP)) || (typeIsVoidPointer(tbP) && !typeIsFunctionPointer(taP))) )
    {
        typeP = typePointer(typeQualified(typeBasic(TY_VOID), (taP->baseP->quals | tbP->baseP->quals)));
        aP = convertTo(aP, typeP, 0);
        bP = convertTo(bP, typeP, 0);
    }
    else
    {
        diagError(loc, "type mismatch in conditional expression");
        return errNode(loc);
    }
    if( (cP->kind == N_CONST) && (aP->kind == N_CONST) && (bP->kind == N_CONST) )
    {
        return constTruth(cP)?aP:bP;
    }
    nP = treeNew(N_COND, loc);
    nP->aP = cP;
    nP->bP = aP;
    nP->cP = bP;
    nP->typeP = typeP;
    return nP;
}

// Returns a simple assignment.
Node *
exprAssign(Node *lhsP, Node *rhsP, SrcLoc loc)
{
Node *nP;
Node *rP;

    if( isErr(lhsP) || isErr(rhsP) )
    {
        return errNode(loc);
    }
    if( !checkModifiable(lhsP, "assignment", loc) )
    {
        return errNode(loc);
    }
    rP = convAssign(rhsP, lhsP->typeP, loc, "assignment");
    if( isErr(rP) )
    {
        return rP;
    }
    nP = treeNew(N_ASSIGN, loc);
    nP->aP = lhsP;
    nP->bP = rP;
    nP->typeP = typeUnqualified(lhsP->typeP);
    return nP;
}

// Returns a compound assignment, lhs op= rhs.
// Notes:
// - The right operand is converted to the type the operation is done in,
//   the usual arithmetic conversions of the two, or the promoted int of a
//   shift count or pointer step.
// - The result goes back to the left operand's type.
Node *
exprOpAssign(NodeKind kind, Node *lhsP, Node *rhsP, SrcLoc loc)
{
Node *nP;
Node *rP;
Type *taP;
Type *tbP;
Type *opTypeP;

    if( isErr(lhsP) || isErr(rhsP) )
    {
        return errNode(loc);
    }
    if( !checkModifiable(lhsP, "assignment", loc) )
    {
        return errNode(loc);
    }
    rP = rvalue(rhsP);
    // An unsigned field's value is an int, as in lhs = lhs op rhs.
    taP = isUnsignedFieldValue(lhsP)?typeBasic(TY_INT):typeUnqualified(lhsP->typeP);
    tbP = rP->typeP;
    opTypeP = NULL;
    switch( kind )
    {
    case N_ADD:
    case N_SUB:
        if( typeIsPointer(taP) && typeIsIntArith(tbP) )
        {
            if( !checkPointerArith(taP, loc) )
            {
                return errNode(loc);
            }
            opTypeP = typePromote(tbP);
        }
        else if( typeIsArithmetic(taP) && typeIsArithmetic(tbP) )
        {
            opTypeP = typeUsualArith(taP, tbP);
        }
        break;
    case N_MUL:
    case N_DIV:
        if( typeIsArithmetic(taP) && typeIsArithmetic(tbP) )
        {
            opTypeP = typeUsualArith(taP, tbP);
        }
        break;
    case N_MOD:
        if( typeIsIntArith(taP) && typeIsIntArith(tbP) )
        {
            opTypeP = typeUsualArith(taP, tbP);
        }
        break;
    case N_SHL:
    case N_SHR:
        if( typeIsInteger(taP) && typeIsIntArith(tbP) )
        {
            opTypeP = typePromote(tbP);
        }
        break;
    default:
        if( typeIsInteger(taP) && typeIsInteger(tbP) )
        {
            opTypeP = typeUsualArith(taP, tbP);
        }
        break;
    }
    if( !opTypeP )
    {
        diagError(loc, "invalid operands to binary %s (have '%s' and '%s')", opSpelling(kind), typeName(taP), typeName(tbP));
        return errNode(loc);
    }
    nP = treeNew(N_OPASSIGN, loc);
    nP->op = kind;
    nP->aP = lhsP;
    nP->bP = convertTo(rP, opTypeP, 0);
    nP->typeP = typeUnqualified(lhsP->typeP);
    return nP;
}

// Returns the comma operator.
Node *
exprComma(Node *aP, Node *bP, SrcLoc loc)
{
Node *nP;

    if( isErr(aP) || isErr(bP) )
    {
        return errNode(loc);
    }
    bP = rvalue(bP);
    nP = treeNew(N_COMMA, loc);
    nP->aP = aP;
    nP->bP = bP;
    nP->typeP = bP->typeP;
    return nP;
}

// Stores in *valueP the value of an integer constant expression.
// Returns 1 for a constant, 0 for anything else.
// Notes:
// - An error node, already reported, counts as the constant 1 so no second
//   message follows.
int
exprIntConstant(Node *exprP, long long *valueP)
{
    if( isErr(exprP) )
    {
        *valueP = 1;
        return 1;
    }
    if( (exprP->kind != N_CONST) || !typeIsInteger(exprP->typeP) )
    {
        return 0;
    }
    *valueP = taToValue(typeTaKind(exprP->typeP), exprP->bits);
    return 1;
}

// The drum text, #pragma drumtext (Docs/UsingC1.md, "Strings kept on the
// drum").
// Its places are resolved after every file of the program is checked, from
// the trees, which c1 keeps whole.
// A member place resolves to the char * member of each struct with its tag,
// or with its typedef name when no struct or union has that tag.
// An object place resolves by name to char * objects and arrays of static
// storage.
// Each string literal stored in a place that goes to the drum is replaced in
// the tree by its mark, and each load of a place by a call of the fetch,
// __c1_dtfetch.
// The later passes see an ordinary constant and an ordinary run-time call.
// The marks are known only after every literal is, because the window's
// size is the longest literal's words.

// A struct or union tag defined in the program's files, or a typedef name of
// one, with typedefName set.
typedef struct DtTag
{
    const char *nameP;
    Type *typeP;
    int typedefName;
    struct DtTag *nextP;
} DtTag;

// A member that a place names, in one struct with the place's tag.
typedef struct DtMember
{
    Member *memberP;
    DtPlace *placeP;
    struct DtMember *nextP;
} DtMember;

// An object place's state as the declarations show it.
typedef struct DtObject
{
    DtPlace *placeP;
    int statics;                // declarations of static storage
    int autos;                  // declarations of automatic storage
    int bad;                    // refused, and not treated as a place
    struct DtObject *nextP;
} DtObject;

// A literal stored in a place, which goes to the drum.
// nodeP is the stored value in the tree, which the literal's mark replaces.
typedef struct DtSite
{
    Node *nodeP;
    StrLit *strP;
    struct DtSite *nextP;
} DtSite;

// A load of a place, which a call of the fetch replaces.
typedef struct DtLoad
{
    Node *nodeP;
    struct DtLoad *nextP;
} DtLoad;

// How the walk's parent uses a node's value.
enum
{
    DT_VALUE,                   // read
    DT_VOID,                    // discarded
    DT_STORE                    // an assignment's left side
};

// The longest literal the window can hold, in chars, not counting its zero.
// The window's two halves of 2047 words each fit in a bank.
#define DT_MAX_CHARS 4093

static DtTag *gDtTagsP = NULL;
static Node **gDtUnitsPP = NULL;
static int gDtUnitCount = 0;
static int gDtUnitCap = 0;
static DtMember *gDtMembersP = NULL;
static DtObject *gDtObjectsP = NULL;
static DtSite *gDtSitesP = NULL;
static DtLoad *gDtLoadsP = NULL;
static Symbol *gDtFetchP = NULL;

// Notes a struct or union tag defined in one of the program's files, or a
// typedef name of one, for #pragma drumtext.
static void
dtNoteTag(const char *nameP, Type *typeP, int typedefName)
{
DtTag *tP;

    if( !gProgramFile || !nameP )
    {
        return;
    }
    tP = treeAlloc(sizeof(DtTag));
    tP->nameP = nameP;
    tP->typeP = typeP;
    tP->typedefName = typedefName;
    tP->nextP = gDtTagsP;
    gDtTagsP = tP;
}

// Keeps the tree of one of the program's checked files for the drum text's
// walk.
void
checkDrumTextUnit(Node *unitP)
{
    if( gDtUnitCount >= gDtUnitCap )
    {
        gDtUnitCap = (gDtUnitCap * 2) + 16;
        gDtUnitsPP = realloc(gDtUnitsPP, (size_t)gDtUnitCap * sizeof(Node *));
        if( !gDtUnitsPP )
        {
            diagFatal("out of memory");
        }
    }
    gDtUnitsPP[gDtUnitCount++] = unitP;
}

// Returns nonzero when typeP is char *, with or without qualifiers on the
// pointer or the char.
static int
dtCharPtr(Type *typeP)
{
    typeP = typeUnqualified(typeP);
    return ( (typeP->kind == TY_POINTER) && (typeUnqualified(typeP->baseP)->kind == TY_CHAR) );
}

// Returns the place a member names, or NULL.
static DtPlace *
dtMemberPlace(Member *mP)
{
DtMember *dP;

    for( dP = gDtMembersP; dP; dP = dP->nextP )
    {
        if( dP->memberP == mP )
        {
            return dP->placeP;
        }
    }
    return NULL;
}

// Returns the object entry of a name, or NULL.
static DtObject *
dtObjectNamed(const char *nameP)
{
DtObject *oP;

    for( oP = gDtObjectsP; oP; oP = oP->nextP )
    {
        if( oP->placeP->nameP == nameP )
        {
            return oP;
        }
    }
    return NULL;
}

// Returns the object entry of symP when it is a variable of static storage
// whose name an object place gives, or NULL, also for a refused object.
static DtObject *
dtObjectOf(Symbol *symP)
{
DtObject *oP;

    if( !symP || (symP->kind != SYM_VAR) || !hasStaticDuration(symP) )
    {
        return NULL;
    }
    oP = dtObjectNamed(symP->nameP);
    return ( (oP && !oP->bad)?oP:NULL );
}

// Returns nonzero when the variable symP is an array.
// Notes:
// - A name can give an array in one file and a char * in another, so each
//   use is judged by its own symbol, never by the name's entry.
static int
dtArrayVar(Symbol *symP)
{
    return ( typeUnqualified(symP->typeP)->kind == TY_ARRAY );
}

// Returns the array object entry when nP is the array's name decayed to a
// pointer, else NULL.
static DtObject *
dtDecayed(Node *nP)
{
DtObject *oP;

    if( !nP || (nP->kind != N_CONV) || (nP->op != CV_DECAY) || !nP->aP || (nP->aP->kind != N_IDENT) )
    {
        return NULL;
    }
    oP = dtObjectOf(nP->aP->symP);
    return ( (oP && dtArrayVar(nP->aP->symP))?oP:NULL );
}

// Returns the place nP is, a member, a char * object or an array's element,
// or NULL.
static DtPlace *
dtPlaceOf(Node *nP)
{
DtObject *oP;

    if( !nP )
    {
        return NULL;
    }
    if( nP->kind == N_MEMBER )
    {
        return dtMemberPlace(nP->memberP);
    }
    if( nP->kind == N_IDENT )
    {
        oP = dtObjectOf(nP->symP);
        return ( (oP && !dtArrayVar(nP->symP))?oP->placeP:NULL );
    }
    if( nP->kind == N_DEREF )
    {
        // msgs[i] is *(msgs + i), and msgs[0] may be *msgs.
        oP = dtDecayed(nP->aP);
        if( !oP && (nP->aP->kind == N_ADD) )
        {
            oP = dtDecayed(nP->aP->aP);
        }
        return ( oP?oP->placeP:NULL );
    }
    return NULL;
}

// Returns a place's name for a message, tag.member for a member place or
// the object's name.
static const char *
dtName(DtPlace *pP)
{
char *textP;
size_t size;

    if( !pP->tagP )
    {
        return pP->nameP;
    }
    size = strlen(pP->tagP) + strlen(pP->nameP) + 2;
    textP = treeAlloc(size);
    snprintf(textP, size, "%s.%s", pP->tagP, pP->nameP);
    return textP;
}

static void dtWalk(Node *nP, int ctx);

// Walks a list of nodes.
static void
dtWalkList(Node *nP, int ctx)
{
    for( ; nP; nP = nP->nextP )
    {
        dtWalk(nP, ctx);
    }
}

// Walks what a place's node reads besides the place, a member's struct or
// an element's index.
static void
dtWalkInner(Node *nP)
{
    if( nP->kind == N_MEMBER )
    {
        dtWalk(nP->aP, DT_VALUE);
    }
    else if( (nP->kind == N_DEREF) && (nP->aP->kind == N_ADD) )
    {
        dtWalk(nP->aP->bP, DT_VALUE);
    }
}

// Notes nP as a load of a place, or as an assignment to one whose value is
// read.
static void
dtLoad(Node *nP)
{
DtLoad *lP;

    lP = treeAlloc(sizeof(DtLoad));
    lP->nodeP = nP;
    lP->nextP = gDtLoadsP;
    gDtLoadsP = lP;
}

// Checks valueP, the value an initializer or assignment stores in place pP,
// as converted, counting each literal and noting each that goes to the drum.
// Only a string literal, a null pointer or another place's value is allowed.
static void
dtStore(DtPlace *pP, Node *valueP)
{
DtSite *sP;
Node *nP;
int words;

    nP = valueP;
    while( ((nP->kind == N_CONV) || (nP->kind == N_CAST)) && (nP->op != CV_DECAY) )
    {
        nP = nP->aP;
    }
    if( (nP->kind == N_CONV) && (nP->op == CV_DECAY) && (nP->aP->kind == N_STRING) )
    {
        words = ((nP->aP->strP->len + 2) / 2);
        if( nP->aP->strP->len < pP->pragmaP->min )
        {
            pP->coreCount++;
            pP->coreWords += words;
            return;
        }
        if( nP->aP->strP->len > DT_MAX_CHARS )
        {
            diagError(nP->aP->loc, "a string literal of %d chars stored in '%s', which #pragma drumtext keeps on the drum, is longer than its window can hold, %d chars",
                      nP->aP->strP->len, dtName(pP), DT_MAX_CHARS);
            return;
        }
        pP->drumCount++;
        pP->drumWords += words;
        sP = treeAlloc(sizeof(DtSite));
        sP->nodeP = valueP;
        sP->strP = nP->aP->strP;
        sP->nextP = gDtSitesP;
        gDtSitesP = sP;
        return;
    }
    if( (nP->kind == N_CONST) && (nP->bits == 0) )
    {
        return;
    }
    if( dtPlaceOf(nP) )
    {
        // The stored value, mark or address, is copied with no fetch, so no
        // buffer's address is kept.
        dtWalkInner(nP);
        return;
    }
    diagError(valueP->loc, "'%s' is kept on the drum by #pragma drumtext: it may be given only a string literal, a null pointer or another such place",
              dtName(pP));
}

// Walks initP, an initializer of an object of typeP.
// objP is the object's place when a pragma names the object, else NULL.
static void
dtInit(Type *typeP, Node *initP, DtPlace *objP)
{
Type *tP;
Member *mP;
Node *eP;

    if( !initP )
    {
        return;
    }
    tP = typeUnqualified(typeP);
    if( initP->kind == N_INITLIST )
    {
        if( initP->op == INIT_GAP )
        {
            return;
        }
        if( tP->kind == TY_ARRAY )
        {
            for( eP = initP->aP; eP; eP = eP->nextP )
            {
                dtInit(tP->baseP, eP, objP);
            }
            return;
        }
        if( typeIsStructOrUnion(tP) )
        {
            mP = initP->memberP?initP->memberP:typeNamedMember(tP->tagP->membersP);
            for( eP = initP->aP; eP && mP; eP = eP->nextP )
            {
                dtInit(mP->typeP, eP, typeIsPartField(mP)?NULL:dtMemberPlace(mP));
                mP = typeNamedMember(mP->nextP);
            }
            return;
        }
        dtWalkList(initP->aP, DT_VALUE);
        return;
    }
    if( objP && dtCharPtr(tP) )
    {
        dtStore(objP, initP);
        return;
    }
    dtWalk(initP, DT_VALUE);
}

// Walks nP, its value used as ctx says, noting places' loads and the
// literals stored in places, and refusing a disallowed store to a place, a
// place's address, and a named array used other than by subscript.
static void
dtWalk(Node *nP, int ctx)
{
DtPlace *pP;
DtObject *oP;

    if( !nP )
    {
        return;
    }
    switch( nP->kind )
    {
    case N_ASM:
        // The names in an __asm block are the programmer's responsibility.
        return;
    case N_DECL:
        oP = dtObjectOf(nP->symP);
        dtInit(nP->symP?nP->symP->typeP:nP->typeP, nP->aP, oP?oP->placeP:NULL);
        return;
    case N_COMPLIT:
        dtInit(nP->typeP, nP->aP, NULL);
        return;
    case N_TAGDEF:
        return;
    case N_FUNCDEF:
        dtWalkList(nP->aP, DT_VOID);
        return;
    case N_EXPRSTMT:
        dtWalkList(nP->aP, DT_VOID);
        return;
    case N_COMMA:
        dtWalk(nP->aP, DT_VOID);
        dtWalk(nP->bP, ctx);
        return;
    case N_FOR:
        dtWalkList(nP->aP, DT_VOID);
        dtWalk(nP->bP, DT_VALUE);
        dtWalk(nP->cP, DT_VOID);
        dtWalk(nP->dP, DT_VOID);
        return;
    case N_ADDR:
        pP = dtPlaceOf(nP->aP);
        oP = ( (nP->aP->kind == N_IDENT)?dtObjectOf(nP->aP->symP):NULL );
        if( pP || oP )
        {
            diagError(nP->loc, "'%s' is kept on the drum by #pragma drumtext, and its address cannot be taken", dtName(pP?pP:oP->placeP));
            return;
        }
        dtWalk(nP->aP, DT_VALUE);
        return;
    case N_ASSIGN:
        pP = dtPlaceOf(nP->aP);
        if( !pP )
        {
            dtWalk(nP->aP, DT_STORE);
            dtWalk(nP->bP, DT_VALUE);
            return;
        }
        dtWalkInner(nP->aP);
        dtStore(pP, nP->bP);
        if( ctx == DT_VALUE )
        {
            // The assignment's value is what it stored.
            dtLoad(nP);
        }
        return;
    case N_OPASSIGN:
    case N_PREINC:
    case N_PREDEC:
    case N_POSTINC:
    case N_POSTDEC:
        pP = dtPlaceOf(nP->aP);
        if( pP )
        {
            diagError(nP->loc, "'%s' is kept on the drum by #pragma drumtext: it may be given only a string literal, a null pointer or another such place",
                      dtName(pP));
            return;
        }
        break;
    case N_CONV:
    case N_CAST:
        if( (nP->op == CV_DECAY) && (oP = dtDecayed(nP)) )
        {
            diagError(nP->loc, "'%s' is kept on the drum by #pragma drumtext, and the array may be used only subscripted or under sizeof",
                      oP->placeP->nameP);
            return;
        }
        dtWalk(nP->aP, (nP->op == CV_VOID)?DT_VOID:DT_VALUE);
        return;
    case N_MEMBER:
    case N_IDENT:
    case N_DEREF:
        pP = dtPlaceOf(nP);
        if( pP )
        {
            if( ctx == DT_VALUE )
            {
                dtLoad(nP);
            }
            dtWalkInner(nP);
            return;
        }
        break;
    default:
        break;
    }
    dtWalkList(nP->aP, DT_VALUE);
    dtWalkList(nP->bP, DT_VALUE);
    dtWalkList(nP->cP, DT_VALUE);
    dtWalkList(nP->dP, DT_VALUE);
}

// Counts the declarations, in the list nP and every node under it, of each
// name an object place gives, and refuses a static object that is neither
// char * nor a one-dimensional array of char *.
static void
dtFindObjects(Node *nP)
{
DtObject *oP;
Type *tP;

    for( ; nP; nP = nP->nextP )
    {
        if( (nP->kind == N_DECL) && nP->symP && (nP->symP->kind == SYM_VAR) && (oP = dtObjectNamed(nP->symP->nameP)) )
        {
            if( !hasStaticDuration(nP->symP) )
            {
                oP->autos++;
            }
            else
            {
                oP->statics++;
                tP = typeUnqualified(nP->symP->typeP);
                if( tP->kind == TY_ARRAY )
                {
                    if( typeUnqualified(tP->baseP)->kind == TY_ARRAY )
                    {
                        diagError(oP->placeP->pragmaP->loc, "#pragma drumtext names '%s', an array of more than one dimension", oP->placeP->nameP);
                        oP->bad = 1;
                    }
                    else if( !dtCharPtr(tP->baseP) )
                    {
                        diagError(oP->placeP->pragmaP->loc, "#pragma drumtext names '%s', an array whose elements are not 'char *'", oP->placeP->nameP);
                        oP->bad = 1;
                    }
                }
                else if( !dtCharPtr(tP) )
                {
                    diagError(oP->placeP->pragmaP->loc, "#pragma drumtext names '%s', which is not 'char *'", oP->placeP->nameP);
                    oP->bad = 1;
                }
            }
        }
        dtFindObjects(nP->aP);
        dtFindObjects(nP->bP);
        dtFindObjects(nP->cP);
        dtFindObjects(nP->dP);
    }
}

// Resolves member place pP to the member of each struct with its tag, or
// with its typedef name when no struct or union has that tag.
static void
dtResolveMember(DtPlace *pP)
{
DtMember *dP;
DtTag *tP;
Member *mP;
Type *typeP;
int found;
int pass;

    found = 0;
    for( pass = 0; (pass < 2) && !found; pass++ )
    {
        for( tP = gDtTagsP; tP; tP = tP->nextP )
        {
            typeP = typeUnqualified(tP->typeP);
            if( (tP->nameP != pP->tagP) || (tP->typedefName != pass) || !typeIsStructOrUnion(typeP) )
            {
                continue;
            }
            found = 1;
            if( typeP->kind == TY_UNION )
            {
                diagError(pP->pragmaP->loc, "#pragma drumtext names '%s', a union's member", dtName(pP));
                continue;
            }
            for( mP = typeP->tagP->membersP; mP; mP = mP->nextP )
            {
                if( mP->nameP == pP->nameP )
                {
                    break;
                }
            }
            if( !mP )
            {
                diagError(pP->pragmaP->loc, "#pragma drumtext names '%s', but 'struct %s' has no member '%s'", dtName(pP),
                          typeP->tagP->nameP?typeP->tagP->nameP:pP->tagP, pP->nameP);
                continue;
            }
            if( typeUnqualified(mP->typeP)->kind == TY_ARRAY )
            {
                diagError(pP->pragmaP->loc, "#pragma drumtext names '%s', a member that is an array", dtName(pP));
                continue;
            }
            if( !dtCharPtr(mP->typeP) )
            {
                diagError(pP->pragmaP->loc, "#pragma drumtext names '%s', which is not 'char *'", dtName(pP));
                continue;
            }
            if( !dtMemberPlace(mP) )
            {
                dP = treeAlloc(sizeof(DtMember));
                dP->memberP = mP;
                dP->placeP = pP;
                dP->nextP = gDtMembersP;
                gDtMembersP = dP;
            }
        }
    }
    if( !found )
    {
        diagError(pP->pragmaP->loc, "#pragma drumtext names '%s', but no struct is tagged or typedef named '%s'", dtName(pP), pP->tagP);
    }
}

// Returns the symbol of the fetch, char *__c1_dtfetch(char *), defined in
// devio.am1, creating the symbol on the first call.
static Symbol *
dtFetchSym(SrcLoc loc)
{
Param *paramP;
Type *ptrP;

    if( !gDtFetchP )
    {
        ptrP = typePointer(typeBasic(TY_CHAR));
        paramP = treeAlloc(sizeof(Param));
        paramP->typeP = ptrP;
        paramP->loc = loc;
        gDtFetchP = symNew(symIntern("__c1_dtfetch", 12), SYM_FUNC, typeFunction(ptrP, paramP, 1, 0), loc);
        gDtFetchP->storage = SC_EXTERN;
        gDtFetchP->linkage = LINK_EXTERNAL;
        gDtFetchP->used = 1;
    }
    return gDtFetchP;
}

// Rewrites the load at nP, in place, as a call of the fetch whose argument
// is the loaded value.
// A load already rewritten is kept as-is.
static void
dtWrapLoad(Node *nP)
{
Node *argP;
Node *identP;
Node *fnP;
Node *nextP;
Type *typeP;

    if( (nP->kind == N_CALL) && nP->aP && (nP->aP->kind == N_CONV) && (nP->aP->aP->kind == N_IDENT)
        && (nP->aP->aP->symP == gDtFetchP) )
    {
        return;
    }
    typeP = typeUnqualified(nP->typeP);
    argP = treeAlloc(sizeof(Node));
    *argP = *nP;
    argP->nextP = NULL;
    argP->typeP = typeP;
    identP = treeNew(N_IDENT, nP->loc);
    identP->symP = dtFetchSym(nP->loc);
    identP->typeP = identP->symP->typeP;
    fnP = treeNew(N_CONV, nP->loc);
    fnP->op = CV_FUNC2PTR;
    fnP->typeP = typePointer(identP->typeP);
    fnP->aP = identP;
    nextP = nP->nextP;
    memset(nP, 0, sizeof(Node));
    nP->kind = N_CALL;
    nP->loc = argP->loc;
    nP->typeP = typeP;
    nP->aP = fnP;
    nP->bP = argP;
    nP->nextP = nextP;
}

// Returns nonzero when two literals have the same chars.
static int
dtSameText(const StrLit *aP, const StrLit *bP)
{
    return ( (aP->len == bP->len) && (memcmp(aP->charsP, bP->charsP, (size_t)aP->len * sizeof(aP->charsP[0])) == 0) );
}

// Resolves #pragma drumtext's places, checks their uses and, when any
// literal goes to the drum, rewrites literals as marks and loads as calls.
// Returns nonzero when an error was reported, else 0.
int
checkDrumText(void)
{
DtPlace *pP;
DtObject *oP;
DtSite *sP;
DtLoad *lP;
StrLit **textsPP;
TaBits *marksP;
SrcLoc *locsP;
Node *constP;
Node *nextP;
int *indexP;
int errors;
int count;
int sites;
int i;
int k;

    if( !ovlDrumTextPlaces() )
    {
        return 0;
    }
    errors = gErrorCount;
    for( pP = ovlDrumTextPlaces(); pP; pP = pP->nextP )
    {
        if( pP->tagP )
        {
            dtResolveMember(pP);
            continue;
        }
        oP = treeAlloc(sizeof(DtObject));
        oP->placeP = pP;
        oP->nextP = gDtObjectsP;
        gDtObjectsP = oP;
    }
    for( i = 0; i < gDtUnitCount; i++ )
    {
        dtFindObjects(gDtUnitsPP[i]);
    }
    for( oP = gDtObjectsP; oP; oP = oP->nextP )
    {
        if( oP->statics > 0 )
        {
            continue;
        }
        oP->bad = 1;
        if( oP->autos > 0 )
        {
            diagError(oP->placeP->pragmaP->loc, "#pragma drumtext names '%s', which no object of static storage is", oP->placeP->nameP);
        }
        else
        {
            diagError(oP->placeP->pragmaP->loc, "#pragma drumtext names '%s', which no object is", oP->placeP->nameP);
        }
    }
    if( gErrorCount > errors )
    {
        return 1;
    }
    for( i = 0; i < gDtUnitCount; i++ )
    {
        dtWalkList(gDtUnitsPP[i], DT_VOID);
    }
    if( (gErrorCount > errors) || !gDtSitesP )
    {
        // With no literal on the drum the places' loads stay plain loads.
        return ( gErrorCount > errors );
    }

    // The distinct texts, each kept once, and each site's text in indexP.
    sites = 0;
    for( sP = gDtSitesP; sP; sP = sP->nextP )
    {
        sites++;
    }
    textsPP = treeAlloc((size_t)sites * sizeof(StrLit *));
    locsP = treeAlloc((size_t)sites * sizeof(SrcLoc));
    marksP = treeAlloc((size_t)sites * sizeof(TaBits));
    indexP = treeAlloc((size_t)sites * sizeof(int));
    count = 0;
    i = 0;
    for( sP = gDtSitesP; sP; sP = sP->nextP )
    {
        for( k = 0; (k < count) && !dtSameText(textsPP[k], sP->strP); k++ )
        {
        }
        if( k == count )
        {
            textsPP[count] = sP->strP;
            locsP[count] = sP->nodeP->loc;
            count++;
        }
        indexP[i++] = k;
    }
    if( bankDrumTextPack(textsPP, count, marksP, locsP) )
    {
        return 1;
    }
    i = 0;
    for( sP = gDtSitesP; sP; sP = sP->nextP )
    {
        constP = treeConst(sP->nodeP->loc, typeUnqualified(sP->nodeP->typeP), marksP[indexP[i++]]);
        nextP = sP->nodeP->nextP;
        *sP->nodeP = *constP;
        sP->nodeP->nextP = nextP;
    }
    for( lP = gDtLoadsP; lP; lP = lP->nextP )
    {
        dtWrapLoad(lP->nodeP);
    }
    return 0;
}
