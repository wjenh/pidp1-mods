// negzero.c - which values may be -0.
// A -0 keeps its bits wherever it goes.
// The code generator makes it +0 only where a value, not its bits, is used,
// and only when the value may be -0.
// This pass finds which those are over the whole program.
// A constant -0 and the bitwise operators may make one, and it may reach a
// variable, a parameter, a function's result or a word in memory through a
// store, an argument or a return.
// The flags only ever turn on, so the pass repeats over every reachable
// function until none changes.
//
// Only int, short, enum and long hold a -0 that a test could misread.
// A long's -0 is both words all ones.
// A character value or a pointer never has its top bit set, and an
// unsigned's 0777777 is its value UINT_MAX, never made +0, nor is an
// unsigned long's all ones.
// A long's low word, a __word or an unsigned, taken as an int, may be -0
// whatever its value, and so may an unsigned long taken as a long.
// So may an int whose compound assignment is done in unsigned.
// A store through a pointer or into a struct member, or a braced
// initializer, is not traced to its object, so one that may leave -0 in
// memory marks every load through a pointer, every member read, every
// variable whose address is taken and every variable with linkage.
// Above -O0, a struct member is traced to its struct type instead, unless
// its word may be reached otherwise (memberOwn).
// Likewise a -0 stored into, or initializing, a variable whose address is
// taken, or a static, whose address another file may take, marks memory,
// since a pointer may read it.
// A variable argument that may be -0 counts as such a store, since va_arg
// reads it through a pointer.
// A signed bit-field's value may always be -0.
//
// Above -O0, since c1 sees every file at once, a static that no pointer
// may reach is judged by its flag alone.
// Such a static is a scalar whose address no file takes, or an array whose
// name is used only as a subscript's base, neither named by __asm nor
// volatile nor defined by the run-time's am1.
// A -0 stored into one, or initializing it, marks it and not memory, and
// memory's flag does not reach it.
// A break handler's stores are seen as any function's, since the flags say
// what a word may ever hold, not when.

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "gen.h"
#include "opt.h"
#include "placed.h"
#include "types.h"

// The kinds of DataInfo's nzOwn.
#define NZ_SCALAR 1     // a scalar whose address no file takes
#define NZ_ARRAY 2      // an array whose name is only subscripted

int gNzOwn = 1;
int gNzStaticClean = 0;
int gNzArrayClean = 0;

static int gChanged = 0;

// Returns nonzero for the types whose value may hold -0.
static int
isSignedWord(Type *typeP)
{
    if( !typeP )
    {
        return 0;
    }
    typeP = typeUnqualified(typeP);
    return ( (typeP->kind == TY_INT) || (typeP->kind == TY_SHORT) || (typeP->kind == TY_ENUM) || (typeP->kind == TY_LONG) );
}

// Returns nonzero for unsigned int and unsigned short, every pattern of
// whose word is a value.
static int
isUnsignedWord(Type *typeP)
{
    if( !typeP )
    {
        return 0;
    }
    typeP = typeUnqualified(typeP);
    return ( (typeP->kind == TY_UINT) || (typeP->kind == TY_USHORT) );
}

// Returns nonzero when a word of the type, or of a member or element of it
// at any depth, holds a signed word a whole-word read takes as a value.
// A bit-field's read is counted -0 always, so it is not one.
static int
holdsSigned(Type *typeP)
{
Member *mP;

    typeP = typeUnqualified(typeP);
    if( isSignedWord(typeP) )
    {
        return 1;
    }
    if( typeP->kind == TY_ARRAY )
    {
        return holdsSigned(typeP->baseP);
    }
    if( ((typeP->kind == TY_STRUCT) || (typeP->kind == TY_UNION)) && typeP->tagP )
    {
        for( mP = typeP->tagP->membersP; mP; mP = mP->nextP )
        {
            if( !mP->isField && holdsSigned(mP->typeP) )
            {
                return 1;
            }
        }
    }
    return 0;
}

// Returns nonzero when a store of the type, or into a member or element of
// it at any depth, may leave a word all ones without being a signed store.
// That is an unsigned, __word or character word, a floating one, or a
// bit-field, never a pointer or a _Bool.
static int
holdsOther(Type *typeP)
{
Member *mP;

    typeP = typeUnqualified(typeP);
    switch( typeP->kind )
    {
    case TY_UINT:
    case TY_USHORT:
    case TY_ULONG:
    case TY_WORD:
    case TY_CHAR:
    case TY_SCHAR:
    case TY_UCHAR:
    case TY_FLOAT:
    case TY_DOUBLE:
    case TY_LDOUBLE:
        return 1;
    case TY_ARRAY:
        return holdsOther(typeP->baseP);
    case TY_STRUCT:
    case TY_UNION:
        if( typeP->tagP )
        {
            for( mP = typeP->tagP->membersP; mP; mP = mP->nextP )
            {
                if( mP->isField || holdsOther(mP->typeP) )
                {
                    return 1;
                }
            }
        }
        return 0;
    default:
        return 0;
    }
}

// Returns nonzero when the type, or a member or element of it at any depth,
// is a union holding a signed word, so another member's store may make one.
static int
holdsSignedUnion(Type *typeP)
{
Member *mP;

    typeP = typeUnqualified(typeP);
    if( typeP->kind == TY_ARRAY )
    {
        return holdsSignedUnion(typeP->baseP);
    }
    if( ((typeP->kind == TY_STRUCT) || (typeP->kind == TY_UNION)) && typeP->tagP )
    {
        if( (typeP->kind == TY_UNION) && holdsSigned(typeP) )
        {
            return 1;
        }
        for( mP = typeP->tagP->membersP; mP; mP = mP->nextP )
        {
            if( holdsSignedUnion(mP->typeP) )
            {
                return 1;
            }
        }
    }
    return 0;
}

// Returns nonzero when the type, or a member or element of it, is a
// bit-field.
static int
holdsField(Type *typeP)
{
Member *mP;

    typeP = typeUnqualified(typeP);
    if( typeP->kind == TY_ARRAY )
    {
        return holdsField(typeP->baseP);
    }
    if( ((typeP->kind == TY_STRUCT) || (typeP->kind == TY_UNION)) && typeP->tagP )
    {
        for( mP = typeP->tagP->membersP; mP; mP = mP->nextP )
        {
            if( mP->isField || holdsField(mP->typeP) )
            {
                return 1;
            }
        }
    }
    return 0;
}

// Returns nonzero when a store of the value nP into a word of the type, not
// a signed word, may leave the word all ones.
// Any value may, but a constant none of whose words is all ones, such as
// text with no char 0777.
// A floating, struct or union value counts always.
static int
onesMay(Type *typeP, Node *nP)
{
TaBits bits;
int i;

    typeP = typeUnqualified(typeP);
    if( nP && (nP->kind == N_STRING) && nP->strP )
    {
        // In a char array's text a word is all ones only by a char 0777.
        for( i = 0; i < nP->strP->len; i++ )
        {
            if( (nP->strP->charsP[i] & 0777) == 0777 )
            {
                return 1;
            }
        }
        return 0;
    }
    if( nP && (nP->kind != N_CONST) && typeIsPointer(typeP) )
    {
        return 0;       // an address
    }
    if( !nP || (nP->kind != N_CONST) || typeIsFloating(typeP) || typeIsStructOrUnion(typeP) )
    {
        return 1;
    }
    bits = nP->bits;
    switch( typeSize(typeP) )
    {
    case 1:
        return ( (bits & 0777) == 0777 );
    case 2:
        return ( (bits & 0777777) == 0777777 );
    case 4:
        return ( ((bits & 0777777) == 0777777) || (((bits >> 18) & 0777777) == 0777777) );
    default:
        return 1;
    }
}

// The pun scan's findings over the program, set by findPuns:
// - gPunSignedOut, a pointer to signed words made one to another type
// - gPunOtherIn, a pointer to a type holding another word made from another
//   type
// - gPunSignedIn, a pointer to signed words made from another type or an
//   integer
// The program may pun, so a store of another type through a pointer may
// land in a word read as signed, when gPunMay is set.
static int gPunSignedOut = 0;
static int gPunOtherIn = 0;
static int gPunSignedIn = 0;
static int gPunMay = 0;

// A pointer made an integer, the way a device or the run-time is handed an
// address to write at.
// gPtrToInt records any, and gPtrToIntSigned one to a type holding signed
// words or to void.
static int gPtrToInt = 0;
static int gPtrToIntSigned = 0;

// The contexts of scanPuns, a value, or an lvalue stored into or whose
// address is taken.
#define PUN_VALUE 0
#define PUN_LVALUE 1

// Returns the C name of the function nP calls directly in fnP, or NULL
// when it calls none directly.
static const char *
calleeName(FuncInfo *fnP, Node *nP)
{
FuncInfo *calleeP;

    if( !fnP || (nP->kind != N_CALL) || progIsPtrCall(nP) || !(calleeP = progCalleeAt(nP, fnP)) )
    {
        return NULL;
    }
    return calleeP->nameP;
}

// Returns nonzero for a conversion of a pointer to a pointer, or of an
// integer to one, which the pun scan judges.
static int
isPtrConv(Node *nP)
{
    if( !nP || ((nP->kind != N_CONV) && (nP->kind != N_CAST)) || !typeIsPointer(nP->typeP) )
    {
        return 0;
    }
    return ( (nP->op == CV_PTR) || (nP->op == CV_BYTE2WORD) || (nP->op == CV_WORD2BYTE) || (nP->op == CV_INT2PTR) );
}

// Returns nonzero when the target type is a pointer or a function, whose
// words are never all ones and never read as a signed value.
static int
isPtrTarget(Type *typeP)
{
    typeP = typeUnqualified(typeP);
    return ( (typeP->kind == TY_POINTER) || (typeP->kind == TY_FUNCTION) );
}

// Judges one pointer conversion in fnP, NULL at file scope.
static void
judgeConv(FuncInfo *fnP, Node *nP)
{
Type *toP;
Type *fromP;
Node *argP;
const char *nameP;
int fromVoid;
int toVoid;

    toP = typeUnqualified(typeUnqualified(nP->typeP)->baseP);
    if( isPtrTarget(toP) )
    {
        return;
    }
    if( nP->op == CV_INT2PTR )
    {
        if( holdsSigned(toP) )
        {
            gPunSignedIn = 1;
        }
        return;
    }
    if( !typeIsPointer(nP->aP->typeP) )
    {
        return;
    }
    fromP = typeUnqualified(typeUnqualified(nP->aP->typeP)->baseP);
    nameP = calleeName(fnP, nP->aP);
    if( nameP && (!strcmp(nameP, "malloc") || !strcmp(nameP, "calloc")) )
    {
        return;         // fresh words
    }
    if( nameP && !strcmp(nameP, "realloc") )
    {
        // Its words are those its argument pointed to, as that type.
        argP = nP->aP->bP;
        if( argP && isPtrConv(argP) && typeIsPointer(argP->aP->typeP) )
        {
            fromP = typeUnqualified(typeUnqualified(argP->aP->typeP)->baseP);
        }
    }
    if( isPtrTarget(fromP) || typeCompatible(toP, fromP) )
    {
        return;
    }
    fromVoid = ( fromP->kind == TY_VOID );
    toVoid = ( toP->kind == TY_VOID );
    if( (fromVoid || holdsOther(fromP)) && holdsSigned(toP) )
    {
        gPunSignedIn = 1;
    }
    if( holdsSigned(fromP) && (toVoid || holdsOther(toP)) )
    {
        gPunSignedOut = 1;
    }
    if( holdsOther(toP) )
    {
        gPunOtherIn = 1;
    }
}

static void scanPuns(FuncInfo *fnP, Node *nP, int ctx);

// Runs the pun scan of one subtree of fnP, NULL at file scope, in the
// context ctx.
static void
scanPunOne(FuncInfo *fnP, Node *nP, int ctx)
{
Node *argP;
const char *nameP;

    switch( nP->kind )
    {
    case N_ASSIGN:
    case N_OPASSIGN:
        scanPuns(fnP, nP->aP, PUN_LVALUE);
        scanPuns(fnP, nP->bP, PUN_VALUE);
        return;
    case N_PREINC:
    case N_PREDEC:
    case N_POSTINC:
    case N_POSTDEC:
    case N_ADDR:
        scanPuns(fnP, nP->aP, PUN_LVALUE);
        return;
    case N_MEMBER:
        scanPuns(fnP, nP->aP, ctx);
        return;
    case N_DEREF:
        if( (ctx == PUN_VALUE) && isPtrConv(nP->aP) )
        {
            // Read through and never stored through, as va_arg's
            // *(T *)ap++ is, so the conversion itself is not judged.
            scanPuns(fnP, nP->aP->aP, PUN_VALUE);
            return;
        }
        scanPuns(fnP, nP->aP, PUN_VALUE);
        return;
    case N_CONV:
    case N_CAST:
        if( isPtrConv(nP) )
        {
            judgeConv(fnP, nP);
        }
        else if( (nP->op == CV_PTR2INT) && typeIsPointer(nP->aP->typeP) )
        {
            gPtrToInt = 1;
            if( typeIsVoidPointer(nP->aP->typeP) || holdsSigned(typeUnqualified(nP->aP->typeP)->baseP) )
            {
                gPtrToIntSigned = 1;
            }
        }
        break;
    case N_CALL:
        nameP = calleeName(fnP, nP);
        if( nameP && (!strcmp(nameP, "free") || !strcmp(nameP, "realloc")) )
        {
            // free's words die.
            // realloc's argument is judged at its result's conversion.
            // The rest is scanned as any call's.
            scanPuns(fnP, nP->aP, PUN_VALUE);
            argP = nP->bP;
            if( argP )
            {
                scanPunOne(fnP, (isPtrConv(argP) ? argP->aP : argP), PUN_VALUE);
                scanPuns(fnP, argP->nextP, PUN_VALUE);
            }
            return;
        }
        break;
    default:
        break;
    }
    scanPuns(fnP, nP->aP, PUN_VALUE);
    scanPuns(fnP, nP->bP, PUN_VALUE);
    scanPuns(fnP, nP->cP, PUN_VALUE);
    scanPuns(fnP, nP->dP, PUN_VALUE);
}

// Runs the pun scan of a list of subtrees, each in the context ctx.
static void
scanPuns(FuncInfo *fnP, Node *nP, int ctx)
{
    for( ; nP; nP = nP->nextP )
    {
        scanPunOne(fnP, nP, ctx);
    }
}

// Decides whether the program may pun, over every reachable function and
// every static's initializer.
static void
findPuns(void)
{
DataInfo *dP;
FuncInfo *fnP;

    for( dP = gProgram.dataP; dP; dP = dP->nextP )
    {
        if( dP->initP )
        {
            scanPuns(NULL, dP->initP, PUN_VALUE);
        }
    }
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->reachable && fnP->defP )
        {
            scanPuns(fnP, fnP->defP->aP, PUN_VALUE);
        }
    }
    gPunMay = ( (gPunSignedOut && gPunOtherIn) || gPunSignedIn );
}

// Returns the data object of a variable with linkage named in the file
// fileIndex, or NULL for any other symbol.
static DataInfo *
staticData(Symbol *symP, int fileIndex)
{
    if( !symP || !progIsStatic(symP) )
    {
        return NULL;
    }
    return progDataOf(symP, fileIndex);
}

// Returns the static array nP subscripts, when nP is *(a + k) with a an
// array's name, as exprIndex builds a[k], named in the file fileIndex.
// Returns NULL otherwise.
static DataInfo *
subscriptData(Node *nP, int fileIndex)
{
Node *decayP;

    if( !nP || (nP->kind != N_DEREF) || !nP->aP || (nP->aP->kind != N_ADD) )
    {
        return NULL;
    }
    decayP = nP->aP->aP;
    if( !decayP || (decayP->kind != N_CONV) || (decayP->op != CV_DECAY) || !decayP->aP || (decayP->aP->kind != N_IDENT) )
    {
        return NULL;
    }
    return staticData(decayP->aP->symP, fileIndex);
}

// Returns the NZ_ kind by which a static may be judged by its flag alone,
// from its type and place, or 0 for none.
// It may be a signed scalar, or an array of them, with linkage, neither
// volatile nor the run-time's.
static int
ownKind(DataInfo *dP)
{
Symbol *symP;
Type *typeP;

    symP = dP->symP;
    // A static local keeps its symbol's flag, which varMay reads.
    if( dP->runtimeFileP || !symP || !progIsStatic(symP) || symP->isComplit || !symP->typeP )
    {
        return 0;
    }
    typeP = symP->typeP;
    if( typeP->quals & Q_VOLATILE )
    {
        return 0;
    }
    if( isSignedWord(typeP) )
    {
        return NZ_SCALAR;
    }
    if( (typeP->kind == TY_ARRAY) && typeP->baseP && !(typeP->baseP->quals & Q_VOLATILE) && isSignedWord(typeP->baseP) )
    {
        return NZ_ARRAY;
    }
    return 0;
}

// Marks as escaping each static the subtree, in the file fileIndex,
// reaches other than by its name, for a scalar or a struct, or as a
// subscript's base, for an array, such as by its address, a decay to a
// pointer, or __asm.
static void
scanUses(Node *nP, int fileIndex)
{
DataInfo *dP;
Node *opP;
Node *eP;

    for( ; nP; nP = nP->nextP )
    {
        switch( nP->kind )
        {
        case N_ASM:
            for( eP = nP->aP; eP; eP = eP->nextP )
            {
                if( (eP->kind == N_IDENT) && (dP = staticData(eP->symP, fileIndex)) )
                {
                    dP->nzEscapes = 1;
                }
            }
            continue;
        case N_ADDR:
            opP = nP->aP;
            while( opP && (opP->kind == N_MEMBER) )
            {
                opP = opP->aP;
            }
            if( opP && (opP->kind == N_IDENT) && (dP = staticData(opP->symP, fileIndex)) )
            {
                dP->nzEscapes = 1;
            }
            if( (dP = subscriptData(opP, fileIndex)) )
            {
                dP->nzEscapes = 1;
            }
            break;
        case N_IDENT:
            // Reached here, an array's name is not a subscript's base.
            if( (dP = staticData(nP->symP, fileIndex)) && ((typeUnqualified(nP->symP->typeP)->kind == TY_ARRAY) || nP->symP->addressTaken) )
            {
                dP->nzEscapes = 1;
            }
            break;
        case N_DEREF:
            if( subscriptData(nP, fileIndex) )
            {
                scanUses(nP->aP->bP, fileIndex);
                continue;
            }
            break;
        default:
            break;
        }
        scanUses(nP->aP, fileIndex);
        scanUses(nP->bP, fileIndex);
        scanUses(nP->cP, fileIndex);
        scanUses(nP->dP, fileIndex);
    }
}

// Finds the statics a pointer or __asm may reach, at every level.
// They are the run-time's, and those a reachable function or a static's
// initializer reaches otherwise than by name or subscript.
// Then, above -O0, whose code is the code before the optimizer, it marks
// every candidate that does not escape as judged by its flag alone.
static void
findOwn(void)
{
DataInfo *dP;
FuncInfo *fnP;
Placed *pP;

    for( dP = gProgram.dataP; dP; dP = dP->nextP )
    {
        dP->nzEscapes = ( dP->runtimeFileP != NULL );
        if( dP->initP )
        {
            scanUses(dP->initP, dP->fileIndex);
        }
    }
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->reachable && fnP->defP )
        {
            scanUses(fnP->defP->aP, fnP->fileIndex);
        }
    }
    for( pP = placedList(); pP; pP = pP->nextP )
    {
        scanUses(pP->nodeP, pP->fileIndex);
    }
    if( !gNzOwn || (gGenOpt == OPT_O0) )
    {
        return;
    }
    for( dP = gProgram.dataP; dP; dP = dP->nextP )
    {
        dP->nzOwn = ( dP->nzEscapes ? 0 : ownKind(dP) );
    }
}

// Turns a flag on, noting the change.
static void
setFlag(int *flagP)
{
    if( !*flagP )
    {
        *flagP = 1;
        gChanged = 1;
    }
}

// Returns the flag of fnP's parameter index, made on first use.
static unsigned char *
paramFlag(FuncInfo *fnP, int index)
{
    if( !fnP->paramMayNegZeroP )
    {
        fnP->paramMayNegZeroP = calloc((size_t)(fnP->paramCount + 1), 1);
        if( !fnP->paramMayNegZeroP )
        {
            diagFatal("out of memory");
        }
    }
    if( (index < 1) || (index > fnP->paramCount) )
    {
        return NULL;
    }
    return &fnP->paramMayNegZeroP[index];
}

// Returns nonzero when the variable, named in fnP, may hold -0.
static int
varMay(FuncInfo *fnP, Symbol *symP)
{
DataInfo *dP;
unsigned char *flagP;
int taken;

    taken = ( symP->addressTaken && gProgram.memMayNegZero );
    if( symP->isParam )
    {
        flagP = paramFlag(fnP, symP->paramIndex);
        return ( taken || (flagP && *flagP) );
    }
    if( progIsStatic(symP) )
    {
        dP = progDataOf(symP, fnP->fileIndex);
        if( dP && (dP->nzOwn == NZ_SCALAR) )
        {
            if( gNzStaticClean && !progIsLibraryFile(dP->fileIndex) )
            {
                return 0;
            }
            return dP->mayNegZero;
        }
        // Its address may be taken in another file.
        return ( gProgram.memMayNegZero || (dP && dP->mayNegZero) );
    }
    return ( taken || symP->mayNegZero );
}

// Returns nonzero when the variable, named in fnP, may hold -0.
// This is the answer gen.c trusts for the passes on the IR, such as
// dataflow.c's range facts.
int
nzSymMay(FuncInfo *fnP, Symbol *symP)
{
int i;

    // A parameter or static of a callee inlined in fnP is asked of that
    // callee, whose parameter flags and file it is.
    for( i = 0; i < fnP->inlineOwnerCount; i++ )
    {
        if( fnP->inlineOwnersP[i].symP == symP )
        {
            fnP = fnP->inlineOwnersP[i].srcP;
            break;
        }
    }
    return ( (symP->kind != SYM_VAR) || varMay(fnP, symP) );
}

// Above -O0, unless -fno-negzero-conv, a conversion to int of an unsigned,
// a __word or a long's low word may be -0 only when the word may be all
// ones.
// An unsigned variable, parameter or result carries a flag saying whether
// it may.
int gNzConv = 1;

// The unsigned words in memory that may be all ones, set by a store of an
// unsigned value that may be, through a pointer or into memory, and by
// whatever else may leave such a word, such as a device, __asm, a char or
// a union's other member.
// A -0 stored as a signed word also counts (memMayNegZero).
static int gMemOnes = 0;

// Returns nonzero when conversions are judged by their values.
static int
convByValue(void)
{
    return ( gNzConv && (gGenOpt != OPT_O0) );
}

// Returns nonzero for the types with a flag saying whether the word may be
// all ones, unsigned int, unsigned short and unsigned long's low word.
static int
isOnesTyped(Type *typeP)
{
    typeP = typeUnqualified(typeP);
    return ( isUnsignedWord(typeP) || (typeP->kind == TY_ULONG) );
}

// Returns the all-ones flag of fnP's parameter index, made on first use.
static unsigned char *
paramOnesFlag(FuncInfo *fnP, int index)
{
    if( !fnP->paramOnesMayP )
    {
        fnP->paramOnesMayP = calloc((size_t)(fnP->paramCount + 1), 1);
        if( !fnP->paramOnesMayP )
        {
            diagFatal("out of memory");
        }
    }
    if( (index < 1) || (index > fnP->paramCount) )
    {
        return NULL;
    }
    return &fnP->paramOnesMayP[index];
}

// Turns a char flag on, noting the change.
static void
setCharFlag(unsigned char *flagP)
{
    if( flagP && !*flagP )
    {
        *flagP = 1;
        gChanged = 1;
    }
}

// Returns nonzero when memory's unsigned words may be all ones.
static int
memOnes(void)
{
    return ( gMemOnes || gProgram.memMayNegZero );
}

// Above -O0, unless -fno-negzero-member, a read of a struct member T.m, by
// any path (s.m, p->m, p[i].m), is judged by T.m's flags, set by every
// store to T.m by any path and every initializer of a T, not by memory's.
// A T copied whole into a T leaves them true, being the same T.m.
// T.m falls back to memory's flags where its word may be reached otherwise:
// - its address taken
// - T in a union
// - a T * made from or into a pointer of another type or an integer,
//   except malloc's, calloc's and realloc's results and free's argument
// - a T * handed to the run-time's am1
// - T an object of the run-time's, or named by __asm, as a T or as a T *
// Each but the first takes every member of T and of the structs and unions
// T holds.
// A union's members are always judged by memory's flags.
// The same struct declared in several files is one T, its members found by
// its tag and its members' names.
int gNzMember = 1;

typedef struct NzMember NzMember;
typedef struct NzMemberRef NzMemberRef;

// T.m's flags.
struct NzMember
{
    char *keyP;             // T's tag and members' names, then m's
    int mayNegZero;
    int onesMay;
    int escapes;            // reached otherwise, so memory's flags judge it
    NzMember *nextP;        // in its key's bucket
};

// The flags a Member of one file's T has.
struct NzMemberRef
{
    const Member *memberP;
    NzMember *recP;
    NzMemberRef *nextP;     // in its Member's bucket
};

#define NZ_MEMBER_BUCKETS 1024

static NzMember *gNzMemberKeys[NZ_MEMBER_BUCKETS];
static NzMemberRef *gNzMemberRefs[NZ_MEMBER_BUCKETS];

// Returns nonzero when members are judged by their flags, not memory's.
static int
memberByType(void)
{
    return ( gNzMember && (gGenOpt != OPT_O0) );
}

// Returns the flags of the member memberP of the tag tagP, made on first
// use.
static NzMember *
memberRec(Tag *tagP, const Member *memberP)
{
NzMemberRef *refP;
NzMember *recP;
Member *mP;
const char *sP;
char *keyP;
char *outP;
size_t len;
unsigned refHash;
unsigned keyHash;

    refHash = (unsigned)(((uintptr_t)memberP >> 4) % NZ_MEMBER_BUCKETS);
    for( refP = gNzMemberRefs[refHash]; refP; refP = refP->nextP )
    {
        if( refP->memberP == memberP )
        {
            return refP->recP;
        }
    }
    // The key: "kind tag{m1,m2,..}m", an unnamed member's name empty.
    len = (strlen(tagP->nameP ? tagP->nameP : "") + strlen(memberP->nameP ? memberP->nameP : "") + 8);
    for( mP = tagP->membersP; mP; mP = mP->nextP )
    {
        len = (len + strlen(mP->nameP ? mP->nameP : "") + 1);
    }
    keyP = malloc(len);
    if( !keyP )
    {
        diagFatal("out of memory");
    }
    outP = keyP;
    *outP++ = ( (tagP->kind == TY_UNION) ? 'u' : 's' );
    for( sP = (tagP->nameP ? tagP->nameP : ""); *sP; sP++ )
    {
        *outP++ = *sP;
    }
    *outP++ = '{';
    for( mP = tagP->membersP; mP; mP = mP->nextP )
    {
        for( sP = (mP->nameP ? mP->nameP : ""); *sP; sP++ )
        {
            *outP++ = *sP;
        }
        *outP++ = ',';
    }
    *outP++ = '}';
    for( sP = (memberP->nameP ? memberP->nameP : ""); *sP; sP++ )
    {
        *outP++ = *sP;
    }
    *outP = '\0';
    keyHash = 5381;
    for( sP = keyP; *sP; sP++ )
    {
        keyHash = ((keyHash * 33) + (unsigned char)*sP);
    }
    keyHash = (keyHash % NZ_MEMBER_BUCKETS);
    for( recP = gNzMemberKeys[keyHash]; recP; recP = recP->nextP )
    {
        if( !strcmp(recP->keyP, keyP) )
        {
            break;
        }
    }
    if( recP )
    {
        free(keyP);
    }
    else
    {
        recP = calloc(1, sizeof(*recP));
        if( !recP )
        {
            diagFatal("out of memory");
        }
        recP->keyP = keyP;
        recP->nextP = gNzMemberKeys[keyHash];
        gNzMemberKeys[keyHash] = recP;
    }
    refP = calloc(1, sizeof(*refP));
    if( !refP )
    {
        diagFatal("out of memory");
    }
    refP->memberP = memberP;
    refP->recP = recP;
    refP->nextP = gNzMemberRefs[refHash];
    gNzMemberRefs[refHash] = refP;
    return recP;
}

// Returns the flags judging the member an N_MEMBER nP takes, or NULL when
// memory's judge it, for a union's member, one that escapes, or with
// member judging off.
static NzMember *
memberOwn(Node *nP)
{
Type *aggP;
NzMember *recP;

    if( !memberByType() || (nP->kind != N_MEMBER) || !nP->memberP || !nP->aP || !nP->aP->typeP )
    {
        return NULL;
    }
    aggP = typeUnqualified(nP->aP->typeP);
    if( (aggP->kind != TY_STRUCT) || !aggP->tagP )
    {
        return NULL;
    }
    recP = memberRec(aggP->tagP, nP->memberP);
    return ( recP->escapes ? NULL : recP );
}

// Returns the type with its arrays taken off.
static Type *
elementType(Type *typeP)
{
    typeP = typeUnqualified(typeP);
    while( (typeP->kind == TY_ARRAY) && typeP->baseP )
    {
        typeP = typeUnqualified(typeP->baseP);
    }
    return typeP;
}

// Marks as escaping every member of the struct or union typeP, its arrays
// taken off, and of each struct or union it holds.
static void
escapeType(Type *typeP)
{
Member *mP;

    typeP = elementType(typeP);
    if( !typeIsStructOrUnion(typeP) || !typeP->tagP )
    {
        return;
    }
    for( mP = typeP->tagP->membersP; mP; mP = mP->nextP )
    {
        memberRec(typeP->tagP, mP)->escapes = 1;
        escapeType(mP->typeP);
    }
}

// Runs escapeType for what a pointer type points to.
static void
escapePointee(Type *typeP)
{
    if( typeP && typeIsPointer(typeP) && typeUnqualified(typeP)->baseP )
    {
        escapeType(typeUnqualified(typeP)->baseP);
    }
}

static int isDeviceWriter(FuncInfo *fnP, Node *nP);

// Judges one pointer conversion in fnP, NULL at file scope, for the member
// flags.
// A struct reached as another type, or another type reached as a struct,
// escapes.
static void
memberConv(FuncInfo *fnP, Node *nP)
{
Type *toP;
Type *fromP;
Node *argP;
const char *nameP;

    toP = typeUnqualified(typeUnqualified(nP->typeP)->baseP);
    if( nP->op == CV_INT2PTR )
    {
        escapeType(toP);
        return;
    }
    if( !typeIsPointer(nP->aP->typeP) )
    {
        return;
    }
    fromP = typeUnqualified(typeUnqualified(nP->aP->typeP)->baseP);
    nameP = calleeName(fnP, nP->aP);
    if( nameP && (!strcmp(nameP, "malloc") || !strcmp(nameP, "calloc")) )
    {
        return;         // fresh words
    }
    if( nameP && !strcmp(nameP, "realloc") )
    {
        // Its words are those its argument pointed to, as that type.
        argP = nP->aP->bP;
        if( argP && isPtrConv(argP) && typeIsPointer(argP->aP->typeP) )
        {
            fromP = typeUnqualified(typeUnqualified(argP->aP->typeP)->baseP);
        }
    }
    if( typeCompatible(toP, fromP) )
    {
        return;
    }
    escapeType(toP);
    escapeType(fromP);
}

// Marks as escaping each struct the pointer arguments of callP point to,
// for a call to code the member scan does not see.
static void
escapeArgs(Node *callP)
{
Node *argP;

    for( argP = callP->bP; argP; argP = argP->nextP )
    {
        escapePointee(argP->typeP);
    }
}

static void scanMembers(FuncInfo *fnP, Node *nP);

// Runs the member escape scan of one subtree of fnP, NULL at file scope.
static void
scanMemberOne(FuncInfo *fnP, Node *nP)
{
Node *opP;
Node *argP;
Type *aggP;
FuncInfo *calleeP;
const char *nameP;

    // Any word of a union may be read as another member.
    if( nP->typeP && (elementType(nP->typeP)->kind == TY_UNION) )
    {
        escapeType(nP->typeP);
    }
    switch( nP->kind )
    {
    case N_CONV:
    case N_CAST:
        if( isPtrConv(nP) )
        {
            memberConv(fnP, nP);
        }
        else if( (nP->op == CV_PTR2INT) && typeIsPointer(nP->aP->typeP) )
        {
            escapePointee(nP->aP->typeP);
        }
        break;
    case N_ADDR:
        opP = nP->aP;
        if( opP && (opP->kind == N_MEMBER) && opP->memberP && opP->aP && opP->aP->typeP )
        {
            aggP = typeUnqualified(opP->aP->typeP);
            if( typeIsStructOrUnion(aggP) && aggP->tagP )
            {
                memberRec(aggP->tagP, opP->memberP)->escapes = 1;
            }
        }
        break;
    case N_ASM:
        for( opP = nP->aP; opP; opP = opP->nextP )
        {
            if( (opP->kind == N_IDENT) && (opP->symP->kind == SYM_VAR) )
            {
                escapeType(opP->symP->typeP);
                escapePointee(opP->symP->typeP);
            }
        }
        return;
    case N_CALL:
        if( isDeviceWriter(fnP, nP) )
        {
            escapeArgs(nP);
        }
        if( fnP && progIsPtrCall(nP) )
        {
            for( calleeP = gProgram.funcsP; calleeP; calleeP = calleeP->nextP )
            {
                if( !calleeP->defP && progPtrTarget(calleeP, progCallType(nP)) )
                {
                    escapeArgs(nP);
                    break;
                }
            }
        }
        else if( fnP && (!(calleeP = progCalleeAt(nP, fnP)) || !calleeP->defP) )
        {
            escapeArgs(nP);
        }
        nameP = calleeName(fnP, nP);
        if( nameP && (!strcmp(nameP, "free") || !strcmp(nameP, "realloc")) )
        {
            // free's words die.
            // realloc's argument is judged at its result's conversion.
            // The rest is scanned as any call's.
            scanMembers(fnP, nP->aP);
            argP = nP->bP;
            if( argP )
            {
                scanMemberOne(fnP, (isPtrConv(argP) ? argP->aP : argP));
                scanMembers(fnP, argP->nextP);
            }
            return;
        }
        break;
    default:
        break;
    }
    scanMembers(fnP, nP->aP);
    scanMembers(fnP, nP->bP);
    scanMembers(fnP, nP->cP);
    scanMembers(fnP, nP->dP);
}

// Runs the member escape scan of a list of subtrees.
static void
scanMembers(FuncInfo *fnP, Node *nP)
{
    for( ; nP; nP = nP->nextP )
    {
        scanMemberOne(fnP, nP);
    }
}

// Finds the members that escape, over every reachable function, every
// static's initializer and the run-time's objects.
static void
findMemberEscapes(void)
{
DataInfo *dP;
FuncInfo *fnP;
Placed *pP;

    if( !memberByType() )
    {
        return;
    }
    for( dP = gProgram.dataP; dP; dP = dP->nextP )
    {
        if( dP->runtimeFileP && dP->symP && dP->symP->typeP )
        {
            escapeType(dP->symP->typeP);
        }
        if( dP->initP )
        {
            scanMembers(NULL, dP->initP);
        }
    }
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->reachable && fnP->defP )
        {
            scanMembers(fnP, fnP->defP->aP);
        }
    }
    for( pP = placedList(); pP; pP = pP->nextP )
    {
        scanMemberOne(NULL, pP->nodeP);
    }
}

// Returns nonzero when the initializer element eP, for the struct member
// mP, is the member's entire value, a scalar's.
// A list, a gap included, or an array's or a struct's value, is not.
static int
memberLeaf(Member *mP, Node *eP)
{
Type *typeP;

    typeP = typeUnqualified(mP->typeP);
    if( (eP->kind == N_INITLIST) || (typeP->kind == TY_ARRAY) || typeIsStructOrUnion(typeP) )
    {
        return 0;
    }
    return 1;
}

// Returns nonzero when the unsigned variable symP, named in fnP, may hold
// all ones.
static int
varOnesMay(FuncInfo *fnP, Symbol *symP)
{
DataInfo *dP;
unsigned char *flagP;
int i;

    for( i = 0; i < fnP->inlineOwnerCount; i++ )
    {
        if( fnP->inlineOwnersP[i].symP == symP )
        {
            fnP = fnP->inlineOwnersP[i].srcP;
            break;
        }
    }
    if( symP->isParam )
    {
        flagP = paramOnesFlag(fnP, symP->paramIndex);
        return ( (symP->addressTaken && memOnes()) || (flagP && *flagP) );
    }
    if( progIsStatic(symP) )
    {
        dP = progDataOf(symP, fnP->fileIndex);
        return ( !dP || (dP->nzEscapes && memOnes()) || dP->onesMay );
    }
    return ( (symP->addressTaken && memOnes()) || symP->onesMay );
}

// Returns nonzero when nP is a constant, its sign bit clear, of least or
// more.
// A division asks for 2, since a divisor above 1 at least halves, and a
// shift asks for 1.
static int
constAtLeast(Node *nP, TaBits least)
{
    return ( nP && (nP->kind == N_CONST) && ((nP->bits & 0777777) >= least) && !(nP->bits & 0400000) );
}

// Returns nonzero when the value of nP, computed in fnP, may leave its
// word, a long's low word, all ones.
// A char's value never does, and a signed int's does as -1 converted, a -0
// being made +0 first.
// This holds above -O0 unless -fno-negzero-conv, else any value but a
// constant may.
static int
onesValMay(FuncInfo *fnP, Node *nP)
{
Type *typeP;
Type *fromP;
FuncInfo *calleeP;
DataInfo *dP;
NzMember *recP;
int size;

    if( !nP )
    {
        return 0;
    }
    typeP = typeUnqualified(nP->typeP);
    size = typeSize(typeP);
    if( nP->kind == N_CONST )
    {
        if( size == 1 )
        {
            return 0;
        }
        if( isSignedWord(typeP) && (size == 2) )
        {
            return ( (nP->bits & 0777777) == 0777776 );
        }
        return ( (nP->bits & 0777777) == 0777777 );
    }
    if( (size == 1) || typeIsPointer(typeP) )
    {
        return 0;
    }
    if( !convByValue() || !fnP )
    {
        return 1;
    }
    switch( nP->kind )
    {
    case N_IDENT:
        if( (nP->symP->kind == SYM_VAR) && isOnesTyped(typeP) )
        {
            return varOnesMay(fnP, nP->symP);
        }
        return 1;
    case N_DEREF:
        if( !isOnesTyped(typeP) )
        {
            return 1;
        }
        dP = subscriptData(nP, fnP->fileIndex);
        if( dP && !dP->nzEscapes )
        {
            return dP->onesMay;
        }
        return memOnes();
    case N_MEMBER:
        if( nP->memberP && typeIsPartField(nP->memberP) && !isSignedWord(typeP) )
        {
            return 0;       // below 2^17
        }
        if( !isOnesTyped(typeP) )
        {
            return 1;
        }
        recP = memberOwn(nP);
        return ( recP ? recP->onesMay : memOnes() );
    case N_CALL:
        if( !isOnesTyped(typeP) )
        {
            return 1;
        }
        if( progIsPtrCall(nP) )
        {
            for( calleeP = gProgram.funcsP; calleeP; calleeP = calleeP->nextP )
            {
                if( progPtrTarget(calleeP, progCallType(nP)) && (!calleeP->defP || calleeP->resultOnesMay) )
                {
                    return 1;
                }
            }
            return 0;
        }
        calleeP = progCalleeAt(nP, fnP);
        return ( !calleeP || !calleeP->defP || calleeP->resultOnesMay );
    case N_BAND:
        return ( onesValMay(fnP, nP->aP) && onesValMay(fnP, nP->bP) );
    case N_MOD:
        // An unsigned remainder is below its divisor, itself a word.
        return !isUnsignedWord(typeP);
    case N_DIV:
        return !( isUnsignedWord(typeP) && constAtLeast(nP->bP, 2) );
    case N_SHR:
        return !( (size == 2) && !isSignedWord(typeP) && constAtLeast(nP->bP, 1) );
    case N_CONV:
    case N_CAST:
        fromP = typeUnqualified(nP->aP->typeP);
        if( typeSize(fromP) == 1 )
        {
            return 0;       // a char widened, 0 to 0777
        }
        if( (nP->op == CV_INT) && isSignedWord(fromP) && (typeSize(fromP) == 2) )
        {
            // -1 becomes all ones.
            // A value an & with a constant from 0 to 0377777 leaves is not
            // negative.
            return !( (nP->aP->kind == N_BAND) && (((nP->aP->aP->kind == N_CONST) && !(nP->aP->aP->bits & 0400000)) || ((nP->aP->bP->kind == N_CONST) && !(nP->aP->bP->bits & 0400000))) );
        }
        if( (nP->op == CV_INT) || (nP->op == CV_NONE) )
        {
            return onesValMay(fnP, nP->aP);
        }
        return 1;
    case N_COND:
        return ( onesValMay(fnP, nP->bP) || onesValMay(fnP, nP->cP) );
    case N_COMMA:
    case N_ASSIGN:
        return onesValMay(fnP, nP->bP);
    case N_OPASSIGN:
        switch( nP->op )
        {
        case N_BAND:
            return ( onesValMay(fnP, nP->aP) && onesValMay(fnP, nP->bP) );
        case N_MOD:
            return !isUnsignedWord(typeP);
        case N_DIV:
            return !( isUnsignedWord(typeP) && constAtLeast(nP->bP, 2) );
        case N_SHR:
            return !( (size == 2) && !isSignedWord(typeP) && constAtLeast(nP->bP, 1) );
        default:
            return 1;
        }
    case N_POSTINC:
    case N_POSTDEC:
        return onesValMay(fnP, nP->aP);
    default:
        // ~, |, ^, <<, and the arithmetic that wraps.
        return 1;
    }
}

// Records a store in fnP of an unsigned value that may be all ones, may
// set, into the lvalue lhsP.
// It sets the variable's flag, a static array's that no pointer reaches,
// or memory's.
static void
markOnes(FuncInfo *fnP, Node *lhsP, int may)
{
Symbol *symP;
DataInfo *dP;
NzMember *recP;

    if( !may || !isOnesTyped(lhsP->typeP) )
    {
        return;
    }
    if( (lhsP->kind == N_MEMBER) && lhsP->memberP && typeIsPartField(lhsP->memberP) )
    {
        return;         // below 2^17 when read as a field
    }
    if( (recP = memberOwn(lhsP)) )
    {
        setFlag(&recP->onesMay);
        return;
    }
    if( (lhsP->kind == N_IDENT) && (lhsP->symP->kind == SYM_VAR) )
    {
        symP = lhsP->symP;
        if( symP->isParam )
        {
            setCharFlag(paramOnesFlag(fnP, symP->paramIndex));
            if( symP->addressTaken )
            {
                setFlag(&gMemOnes);
            }
        }
        else if( progIsStatic(symP) )
        {
            dP = progDataOf(symP, fnP->fileIndex);
            if( dP )
            {
                setFlag(&dP->onesMay);
            }
            if( !dP || dP->nzEscapes )
            {
                setFlag(&gMemOnes);
            }
        }
        else
        {
            setFlag(&symP->onesMay);
            if( symP->addressTaken )
            {
                setFlag(&gMemOnes);
            }
        }
        return;
    }
    dP = subscriptData(lhsP, fnP->fileIndex);
    if( dP && !dP->nzEscapes )
    {
        setFlag(&dP->onesMay);
        return;
    }
    setFlag(&gMemOnes);
}

// Above -O0, unless -fno-negzero-sign, a | or ^ of two words whose sign
// bits are known clear is never -0, as its sign bit is clear.
int gNzSign = 1;

// Returns nonzero when the sign bit of the word nP computes is clear
// whatever its operands hold.
// Such words are a char widened, except a signed char, a constant below
// 0400000, an & with such a value, an unsigned >> by 1 or more, and a |, ^
// or ?: of such values.
static int
signClear(Node *nP)
{
Type *typeP;
Type *fromP;

    if( !nP )
    {
        return 0;
    }
    typeP = typeUnqualified(nP->typeP);
    if( typeSize(typeP) == 1 )
    {
        return ( typeP->kind != TY_SCHAR );
    }
    if( typeSize(typeP) != 2 )
    {
        return 0;
    }
    switch( nP->kind )
    {
    case N_CONST:
        return !(nP->bits & 0400000);
    case N_BAND:
        return ( signClear(nP->aP) || signClear(nP->bP) );
    case N_BOR:
    case N_BXOR:
        return ( signClear(nP->aP) && signClear(nP->bP) );
    case N_COND:
        return ( signClear(nP->bP) && signClear(nP->cP) );
    case N_SHR:
        return ( isUnsignedWord(typeP) && constAtLeast(nP->bP, 1) );
    case N_CONV:
    case N_CAST:
        // A char widens to 0 to 0777 by any conversion that gives a word.
        // Between words only CV_INT and CV_NONE keep the bits.
        fromP = typeUnqualified(nP->aP->typeP);
        if( typeSize(fromP) == 1 )
        {
            return ( fromP->kind != TY_SCHAR );
        }
        if( (typeSize(fromP) == 2) && ((nP->op == CV_INT) || (nP->op == CV_NONE)) )
        {
            return signClear(nP->aP);
        }
        return 0;
    default:
        return 0;
    }
}

// Returns nonzero when the | or ^ of aP and bP, a word, is known never -0.
static int
orSignClear(Node *aP, Node *bP)
{
    return ( gNzSign && (gGenOpt != OPT_O0) && signClear(aP) && signClear(bP) );
}

// Returns nonzero when nP is a signed bit-field holding part of its word.
// Read, its top bit spreads, so a field of all ones, such as 31 in five
// bits, is -0 whatever was stored in it.
static int
isSignedField(Node *nP)
{
    return ( (nP->kind == N_MEMBER) && typeIsPartField(nP->memberP) && isSignedWord(nP->typeP) );
}

// Returns nonzero when the value of nP, computed in fnP, may be -0.
int
nzMay(FuncInfo *fnP, Node *nP)
{
FuncInfo *calleeP;
DataInfo *dP;
NzMember *recP;
Type *fromP;

    if( !nP )
    {
        return 0;
    }
    if( nP->kind == GN_OPERAND )
    {
        return nP->op;
    }
    if( !isSignedWord(nP->typeP) )
    {
        return 0;
    }
    switch( nP->kind )
    {
    case N_ASSIGN:
    case N_OPASSIGN:
    case N_PREINC:
    case N_PREDEC:
    case N_POSTINC:
    case N_POSTDEC:
        // A signed field's store leaves the value as read back, as gen.c's
        // fieldStore does.
        // A postfix one's is the field's old value.
        if( isSignedField(nP->aP) )
        {
            return 1;
        }
        break;
    default:
        break;
    }
    if( isSignedField(nP) )
    {
        return 1;
    }
    switch( nP->kind )
    {
    case N_CONST:
        return taIsNegZero(typeTaKind(nP->typeP), nP->bits);
    case N_IDENT:
        return ( (nP->symP->kind == SYM_VAR) && varMay(fnP, nP->symP) );
    case N_DEREF:
        if( fnP && (dP = subscriptData(nP, fnP->fileIndex)) && (dP->nzOwn == NZ_ARRAY) )
        {
            if( gNzArrayClean && !progIsLibraryFile(dP->fileIndex) )
            {
                return 0;
            }
            return dP->mayNegZero;
        }
        return gProgram.memMayNegZero;
    case N_MEMBER:
        if( (recP = memberOwn(nP)) )
        {
            return recP->mayNegZero;
        }
        return gProgram.memMayNegZero;
    case N_COMPLIT:
        // gen.c's lowerComplits makes a compound literal's words read as
        // memory, so visit marks memory for its initializer.
        return gProgram.memMayNegZero;
    case N_BOR:
    case N_BXOR:
        return !( (typeSize(nP->typeP) == 2) && orSignClear(nP->aP, nP->bP) );
    case N_COMPL:
    case N_SHL:
    case N_SHR:
        return 1;
    case N_BAND:
        return ( nzMay(fnP, nP->aP) && nzMay(fnP, nP->bP) );
    case N_ROTL:
    case N_ROTR:
        // A rotate keeps a -0's bits.
        // A char's is 0 to 0777.
        return ( typeSize(nP->typeP) != 1 );
    case N_ASSIGN:
        return nzMay(fnP, nP->bP);
    case N_OPASSIGN:
        if( (((typeSize(nP->typeP) == 2) && isUnsignedWord(nP->bP->typeP)) || ((typeSize(nP->typeP) == 4) && (typeUnqualified(nP->bP->typeP)->kind == TY_ULONG))) && (nP->op != N_SHL) && (nP->op != N_SHR) )
        {
            // gen.c's genOpAssign does it in unsigned or unsigned long, the
            // result's bits kept as the int's or the long's.
            return 1;
        }
        switch( nP->op )
        {
        case N_BAND:
            return ( nzMay(fnP, nP->aP) && nzMay(fnP, nP->bP) );
        case N_BOR:
        case N_BXOR:
            return !( (typeSize(nP->typeP) == 2) && orSignClear(nP->aP, nP->bP) );
        case N_SHL:
        case N_SHR:
            return 1;
        default:
            return 0;
        }
    case N_COND:
        return ( nzMay(fnP, nP->bP) || nzMay(fnP, nP->cP) );
    case N_COMMA:
        return nzMay(fnP, nP->bP);
    case N_CALL:
        if( progIsPtrCall(nP) )
        {
            // Any function the pointer may reach.
            for( calleeP = gProgram.funcsP; calleeP; calleeP = calleeP->nextP )
            {
                if( progPtrTarget(calleeP, progCallType(nP)) && calleeP->resultMayNegZero )
                {
                    return 1;
                }
            }
            return 0;
        }
        calleeP = progCalleeAt(nP, fnP);
        return ( calleeP && calleeP->resultMayNegZero );
    case N_CONV:
    case N_CAST:
        if( (nP->op != CV_INT) && (nP->op != CV_NONE) )
        {
            return 0;
        }
        fromP = typeUnqualified(nP->aP->typeP);
        // The low word of a long, a __word or an unsigned is -0 when it is
        // all ones.
        if( (typeSize(nP->typeP) == 2) && ((typeSize(fromP) == 4) || (fromP->kind == TY_WORD) || isUnsignedWord(fromP)) )
        {
            return onesValMay(fnP, nP->aP);
        }
        // An unsigned long's bits made a long, ULONG_MAX's being -0.
        if( (typeSize(nP->typeP) == 4) && (fromP->kind == TY_ULONG) )
        {
            return 1;
        }
        if( isSignedWord(fromP) )
        {
            return nzMay(fnP, nP->aP);
        }
        // A signed char's -0, 0777, widens to -0.
        return ( fromP->kind == TY_SCHAR );
    default:
        // The arithmetic operators, comparisons, ++ and -- never give -0.
        return 0;
    }
}

// Marks the variable symP, named in fnP, as a -0 may reach it.
// It also marks memory when a pointer may read the variable, when its
// address is taken or it is a static not judged by its flag alone, whose
// address another file may take.
static void
markNamed(FuncInfo *fnP, Symbol *symP)
{
DataInfo *dP;

    if( progIsStatic(symP) )
    {
        dP = progDataOf(symP, fnP->fileIndex);
        if( dP && (dP->nzOwn == NZ_SCALAR) )
        {
            return;
        }
        setFlag(&gProgram.memMayNegZero);
    }
    else if( symP->addressTaken )
    {
        setFlag(&gProgram.memMayNegZero);
    }
}

// Records a store of a value that may be -0, may set, into the lvalue
// lhsP.
static void
markStore(FuncInfo *fnP, Node *lhsP, int may)
{
Symbol *symP;
DataInfo *dP;
NzMember *recP;
unsigned char *flagP;

    if( !may || !isSignedWord(lhsP->typeP) )
    {
        return;
    }
    if( (lhsP->kind == N_MEMBER) && typeIsPartField(lhsP->memberP) )
    {
        // Its read is counted as -0 always (isSignedField).
        // The word it shares is read whole only through a union, which, as
        // for a char, is not traced.
        return;
    }
    if( (recP = memberOwn(lhsP)) )
    {
        setFlag(&recP->mayNegZero);
        return;
    }
    if( (lhsP->kind == N_IDENT) && (lhsP->symP->kind == SYM_VAR) )
    {
        symP = lhsP->symP;
        if( symP->isParam )
        {
            flagP = paramFlag(fnP, symP->paramIndex);
            if( flagP && !*flagP )
            {
                *flagP = 1;
                gChanged = 1;
            }
        }
        else if( progIsStatic(symP) )
        {
            dP = progDataOf(symP, fnP->fileIndex);
            if( dP )
            {
                setFlag(&dP->mayNegZero);
            }
        }
        else
        {
            setFlag(&symP->mayNegZero);
        }
        markNamed(fnP, symP);
        return;
    }
    dP = subscriptData(lhsP, fnP->fileIndex);
    if( dP && (dP->nzOwn == NZ_ARRAY) )
    {
        setFlag(&dP->mayNegZero);
        return;
    }
    setFlag(&gProgram.memMayNegZero);
}

// Returns the node an lvalue's member and subscript steps start from, lP
// less each member taken (s.m, p->m) and each subscript of an array's name
// (a[k], as exprIndex builds it).
// Sets *inUnionP when a step goes through a union holding a signed word.
// Sets *memberArrayP when one subscripts a member's array, whose decay a
// pointer may have taken without the variable's address being marked
// taken.
static Node *
lvalueBase(Node *lP, int *inUnionP, int *memberArrayP)
{
Type *aggP;

    *inUnionP = 0;
    *memberArrayP = 0;
    for( ;; )
    {
        if( (lP->kind == N_MEMBER) && lP->aP )
        {
            aggP = typeUnqualified(lP->aP->typeP);
            if( (aggP->kind == TY_UNION) && holdsSigned(aggP) )
            {
                *inUnionP = 1;
            }
            lP = lP->aP;
            continue;
        }
        if( (lP->kind == N_DEREF) && lP->aP && (lP->aP->kind == N_ADD) && lP->aP->aP && (lP->aP->aP->kind == N_CONV) && (lP->aP->aP->op == CV_DECAY) && lP->aP->aP->aP )
        {
            lP = lP->aP->aP->aP;
            if( lP->kind == N_MEMBER )
            {
                *memberArrayP = 1;
            }
            continue;
        }
        return lP;
    }
}

// Returns nonzero when the variable symP, named in fnP, may be reached by
// a pointer.
// That is when its address is taken, when it is a local array, whose decay
// is not marked, or when it is a static that escapes.
static int
symReached(FuncInfo *fnP, Symbol *symP)
{
DataInfo *dP;

    if( progIsStatic(symP) )
    {
        dP = progDataOf(symP, fnP->fileIndex);
        return ( !dP || dP->nzEscapes );
    }
    return ( symP->addressTaken || (typeUnqualified(symP->typeP)->kind == TY_ARRAY) );
}

// Records a store in fnP into the lvalue lhsP of a value that may leave
// its word all ones, may set, not being a signed store.
// It marks memory when the word may be read as signed, as a union's other
// member, or, when the program may pun, through a pointer.
static void
markOther(FuncInfo *fnP, Node *lhsP, int may)
{
Node *baseP;
int inUnion;
int memberArray;
int field;

    if( !may )
    {
        return;
    }
    field = ( (lhsP->kind == N_MEMBER) && lhsP->memberP && lhsP->memberP->isField );
    if( !field && (isSignedWord(lhsP->typeP) || !holdsOther(lhsP->typeP)) )
    {
        return;
    }
    // A member with its own flags is a word that no signed read reaches
    // except the member's.
    if( memberOwn(lhsP) )
    {
        return;
    }
    baseP = lvalueBase(lhsP, &inUnion, &memberArray);
    if( inUnion )
    {
        setFlag(&gProgram.memMayNegZero);
        return;
    }
    if( !gPunMay )
    {
        return;
    }
    if( !memberArray && (baseP->kind == N_IDENT) && (baseP->symP->kind == SYM_VAR) && !symReached(fnP, baseP->symP) )
    {
        return;
    }
    setFlag(&gProgram.memMayNegZero);
}

// Returns nonzero when a store in fnP of valP into lhsP may leave its word
// all ones.
// A bit-field's store counts always.
// An unsigned's is judged by its value.
static int
storeOnesMay(FuncInfo *fnP, Node *lhsP, Node *valP)
{
    if( (lhsP->kind == N_MEMBER) && lhsP->memberP && lhsP->memberP->isField )
    {
        return 1;
    }
    if( isUnsignedWord(lhsP->typeP) )
    {
        return onesValMay(fnP, valP);
    }
    return onesMay(lhsP->typeP, valP);
}

// Returns nonzero when the lvalue lP is a union or a member taken of one,
// at any step, whose words another member may read.
static int
anyUnion(Node *lP)
{
    for( ; lP; lP = lP->aP )
    {
        if( typeUnqualified(lP->typeP)->kind == TY_UNION )
        {
            return 1;
        }
        if( lP->kind != N_MEMBER )
        {
            return 0;
        }
    }
    return 0;
}

// Records a store in fnP into lhsP of a value of another type than
// unsigned or a signed word, a char's, a floating one's, a bit-field's or a
// struct's, that may leave a word all ones, may set.
// It marks memory's unsigned words as possibly all ones when the word may
// be read as unsigned, as a union's member, or through a pointer made from
// a pointer of another type.
static void
markOnesOther(FuncInfo *fnP, Node *lhsP, int may)
{
Node *baseP;
int inUnion;
int memberArray;

    if( !may )
    {
        return;
    }
    if( !((lhsP->kind == N_MEMBER) && lhsP->memberP && lhsP->memberP->isField) && (isSignedWord(lhsP->typeP) || isOnesTyped(lhsP->typeP) || !holdsOther(lhsP->typeP)) )
    {
        return;
    }
    if( memberOwn(lhsP) )
    {
        return;
    }
    baseP = lvalueBase(lhsP, &inUnion, &memberArray);
    if( inUnion || anyUnion(lhsP) )
    {
        setFlag(&gMemOnes);
        return;
    }
    if( gPunOtherIn && !(!memberArray && (baseP->kind == N_IDENT) && (baseP->symP->kind == SYM_VAR) && !symReached(fnP, baseP->symP)) )
    {
        setFlag(&gMemOnes);
    }
}

static int initOnesMay(FuncInfo *fnP, Type *typeP, Node *nP);

// Marks memory for an initializer of the variable symP, in fnP, when its
// words of another type may be read as signed.
// fnP is NULL at file scope, where dP is the variable's object.
static void
markOtherInit(FuncInfo *fnP, Symbol *symP, DataInfo *dP, Node *initP)
{
Type *typeP;

    typeP = symP->typeP;
    if( !initP || !initOnesMay(fnP, typeP, initP) )
    {
        return;
    }
    if( holdsSignedUnion(typeP) )
    {
        setFlag(&gProgram.memMayNegZero);
        return;
    }
    if( !gPunMay )
    {
        return;
    }
    if( dP ? dP->nzEscapes : symReached(fnP, symP) )
    {
        setFlag(&gProgram.memMayNegZero);
    }
}

// Returns nonzero when nP calls a routine that has a device write words it
// reads at an address it is given.
// Those are the run-time's drum, microtape, disk and file system calls,
// and an IOT, since IOT 40 reads a host file into memory.
static int
isDeviceWriter(FuncInfo *fnP, Node *nP)
{
const char *nameP;

    nameP = calleeName(fnP, nP);
    return ( nameP && (!strcmp(nameP, "__c1_drio") || !strcmp(nameP, "__c1_mtio") || !strcmp(nameP, "__c1_fscall") || !strcmp(nameP, "__c1_dkio") || !strcmp(nameP, "__c1_iot") || !strcmp(nameP, "__c1_iotac")) );
}

// Returns nonzero when a call passes a pointer to a type holding signed
// words, or to void.
static int
signedPtrArg(Node *callP)
{
Node *argP;

    for( argP = callP->bP; argP; argP = argP->nextP )
    {
        if( typeIsPointer(argP->typeP) && (typeIsVoidPointer(argP->typeP) || holdsSigned(typeUnqualified(argP->typeP)->baseP)) )
        {
            return 1;
        }
    }
    return 0;
}

// Returns nonzero when an initializer of typeP, in fnP or, with fnP NULL,
// at file scope, may put -0 in one of its words that memory's flag judges.
// A struct member with its own flags takes its value's instead.
static int
initMay(FuncInfo *fnP, Type *typeP, Node *nP)
{
Type *tP;
Node *eP;
Member *mP;
NzMember *recP;
int any;

    if( !nP )
    {
        return 0;
    }
    if( nP->kind != N_INITLIST )
    {
        return ( isSignedWord(nP->typeP) && nzMay(fnP, nP) );
    }
    any = 0;
    tP = typeUnqualified(typeP);
    if( (tP->kind == TY_STRUCT) && tP->tagP && memberByType() )
    {
        mP = ( nP->memberP ? nP->memberP : typeNamedMember(tP->tagP->membersP) );
        for( eP = nP->aP; eP && mP; eP = eP->nextP )
        {
            recP = memberRec(tP->tagP, mP);
            if( !recP->escapes && memberLeaf(mP, eP) )
            {
                // A signed field's read is -0 always (isSignedField).
                if( !typeIsPartField(mP) && isSignedWord(mP->typeP) && nzMay(fnP, eP) )
                {
                    setFlag(&recP->mayNegZero);
                }
            }
            else if( initMay(fnP, mP->typeP, eP) )
            {
                any = 1;
            }
            mP = typeNamedMember(mP->nextP);
        }
        return any;
    }
    // Every element is walked, each struct's members marked.
    for( eP = nP->aP; eP; eP = eP->nextP )
    {
        if( initMay(fnP, ((tP->kind == TY_ARRAY) ? tP->baseP : eP->typeP), eP) )
        {
            any = 1;
        }
    }
    return any;
}

// Returns nonzero when an initializer of typeP, in fnP or, with fnP NULL,
// at file scope, may leave a word all ones by a word that is not a signed
// one, where memory's flags judge it.
// Notes:
// - A leaf counts by onesMay, and a list counts for a type holding a
//   bit-field, whose leaves give no field's width.
// - A struct member with its own flags takes its value's instead, in an
//   unsigned's all-ones flag.
//   Any other member's word is read as signed only where it escapes.
static int
initOnesMay(FuncInfo *fnP, Type *typeP, Node *nP)
{
Type *tP;
Node *eP;
Member *mP;
NzMember *recP;
int any;

    if( !nP )
    {
        return 0;
    }
    if( nP->kind != N_INITLIST )
    {
        return ( holdsOther(nP->typeP) && !isSignedWord(nP->typeP) && onesMay(nP->typeP, nP) );
    }
    any = 0;
    tP = typeUnqualified(typeP);
    if( (tP->kind == TY_STRUCT) && tP->tagP && memberByType() )
    {
        mP = ( nP->memberP ? nP->memberP : typeNamedMember(tP->tagP->membersP) );
        for( eP = nP->aP; eP && mP; eP = eP->nextP )
        {
            recP = memberRec(tP->tagP, mP);
            if( !recP->escapes && (memberLeaf(mP, eP) || typeIsPartField(mP)) )
            {
                if( !typeIsPartField(mP) && isOnesTyped(mP->typeP) && (eP->kind != N_INITLIST) && onesValMay(fnP, eP) )
                {
                    setFlag(&recP->onesMay);
                }
            }
            else if( mP->isField || initOnesMay(fnP, mP->typeP, eP) )
            {
                any = 1;
            }
            mP = typeNamedMember(mP->nextP);
        }
        return any;
    }
    if( holdsField(typeP) )
    {
        any = 1;
    }
    // Every element is walked, each struct's members marked.
    for( eP = nP->aP; eP; eP = eP->nextP )
    {
        if( initOnesMay(fnP, ((tP->kind == TY_ARRAY) ? tP->baseP : eP->typeP), eP) )
        {
            any = 1;
        }
    }
    return any;
}

// Marks calleeP's parameters whose arguments, in a call from fnP, may be
// -0.
// A variable argument, variadic set, goes to a word of the caller's frame
// that va_arg reads through a pointer, so it marks memory.
static void
passArgs(FuncInfo *fnP, FuncInfo *calleeP, Node *callP, int variadic)
{
Node *argP;
unsigned char *flagP;
int i;

    i = 1;
    for( argP = callP->bP; argP; argP = argP->nextP )
    {
        if( calleeP->defP && nzMay(fnP, argP) && (flagP = paramFlag(calleeP, i)) && !*flagP )
        {
            *flagP = 1;
            gChanged = 1;
        }
        if( variadic && (i > calleeP->paramCount) && isSignedWord(argP->typeP) && nzMay(fnP, argP) )
        {
            setFlag(&gProgram.memMayNegZero);
        }
        // The same for an unsigned that may be all ones.
        if( isOnesTyped(argP->typeP) && onesValMay(fnP, argP) )
        {
            if( variadic && (i > calleeP->paramCount) )
            {
                setFlag(&gMemOnes);
            }
            else if( calleeP->defP )
            {
                setCharFlag(paramOnesFlag(calleeP, i));
            }
        }
        i++;
    }
}

// Marks a variable an __asm line in fnP names, or a placed block's when fnP
// is NULL, in the file fileIndex, its flags, and memory's when
// a pointer or a member read may reach its words.
// A local scalar or parameter whose address is never taken is read only by
// its name, so its flag is enough, as for iot.c's and time.c's IOT results.
static void
markAsmNamed(FuncInfo *fnP, int fileIndex, Symbol *symP)
{
DataInfo *dP;
unsigned char *flagP;
Type *typeP;
int own;

    typeP = typeUnqualified(symP->typeP);
    own = ( !progIsStatic(symP) && !symP->addressTaken && (typeP->kind != TY_ARRAY) && !typeIsStructOrUnion(typeP) );
    if( symP->isParam )
    {
        flagP = paramFlag(fnP, symP->paramIndex);
        if( flagP && !*flagP )
        {
            *flagP = 1;
            gChanged = 1;
        }
        setCharFlag(paramOnesFlag(fnP, symP->paramIndex));
    }
    else if( progIsStatic(symP) )
    {
        dP = progDataOf(symP, fileIndex);
        if( dP )
        {
            setFlag(&dP->mayNegZero);
            setFlag(&dP->onesMay);
        }
    }
    else
    {
        setFlag(&symP->mayNegZero);
        setFlag(&symP->onesMay);
    }
    if( !own )
    {
        setFlag(&gProgram.memMayNegZero);
        setFlag(&gMemOnes);
    }
}

// Marks a declaration's initializer in fnP in an unsigned scalar's flag,
// or, for a braced list that may put all ones in a word, in memory's.
static void
markOnesInit(FuncInfo *fnP, Symbol *symP, Node *initP)
{
    if( initP->kind == N_INITLIST )
    {
        if( initOnesMay(fnP, symP->typeP, initP) )
        {
            setFlag(&gMemOnes);
        }
        return;
    }
    if( isOnesTyped(symP->typeP) && onesValMay(fnP, initP) )
    {
        setFlag(&symP->onesMay);
        if( symP->addressTaken )
        {
            setFlag(&gMemOnes);
        }
    }
}

// Runs one pass over a subtree of fnP's body.
static void
visit(FuncInfo *fnP, Node *nP)
{
FuncInfo *calleeP;
Node *eP;

    for( ; nP; nP = nP->nextP )
    {
        switch( nP->kind )
        {
        case N_ASSIGN:
            markStore(fnP, nP->aP, nzMay(fnP, nP->bP));
            markOther(fnP, nP->aP, storeOnesMay(fnP, nP->aP, nP->bP));
            markOnes(fnP, nP->aP, onesValMay(fnP, nP->bP));
            markOnesOther(fnP, nP->aP, storeOnesMay(fnP, nP->aP, nP->bP));
            break;
        case N_OPASSIGN:
            markStore(fnP, nP->aP, nzMay(fnP, nP));
            markOther(fnP, nP->aP, 1);
            markOnes(fnP, nP->aP, onesValMay(fnP, nP));
            markOnesOther(fnP, nP->aP, 1);
            break;
        case N_PREINC:
        case N_PREDEC:
        case N_POSTINC:
        case N_POSTDEC:
            markOther(fnP, nP->aP, 1);
            markOnes(fnP, nP->aP, 1);
            markOnesOther(fnP, nP->aP, 1);
            break;
        case N_STRING:
            // A literal's words are memory.
            // One holding a char 0777 may be all ones, read that way
            // through a pointer of another type.
            if( onesMay(nP->typeP, nP) )
            {
                if( gPunOtherIn )
                {
                    setFlag(&gMemOnes);
                }
                if( gPunMay )
                {
                    setFlag(&gProgram.memMayNegZero);
                }
            }
            break;
        case N_DECL:
            if( (nP->symP->kind == SYM_VAR) && (nP->symP->storage != SC_EXTERN) && nP->aP && isSignedWord(nP->symP->typeP) && nzMay(fnP, nP->aP) )
            {
                setFlag(&nP->symP->mayNegZero);
                markNamed(fnP, nP->symP);
            }
            // An array's or a struct's words are memory, read through
            // pointers and members.
            if( (nP->symP->kind == SYM_VAR) && (nP->aP && (nP->aP->kind == N_INITLIST)) && initMay(fnP, nP->symP->typeP, nP->aP) )
            {
                setFlag(&gProgram.memMayNegZero);
            }
            if( (nP->symP->kind == SYM_VAR) && (nP->symP->storage != SC_EXTERN) && nP->aP )
            {
                markOtherInit(fnP, nP->symP, NULL, nP->aP);
                markOnesInit(fnP, nP->symP, nP->aP);
            }
            break;
        case N_COMPLIT:
            // Its words, even a scalar's, are memory.
            if( !nP->op && initMay(fnP, nP->typeP, nP->aP) )
            {
                setFlag(&gProgram.memMayNegZero);
            }
            if( !nP->op && initOnesMay(fnP, nP->typeP, nP->aP) )
            {
                setFlag(&gMemOnes);
                if( gPunMay || holdsSignedUnion(nP->typeP) )
                {
                    setFlag(&gProgram.memMayNegZero);
                }
            }
            break;
        case N_ASM:
            // c1 does not read what the line stores, so each variable it
            // names may be left -0, and memory with it.
            for( eP = nP->aP; eP; eP = eP->nextP )
            {
                if( (eP->kind == N_IDENT) && (eP->symP->kind == SYM_VAR) )
                {
                    markAsmNamed(fnP, fnP->fileIndex, eP->symP);
                }
            }
            continue;
        case N_CALL:
            // A device may write any word at an address it is handed as
            // an integer, so memory is marked for an address of signed
            // words, or for any when they may pun.
            if( isDeviceWriter(fnP, nP) )
            {
                setFlag(&gMemOnes);
                if( gPtrToIntSigned || (gPunMay && gPtrToInt) || signedPtrArg(nP) )
                {
                    setFlag(&gProgram.memMayNegZero);
                }
            }
            if( progIsPtrCall(nP) )
            {
                // Through a pointer, to each function it may reach.
                for( calleeP = gProgram.funcsP; calleeP; calleeP = calleeP->nextP )
                {
                    if( progPtrTarget(calleeP, progCallType(nP)) )
                    {
                        passArgs(fnP, calleeP, nP, progCallType(nP)->isVariadic);
                    }
                }
            }
            else if( (calleeP = progCalleeAt(nP, fnP)) )
            {
                passArgs(fnP, calleeP, nP, progIsVariadicCall(calleeP, nP));
            }
            break;
        case N_RETURN:
            if( nP->aP && nzMay(fnP, nP->aP) )
            {
                setFlag(&fnP->resultMayNegZero);
            }
            if( nP->aP && isOnesTyped(nP->aP->typeP) && onesValMay(fnP, nP->aP) )
            {
                setFlag(&fnP->resultOnesMay);
            }
            break;
        default:
            break;
        }
        visit(fnP, nP->aP);
        visit(fnP, nP->bP);
        visit(fnP, nP->cP);
        visit(fnP, nP->dP);
    }
}

// Finds every value of the program that may be -0.
// It runs after progLink, on a program without errors.
void
nzAnalyze(void)
{
FuncInfo *fnP;
DataInfo *dP;
Placed *pP;
Node *nP;
long owns;

    findOwn();
    findPuns();
    findMemberEscapes();
    for( dP = gProgram.dataP; dP; dP = dP->nextP )
    {
        if( dP->initP && dP->symP )
        {
            markOtherInit(NULL, dP->symP, dP, dP->initP);
            // Its words that may start all ones.
            if( (dP->initP->kind == N_INITLIST) ? initOnesMay(NULL, dP->symP->typeP, dP->initP) : (isOnesTyped(dP->symP->typeP) && onesValMay(NULL, dP->initP)) )
            {
                dP->onesMay = 1;
                if( dP->nzEscapes || dP->symP->isComplit || (dP->initP->kind == N_INITLIST && typeUnqualified(dP->symP->typeP)->kind != TY_ARRAY) )
                {
                    gMemOnes = 1;
                }
            }
        }
        if( dP->nzOwn )
        {
            // No pointer may read it, so its initializer marks it alone.
            if( dP->initP && initMay(NULL, dP->symP->typeP, dP->initP) )
            {
                dP->mayNegZero = 1;
            }
            continue;
        }
        // A pointer may read this static, so memory may also hold -0.
        if( dP->initP && (dP->initP->kind == N_CONST) && isSignedWord(dP->symP->typeP) && taIsNegZero(typeTaKind(dP->initP->typeP), dP->initP->bits) )
        {
            dP->mayNegZero = 1;
            gProgram.memMayNegZero = 1;
        }
        // A file-scope compound literal, even a scalar one, is read only
        // as memory.
        if( dP->initP && ((dP->initP->kind == N_INITLIST) || (dP->symP && dP->symP->isComplit)) && initMay(NULL, dP->symP->typeP, dP->initP) )
        {
            gProgram.memMayNegZero = 1;
        }
    }
    // A placed block's code can run at any time, so what it may leave in the
    // objects it names holds from the start.
    for( pP = placedList(); pP; pP = pP->nextP )
    {
        for( nP = pP->nodeP->aP; nP; nP = nP->nextP )
        {
            markAsmNamed(NULL, pP->fileIndex, nP->symP);
        }
    }
    do
    {
        gChanged = 0;
        for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
        {
            if( fnP->reachable && fnP->defP )
            {
                visit(fnP, fnP->defP->aP);
            }
        }
    } while( gChanged );
    // Under a name no function's label is, which each generation's counts
    // would overwrite.
    owns = 0;
    for( dP = gProgram.dataP; dP; dP = dP->nextP )
    {
        if( dP->reachable && dP->nzOwn && !dP->mayNegZero && gProgram.memMayNegZero )
        {
            owns++;
        }
    }
    optCountsAdd("negzero", OPT_NZ_STATIC_OWN, owns);
}
