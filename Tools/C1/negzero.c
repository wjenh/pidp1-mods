// negzero.c - which values may be -0.
// A -0 keeps its bits wherever it goes; the code generator makes it +0 only
// where a value, not its bits, is used, and only when the value may be -0.
// This pass finds which those are over the whole program.
// A constant -0 and the bitwise operators may make one, and it may reach a
// variable, a parameter, a function's result or a word in memory through a
// store, an argument or a return.
// The flags only ever turn on, so the pass repeats over every reachable
// function until none changes.
//
// Only int, short, enum and long hold a -0 that a test could misread (a
// long's is both words all ones).
// A character value or a pointer never has its top bit set, and an
// unsigned's 0777777 is its value UINT_MAX, never made +0, nor is an
// unsigned long's all ones.
// A long's low word, a __word or an unsigned, taken as an int, may be -0
// whatever its value, and an unsigned long taken as a long; so may an int
// whose compound assignment is done in unsigned.
// A store through a pointer or into a struct member, or a braced
// initializer, is not traced to its object, so one that may leave -0 in
// memory marks every load through a pointer, every member read, every
// variable whose address is taken and every variable with linkage.
// Likewise a -0 stored into, or initializing, a variable whose address is
// taken or a static (whose address another file may take) marks memory,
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

#include <stdlib.h>

#include "gen.h"
#include "opt.h"
#include "types.h"

// The kinds of DataInfo's nzOwn.
#define NZ_SCALAR 1     // a scalar whose address no file takes
#define NZ_ARRAY 2      // an array whose name is only subscripted

int gNzOwn = 1;
int gNzStaticClean = 0;
int gNzArrayClean = 0;

static int gChanged = 0;

// Nonzero for the types whose value may hold -0.
static int isSignedWord(Type *typeP)
{
    if( !typeP )
    {
        return 0;
    }
    typeP = typeUnqualified(typeP);
    return ( (typeP->kind == TY_INT) || (typeP->kind == TY_SHORT) || (typeP->kind == TY_ENUM) || (typeP->kind == TY_LONG) );
}

// Nonzero for unsigned int and unsigned short, every pattern of whose word
// is a value.
static int isUnsignedWord(Type *typeP)
{
    if( !typeP )
    {
        return 0;
    }
    typeP = typeUnqualified(typeP);
    return ( (typeP->kind == TY_UINT) || (typeP->kind == TY_USHORT) );
}

// The data object of a variable with linkage named in the file fileIndex;
// NULL for any other symbol.
static DataInfo *staticData(Symbol *symP, int fileIndex)
{
    if( !symP || !progIsStatic(symP) )
    {
        return NULL;
    }
    return progDataOf(symP, fileIndex);
}

// The static array nP subscripts, when nP is *(a + k) with a an array's
// name, as exprIndex builds a[k], named in the file fileIndex; else NULL.
static DataInfo *subscriptData(Node *nP, int fileIndex)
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

// The NZ_ kind by which a static may be judged by its flag alone, from its
// type and place (a signed scalar, or an array of them, with linkage,
// neither volatile nor the run-time's); 0 for none.
static int ownKind(DataInfo *dP)
{
    Symbol *symP;
    Type *typeP;

    symP = dP->symP;
    // A static local keeps its symbol's flag (varMay).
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

// Clear the nzOwn kind of each static the subtree, in the file fileIndex,
// reaches other than by its name (a scalar) or as a subscript's base (an
// array), such as by its address, a decay to a pointer, or __asm.
static void scanUses(Node *nP, int fileIndex)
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
                    dP->nzOwn = 0;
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
                dP->nzOwn = 0;
            }
            if( (dP = subscriptData(opP, fileIndex)) )
            {
                dP->nzOwn = 0;
            }
            break;
        case N_IDENT:
            // Reached here, an array's name is not a subscript's base.
            if( (dP = staticData(nP->symP, fileIndex)) && ((dP->nzOwn == NZ_ARRAY) || nP->symP->addressTaken) )
            {
                dP->nzOwn = 0;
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

// Find the statics judged by their flag alone, every candidate less those
// a reachable function or a static's initializer reaches otherwise.
// Not at -O0, whose code is the code before the optimizer.
static void findOwn(void)
{
    DataInfo *dP;
    FuncInfo *fnP;

    if( !gNzOwn || (gGenOpt == OPT_O0) )
    {
        return;
    }
    for( dP = gProgram.dataP; dP; dP = dP->nextP )
    {
        dP->nzOwn = ownKind(dP);
    }
    for( dP = gProgram.dataP; dP; dP = dP->nextP )
    {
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
}

// Turn a flag on, noting the change.
static void setFlag(int *flagP)
{
    if( !*flagP )
    {
        *flagP = 1;
        gChanged = 1;
    }
}

// The flag of fnP's parameter index, made on first use.
static unsigned char *paramFlag(FuncInfo *fnP, int index)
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

// Nonzero when the variable, named in fnP, may hold -0.
static int varMay(FuncInfo *fnP, Symbol *symP)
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

// Nonzero when the variable, named in fnP, may hold -0.
// This is the answer gen.c trusts for the passes on the IR (dataflow.c's
// range facts).
int nzSymMay(FuncInfo *fnP, Symbol *symP)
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

// Nonzero when nP is a signed bit-field holding part of its word.
// Read, its top bit spreads, so a field of all ones (31 in five bits) is
// -0 whatever was stored in it.
static int isSignedField(Node *nP)
{
    return ( (nP->kind == N_MEMBER) && typeIsPartField(nP->memberP) && isSignedWord(nP->typeP) );
}

// Nonzero when the value of nP, computed in fnP, may be -0.
int nzMay(FuncInfo *fnP, Node *nP)
{
    FuncInfo *calleeP;
    DataInfo *dP;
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
        // A signed field's store leaves the value as read back (gen.c's
        // fieldStore); a postfix one's is the field's old value.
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
    case N_COMPLIT:
        // A compound literal's words are read as memory (gen.c's
        // lowerComplits), so its initializer marks memory (visit).
        return gProgram.memMayNegZero;
    case N_COMPL:
    case N_BOR:
    case N_BXOR:
    case N_SHL:
    case N_SHR:
        return 1;
    case N_BAND:
        return ( nzMay(fnP, nP->aP) && nzMay(fnP, nP->bP) );
    case N_ROTL:
    case N_ROTR:
        // A rotate keeps a -0's bits; a char's is 0 to 0777.
        return ( typeSize(nP->typeP) != 1 );
    case N_ASSIGN:
        return nzMay(fnP, nP->bP);
    case N_OPASSIGN:
        if( (((typeSize(nP->typeP) == 2) && isUnsignedWord(nP->bP->typeP)) || ((typeSize(nP->typeP) == 4) && (typeUnqualified(nP->bP->typeP)->kind == TY_ULONG))) && (nP->op != N_SHL) && (nP->op != N_SHR) )
        {
            // Done in unsigned or unsigned long (gen.c's genOpAssign), the
            // result's bits kept as the int's or the long's.
            return 1;
        }
        switch( nP->op )
        {
        case N_BAND:
            return ( nzMay(fnP, nP->aP) && nzMay(fnP, nP->bP) );
        case N_BOR:
        case N_BXOR:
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
        // The low word of a long, a __word or an unsigned may be -0,
        // whatever the value.
        if( (typeSize(nP->typeP) == 2) && ((typeSize(fromP) == 4) || (fromP->kind == TY_WORD) || isUnsignedWord(fromP)) )
        {
            return 1;
        }
        // An unsigned long's bits made a long: ULONG_MAX's are -0.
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

// A -0 that may reach the variable symP, named in fnP, marks memory too
// when a pointer may read it, that is when its address is taken or it is a
// static not judged by its flag alone (another file may take its address).
static void markNamed(FuncInfo *fnP, Symbol *symP)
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

// A store of a value that may be -0 (may set) into the lvalue lhsP.
static void markStore(FuncInfo *fnP, Node *lhsP, int may)
{
    Symbol *symP;
    DataInfo *dP;
    unsigned char *flagP;

    if( !may || !isSignedWord(lhsP->typeP) )
    {
        return;
    }
    if( (lhsP->kind == N_MEMBER) && typeIsPartField(lhsP->memberP) )
    {
        // Its read is counted as -0 always (isSignedField); the word it
        // shares is read whole only through a union, which, as for a char,
        // is not traced.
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

// Nonzero when a braced initializer, in fnP or (fnP NULL) at file scope,
// may put -0 in one of its words.
static int initMay(FuncInfo *fnP, Node *nP)
{
    Node *eP;

    if( !nP )
    {
        return 0;
    }
    if( nP->kind != N_INITLIST )
    {
        return ( isSignedWord(nP->typeP) && nzMay(fnP, nP) );
    }
    for( eP = nP->aP; eP; eP = eP->nextP )
    {
        if( initMay(fnP, eP) )
        {
            return 1;
        }
    }
    return 0;
}

// Mark calleeP's parameters whose arguments, in a call from fnP, may be -0.
// A variable argument (variadic set) goes to a word of the caller's frame
// that va_arg reads through a pointer, so it marks memory.
static void passArgs(FuncInfo *fnP, FuncInfo *calleeP, Node *callP, int variadic)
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
        i++;
    }
}

// One pass over a subtree of fnP's body.
static void visit(FuncInfo *fnP, Node *nP)
{
    FuncInfo *calleeP;

    for( ; nP; nP = nP->nextP )
    {
        switch( nP->kind )
        {
        case N_ASSIGN:
            markStore(fnP, nP->aP, nzMay(fnP, nP->bP));
            break;
        case N_OPASSIGN:
            markStore(fnP, nP->aP, nzMay(fnP, nP));
            break;
        case N_DECL:
            if( (nP->symP->kind == SYM_VAR) && (nP->symP->storage != SC_EXTERN) && nP->aP && isSignedWord(nP->symP->typeP) && nzMay(fnP, nP->aP) )
            {
                setFlag(&nP->symP->mayNegZero);
                markNamed(fnP, nP->symP);
            }
            // An array's or a struct's words are memory, read through
            // pointers and members.
            if( (nP->symP->kind == SYM_VAR) && (nP->aP && (nP->aP->kind == N_INITLIST)) && initMay(fnP, nP->aP) )
            {
                setFlag(&gProgram.memMayNegZero);
            }
            break;
        case N_COMPLIT:
            // Its words, a scalar's too, are memory.
            if( !nP->op && initMay(fnP, nP->aP) )
            {
                setFlag(&gProgram.memMayNegZero);
            }
            break;
        case N_CALL:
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

// Find every value of the program that may be -0.
// Run after progLink, on a program without errors.
void nzAnalyze(void)
{
    FuncInfo *fnP;
    DataInfo *dP;
    long owns;

    findOwn();
    for( dP = gProgram.dataP; dP; dP = dP->nextP )
    {
        if( dP->nzOwn )
        {
            // No pointer may read it, so its initializer marks it alone.
            if( dP->initP && initMay(NULL, dP->initP) )
            {
                dP->mayNegZero = 1;
            }
            continue;
        }
        // A pointer may read this static, so memory may hold -0 too.
        if( dP->initP && (dP->initP->kind == N_CONST) && isSignedWord(dP->symP->typeP) && taIsNegZero(typeTaKind(dP->initP->typeP), dP->initP->bits) )
        {
            dP->mayNegZero = 1;
            gProgram.memMayNegZero = 1;
        }
        // A file-scope compound literal is read only as memory, a scalar
        // one too.
        if( dP->initP && ((dP->initP->kind == N_INITLIST) || (dP->symP && dP->symP->isComplit)) && initMay(NULL, dP->initP) )
        {
            gProgram.memMayNegZero = 1;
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
