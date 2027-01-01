// dataflow.c - c1's dataflow framework.
// It holds the solver, the locations a function names, what each
// instruction does to them, liveness, reaching definitions, the value
// facts, the available expressions and the postdominators.
//
// The locations are AC, IO, the overflow flag, each word an operand of the
// function names, each frame word an address operand names and those a
// floating routine's data word loads or stores, and "other", every word no
// operand names.
// A word an operand names is a frame word, a static object's word, a
// run-time word or a numeric address.
// Each instruction can read some, surely writes some and can write others.
// A write that is only possible never kills, so both analyses err only
// toward keeping a value, a missed fact and never a wrong one.
// Such a write is a store through a pointer, a call, or the overflow flag
// an add can set.
//
// What the graph does not show is given here:
// - A store through a pointer can write any static word, any word whose
//   address is taken, any other function's frame word and any other word.
//   A load through a pointer can read them.
// - A call can read and write AC, IO, the flag, those words and the
//   run-time's words.
//   A call of the function itself, or through a pointer, can also read and
//   write its frame.
// - A call between members of a cycle is wrapped in a push and a pop of the
//   callee's frame, the push reading that frame and the pop writing it
//   back, so the caller's frame comes back unchanged.
// - An IOT, an opaque operand and an __asm statement read everything and
//   can write everything.
//   While gIrAsmByText is set, an __asm statement's effect is by its text
//   (asmEffect).
// A volatile word, or one a break handler writes, can change, or be read,
// between any two instructions.
// It is live everywhere, and the value from outside the function, the
// entry's definition, reaches everywhere.

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include "dataflow.h"
#include "diag.h"
#include "gen.h"
#include "opt.h"
#include "symbols.h"
#include "tree.h"

int gDfCallReadsNothing = 0;
int gDfCallKeepsOwn = 0;
int gDfPtrStoreWritesNothing = 0;
int gDfCallKeepsFacts = 0;
int gDfAvailNoKill = 0;
int gDfFliveCallReadsNone = 0;
int gDfFliveFloatNone = 0;
int gDfFliveStackThrough = 0;
int (*gDfRunWordP)(int fn, const DfLoc *lP) = NULL;
int gDfDomEntryOnly = 0;
int gDfAsmNamesNone = 0;
int gDfVoidExit = 1;
int gDfVoidExitMain = 0;
const DfRegion *gDfRegionP = NULL;

// Returns the index of nameP in a region's sorted names, or -1.
static int
regionNamed(const char *const *namesPP, int count, const char *nameP)
{
int lo;
int hi;
int mid;
int c;

    lo = 0;
    hi = count - 1;
    while( lo <= hi )
    {
        mid = ( (lo + hi) / 2 );
        c = strcmp(namesPP[mid], nameP);
        if( c == 0 )
        {
            return mid;
        }
        if( c < 0 )
        {
            lo = mid + 1;
        }
        else
        {
            hi = mid - 1;
        }
    }
    return -1;
}

// Sets.

// Returns size bytes of zeroed memory, at least one.
// Out of memory is fatal.
static void *
dfAlloc(size_t size)
{
void *p;

    p = calloc(1, ( (size > 0)?size:1 ));
    if( !p )
    {
        diagFatal("out of memory");
    }
    return p;
}

// Returns a new empty set of words words.
static DfWord *
setNew(int words)
{
    return dfAlloc((size_t)words * sizeof(DfWord));
}

// Adds bit to the set.
static void
setAdd(DfWord *sP, int bit)
{
    sP[bit / DF_WORD_BITS] |= ( (DfWord)1 << (bit % DF_WORD_BITS) );
}

// Returns 1 when bit is in the set, else 0.
static int
setHas(const DfWord *sP, int bit)
{
    return ( (sP[bit / DF_WORD_BITS] >> (bit % DF_WORD_BITS)) & 1 );
}

// Returns the first bit of the set at from or after it and below bits, or
// -1.
// It goes a word at a time, zero words skipped, so a sparse set costs its
// words, not its bits.
static int
setNext(const DfWord *sP, int bits, int from)
{
DfWord word;
int w;
int last;

    if( from >= bits )
    {
        return -1;
    }
    w = ( from / DF_WORD_BITS );
    last = ( (bits - 1) / DF_WORD_BITS );
    word = ( sP[w] & (~(DfWord)0 << (from % DF_WORD_BITS)) );
    while( word == 0 )
    {
        if( ++w > last )
        {
            return -1;
        }
        word = sP[w];
    }
    from = ( (w * DF_WORD_BITS) + __builtin_ctzl(word) );
    return ( (from < bits)?from:-1 );
}

// Adds every bit of set bP to set aP.
static void
setOr(DfWord *aP, const DfWord *bP, int words)
{
int i;

    for( i = 0; i < words; i++ )
    {
        aP[i] |= bP[i];
    }
}

// Keeps in set aP only the bits also in set bP.
static void
setAnd(DfWord *aP, const DfWord *bP, int words)
{
int i;

    for( i = 0; i < words; i++ )
    {
        aP[i] &= bP[i];
    }
}

// Removes every bit of set bP from set aP.
static void
setAndNot(DfWord *aP, const DfWord *bP, int words)
{
int i;

    for( i = 0; i < words; i++ )
    {
        aP[i] &= ~bP[i];
    }
}

// Copies set bP into set aP.
static void
setCopy(DfWord *aP, const DfWord *bP, int words)
{
    memcpy(aP, bP, (size_t)words * sizeof(DfWord));
}

// Empties the set.
static void
setClear(DfWord *aP, int words)
{
    memset(aP, 0, (size_t)words * sizeof(DfWord));
}

// Returns nonzero when the two sets are equal.
static int
setEqual(const DfWord *aP, const DfWord *bP, int words)
{
    return ( memcmp(aP, bP, (size_t)words * sizeof(DfWord)) == 0 );
}

// Fills the set with every one of bits, a word at a time.
static void
setFill(DfWord *aP, int bits, int words)
{
int full;

    setClear(aP, words);
    full = ( bits / DF_WORD_BITS );
    memset(aP, 0xff, (size_t)full * sizeof(DfWord));
    if( (bits % DF_WORD_BITS) != 0 )
    {
        aP[full] = ( ((DfWord)1 << (bits % DF_WORD_BITS)) - 1 );
    }
}

// The solver.

// Solves a problem over a function's graph by round-robin iteration until
// nothing changes, visiting the blocks in the list's order forward and in
// its reverse backward.
// Returns the solution, newly allocated.
DfResult *
dfSolve(const Flow *flowP, const DfProblem *pP)
{
DfResult *rP;
DfWord *meetP;
DfWord *nextP;
DfWord *sideP;
DfWord *otherP;
char *doneP;
const Block *bP;
const Block *const *inputsPP;
int inputs;
int boundary;
int changed;
int count;
int n;
int k;
int b;
int i;

    count = flowP->count;
    rP = dfAlloc(sizeof(DfResult));
    rP->bits = pP->bits;
    rP->words = ( (pP->bits + DF_WORD_BITS - 1) / DF_WORD_BITS );
    if( rP->words == 0 )
    {
        rP->words = 1;
    }
    rP->inPP = dfAlloc((size_t)(count + 1) * sizeof(DfWord *));
    rP->outPP = dfAlloc((size_t)(count + 1) * sizeof(DfWord *));
    for( b = 0; b < count; b++ )
    {
        rP->inPP[b] = setNew(rP->words);
        rP->outPP[b] = setNew(rP->words);
        // Under DF_INTERSECT every set starts full, so a loop's back edge
        // does not empty it.
        if( pP->meet == DF_INTERSECT )
        {
            setFill(rP->inPP[b], pP->bits, rP->words);
            setFill(rP->outPP[b], pP->bits, rP->words);
        }
    }
    meetP = setNew(rP->words);
    nextP = setNew(rP->words);
    doneP = dfAlloc((size_t)count + 1);
    do
    {
        changed = 0;
        for( k = 0; k < count; k++ )
        {
            b = ( pP->forward?k:(count - 1 - k) );
            bP = flowP->blocksPP[b];
            if( pP->forward )
            {
                inputsPP = (const Block *const *)bP->predPP;
                inputs = bP->predCount;
                boundary = bP->isEntry;
                sideP = rP->inPP[b];
                otherP = rP->outPP[b];
            }
            else
            {
                inputsPP = (const Block *const *)bP->succPP;
                inputs = bP->succCount;
                boundary = bP->toExit;
                sideP = rP->outPP[b];
                otherP = rP->inPP[b];
            }
            // The meet takes every predecessor's set going forward, or every
            // successor's going backward, and the boundary set where the
            // function is entered or can be left.
            // A block with no input at all starts from the empty set.
            n = 0;
            for( i = 0; i < inputs; i++ )
            {
                DfWord *fromP;

                fromP = ( pP->forward?rP->outPP[inputsPP[i]->id]:rP->inPP[inputsPP[i]->id] );
                if( n++ == 0 )
                {
                    setCopy(meetP, fromP, rP->words);
                }
                else if( pP->meet == DF_UNION )
                {
                    setOr(meetP, fromP, rP->words);
                }
                else
                {
                    setAnd(meetP, fromP, rP->words);
                }
            }
            if( boundary )
            {
                if( n++ == 0 )
                {
                    setCopy(meetP, pP->boundaryP, rP->words);
                }
                else if( pP->meet == DF_UNION )
                {
                    setOr(meetP, pP->boundaryP, rP->words);
                }
                else
                {
                    setAnd(meetP, pP->boundaryP, rP->words);
                }
            }
            if( n == 0 )
            {
                setClear(meetP, rP->words);
            }
            // A block whose input set is the one its last transfer took is
            // not transferred again.
            // Every transfer is a function of the block and its input
            // alone, so it would give the set its other side already holds.
            if( !setEqual(meetP, sideP, rP->words) )
            {
                setCopy(sideP, meetP, rP->words);
                changed = 1;
            }
            else if( doneP[b] )
            {
                continue;
            }
            doneP[b] = 1;
            pP->transferP(pP->ctxP, bP, sideP, nextP);
            if( !setEqual(nextP, otherP, rP->words) )
            {
                setCopy(otherP, nextP, rP->words);
                changed = 1;
            }
        }
    } while( changed );
    free(doneP);
    free(meetP);
    free(nextP);
    return rP;
}

// The locations.

#define DF_BUCKETS 256

// The table being built, the locations chained by hash.
typedef struct LocTable
{
    DfLoc *locsP;
    int count;
    int cap;
    int *nextP;                 // a location's chain
    int heads[DF_BUCKETS];
} LocTable;

// Returns the hash bucket of a location, its base name and offset.
static unsigned
hashLoc(const char *baseP, long offset)
{
unsigned h;

    h = 5381u + (unsigned)offset;
    if( baseP )
    {
        while( *baseP )
        {
            h = (h * 33u) ^ (unsigned char)*baseP;
            baseP++;
        }
    }
    return ( h % DF_BUCKETS );
}

// Returns nonzero when two base names, either NULL, are the same.
static int
sameBase(const char *aP, const char *bP)
{
    if( !aP || !bP )
    {
        return ( aP == bP );
    }
    return ( strcmp(aP, bP) == 0 );
}

// Returns the location of baseP plus offset in the table, or -1.
static int
tableFind(const LocTable *tP, const char *baseP, long offset)
{
int l;

    for( l = tP->heads[hashLoc(baseP, offset)]; l >= 0; l = tP->nextP[l] )
    {
        if( (tP->locsP[l].offset == offset) && sameBase(tP->locsP[l].baseP, baseP) )
        {
            return l;
        }
    }
    return -1;
}

// Adds a location to the table and returns its index.
static int
tableAdd(LocTable *tP, const char *nameP, DfClass cls, const char *baseP, long offset)
{
DfLoc *lP;
unsigned h;
int l;

    if( tP->count >= tP->cap )
    {
        tP->cap = ( (tP->cap == 0)?64:(tP->cap * 2) );
        tP->locsP = realloc(tP->locsP, (size_t)tP->cap * sizeof(DfLoc));
        tP->nextP = realloc(tP->nextP, (size_t)tP->cap * sizeof(int));
        if( !tP->locsP || !tP->nextP )
        {
            diagFatal("out of memory");
        }
    }
    l = tP->count++;
    lP = &tP->locsP[l];
    memset(lP, 0, sizeof(DfLoc));
    lP->nameP = nameP;
    lP->cls = cls;
    lP->baseP = baseP;
    lP->offset = offset;
    lP->fn = -1;
    h = hashLoc(baseP, offset);
    tP->nextP[l] = tP->heads[h];
    tP->heads[h] = l;
    return l;
}

// Returns nonzero when the operand names a word, a frame's, a static
// object's, the run-time's, or one at a number.
// Through "i W" it names W.
static int
namesWord(const Operand *oP)
{
    return ( oP && ((oP->kind == OPND_FRAME) || (oP->kind == OPND_STATIC) || (oP->kind == OPND_RUNTIME) || (oP->kind == OPND_ABS)) );
}

// Finds the word's base and offset.
// An absolute word has no base, and its address is the offset.
static void
wordKey(const Operand *oP, const char **basePP, long *offsetP)
{
    if( oP->kind == OPND_ABS )
    {
        *basePP = NULL;
        *offsetP = (long)oP->bits;
        return;
    }
    *basePP = oP->baseP;
    *offsetP = oP->offset;
}

// Finds the values a scalar C object of the type can hold in its word, for
// the range facts.
// Returns nonzero when found, or zero for a type that bounds nothing.
// An 18-bit unsigned bounds nothing, since 0777777 is one of its values.
// A pointer holds any word, since an integer cast to one keeps its bits.
// Its 0777777 is not counted as a -0, the same as in negzero.c.
static int
typeBound(Type *typeP, long *loP, long *hiP, int *mzP)
{
    if( !typeP )
    {
        return 0;
    }
    if( typeIsPointer(typeP) )
    {
        *loP = -DF_RANGE_MAX;
        *hiP = DF_RANGE_MAX;
        *mzP = 0;
        return 1;
    }
    switch( typeP->kind )
    {
    case TY_BOOL:
        *loP = 0;
        *hiP = 1;
        *mzP = 0;
        return 1;
    case TY_CHAR:
    case TY_UCHAR:
        *loP = 0;
        *hiP = 0777;
        *mzP = 0;
        return 1;
    case TY_SCHAR:
        *loP = -0377;
        *hiP = 0377;
        *mzP = 1;
        return 1;
    default:
        return 0;
    }
}

// Returns nonzero when the variable is an int, short or enum that
// negzero.c finds never holds -0 in the function being generated.
static int
mayNegZeroKnown(Symbol *symP)
{
FuncInfo *fnP;
Type *typeP;

    if( !(fnP = genCurrent()) || !symP->typeP )
    {
        return 0;
    }
    typeP = typeUnqualified(symP->typeP);
    if( (typeP->kind != TY_INT) && (typeP->kind != TY_SHORT) && (typeP->kind != TY_ENUM) )
    {
        return 0;
    }
    return !nzSymMay(fnP, symP);
}

// Records the bound the operand's C object gives its word, only for the
// object's first word, at offset 0, of a scalar type.
// Two operands that disagree leave the word unbounded.
static void
noteBound(DfLoc *lP, const Operand *oP)
{
long lo;
long hi;
int mz;

    if( lP->boundClash || !oP->symP || (oP->offset != 0) || oP->indirect )
    {
        return;
    }
    if( !typeBound(oP->symP->typeP, &lo, &hi, &mz) )
    {
        lo = -DF_RANGE_MAX;
        hi = DF_RANGE_MAX;
        mz = 1;
        // An int, short or enum variable holds -0 only where negzero.c
        // finds one can reach it.
        // gen.c already trusts that answer.
        if( mayNegZeroKnown(oP->symP) )
        {
            mz = 0;
        }
    }
    if( !lP->bounded )
    {
        lP->bounded = 1;
        lP->boundLo = lo;
        lP->boundHi = hi;
        lP->boundMz = mz;
    }
    else if( (lP->boundLo != lo) || (lP->boundHi != hi) || (lP->boundMz != mz) )
    {
        lP->boundClash = 1;
        lP->bounded = 0;
    }
}

// Returns nonzero when the type is volatile, or an array or struct or union
// holding a volatile element or member at any depth.
// A word of such an object can be a volatile one whatever offset names it.
static int
typeHoldsVolatile(const Type *typeP, int depth)
{
const Member *mP;

    if( !typeP || (depth > 32) )
    {
        return ( typeP != NULL );
    }
    if( typeP->quals & Q_VOLATILE )
    {
        return 1;
    }
    if( typeP->kind == TY_ARRAY )
    {
        return typeHoldsVolatile(typeP->baseP, depth + 1);
    }
    if( ((typeP->kind == TY_STRUCT) || (typeP->kind == TY_UNION)) && typeP->tagP )
    {
        for( mP = typeP->tagP->membersP; mP; mP = mP->nextP )
        {
            if( typeHoldsVolatile(mP->typeP, depth + 1) )
            {
                return 1;
            }
        }
    }
    return 0;
}

// Returns a location's name in the dump, such as "F3p1", "c_a+03" or
// "0100", newly allocated.
static char *
locName(const char *baseP, long offset)
{
char *nameP;

    nameP = dfAlloc(( baseP?strlen(baseP):0 ) + 32);
    if( !baseP )
    {
        sprintf(nameP, "0%lo", (unsigned long)offset);
    }
    else if( offset > 0 )
    {
        sprintf(nameP, "%s+0%lo", baseP, (unsigned long)offset);
    }
    else if( offset < 0 )
    {
        sprintf(nameP, "%s-0%lo", baseP, (unsigned long)-offset);
    }
    else
    {
        strcpy(nameP, baseP);
    }
    return nameP;
}

// Returns the location of a word an operand names, adding it the first
// time.
static int
wordLoc(LocTable *tP, const Operand *oP, int fn)
{
const char *baseP;
char *nameP;
DfClass cls;
long offset;
int l;

    wordKey(oP, &baseP, &offset);
    if( (l = tableFind(tP, baseP, offset)) < 0 )
    {
        nameP = locName(baseP, offset);
        switch( oP->kind )
        {
        case OPND_FRAME:
            cls = ( ((oP->nameClass == NAME_FRAME) && (fn >= 0) && (oP->fn == fn))?DFC_OWN:DFC_FRAME );
            break;
        case OPND_STATIC:
            cls = DFC_STATIC;
            break;
        case OPND_RUNTIME:
            cls = DFC_RUNTIME;
            break;
        default:
            cls = DFC_ABS;
            break;
        }
        l = tableAdd(tP, nameP, cls, baseP, offset);
        tP->locsP[l].fn = ( (oP->kind == OPND_FRAME)?oP->fn:-1 );
        tP->locsP[l].part = ( (oP->kind == OPND_FRAME)?oP->part:0 );
    }
    if( oP->addrTaken )
    {
        tP->locsP[l].escaped = 1;
        tP->locsP[l].fescaped = 1;
    }
    if( oP->isVolatile )
    {
        tP->locsP[l].isVolatile = 1;
    }
    if( oP->shared )
    {
        tP->locsP[l].shared = 1;
    }
    // A word named by no C object is taken as one a volatile object can
    // hold, except the function's temporaries, which hold values only.
    if( oP->isVolatile || (oP->symP && typeHoldsVolatile(oP->symP->typeP, 0)) || (!oP->symP && !((tP->locsP[l].cls == DFC_OWN) && (tP->locsP[l].part == 't'))) )
    {
        tP->locsP[l].mayVolatile = 1;
    }
    noteBound(&tP->locsP[l], oP);
    return l;
}

// Returns the location of the word offset words past baseP, or -1.
// A NULL baseP names a word by its number.
static int
locAt(const DfFunc *dP, const char *baseP, long offset)
{
int l;

    for( l = dP->locHeadsP[hashLoc(baseP, offset)]; l >= 0; l = dP->locNextP[l] )
    {
        if( (l >= DFL_WORDS) && (dP->locsP[l].offset == offset) && sameBase(dP->locsP[l].baseP, baseP) )
        {
            return l;
        }
    }
    return -1;
}

// Returns the location of the word an operand names, or -1.
// AC, IO and the flag are not operands.
// An operand naming no word, such as a constant, an address or a label,
// has no location.
int
dfLocOf(const DfFunc *dP, const Operand *oP)
{
const char *baseP;
long offset;

    if( !namesWord(oP) )
    {
        return -1;
    }
    wordKey(oP, &baseP, &offset);
    return locAt(dP, baseP, offset);
}

// Returns nonzero for a call of stack.am1's recursion stack push or pop,
// whose data words name the run of a frame it saves or restores.
// *popP is set for a pop, *firstP for a pop with a count word first.
static int
stackRoutine(const Operand *oP, int *popP, int *firstP)
{
    if( !oP || (oP->kind != OPND_ROUTINE) || !oP->baseP )
    {
        return 0;
    }
    if( strcmp(oP->baseP, "__push") == 0 )
    {
        *popP = 0;
        *firstP = 0;
        return 1;
    }
    if( strcmp(oP->baseP, "__pop") == 0 )
    {
        *popP = 1;
        *firstP = 0;
        return 1;
    }
    if( strcmp(oP->baseP, "__popx") == 0 )
    {
        // The data words are the minus count of the words dropped, then the
        // run's two words.
        *popP = 1;
        *firstP = 1;
        return 1;
    }
    return 0;
}

// Puts the data words after a call, up to max, into dataPP.
// Returns their count, which can exceed max.
static int
dataWords(Insn *iP, Insn **dataPP, int max)
{
Insn *jP;
int n;

    n = 0;
    for( jP = iP->nextP; jP; jP = jP->nextP )
    {
        if( jP->commentP || jP->deleted )
        {
            continue;
        }
        if( !jP->opP || jP->raw || (jP->opP[0] != '\0') )
        {
            break;
        }
        if( n < max )
        {
            dataPP[n] = jP;
        }
        n++;
    }
    return n;
}

// The floating routines of float.am1 whose data word names their operand.
// A load reads the words of the double, three, or the float, two, there.
// A store surely writes them, both of its ways, a zero's dzm included.
// An operation taking the double at A as FB, such as __faddm A, reads it
// as a load does.
// The forms ending in i read the data word's word, which holds the
// operand's address, and load or store through it.
enum { FLR_LOAD, FLR_STORE, FLR_LOADI, FLR_STOREI };

static const struct FloatRoutine
{
    const char *nameP;
    int words;
    int role;
} gFloatRoutines[] =
{
    { "__fld",    3, FLR_LOAD },
    { "__flb",    3, FLR_LOAD },
    { "__fst",    3, FLR_STORE },
    { "__ffld",   2, FLR_LOAD },
    { "__fflb",   2, FLR_LOAD },
    { "__ffst",   2, FLR_STORE },
    { "__fldi",   3, FLR_LOADI },
    { "__flbi",   3, FLR_LOADI },
    { "__fsti",   3, FLR_STOREI },
    { "__ffldi",  2, FLR_LOADI },
    { "__fflbi",  2, FLR_LOADI },
    { "__ffsti",  2, FLR_STOREI },
    { "__faddm",  3, FLR_LOAD },
    { "__fsubm",  3, FLR_LOAD },
    { "__frsbm",  3, FLR_LOAD },
    { "__fcmpm",  3, FLR_LOAD },
    { "__fmulm",  3, FLR_LOAD },
    { "__fquom",  3, FLR_LOAD },
    { "__frqum",  3, FLR_LOAD },
    { "__faddi",  3, FLR_LOADI },
    { "__fsubi",  3, FLR_LOADI },
    { "__frsbi",  3, FLR_LOADI },
    { "__fcmpi",  3, FLR_LOADI },
    { "__fmuli",  3, FLR_LOADI },
    { "__fquoi",  3, FLR_LOADI },
    { "__frqui",  3, FLR_LOADI },
    { NULL,       0, 0 }
};

// Returns nonzero for a call of one of the routines above, by its name or
// its break-level copy's, __B..., with its words and its role.
static int
floatRoutine(const Insn *iP, int *wordsP, int *roleP)
{
const Operand *oP;
const char *nameP;
int k;

    oP = iP->operandP;
    if( !iP->infoP || !(iP->infoP->flags & OPF_CALL) || !oP || (oP->kind != OPND_ROUTINE) || !oP->baseP )
    {
        return 0;
    }
    nameP = oP->baseP;
    for( k = 0; gFloatRoutines[k].nameP; k++ )
    {
        if( (strcmp(nameP, gFloatRoutines[k].nameP) == 0)
            || ((strncmp(nameP, "__B", 3) == 0) && (strcmp(nameP + 3, gFloatRoutines[k].nameP + 2) == 0)) )
        {
            *wordsP = gFloatRoutines[k].words;
            *roleP = gFloatRoutines[k].role;
            return 1;
        }
    }
    return 0;
}

// What an address operand naming a frame, such as law F3a1, [F3a1*2] or a
// data word, is to the walks below.
// ADDR_NONE is no such operand, or a word of the push's or the pop's run.
// ADDR_FLOAT is a floating routine's data word, and ADDR_PLAIN any other.
enum { ADDR_NONE, ADDR_PLAIN, ADDR_FLOAT };

// Returns the ADDR_ use of an instruction or data word iP.
// callP is the last instruction before it and index its place among
// callP's data words, -1 for an instruction itself.
static int
addrUse(const Insn *iP, const Insn *callP, int index)
{
const Operand *oP;
int isPop;
int first;
int words;
int role;

    oP = iP->operandP;
    if( !oP || (oP->kind != OPND_ADDR) || (oP->nameClass != NAME_FRAME) )
    {
        return ADDR_NONE;
    }
    if( (index >= 0) && callP )
    {
        if( stackRoutine(callP->operandP, &isPop, &first) && (callP->infoP->flags & OPF_CALL) )
        {
            return ADDR_NONE;
        }
        if( (index == 0) && floatRoutine(callP, &words, &role) )
        {
            return ADDR_FLOAT;
        }
    }
    return ADDR_PLAIN;
}

// Finds in *offsetP the word offset of the frame word an address operand
// names.
// Returns zero for a byte address before its base, which names no word of
// it, else 1.
static int
addrWord(const Operand *oP, long *offsetP)
{
    if( oP->byte )
    {
        if( oP->offset < 0 )
        {
            return 0;
        }
        *offsetP = oP->offset / 2;
        return 1;
    }
    *offsetP = oP->offset;
    return 1;
}

// Returns the location of the frame word offset words past an address
// operand's base, adding it the first time.
static int
frameAddrLoc(LocTable *tP, const Operand *oP, long offset, int fn)
{
int l;

    if( (l = tableFind(tP, oP->baseP, offset)) < 0 )
    {
        l = tableAdd(tP, locName(oP->baseP, offset), ((fn >= 0) && (oP->fn == fn))?DFC_OWN:DFC_FRAME, oP->baseP, offset);
        tP->locsP[l].fn = oP->fn;
        tP->locsP[l].part = oP->part;
    }
    return l;
}

// Returns nonzero for an instruction that starts a site of its block.
// A label, a comment, a call's data word or an instruction a pass deleted
// starts none.
static int
isSite(const Insn *iP)
{
    return ( iP->opP && !iP->commentP && !iP->deleted && (iP->raw || (iP->opP[0] != '\0')) );
}

// Marks as escaped each word of the function whose address an __asm
// statement may take, for gIrAsmByText.
static void
asmEscapes(const DfFunc *dP, LocTable *tP)
{
const AsmUse *uP;
const Insn *iP;
int l;

    for( iP = dP->flowP->codeP; iP; iP = iP->nextP )
    {
        for( uP = ((iP->deleted || !iP->raw)?NULL:iP->usesP); uP; uP = uP->nextP )
        {
            if( uP->unit || irAsmOperand(iP->opP, uP->labelP) )
            {
                continue;
            }
            for( l = DFL_WORDS; l < tP->count; l++ )
            {
                if( (tP->locsP[l].cls == DFC_OWN) && sameBase(tP->locsP[l].baseP, uP->labelP) )
                {
                    tP->locsP[l].escaped = 1;
                }
            }
        }
    }
}

// Finds every word the function's operands name, in the order first named,
// then the frame words only address operands name.
// It marks which of them escape and which no value fact can name.
static void
buildLocations(DfFunc *dP)
{
LocTable table;
DfLoc *lP;
Insn *iP;
const Insn *callP;
const Operand *oP;
long offset;
int index;
int pass;
int use;
int span;
int words;
int role;
int k;
int l;

    memset(&table, 0, sizeof(table));
    memset(table.heads, -1, sizeof(table.heads));
    tableAdd(&table, "AC", DFC_REG, "AC", 0);
    tableAdd(&table, "IO", DFC_REG, "IO", 0);
    tableAdd(&table, "OV", DFC_REG, "OV", 0);
    tableAdd(&table, "other", DFC_OTHER, "other", 0);
    for( iP = dP->flowP->codeP; iP; iP = iP->nextP )
    {
        if( !iP->deleted && namesWord(iP->operandP) )
        {
            l = wordLoc(&table, iP->operandP, dP->fn);
            if( iP->flags & INSN_KEEP )
            {
                // A word a volatile expression names is never a fact, as
                // the peephole's facts have it.
                table.locsP[l].noFact = 1;
                table.locsP[l].keepNamed = 1;
            }
        }
    }
    // A C function's frame word an address operand names is also a word, as
    // is each word a floating routine's data word loads or stores.
    for( pass = 0; pass < 2; pass++ )
    {
        callP = NULL;
        index = -1;
        for( iP = dP->flowP->codeP; iP; iP = iP->nextP )
        {
            if( iP->commentP || !iP->opP || iP->raw || iP->deleted )
            {
                continue;
            }
            if( iP->opP[0] != '\0' )
            {
                callP = iP;
                index = -1;
            }
            else
            {
                index++;
            }
            if( (use = addrUse(iP, callP, index)) == ADDR_NONE )
            {
                continue;
            }
            oP = iP->operandP;
            if( pass == 0 )
            {
                // The words, once every directly named word is in the
                // table, so the order first named stands.
                if( (oP->fn < 0) || !addrWord(oP, &offset) )
                {
                    continue;
                }
                span = 1;
                if( (use == ADDR_FLOAT) && floatRoutine(callP, &words, &role) && ((role == FLR_LOAD) || (role == FLR_STORE)) )
                {
                    span = words;
                }
                for( k = 0; k < span; k++ )
                {
                    frameAddrLoc(&table, oP, offset + k, dP->fn);
                }
                continue;
            }
            // The escapes, once every word is in the table.
            // Besides a word whose C object's address is taken, a word
            // escapes when an address operand holds its name, such as law
            // F3a1, [F3a1*2] or a floating routine's data word.
            // The push's and pop's data words are excepted, since they only
            // name the run they save.
            // Every word of the base escapes, also for the frame liveness
            // unless a floating routine's use of it is modeled.
            for( l = DFL_WORDS; l < table.count; l++ )
            {
                if( ((table.locsP[l].cls == DFC_OWN) || (table.locsP[l].cls == DFC_FRAME)) && sameBase(table.locsP[l].baseP, oP->baseP) )
                {
                    table.locsP[l].escaped = 1;
                    if( use != ADDR_FLOAT )
                    {
                        table.locsP[l].fescaped = 1;
                    }
                }
            }
        }
    }
    // A region's words escape, and a KEEP instruction names them, as in the
    // entire function, since the address taken or the KEEP can be in code
    // the region does not hold.
    for( l = DFL_WORDS; gDfRegionP && (l < table.count); l++ )
    {
        if( (k = regionNamed(gDfRegionP->wordNamesPP, gDfRegionP->wordNames, table.locsP[l].nameP)) >= 0 )
        {
            if( gDfRegionP->wordFlagsP[k] & DF_REGION_ESCAPED )
            {
                table.locsP[l].escaped = 1;
            }
            if( gDfRegionP->wordFlagsP[k] & DF_REGION_FESCAPED )
            {
                table.locsP[l].fescaped = 1;
            }
            if( gDfRegionP->wordFlagsP[k] & DF_REGION_KEEP_NAMED )
            {
                table.locsP[l].keepNamed = 1;
                table.locsP[l].noFact = 1;
            }
        }
    }
    if( gIrAsmByText )
    {
        asmEscapes(dP, &table);
    }
    // Other is no word a fact can name.
    // A word at a number can also be a named word.
    table.locsP[DFL_OTHER].noFact = 1;
    for( l = DFL_WORDS; l < table.count; l++ )
    {
        if( (table.locsP[l].cls == DFC_ABS) || table.locsP[l].isVolatile || table.locsP[l].shared )
        {
            table.locsP[l].noFact = 1;
        }
    }
    // The range facts model a KEEP instruction as any other, so a word it
    // names keeps its facts unless a volatile object can hold it or a
    // device can reach it through its address.
    for( l = 0; l < table.count; l++ )
    {
        lP = &table.locsP[l];
        lP->rangeNoFact = lP->noFact;
        if( gDfRangeVolatile && lP->keepNamed && !lP->mayVolatile && !lP->escaped && !lP->isVolatile && !lP->shared && (l >= DFL_WORDS) && (lP->cls != DFC_ABS) )
        {
            lP->rangeNoFact = 0;
        }
    }
    dP->locsP = table.locsP;
    dP->locCount = table.count;
    dP->words = ( (table.count + DF_WORD_BITS - 1) / DF_WORD_BITS );
    dP->locNextP = table.nextP;
    dP->locHeadsP = dfAlloc(sizeof(table.heads));
    memcpy(dP->locHeadsP, table.heads, sizeof(table.heads));
}

// What each instruction does.

// The sets every site's effect is made of.
typedef struct Sets
{
    DfWord *allP;               // every location
    DfWord *regsP;              // AC, IO, the flag
    DfWord *aliasP;             // what a pointer can reach
    DfWord *runtimeP;           // the run-time's words
    DfWord *ownP;               // this function's frame
    DfWord *keepP;              // the volatile and shared words
} Sets;

// Returns nonzero when the location is a word of frame fn's run that a push
// or a full pop names, F<fn>r up to F<fn>z.
// The run is the frame's return word, parameters, automatics and
// temporaries.
static int
inFrameRun(const DfLoc *lP, int fn)
{
    return ( ((lP->cls == DFC_OWN) || (lP->cls == DFC_FRAME)) && (lP->fn == fn) && (fn >= 0) && lP->part && strchr("rpat", lP->part) );
}

// What a push saves or a pop restores, from its two words, the run's first
// word and minus its count, "A-B".
// F<fn>r-F<fn>z is frame fn's entire run.
// A-(A+01) or A-(A+1) is the one word A.
// That word is a pointer entry's return word, the run-time's __stmp, or the
// return word alone under -fcontrol-no-save.
// Any other run, such as one with a struct result's block left out, is a
// part of frame fn, which a pop can only possibly write.
enum { RUN_WHOLE, RUN_ONE, RUN_PART };

// Returns the RUN_ kind of the run a push or pop names by firstP and countP.
static int
popRun(const Operand *firstP, const Operand *countP, int fn)
{
char endText[64];
char oneText[600];
size_t len;
const char *endP;

    len = strlen(firstP->textP);
    if( !countP || (strncmp(countP->textP, firstP->textP, len) != 0) || (countP->textP[len] != '-') )
    {
        return RUN_PART;
    }
    endP = countP->textP + len + 1;
    snprintf(endText, sizeof(endText), "F%dz", fn);
    if( (firstP->part == 'r') && (firstP->offset == 0) && (strcmp(endP, endText) == 0) )
    {
        return RUN_WHOLE;
    }
    snprintf(oneText, sizeof(oneText), "(%s+01)", firstP->textP);
    if( strcmp(endP, oneText) == 0 )
    {
        return RUN_ONE;
    }
    snprintf(oneText, sizeof(oneText), "(%s+1)", firstP->textP);
    if( strcmp(endP, oneText) == 0 )
    {
        return RUN_ONE;
    }
    return RUN_PART;
}

// Adds the effect of a push or a pop of the recursion stack to the site.
// Both read AC, IO, the flag and the run-time's words and write AC.
// The push reads the frame's run and the pop writes it back, surely when it
// restores the entire run.
static void
stackEffect(DfFunc *dP, const Sets *setsP, DfSite *sP, int isPop, Insn **dataPP, int dataCount, int first)
{
const Operand *firstP;
const Operand *countP;
DfWord *runP;
int words;
int kind;
int fn;
int l;

    words = dP->words;
    setOr(sP->readsP, setsP->regsP, words);
    setOr(sP->readsP, setsP->runtimeP, words);
    setOr(sP->mayP, setsP->regsP, words);
    setOr(sP->mayP, setsP->runtimeP, words);
    setAdd(sP->mustP, DFL_AC);
    firstP = ( (dataCount >= first + 2)?dataPP[first]->operandP:NULL );
    countP = ( (dataCount >= first + 2)?dataPP[first + 1]->operandP:NULL );
    fn = ( (firstP && (firstP->nameClass == NAME_FRAME))?firstP->fn:-1 );
    kind = ( (firstP && (firstP->kind == OPND_ADDR))?popRun(firstP, countP, fn):RUN_PART );
    if( !firstP || (firstP->kind != OPND_ADDR) || ((kind != RUN_ONE) && (fn < 0)) )
    {
        // Not a run gen.c writes, so everything.
        setOr(sP->readsP, setsP->allP, words);
        setOr(sP->mayP, setsP->allP, words);
        return;
    }
    // The run's words are the one word, or frame fn's run, all of it or a
    // part.
    // The one word is a pointer entry's return word, __stmp, or the return
    // word alone under -fcontrol-no-save.
    // F<fn>r to F<fn>z is the saved run alone where frames.c knows it.
    runP = setNew(words);
    for( l = DFL_WORDS; l < dP->locCount; l++ )
    {
        if( (kind == RUN_ONE)?((dP->locsP[l].offset == firstP->offset) && sameBase(dP->locsP[l].baseP, firstP->baseP))
                             :(inFrameRun(&dP->locsP[l], fn) && ((kind != RUN_WHOLE) || !gDfRunWordP || (gDfRunWordP(fn, &dP->locsP[l]) != 0))) )
        {
            setAdd(runP, l);
        }
    }
    if( !isPop )
    {
        setOr(sP->readsP, runP, words);
        setAdd(sP->readsP, DFL_OTHER);
        free(runP);
        return;
    }
    setAdd(sP->mayP, DFL_OTHER);
    if( kind == RUN_PART )
    {
        setOr(sP->mayP, runP, words);
    }
    else
    {
        setOr(sP->mustP, runP, words);
    }
    free(runP);
}

// Adds the effect of a direct call of a function whose write summary is
// made, the words it can write narrowed to the summary's, AC, IO and the
// flag still written.
// Returns 1 when the call is narrowed, or 0 with nothing added.
static int
callNarrowed(DfFunc *dP, const Sets *setsP, DfSite *sP, const Operand *oP)
{
const WriteSummary *sumP;
const DfLoc *lP;
int words;
int memory;
int l;

    if( !gProgSummaries || (gGenOpt == OPT_O0) || !oP || (oP->kind != OPND_ENTRY) || !oP->baseP )
    {
        return 0;
    }
    sumP = progSummaryOf(oP->baseP);
    if( !sumP || sumP->all )
    {
        return 0;
    }
    words = dP->words;
    setOr(sP->mayP, setsP->regsP, words);
    if( sumP->pointer )
    {
        setOr(sP->mayP, setsP->aliasP, words);
    }
    memory = 0;
    for( l = DFL_WORDS; l < dP->locCount; l++ )
    {
        lP = &dP->locsP[l];
        if( !lP->baseP )
        {
            continue;
        }
        if( lP->cls == DFC_RUNTIME )
        {
            if( progSummaryWrites(sumP, lP->baseP, 1) )
            {
                setAdd(sP->mayP, l);
            }
        }
        else if( (lP->cls == DFC_STATIC) || (lP->cls == DFC_FRAME) || (lP->cls == DFC_OWN) )
        {
            // This function's frame only through the call's cycle, which a
            // summary made before the call's passes never is.
            if( (lP->cls != DFC_OWN) && progSummaryWrites(sumP, lP->baseP, 0) )
            {
                setAdd(sP->mayP, l);
                memory = 1;
            }
        }
    }
    // A static or another frame's word it names can also be one a pointer
    // here reaches, which "other" stands for.
    for( l = 0; (l < sumP->nameCount) && !memory; l++ )
    {
        memory = ( strncmp(sumP->namesPP[l], "__", 2) != 0 );
    }
    if( memory )
    {
        setAdd(sP->mayP, DFL_OTHER);
    }
    return 1;
}

// Adds the effect of a call, a jsp, jsp i, jda, %%ovcall or a tail call's
// jmp, to the site.
// A call can read and write AC, IO, the flag, the run-time's words and what
// a pointer can reach, or only what its callee's summary says.
static void
callEffect(DfFunc *dP, const Sets *setsP, DfSite *sP, Insn *iP)
{
const Operand *oP;
int words;
int isSelf;
int viaPointer;
int l;

    words = dP->words;
    oP = iP->operandP;
    setOr(sP->readsP, setsP->regsP, words);
    if( !gDfCallReadsNothing )
    {
        setOr(sP->readsP, setsP->runtimeP, words);
        setOr(sP->readsP, setsP->aliasP, words);
    }
    isSelf = ( oP && (oP->kind == OPND_ENTRY) && oP->baseP && (strcmp(oP->baseP, dP->flowP->nameP) == 0) );
    viaPointer = ( (iP->infoP->flags & OPF_INDIRECT) || (oP && oP->indirect) );
    if( !isSelf && !viaPointer && callNarrowed(dP, setsP, sP, oP) )
    {
        // A jsp puts the return address in AC, so the callee never sees
        // what AC held.
        // A tail call's jmp passes AC as the return, and a jda as its first
        // argument.
        if( strcmp(iP->infoP->nameP, "jsp") == 0 )
        {
            sP->readsP[DFL_AC / DF_WORD_BITS] &= ~( (DfWord)1 << (DFL_AC % DF_WORD_BITS) );
        }
        return;
    }
    setOr(sP->mayP, setsP->regsP, words);
    setOr(sP->mayP, setsP->runtimeP, words);
    setOr(sP->mayP, setsP->aliasP, words);
    // A call through a pointer, or of the function itself, also reaches its
    // frame.
    if( isSelf || viaPointer )
    {
        if( !gDfCallKeepsOwn )
        {
            setOr(sP->mayP, setsP->ownP, words);
        }
        if( !gDfCallReadsNothing )
        {
            setOr(sP->readsP, setsP->ownP, words);
        }
    }
    if( viaPointer && ((l = dfLocOf(dP, oP)) >= 0) )
    {
        // The word holding the function's address.
        setAdd(sP->readsP, l);
    }
}

// Returns nonzero when the __asm statement of block bP names a word of the
// object at label baseP.
static int
asmNames(const Block *bP, const char *baseP)
{
const AsmUse *uP;
const Insn *iP;

    for( iP = bP->firstP; iP && !gDfAsmNamesNone; iP = iP->nextP )
    {
        for( uP = ((iP->deleted || !iP->raw)?NULL:iP->usesP); uP; uP = uP->nextP )
        {
            if( !uP->unit && sameBase(uP->labelP, baseP) )
            {
                return 1;
            }
        }
        if( iP == bP->lastP )
        {
            break;
        }
    }
    return 0;
}

// Fills in what an __asm statement does by its text, for gIrAsmByText.
// It reads and can write every word but the function's that it does not
// name and whose address is not taken.
// AC and IO hold nothing for it where it starts and nothing for C where it
// ends, so it surely writes both and reads neither.
// It reads the overflow flag, clear where it starts, and can write it.
static void
asmEffect(const DfFunc *dP, DfSite *sP)
{
const DfLoc *lP;
int l;

    setAdd(sP->readsP, DFL_OV);
    setAdd(sP->mustP, DFL_AC);
    setAdd(sP->mustP, DFL_IO);
    for( l = 0; l < dP->locCount; l++ )
    {
        lP = &dP->locsP[l];
        if( (lP->cls == DFC_OWN) && !lP->escaped && !asmNames(sP->blockP, lP->baseP) )
        {
            continue;
        }
        setAdd(sP->mayP, l);
        if( l >= DFL_OTHER )
        {
            setAdd(sP->readsP, l);
        }
    }
}

// Fills in what one instruction does, by its row of the opcode table and
// its operand, with the effects above for the calls.
// An __asm statement reads and can write everything.
static void
siteEffect(DfFunc *dP, const Sets *setsP, DfSite *sP)
{
Insn *iP;
Insn *dataPP[3];
const OpInfo *infoP;
const Operand *oP;
int words;
int dataCount;
int isPop;
int first;
int l;

    iP = sP->insnP;
    words = dP->words;
    if( iP->raw && gIrAsmByText )
    {
        asmEffect(dP, sP);
        return;
    }
    if( iP->raw )
    {
        setOr(sP->readsP, setsP->allP, words);
        setOr(sP->mayP, setsP->allP, words);
        return;
    }
    infoP = iP->infoP;
    oP = iP->operandP;
    if( infoP->reads & LOC_AC )
    {
        setAdd(sP->readsP, DFL_AC);
    }
    if( infoP->reads & LOC_IO )
    {
        setAdd(sP->readsP, DFL_IO);
    }
    if( infoP->reads & LOC_OV )
    {
        setAdd(sP->readsP, DFL_OV);
    }
    if( infoP->writes & LOC_AC )
    {
        setAdd(sP->mustP, DFL_AC);
    }
    if( infoP->writes & LOC_IO )
    {
        setAdd(sP->mustP, DFL_IO);
    }
    if( infoP->writes & LOC_OV )
    {
        // szo clears the flag.
        // An add or a subtract sets it only on an overflow and otherwise
        // leaves it unchanged.
        if( strncmp(infoP->nameP, "szo", 3) == 0 )
        {
            setAdd(sP->mustP, DFL_OV);
        }
        else
        {
            setAdd(sP->mayP, DFL_OV);
        }
    }
    if( (infoP->reads & LOC_ALL) || (oP && (oP->kind == OPND_OPAQUE)) )
    {
        setOr(sP->readsP, setsP->allP, words);
    }
    if( (infoP->writes & LOC_ALL) || (oP && (oP->kind == OPND_OPAQUE)) )
    {
        setOr(sP->mayP, setsP->allP, words);
    }
    if( stackRoutine(oP, &isPop, &first) && (infoP->flags & OPF_CALL) )
    {
        dataCount = dataWords(iP, dataPP, 3);
        stackEffect(dP, setsP, sP, isPop, dataPP, dataCount, first);
    }
    else if( (infoP->flags & OPF_CALL) || (iP->flags & INSN_TAIL) )
    {
        callEffect(dP, setsP, sP, iP);
    }
    else if( ((infoP->reads | infoP->writes) & LOC_MEM) && ((l = dfLocOf(dP, oP)) >= 0) )
    {
        if( (infoP->flags & OPF_INDIRECT) || !oP->indirect )
        {
            // The word itself.
            // jmp i W reads W.
            if( infoP->reads & LOC_MEM )
            {
                setAdd(sP->readsP, l);
            }
            if( infoP->writes & LOC_MEM )
            {
                setAdd(sP->mustP, l);
            }
        }
        else
        {
            // Through the word, W is read, and what it points to is one of
            // the words a pointer can reach.
            setAdd(sP->readsP, l);
            if( infoP->reads & LOC_MEM )
            {
                setOr(sP->readsP, setsP->aliasP, words);
            }
            if( (infoP->writes & LOC_MEM) && !gDfPtrStoreWritesNothing )
            {
                setOr(sP->mayP, setsP->aliasP, words);
            }
        }
    }
    setOr(sP->mayP, sP->mustP, words);
}

// Returns nonzero when AC is dead at function fn's exit, since it returns
// void.
// main is excepted, because crt0.am1 stores AC as the status when main
// returns, so a void main's last zero must stay in AC.
static int
voidExit(int fn)
{
FuncInfo *fnP;

    if( !gDfVoidExit || (gGenOpt == OPT_O0) || (fn < 0) )
    {
        return 0;
    }
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->defP && (fnP->number == fn) )
        {
            if( (fnP == gProgram.mainP) && !gDfVoidExitMain )
            {
                return 0;
            }
            return ( fnP->defP->typeP && fnP->defP->typeP->baseP && typeIsVoid(fnP->defP->typeP->baseP) );
        }
    }
    return 0;
}

// Builds the sets, the sites block by block, and each site's effect.
// The volatile and shared words are read at every site and never surely
// written.
static void
buildSites(DfFunc *dP)
{
const Flow *flowP;
const Block *bP;
const DfLoc *lP;
Sets sets;
DfSite *sP;
Insn *iP;
DfWord *unreadP;
int words;
int count;
int cap;
int ordinal;
int b;
int l;

    flowP = dP->flowP;
    words = dP->words;
    sets.allP = setNew(words);
    sets.regsP = setNew(words);
    sets.aliasP = setNew(words);
    sets.runtimeP = setNew(words);
    sets.ownP = setNew(words);
    sets.keepP = setNew(words);
    dP->exitLiveP = setNew(words);
    setFill(sets.allP, dP->locCount, words);
    setAdd(sets.regsP, DFL_AC);
    setAdd(sets.regsP, DFL_IO);
    setAdd(sets.regsP, DFL_OV);
    setAdd(sets.aliasP, DFL_OTHER);
    for( l = DFL_WORDS; l < dP->locCount; l++ )
    {
        lP = &dP->locsP[l];
        if( (lP->cls == DFC_STATIC) || (lP->cls == DFC_ABS) || (lP->cls == DFC_FRAME) || ((lP->cls == DFC_OWN) && lP->escaped) )
        {
            setAdd(sets.aliasP, l);
        }
        if( lP->cls == DFC_RUNTIME )
        {
            setAdd(sets.runtimeP, l);
        }
        if( lP->cls == DFC_OWN )
        {
            setAdd(sets.ownP, l);
        }
        if( lP->isVolatile || lP->shared )
        {
            setAdd(sets.keepP, l);
        }
    }
    // Left, the function leaves everything to its caller but its frame,
    // which no one reads again before writing it, since a caller of its
    // cycle restores it.
    // A word of it whose address is taken can still be read through the
    // address.
    setCopy(dP->exitLiveP, sets.allP, words);
    for( l = DFL_WORDS; l < dP->locCount; l++ )
    {
        if( (dP->locsP[l].cls == DFC_OWN) && !dP->locsP[l].escaped && !(gDfRegionP && (regionNamed(gDfRegionP->liveNamesPP, gDfRegionP->liveNames, dP->locsP[l].nameP) >= 0)) )
        {
            dP->exitLiveP[l / DF_WORD_BITS] &= ~( (DfWord)1 << (l % DF_WORD_BITS) );
        }
    }
    // A region is left into the rest of its function, which reads the
    // function's words and the registers that are live there.
    for( l = DFL_AC; gDfRegionP && (l <= DFL_OV); l++ )
    {
        if( !(gDfRegionP->regsLive & (1 << l)) )
        {
            dP->exitLiveP[l / DF_WORD_BITS] &= ~( (DfWord)1 << (l % DF_WORD_BITS) );
        }
    }
    // A function returning void leaves nothing in AC for its caller.
    // The flow's number names the function, not genCurrent(), since a pass
    // can build the liveness after other functions are generated.
    // A region's exit goes on into its function and keeps the registers
    // the region is given.
    if( !gDfRegionP && voidExit(flowP->fn) )
    {
        dP->exitLiveP[DFL_AC / DF_WORD_BITS] &= ~( (DfWord)1 << (DFL_AC % DF_WORD_BITS) );
    }
    count = 0;
    cap = 64;
    dP->sitesP = dfAlloc((size_t)cap * sizeof(DfSite));
    dP->blockSiteP = dfAlloc((size_t)(flowP->count + 1) * sizeof(int));
    for( b = 0; b < flowP->count; b++ )
    {
        bP = flowP->blocksPP[b];
        dP->blockSiteP[b] = count;
        ordinal = 0;
        for( iP = bP->firstP; iP; iP = iP->nextP )
        {
            if( isSite(iP) && !(iP->raw && (ordinal > 0) && bP->isAsm) )
            {
                if( count >= cap )
                {
                    cap *= 2;
                    dP->sitesP = realloc(dP->sitesP, (size_t)cap * sizeof(DfSite));
                    if( !dP->sitesP )
                    {
                        diagFatal("out of memory");
                    }
                }
                sP = &dP->sitesP[count++];
                memset(sP, 0, sizeof(DfSite));
                sP->insnP = iP;
                sP->blockP = bP;
                sP->ordinal = ++ordinal;
                // One allocation holds the three.
                // dfFree frees it by readsP.
                sP->readsP = setNew(3 * words);
                sP->mustP = ( sP->readsP + words );
                sP->mayP = ( sP->readsP + (2 * words) );
                sP->memLoc = ( iP->raw?-1:dfLocOf(dP, iP->operandP) );
            }
            if( iP == bP->lastP )
            {
                break;
            }
        }
    }
    dP->blockSiteP[flowP->count] = count;
    dP->siteCount = count;
    // A callee's parameter word known as a constant from its entry and
    // named by none of its code is read by no one, so the callers' stores
    // of it are dead.
    unreadP = setNew(words);
    for( l = DFL_WORDS; l < dP->locCount; l++ )
    {
        lP = &dP->locsP[l];
        if( (lP->cls == DFC_FRAME) && (lP->part == 'p') && (lP->offset == 0) && lP->baseP && !lP->escaped && progWordUnread(lP->baseP) )
        {
            dP->locsP[l].unread = 1;
            setAdd(unreadP, l);
        }
    }
    setAndNot(dP->exitLiveP, unreadP, words);
    for( b = 0; b < count; b++ )
    {
        sP = &dP->sitesP[b];
        siteEffect(dP, &sets, sP);
        setAndNot(sP->readsP, unreadP, words);
        setOr(sP->readsP, sets.keepP, words);
        setAndNot(sP->mustP, sets.keepP, words);
    }
    free(unreadP);
    free(sets.allP);
    free(sets.regsP);
    free(sets.aliasP);
    free(sets.runtimeP);
    free(sets.ownP);
    free(sets.keepP);
}

// Liveness.

// Finds what is live before block bP from what is live after it.
// Backward through a block, what is live before a site is what it reads,
// and what is live after it that it does not surely write.
static void
liveTransfer(void *ctxP, const Block *bP, const DfWord *afterP, DfWord *beforeP)
{
DfFunc *dP;
DfSite *sP;
int s;

    dP = ctxP;
    setCopy(beforeP, afterP, dP->words);
    for( s = dP->blockSiteP[bP->id + 1] - 1; s >= dP->blockSiteP[bP->id]; s-- )
    {
        sP = &dP->sitesP[s];
        setAndNot(beforeP, sP->mustP, dP->words);
        setOr(beforeP, sP->readsP, dP->words);
    }
}

// Finds in liveP what is live just after a site, its block's live set at
// its end taken back through the sites after it.
void
dfLiveAfter(const DfFunc *dP, int site, DfWord *liveP)
{
const DfSite *sP;
int s;

    sP = &dP->sitesP[site];
    setCopy(liveP, dP->liveP->outPP[sP->blockP->id], dP->words);
    for( s = dP->blockSiteP[sP->blockP->id + 1] - 1; s > site; s-- )
    {
        setAndNot(liveP, dP->sitesP[s].mustP, dP->words);
        setOr(liveP, dP->sitesP[s].readsP, dP->words);
    }
}

// The frame liveness.
//
// A backward analysis over the frame words alone, for sharing the words
// between functions.
// The frame words are every F<n> word an operand of the function names,
// its own and its callees' parameters.
// Its effects differ from the liveness above, which keeps every word
// outside the function live where it is left and across a call, and so
// would make every other function's words live in this one.
// The frame liveness's effects are these:
// - Where the function is left no frame word is live.
//   Its own words are dead once it returns, since a pointer to one kept
//   after the return is undefined in C.
//   Another function's words are that function's to keep.
// - A call reads every parameter word of the function it calls, and the
//   function's escaped words, which the callee can read through a pointer.
//   A call through a pointer reads its pointer's word and __args, which is
//   no frame word.
//   A call surely writes no frame word.
// - A load through a pointer reads the function's escaped words, and a
//   store through one surely writes none.
// - The recursion stack's push reads the run its data words name, and its
//   pop surely writes it when it restores the entire run, as above.
// - An IOT, an opaque operand and an __asm statement read every frame word
//   and surely write none.
// - A floating routine's load reads the words its data word names, and its
//   store surely writes them.
//   These are no escape here, since buildLocations makes a frame word only
//   an address operand names a location.
// - A volatile word, one a break handler writes and one a KEEP
//   instruction names are read everywhere, the function's ends included,
//   and never surely written.

// Returns nonzero for a frame word, a C function's F<n> word, this
// function's or another's.
// A run-time function's parameter, __name_p<k>, is the run-time's.
static int
isFrameLoc(const DfLoc *lP)
{
    return ( ((lP->cls == DFC_OWN) || (lP->cls == DFC_FRAME)) && (lP->fn >= 0) );
}

// Returns the frame number of the C function a call's operand enters, a
// jsp's, a tail call's jmp or an overlay call's.
// Returns -1 for a call through a pointer, a run-time routine or a run-time
// function in am1, none with C frame words.
static int
calleeFrame(const Operand *oP)
{
FuncInfo *fnP;

    if( !oP || (oP->kind != OPND_ENTRY) || !oP->baseP || oP->indirect )
    {
        return -1;
    }
    fnP = progFuncInC(oP->baseP);
    return ( fnP?fnP->number:-1 );
}

// Fills in a floating routine's site, a load reading its operand's words
// and a store surely writing them, and no other frame word touched.
static void
floatEffect(DfFunc *dP, const DfWord *frameP, const DfWord *escP, DfSite *sP, int words, int role)
{
Insn *dataPP[1];
const Operand *oP;
long offset;
int k;
int l;

    if( dataWords(sP->insnP, dataPP, 1) < 1 )
    {
        return;
    }
    oP = dataPP[0]->operandP;
    // A data word naming no frame word, such as a static or a constant,
    // touches none.
    if( !oP || (oP->kind != OPND_ADDR) || (oP->nameClass != NAME_FRAME) || !addrWord(oP, &offset) )
    {
        return;
    }
    // The forms ending in i read the word holding the address, a load
    // through it reading the function's escaped words as any load through a
    // pointer.
    if( (role == FLR_LOADI) || (role == FLR_STOREI) )
    {
        if( ((l = locAt(dP, oP->baseP, offset)) >= 0) && setHas(frameP, l) )
        {
            setAdd(sP->freadsP, l);
        }
        if( role == FLR_LOADI )
        {
            setOr(sP->freadsP, escP, dP->words);
        }
        return;
    }
    for( k = 0; k < words; k++ )
    {
        if( ((l = locAt(dP, oP->baseP, offset + k)) >= 0) && setHas(frameP, l) )
        {
            setAdd(( (role == FLR_LOAD)?sP->freadsP:sP->fmustP ), l);
        }
    }
}

// Fills in what one site does to the frame words, by the rules above.
// frameP is every frame word, escP the function's escaped ones.
static void
frameEffect(DfFunc *dP, const DfWord *frameP, const DfWord *escP, DfSite *sP)
{
Insn *iP;
const OpInfo *infoP;
const Operand *oP;
const DfLoc *lP;
int words;
int isPop;
int first;
int callee;
int fwords;
int role;
int l;

    iP = sP->insnP;
    words = dP->words;
    if( iP->raw )
    {
        setOr(sP->freadsP, frameP, words);
        return;
    }
    infoP = iP->infoP;
    oP = iP->operandP;
    if( (infoP->reads & LOC_ALL) || (oP && (oP->kind == OPND_OPAQUE)) )
    {
        setOr(sP->freadsP, frameP, words);
    }
    if( stackRoutine(oP, &isPop, &first) && (infoP->flags & OPF_CALL) && gDfFliveStackThrough )
    {
        // The push and the pop are taken as the identity on the run, a word
        // live before the push only where it is live after the pop.
    }
    else if( stackRoutine(oP, &isPop, &first) && (infoP->flags & OPF_CALL) )
    {
        // The liveness's sets already hold the run's frame words.
        DfWord *runP;

        runP = setNew(words);
        setCopy(runP, sP->readsP, words);
        setAnd(runP, frameP, words);
        setOr(sP->freadsP, runP, words);
        setCopy(runP, sP->mustP, words);
        setAnd(runP, frameP, words);
        setOr(sP->fmustP, runP, words);
        free(runP);
    }
    else if( !gDfFliveFloatNone && floatRoutine(iP, &fwords, &role) )
    {
        floatEffect(dP, frameP, escP, sP, fwords, role);
    }
    else if( (infoP->flags & OPF_CALL) || (iP->flags & INSN_TAIL) )
    {
        if( !gDfFliveCallReadsNone && ((callee = calleeFrame(oP)) >= 0) )
        {
            for( l = DFL_WORDS; l < dP->locCount; l++ )
            {
                lP = &dP->locsP[l];
                if( isFrameLoc(lP) && (lP->fn == callee) && (lP->part == 'p') && !lP->unread )
                {
                    setAdd(sP->freadsP, l);
                }
            }
        }
        setOr(sP->freadsP, escP, words);
        if( ((infoP->flags & OPF_INDIRECT) || (oP && oP->indirect)) && ((l = dfLocOf(dP, oP)) >= 0) && setHas(frameP, l) )
        {
            // The frame word holding the function's address.
            setAdd(sP->freadsP, l);
        }
    }
    else if( ((infoP->reads | infoP->writes) & LOC_MEM) && ((l = dfLocOf(dP, oP)) >= 0) )
    {
        if( (infoP->flags & OPF_INDIRECT) || !oP->indirect )
        {
            // The word itself.
            // jmp i W reads W.
            if( setHas(frameP, l) && (infoP->reads & LOC_MEM) )
            {
                setAdd(sP->freadsP, l);
            }
            if( setHas(frameP, l) && (infoP->writes & LOC_MEM) )
            {
                setAdd(sP->fmustP, l);
            }
        }
        else
        {
            // Through the word, W is read, and a load can read any of the
            // function's escaped words.
            if( setHas(frameP, l) )
            {
                setAdd(sP->freadsP, l);
            }
            if( infoP->reads & LOC_MEM )
            {
                setOr(sP->freadsP, escP, words);
            }
        }
    }
}

// Finds what is frame-live before block bP, as liveTransfer does, by the
// frame effects.
static void
fliveTransfer(void *ctxP, const Block *bP, const DfWord *afterP, DfWord *beforeP)
{
DfFunc *dP;
DfSite *sP;
int s;

    dP = ctxP;
    setCopy(beforeP, afterP, dP->words);
    for( s = dP->blockSiteP[bP->id + 1] - 1; s >= dP->blockSiteP[bP->id]; s-- )
    {
        sP = &dP->sitesP[s];
        setAndNot(beforeP, sP->fmustP, dP->words);
        setOr(beforeP, sP->freadsP, dP->words);
    }
}

// Solves the frame liveness, on the locations and sites dfBuild made.
void
dfFrameLiveness(DfFunc *dP)
{
DfProblem problem;
const DfLoc *lP;
DfWord *escP;
DfWord *keepP;
DfSite *sP;
int words;
int s;
int l;

    words = dP->words;
    dP->frameP = setNew(words);
    escP = setNew(words);
    keepP = setNew(words);
    for( l = DFL_WORDS; l < dP->locCount; l++ )
    {
        lP = &dP->locsP[l];
        if( !isFrameLoc(lP) )
        {
            continue;
        }
        setAdd(dP->frameP, l);
        if( (lP->cls == DFC_OWN) && lP->fescaped )
        {
            setAdd(escP, l);
        }
        if( lP->isVolatile || lP->shared || lP->keepNamed )
        {
            setAdd(keepP, l);
        }
    }
    for( s = 0; s < dP->siteCount; s++ )
    {
        sP = &dP->sitesP[s];
        // One allocation holds the two.
        // dfFree frees it by freadsP.
        sP->freadsP = setNew(2 * words);
        sP->fmustP = ( sP->freadsP + words );
        frameEffect(dP, dP->frameP, escP, sP);
        setOr(sP->freadsP, keepP, words);
        setAndNot(sP->fmustP, keepP, words);
    }
    // Left, only the words live everywhere are live.
    // A region's exits go on into the rest of its function, so there every
    // frame word the liveness keeps live at them is also live.
    if( gDfRegionP )
    {
        for( l = 0; l < dP->locCount; l++ )
        {
            if( setHas(dP->frameP, l) && setHas(dP->exitLiveP, l) )
            {
                setAdd(keepP, l);
            }
        }
    }
    problem.forward = 0;
    problem.meet = DF_UNION;
    problem.bits = dP->locCount;
    problem.boundaryP = keepP;
    problem.transferP = fliveTransfer;
    problem.ctxP = dP;
    dP->fliveP = dfSolve(dP->flowP, &problem);
    free(escP);
    free(keepP);
}

// Reaching definitions.

// The reaching definitions' state, each location's definitions.
typedef struct ReachCtx
{
    DfFunc *dP;
    int words;                  // the words of a definition set
    DfWord **locDefsPP;         // by location
} ReachCtx;

// Finds the definitions reaching the end of block bP from those reaching
// its start.
// Forward through a block, a site kills every definition of what it surely
// writes, then adds its definitions, one for each location it can write.
static void
reachTransfer(void *ctxP, const Block *bP, const DfWord *beforeP, DfWord *afterP)
{
ReachCtx *cP;
DfFunc *dP;
DfSite *sP;
int s;
int l;
int k;

    cP = ctxP;
    dP = cP->dP;
    setCopy(afterP, beforeP, cP->words);
    for( s = dP->blockSiteP[bP->id]; s < dP->blockSiteP[bP->id + 1]; s++ )
    {
        sP = &dP->sitesP[s];
        for( l = 0; l < dP->locCount; l++ )
        {
            if( setHas(sP->mustP, l) )
            {
                setAndNot(afterP, cP->locDefsPP[l], cP->words);
            }
        }
        k = sP->firstDef;
        for( l = 0; l < dP->locCount; l++ )
        {
            if( setHas(sP->mayP, l) )
            {
                setAdd(afterP, k++);
            }
        }
    }
}

// Numbers every definition and solves the reaching definitions.
static void
reaching(DfFunc *dP)
{
ReachCtx ctx;
DfProblem problem;
DfWord *entryP;
DfSite *sP;
int defs;
int s;
int l;

    defs = dP->locCount;
    for( s = 0; s < dP->siteCount; s++ )
    {
        sP = &dP->sitesP[s];
        sP->firstDef = defs;
        for( l = 0; l < dP->locCount; l++ )
        {
            defs += setHas(sP->mayP, l);
        }
    }
    dP->defCount = defs;
    dP->defLocP = dfAlloc((size_t)defs * sizeof(int));
    dP->defSiteP = dfAlloc((size_t)defs * sizeof(int));
    ctx.dP = dP;
    ctx.words = ( (defs + DF_WORD_BITS - 1) / DF_WORD_BITS );
    ctx.locDefsPP = dfAlloc((size_t)dP->locCount * sizeof(DfWord *));
    for( l = 0; l < dP->locCount; l++ )
    {
        ctx.locDefsPP[l] = setNew(ctx.words);
        setAdd(ctx.locDefsPP[l], l);
        dP->defLocP[l] = l;
        dP->defSiteP[l] = -1;
    }
    for( s = 0; s < dP->siteCount; s++ )
    {
        sP = &dP->sitesP[s];
        defs = sP->firstDef;
        for( l = 0; l < dP->locCount; l++ )
        {
            if( setHas(sP->mayP, l) )
            {
                setAdd(ctx.locDefsPP[l], defs);
                dP->defLocP[defs] = l;
                dP->defSiteP[defs] = s;
                defs++;
            }
        }
    }
    // Entered, every location holds what the caller left, the entry's
    // definitions.
    entryP = setNew(ctx.words);
    for( l = 0; l < dP->locCount; l++ )
    {
        setAdd(entryP, l);
    }
    problem.forward = 1;
    problem.meet = DF_UNION;
    problem.bits = dP->defCount;
    problem.boundaryP = entryP;
    problem.transferP = reachTransfer;
    problem.ctxP = &ctx;
    dP->reachP = dfSolve(dP->flowP, &problem);
}

// The value facts.
//
// A forward, intersection analysis of what each location holds.
// A fact is that a location holds a value, a constant's bits or an address
// constant's, or that AC or IO holds the same bits as a word, or AC as IO.
// A fact holds into a block only when it holds at the end of every
// predecessor.
// The solver's sets are sets of facts drawn from a universe built for the
// function, the facts found at each block's end by running it from nothing
// known, then from what the solution says holds into it, until a round
// finds no new one.
// A fact left out of the universe is only a fact lost.
//
// Through a block the facts are run as value numbers, each location having
// one, the same number for the same bits, and a value its own number, so -0
// is never +0.
// A set that gives a location two values is unreached.
// Only a block the solver has not yet reached, or one no path from the
// entry reaches, can hold such a set.
// Its transfer gives every fact, the meet's identity, so the transfer stays
// monotone.
// A location with noFact set is never in a fact, and a read of it is a
// value no other location holds.

#define DF_FACT_ROUNDS 4
#define DF_FACT_MAX 65536
#define DF_FACT_BUCKETS 4096

enum
{
    FACT_CONST,                 // location a holds value b
    FACT_COPY                   // locations a and b hold the same bits
};

// A value, an 18-bit pattern or an address constant known by its text.
typedef struct DfValue
{
    const char *keyP;           // "#bits" or "@name+offset"
    int isBits;
    unsigned long bits;
} DfValue;

typedef struct DfFacts
{
    DfValue *valuesP;
    int valueCount;
    int valueCap;
    int valueHeads[DF_BUCKETS];
    int *valueNextP;
    int factCount;
    int factCap;
    int *kindP;
    int *aP;
    int *bP;
    int factHeads[DF_FACT_BUCKETS];
    int *factNextP;
    int solvedBits;             // the universe's size at the last solve
    int words;                  // and the words of its sets
    DfResult *resultP;
    // Scratch for stateFromSet, a union-find over the locations its facts
    // name only.
    // A location is in it when ufStampP holds ufStamp, listed in ufListP.
    int *parentP;               // a location's parent
    int *constP;                // a root's value, or -1
    int *ufStampP;
    int ufStamp;
    int *ufListP;
    int ufCount;
    DfState *scratchP;          // the transfer's state
} DfFacts;

// A value number is above 0 for a value no fact names, below 0 for the
// value -(vn + 1) of the table, and 0 for none.
// A location not set since the state was made, its stampP not stamp, holds
// a value of its own, l + 1, which no fresh number takes.
// So making a state, and reading its facts, costs what the facts name and
// what the instructions write, not the function's locations.
struct DfState
{
    int *vnP;                   // by location, when stamped
    int *stampP;                // by location
    int stamp;
    int *setP;                  // the locations stamped
    int setCount;
    int count;                  // the locations
    int next;                   // the last unknown's number
};

// The write list's mark for a location an instruction leaves unchanged.
#define VN_SAME 0

static void resultFree(DfResult *rP, int count);

// Returns a new state for count locations.
static DfState *
stateNew(int count)
{
DfState *stP;

    stP = dfAlloc(sizeof(DfState));
    stP->vnP = dfAlloc((size_t)count * sizeof(int));
    stP->stampP = dfAlloc((size_t)count * sizeof(int));
    stP->setP = dfAlloc((size_t)count * sizeof(int));
    stP->count = count;
    return stP;
}

// Frees a state, which can be NULL.
static void
stateFree(DfState *stP)
{
    if( stP )
    {
        free(stP->vnP);
        free(stP->stampP);
        free(stP->setP);
        free(stP);
    }
}

// Returns a value number no location holds yet.
static int
freshVn(DfState *stP)
{
    return ++stP->next;
}

// Returns location l's value number.
static int
vnOf(const DfState *stP, int l)
{
    return ( (stP->stampP[l] == stP->stamp)?stP->vnP[l]:(l + 1) );
}

// Sets location l's value number to vn.
static void
vnSet(DfState *stP, int l, int vn)
{
    if( stP->stampP[l] != stP->stamp )
    {
        stP->stampP[l] = stP->stamp;
        stP->setP[stP->setCount++] = l;
    }
    stP->vnP[l] = vn;
}

// Resets the state, every location a value of its own, the fresh numbers
// after them.
static void
stateReset(DfState *stP)
{
    stP->stamp++;
    if( stP->stamp == INT_MAX )
    {
        memset(stP->stampP, 0, (size_t)stP->count * sizeof(int));
        stP->stamp = 1;
    }
    stP->setCount = 0;
    stP->next = stP->count;
}

// Returns the number of the value keyed keyP, added the first time.
static int
valueVn(DfFacts *fP, const char *keyP, int isBits, unsigned long bits)
{
unsigned h;
int v;

    h = hashLoc(keyP, 0);
    for( v = fP->valueHeads[h]; v >= 0; v = fP->valueNextP[v] )
    {
        if( strcmp(fP->valuesP[v].keyP, keyP) == 0 )
        {
            return -(v + 1);
        }
    }
    if( fP->valueCount >= fP->valueCap )
    {
        fP->valueCap = ( (fP->valueCap == 0)?64:(fP->valueCap * 2) );
        fP->valuesP = realloc(fP->valuesP, (size_t)fP->valueCap * sizeof(DfValue));
        fP->valueNextP = realloc(fP->valueNextP, (size_t)fP->valueCap * sizeof(int));
        if( !fP->valuesP || !fP->valueNextP )
        {
            diagFatal("out of memory");
        }
    }
    v = fP->valueCount++;
    fP->valuesP[v].keyP = strcpy(dfAlloc(strlen(keyP) + 1), keyP);
    fP->valuesP[v].isBits = isBits;
    fP->valuesP[v].bits = bits;
    fP->valueNextP[v] = fP->valueHeads[h];
    fP->valueHeads[h] = v;
    return -(v + 1);
}

// Returns the number of an 18-bit pattern.
// Under -fcontrol-fold-negzero, -0 is taken for +0.
int
dfFactsBitsVn(DfFunc *dP, unsigned long bits)
{
char key[24];

    bits &= 0777777UL;
    if( gOptFoldNegZero && (bits == 0777777UL) )
    {
        bits = 0;
    }
    snprintf(key, sizeof(key), "#%lo", bits);
    return valueVn(dP->factsP, key, 1, bits);
}

// Returns the number of an address constant, law sym or a pool literal
// [sym].
static int
addrVn(DfFunc *dP, const Operand *oP)
{
char *keyP;
int vn;

    keyP = dfAlloc(strlen(oP->baseP) + 40);
    sprintf(keyP, "@%s%+ld%s", oP->baseP, oP->offset, oP->byte?"*2":"");
    vn = valueVn(dP->factsP, keyP, 0, 0);
    free(keyP);
    return vn;
}

// Returns nonzero when vn is a known pattern, with its bits in *bitsP.
int
dfFactsBits(const DfFunc *dP, int vn, unsigned long *bitsP)
{
const DfValue *vP;

    if( vn >= 0 )
    {
        return 0;
    }
    vP = &dP->factsP->valuesP[-vn - 1];
    if( !vP->isBits )
    {
        return 0;
    }
    *bitsP = vP->bits;
    return 1;
}

// Returns the fact's number in the universe, added when add is set and
// there is room, or -1 when it is not there.
static int
factFind(DfFacts *fP, int kind, int a, int b, int add)
{
unsigned h;
int f;

    h = ( ((unsigned)kind * 31u) + ((unsigned)a * 131u) + ((unsigned)b * 7u) ) % DF_FACT_BUCKETS;
    for( f = fP->factHeads[h]; f >= 0; f = fP->factNextP[f] )
    {
        if( (fP->kindP[f] == kind) && (fP->aP[f] == a) && (fP->bP[f] == b) )
        {
            return f;
        }
    }
    if( !add || (fP->factCount >= DF_FACT_MAX) )
    {
        return -1;
    }
    if( fP->factCount >= fP->factCap )
    {
        fP->factCap = ( (fP->factCap == 0)?256:(fP->factCap * 2) );
        fP->kindP = realloc(fP->kindP, (size_t)fP->factCap * sizeof(int));
        fP->aP = realloc(fP->aP, (size_t)fP->factCap * sizeof(int));
        fP->bP = realloc(fP->bP, (size_t)fP->factCap * sizeof(int));
        fP->factNextP = realloc(fP->factNextP, (size_t)fP->factCap * sizeof(int));
        if( !fP->kindP || !fP->aP || !fP->bP || !fP->factNextP )
        {
            diagFatal("out of memory");
        }
    }
    f = fP->factCount++;
    fP->kindP[f] = kind;
    fP->aP[f] = a;
    fP->bP[f] = b;
    fP->factNextP[f] = fP->factHeads[h];
    fP->factHeads[h] = f;
    return f;
}

// Returns the root of location l's class, l entered alone the first time.
static int
ufFind(DfFacts *fP, int l)
{
int *parentP;

    if( fP->ufStampP[l] != fP->ufStamp )
    {
        fP->ufStampP[l] = fP->ufStamp;
        fP->parentP[l] = l;
        fP->constP[l] = -1;
        fP->ufListP[fP->ufCount++] = l;
        return l;
    }
    parentP = fP->parentP;
    while( parentP[l] != l )
    {
        parentP[l] = parentP[parentP[l]];
        l = parentP[l];
    }
    return l;
}

// Makes stP the state the first bits facts of setP describe, every
// location not in one of them a value of its own.
// Returns 1, or zero when the set gives one location two values, unreached.
static int
stateFromSet(DfFunc *dP, const DfWord *setP, int bits, DfState *stP)
{
DfFacts *fP;
int vn;
int f;
int i;
int l;
int r;
int s;

    fP = dP->factsP;
    stateReset(stP);
    fP->ufStamp++;
    if( fP->ufStamp == INT_MAX )
    {
        memset(fP->ufStampP, 0, (size_t)dP->locCount * sizeof(int));
        fP->ufStamp = 1;
    }
    fP->ufCount = 0;
    for( f = setNext(setP, bits, 0); f >= 0; f = setNext(setP, bits, f + 1) )
    {
        if( fP->kindP[f] == FACT_COPY )
        {
            r = ufFind(fP, fP->aP[f]);
            s = ufFind(fP, fP->bP[f]);
            if( r != s )
            {
                fP->parentP[r] = s;
            }
        }
    }
    for( f = setNext(setP, bits, 0); f >= 0; f = setNext(setP, bits, f + 1) )
    {
        if( fP->kindP[f] == FACT_CONST )
        {
            r = ufFind(fP, fP->aP[f]);
            if( fP->constP[r] < 0 )
            {
                fP->constP[r] = fP->bP[f];
            }
            else if( fP->constP[r] != fP->bP[f] )
            {
                return 0;
            }
        }
    }
    // A class of copies with no constant takes the value of its root.
    for( i = 0; i < fP->ufCount; i++ )
    {
        l = fP->ufListP[i];
        r = ufFind(fP, l);
        vn = ( (fP->constP[r] >= 0)?-(fP->constP[r] + 1):(r + 1) );
        if( vn != (l + 1) )
        {
            vnSet(stP, l, vn);
        }
    }
    return 1;
}

// Resets the state to nothing known, every location a value of its own.
static void
stateNothing(const DfFunc *dP, DfState *stP)
{
    stateReset(stP);
}

// Returns the parameter number k of a frame word F<n>p<k>, or 0.
// It is read from the front, since the C name after k can hold a 'p'.
static int
paramNumber(const DfLoc *lP)
{
const char *cP;
int k;

    if( (lP->part != 'p') || (lP->offset != 0) || !lP->baseP || (lP->baseP[0] != 'F') )
    {
        return 0;
    }
    for( cP = lP->baseP + 1; (*cP >= '0') && (*cP <= '9'); cP++ )
    {
    }
    if( *cP != 'p' )
    {
        return 0;
    }
    k = 0;
    for( cP++; (*cP >= '0') && (*cP <= '9'); cP++ )
    {
        k = (k * 10) + (*cP - '0');
    }
    return ( layoutNameTail(cP)?k:0 );
}

// Makes stP the state at the function's entry.
// Nothing is known but the parameters every call stores one constant in,
// which hold its bits.
static void
stateEntry(DfFunc *dP, DfState *stP)
{
const DfLoc *lP;
unsigned long bits;
int k;
int l;

    stateNothing(dP, stP);
    // A region's entry comes from code before it, which can have written a
    // parameter.
    for( l = DFL_WORDS; !gDfRegionP && (l < dP->locCount); l++ )
    {
        lP = &dP->locsP[l];
        if( (lP->cls != DFC_OWN) || lP->noFact || lP->isVolatile || lP->shared || ((k = paramNumber(lP)) == 0) )
        {
            continue;
        }
        if( progParamBits(dP->flowP->nameP, k, &bits) )
        {
            vnSet(stP, l, dfFactsBitsVn(dP, bits));
        }
    }
}

// Returns the qsort order of two ints.
static int
compareInts(const void *aP, const void *bP)
{
    return ( *(const int *)aP - *(const int *)bP );
}

// Adds a fact stateToSet found with add into setP, when it is in the
// solved universe.
static void
factInSet(DfFacts *fP, DfWord *setP, int f)
{
    if( setP && (f >= 0) && (f < fP->solvedBits) )
    {
        setAdd(setP, f);
    }
}

// Puts the facts of the state that are in the universe into setP, and with
// add, adds those not yet in it.
// setP holds the universe's words, or is NULL for none.
// Returns the count added.
static int
stateToSet(DfFunc *dP, DfState *stP, DfWord *setP, int add)
{
DfFacts *fP;
int before;
int regs[2];
int own;
int vn;
int r;
int i;
int l;

    fP = dP->factsP;
    before = fP->factCount;
    if( setP )
    {
        setClear(setP, fP->words);
    }
    // With add the facts go in by location, every time, so the universe is
    // numbered the same and its order kept.
    if( add )
    {
        qsort(stP->setP, (size_t)stP->setCount, sizeof(int), compareInts);
    }
    for( i = 0; i < stP->setCount; i++ )
    {
        l = stP->setP[i];
        vn = stP->vnP[l];
        if( !dP->locsP[l].noFact && (vn < 0) )
        {
            factInSet(fP, setP, factFind(fP, FACT_CONST, l, -vn - 1, add));
        }
    }
    // The copies of a register, AC or IO and a word, or AC and IO, holding
    // the same value, a constant included.
    // A path that knows only the copy then meets one that knows the
    // constant and keeps the copy.
    // A loop's counter, cleared before the loop and stepped in it, is in AC
    // at its head.
    regs[0] = DFL_AC;
    regs[1] = DFL_IO;
    for( r = 0; r < 2; r++ )
    {
        vn = vnOf(stP, regs[r]);
        if( vn == 0 )
        {
            continue;
        }
        // Only a stamped location can hold a constant or another's value.
        // The one location not stamped that can hold vn is vn - 1.
        own = -1;
        if( (vn > 0) && (vn <= stP->count) && (stP->stampP[vn - 1] != stP->stamp) )
        {
            own = vn - 1;
        }
        for( i = 0; i <= stP->setCount; i++ )
        {
            l = ( (i < stP->setCount)?stP->setP[i]:stP->count );
            if( (own >= 0) && (own < l) )
            {
                // The unstamped location in its place by location.
                l = own;
                own = -1;
                i--;
            }
            else if( i == stP->setCount )
            {
                break;
            }
            if( (l < ((r == 0)?DFL_IO:DFL_WORDS)) || (l == DFL_OV) || (l == DFL_OTHER) || dP->locsP[l].noFact || (vnOf(stP, l) != vn) )
            {
                continue;
            }
            factInSet(fP, setP, factFind(fP, FACT_COPY, regs[r], l, add));
        }
    }
    return ( fP->factCount - before );
}

// Returns the value number a read of location l gives.
// A location no fact can name gives a fresh number, since it can change
// between any two reads.
static int
readVn(DfFunc *dP, DfState *stP, int l)
{
    if( (l < 0) || dP->locsP[l].noFact )
    {
        return freshVn(stP);
    }
    return vnOf(stP, l);
}

// Returns the value number a memory operand gives, a pool literal's or its
// word's, or a fresh one through a pointer.
static int
memValue(DfFunc *dP, DfState *stP, const DfSite *sP)
{
const Operand *oP;

    oP = sP->insnP->operandP;
    if( !oP || oP->indirect )
    {
        return freshVn(stP);
    }
    if( oP->kind == OPND_CONST )
    {
        return dfFactsBitsVn(dP, oP->bits);
    }
    if( (oP->kind == OPND_ADDR) && oP->baseP )
    {
        return addrVn(dP, oP);
    }
    return readVn(dP, stP, sP->memLoc);
}

// Returns the value number law loads, a number, its complement under "i",
// or an address.
static int
lawValue(DfFunc *dP, DfState *stP, const Operand *oP)
{
    if( oP && (oP->kind == OPND_IMM) )
    {
        return dfFactsBitsVn(dP, oP->bits);
    }
    if( oP && (oP->kind == OPND_ADDR) && oP->baseP && !oP->indirect )
    {
        return addrVn(dP, oP);
    }
    return freshVn(stP);
}

// Returns the value number the instruction at site takes from its operand,
// a word or a constant, as a fact.
// Returns 0 when it is none, through a pointer, a word no fact names, or no
// operand.
int
dfFactsOperand(DfFunc *dP, DfState *stP, int site)
{
const DfSite *sP;
const Operand *oP;

    sP = &dP->sitesP[site];
    if( sP->insnP->raw || !sP->insnP->infoP )
    {
        return 0;
    }
    oP = sP->insnP->operandP;
    if( !oP || oP->indirect )
    {
        return 0;
    }
    if( sP->insnP->infoP->role == ROLE_IMM )
    {
        return ( ((oP->kind == OPND_IMM) || ((oP->kind == OPND_ADDR) && oP->baseP))?lawValue(dP, stP, oP):0 );
    }
    if( sP->insnP->infoP->role != ROLE_MEM )
    {
        return 0;
    }
    if( (oP->kind == OPND_CONST) || ((oP->kind == OPND_ADDR) && oP->baseP) )
    {
        return memValue(dP, stP, sP);
    }
    if( (sP->memLoc < 0) || dP->locsP[sP->memLoc].noFact )
    {
        return 0;
    }
    return vnOf(stP, sP->memLoc);
}

// Appends location l and its value number vn to the write list.
static void
put(int *countP, int *locsP, int *vnsP, int l, int vn)
{
    locsP[*countP] = l;
    vnsP[*countP] = vn;
    (*countP)++;
}

// Returns the shift of AC a shift of IO matches, so optShift works one
// register.
static const char *
acShift(const char *opP)
{
static const char *const ioPP[] = { "ril", "rir", "sil", "sir", NULL };
static const char *const acPP[] = { "ral", "rar", "sal", "sar", NULL };
int i;

    for( i = 0; ioPP[i]; i++ )
    {
        if( strcmp(opP, ioPP[i]) == 0 )
        {
            return acPP[i];
        }
    }
    return opP;
}

// Fills the write list with what the instruction at sP writes that the
// facts model, each a location and its new value, VN_SAME for one left
// unchanged.
// Returns its length.
// 0, an instruction not modeled, makes every possible write a new value.
static int
modeled(DfFunc *dP, DfState *stP, const DfSite *sP, int *wlP, int *wvP)
{
const Insn *iP;
const Operand *oP;
const char *opP;
unsigned long a;
unsigned long b;
unsigned long r;
int direct;
int ml;
int ok;
int ovf;
int reg;
int vn;
int n;

    iP = sP->insnP;
    oP = iP->operandP;
    opP = iP->infoP->nameP;
    direct = ( oP && !oP->indirect );
    ml = sP->memLoc;
    n = 0;
    // Every name below starts with one of these, so any other is found not
    // modeled without testing it against each.
    if( !strchr("lcdasirx", opP[0]) || (opP[0] == '\0') )
    {
        return 0;
    }
    if( (strcmp(opP, "lac") == 0) || (strcmp(opP, "lio") == 0) )
    {
        if( !direct )
        {
            return 0;
        }
        put(&n, wlP, wvP, ( (opP[1] == 'a')?DFL_AC:DFL_IO ), memValue(dP, stP, sP));
    }
    else if( strcmp(opP, "law") == 0 )
    {
        put(&n, wlP, wvP, DFL_AC, lawValue(dP, stP, oP));
    }
    else if( strcmp(opP, "cla") == 0 )
    {
        put(&n, wlP, wvP, DFL_AC, dfFactsBitsVn(dP, 0));
    }
    else if( strcmp(opP, "cli") == 0 )
    {
        put(&n, wlP, wvP, DFL_IO, dfFactsBitsVn(dP, 0));
    }
    else if( strcmp(opP, "clc") == 0 )
    {
        put(&n, wlP, wvP, DFL_AC, dfFactsBitsVn(dP, 0777777UL));
    }
    else if( strcmp(opP, "cma") == 0 )
    {
        vn = ( dfFactsBits(dP, vnOf(stP, DFL_AC), &a)?dfFactsBitsVn(dP, ~a):freshVn(stP) );
        put(&n, wlP, wvP, DFL_AC, vn);
    }
    else if( strcmp(opP, "lai") == 0 )
    {
        put(&n, wlP, wvP, DFL_AC, vnOf(stP, DFL_IO));
    }
    else if( strcmp(opP, "lia") == 0 )
    {
        put(&n, wlP, wvP, DFL_IO, vnOf(stP, DFL_AC));
    }
    else if( (strcmp(opP, "dac") == 0) || (strcmp(opP, "dio") == 0) || (strcmp(opP, "dzm") == 0) )
    {
        if( !direct || (ml < 0) )
        {
            return 0;
        }
        if( dP->locsP[ml].noFact )
        {
            vn = freshVn(stP);
        }
        else if( opP[1] == 'a' )
        {
            vn = vnOf(stP, DFL_AC);
        }
        else if( opP[1] == 'i' )
        {
            vn = vnOf(stP, DFL_IO);
        }
        else
        {
            vn = dfFactsBitsVn(dP, 0);
        }
        put(&n, wlP, wvP, ml, vn);
    }
    else if( (strcmp(opP, "dap") == 0) || (strcmp(opP, "dip") == 0) )
    {
        // AC keeps its value, which is not the word's.
        if( !direct || (ml < 0) )
        {
            return 0;
        }
        vn = freshVn(stP);
        if( !dP->locsP[ml].noFact && dfFactsBits(dP, vnOf(stP, DFL_AC), &a) && dfFactsBits(dP, vnOf(stP, ml), &b) )
        {
            r = ( (opP[1] == 'a')?07777UL:0770000UL );
            vn = dfFactsBitsVn(dP, (a & r) | (b & ~r));
        }
        put(&n, wlP, wvP, ml, vn);
    }
    else if( (strcmp(opP, "add") == 0) || (strcmp(opP, "sub") == 0) )
    {
        ok = ( direct && dfFactsBits(dP, vnOf(stP, DFL_AC), &a) && dfFactsBits(dP, memValue(dP, stP, sP), &b) );
        if( ok )
        {
            ok = ( (opP[0] == 'a')?optAdd(a, b, &r, &ovf):optSub(a, b, &r, &ovf) );
        }
        if( ok )
        {
            put(&n, wlP, wvP, DFL_AC, dfFactsBitsVn(dP, r));
            put(&n, wlP, wvP, DFL_OV, ( (ovf && !(sP->insnP->flags & INSN_ADDR))?dfFactsBitsVn(dP, 1):VN_SAME ));
        }
        else if( sP->insnP->flags & INSN_ADDR )
        {
            // Pointer arithmetic, which within C's rules never overflows,
            // leaves the flag.
            put(&n, wlP, wvP, DFL_AC, freshVn(stP));
            put(&n, wlP, wvP, DFL_OV, VN_SAME);
        }
        else
        {
            // The flag is set on an overflow and otherwise left, so a set
            // flag stays set.
            put(&n, wlP, wvP, DFL_AC, freshVn(stP));
            ovf = ( dfFactsBits(dP, vnOf(stP, DFL_OV), &a) && (a == 1) );
            put(&n, wlP, wvP, DFL_OV, ( ovf?VN_SAME:freshVn(stP) ));
        }
    }
    else if( (strcmp(opP, "and") == 0) || (strcmp(opP, "ior") == 0) || (strcmp(opP, "xor") == 0) )
    {
        ok = ( direct && dfFactsBits(dP, vnOf(stP, DFL_AC), &a) && dfFactsBits(dP, memValue(dP, stP, sP), &b) && optLogic(opP, a, b, &r) );
        put(&n, wlP, wvP, DFL_AC, ( ok?dfFactsBitsVn(dP, r):freshVn(stP) ));
    }
    else if( (strcmp(opP, "idx") == 0) || (strcmp(opP, "isp") == 0) )
    {
        if( !direct || (ml < 0) )
        {
            return 0;
        }
        if( !dP->locsP[ml].noFact && dfFactsBits(dP, vnOf(stP, ml), &a) )
        {
            vn = dfFactsBitsVn(dP, optIndex(a));
        }
        else
        {
            vn = freshVn(stP);
        }
        put(&n, wlP, wvP, ml, vn);
        put(&n, wlP, wvP, DFL_AC, vn);
    }
    else if( strchr("rs", opP[0]) && (strlen(opP) == 3) && strchr("ai", opP[1]) && strchr("lr", opP[2]) )
    {
        // ral rar sal sar on AC, ril rir sil sir on IO.
        reg = ( (opP[1] == 'a')?DFL_AC:DFL_IO );
        ok = ( oP && (oP->kind == OPND_SHIFT) && dfFactsBits(dP, vnOf(stP, reg), &a) && optShift(acShift(opP), a, (int)oP->bits, &r) );
        put(&n, wlP, wvP, reg, ( ok?dfFactsBitsVn(dP, r):freshVn(stP) ));
    }
    else if( strncmp(opP, "szo", 3) == 0 )
    {
        // Either way it skips, the flag is cleared.
        put(&n, wlP, wvP, DFL_OV, dfFactsBitsVn(dP, 0));
    }
    return n;
}

// Runs the state past the instruction at site, with what it models and a
// new value for each other location it can write.
void
dfFactsStep(DfFunc *dP, DfState *stP, int site)
{
const DfSite *sP;
const Insn *iP;
unsigned long bits;
int wl[4];
int wv[4];
int isCall;
int n;
int l;
int i;

    sP = &dP->sitesP[site];
    iP = sP->insnP;
    n = 0;
    if( !iP->raw && !(iP->flags & INSN_KEEP) )
    {
        n = modeled(dP, stP, sP, wl, wv);
    }
    isCall = ( !iP->raw && ((iP->infoP->flags & OPF_CALL) || (iP->flags & INSN_TAIL)) );
    for( l = setNext(sP->mayP, dP->locCount, 0); l >= 0; l = setNext(sP->mayP, dP->locCount, l + 1) )
    {
        if( isCall && gDfCallKeepsFacts && (l >= DFL_WORDS) )
        {
            continue;
        }
        for( i = 0; (i < n) && (wl[i] != l); i++ )
        {
        }
        if( i == n )
        {
            vnSet(stP, l, freshVn(stP));
        }
    }
    if( !iP->raw && (sP->memLoc >= 0) && (dP->locsP[sP->memLoc].cls == DFC_ABS) && (iP->infoP->writes & LOC_MEM) )
    {
        // A word at a number can be any named word.
        for( l = DFL_WORDS; l < dP->locCount; l++ )
        {
            vnSet(stP, l, freshVn(stP));
        }
    }
    for( i = 0; i < n; i++ )
    {
        if( wv[i] != VN_SAME )
        {
            vnSet(stP, wl[i], wv[i]);
        }
    }
    if( isCall && !(iP->flags & INSN_TAIL) && !(iP->infoP->flags & OPF_INDIRECT) && iP->operandP && (iP->operandP->kind == OPND_ENTRY) && !iP->operandP->indirect && iP->operandP->baseP && progResultBits(iP->operandP->baseP, &bits) )
    {
        // Its callee leaves these bits in AC at every return.
        vnSet(stP, DFL_AC, dfFactsBitsVn(dP, bits));
    }
}

// Finds the facts out of block bP from the facts into it.
static void
factsTransfer(void *ctxP, const Block *bP, const DfWord *inP, DfWord *outP)
{
DfFunc *dP;
DfFacts *fP;
int s;

    dP = ctxP;
    fP = dP->factsP;
    if( !stateFromSet(dP, inP, fP->solvedBits, fP->scratchP) )
    {
        setFill(outP, fP->solvedBits, fP->words);
        return;
    }
    for( s = dP->blockSiteP[bP->id]; s < dP->blockSiteP[bP->id + 1]; s++ )
    {
        dfFactsStep(dP, fP->scratchP, s);
    }
    stateToSet(dP, fP->scratchP, outP, 0);
}

// Solves the value facts over the universe found so far.
static void
factsSolve(DfFunc *dP)
{
DfFacts *fP;
DfProblem problem;
DfWord *entryP;

    fP = dP->factsP;
    resultFree(fP->resultP, dP->flowP->count);
    fP->solvedBits = fP->factCount;
    fP->words = ( (fP->solvedBits + DF_WORD_BITS - 1) / DF_WORD_BITS );
    if( fP->words == 0 )
    {
        fP->words = 1;
    }
    // Entered, nothing is known but the constant parameters.
    entryP = setNew(fP->words);
    stateEntry(dP, fP->scratchP);
    stateToSet(dP, fP->scratchP, entryP, 0);
    problem.forward = 1;
    problem.meet = DF_INTERSECT;
    problem.bits = fP->solvedBits;
    problem.boundaryP = entryP;
    problem.transferP = factsTransfer;
    problem.ctxP = dP;
    fP->resultP = dfSolve(dP->flowP, &problem);
    free(entryP);
}

// Finds the value facts, the universe found round by round and solved each
// time it grows.
void
dfFacts(DfFunc *dP)
{
DfFacts *fP;
DfState *stP;
const Block *bP;
int added;
int round;
int b;
int s;

    fP = dfAlloc(sizeof(DfFacts));
    memset(fP->valueHeads, -1, sizeof(fP->valueHeads));
    memset(fP->factHeads, -1, sizeof(fP->factHeads));
    fP->parentP = dfAlloc((size_t)dP->locCount * sizeof(int));
    fP->constP = dfAlloc((size_t)dP->locCount * sizeof(int));
    fP->ufStampP = dfAlloc((size_t)dP->locCount * sizeof(int));
    fP->ufListP = dfAlloc((size_t)dP->locCount * sizeof(int));
    fP->scratchP = stateNew(dP->locCount);
    dP->factsP = fP;
    stP = stateNew(dP->locCount);
    for( round = 0; round < DF_FACT_ROUNDS; round++ )
    {
        added = 0;
        for( b = 0; b < dP->flowP->count; b++ )
        {
            bP = dP->flowP->blocksPP[b];
            if( (round == 0) && bP->isEntry )
            {
                stateEntry(dP, stP);
                added += stateToSet(dP, stP, NULL, 1);
            }
            else if( round == 0 )
            {
                stateNothing(dP, stP);
            }
            else if( !stateFromSet(dP, fP->resultP->inPP[b], fP->solvedBits, stP) )
            {
                continue;
            }
            for( s = dP->blockSiteP[bP->id]; s < dP->blockSiteP[bP->id + 1]; s++ )
            {
                dfFactsStep(dP, stP, s);
            }
            added += stateToSet(dP, stP, NULL, 1);
        }
        if( (round > 0) && (added == 0) )
        {
            break;
        }
        factsSolve(dP);
    }
    stateFree(stP);
}

// Returns the state where block bP starts, newly allocated, or NULL when
// the facts say no path reaches it.
DfState *
dfFactsEnter(DfFunc *dP, const Block *bP)
{
DfState *stP;

    stP = stateNew(dP->locCount);
    if( !stateFromSet(dP, dP->factsP->resultP->inPP[bP->id], dP->factsP->solvedBits, stP) )
    {
        stateFree(stP);
        return NULL;
    }
    return stP;
}

// Frees a state dfFactsEnter returned, which can be NULL.
void
dfFactsLeave(DfState *stP)
{
    stateFree(stP);
}

// Returns location loc's value number in the state.
int
dfFactsLoc(const DfState *stP, int loc)
{
    return vnOf(stP, loc);
}

// Frees the value facts, which can be NULL, of a function of count blocks.
static void
factsFree(DfFacts *fP, int count)
{
int v;

    if( !fP )
    {
        return;
    }
    for( v = 0; v < fP->valueCount; v++ )
    {
        free((char *)fP->valuesP[v].keyP);
    }
    free(fP->valuesP);
    free(fP->valueNextP);
    free(fP->kindP);
    free(fP->aP);
    free(fP->bP);
    free(fP->factNextP);
    resultFree(fP->resultP, count);
    free(fP->parentP);
    free(fP->constP);
    free(fP->ufStampP);
    free(fP->ufListP);
    stateFree(fP->scratchP);
    free(fP);
}

// The range facts.
//
// A forward analysis of each location's interval by value, and whether its
// bits can be -0, with AC's relation to the words beside it, a copy of a
// word's value or a difference whose sign a comparison's skip reads.
// A block's state is the hull of what each way in brings.
// A skip's two ways out each narrow it by what the skip found, so the
// solver takes a transfer on each edge, which dfSolve's sets do not hold.
// For example, a comparison's true way into a loop's body bounds its
// counter.
// The states are intervals, solved here round by round in the list's order
// as dfSolve solves.
//
// A word of a scalar C object, such as an unsigned, a char, a pointer or a
// _Bool, holds its type's values.
// So when a call or a store through a pointer forgets what it held, it
// still holds one of those.
// The overflow flag is clear where the function is entered and where a
// call returns.
// An add or subtract that can overflow can set it, and szo clears it.
//
// A natural loop's head widens a bound that is still moving after
// DF_RANGE_WIDEN changes.
// For a cycle no back edge closes, the head is a block of no loop entered
// from later in the list.
// The bound widens to DF_RANGE_WIDEN_FIRST or its negative, then, should it
// move again, to the word's limit, then within the type's values.
// Once nothing moves, DF_RANGE_NARROW more rounds without widening take
// back what the loop's test bounds.
// A function that does not settle in DF_RANGE_ROUNDS rounds gets no range
// facts at all.
//
// A word no site of a loop can write, and that a fact can name, is not
// widened at the loop's head.
// It holds there what it holds on the ways in from outside the loop, which
// the back edges can only narrow.
// Widening it would lose an outer loop's counter at an inner loop's head,
// where it changes from one outer turn to the next, and no round without
// widening takes the limit back once the inner loop carries it round.

int gDfRangeOverCall = 0;
int gDfRangeTrustMul = 0;
int gDfRangeMulSign = 0;
int gDfRangeKeep = 1;
int gDfRangeKeepWritten = 0;
int gDfRangeWidenMax = 0;
int gDfRangeDiv = 1;
int gDfRangeVolatile = 1;
int gDfRangeUcompare = 1;

#define DF_RANGE_WIDEN 2
#define DF_RANGE_WIDEN_FIRST 0177777L
#define DF_RANGE_NARROW 2
#define DF_RANGE_ROUNDS 200

typedef struct DfRanges
{
    int count;                  // the blocks
    DfRangeState **inPP;        // by block, at its start
    DfRangeState **outPP;       // after its last site, before a skip's
                                // two ways part
} DfRanges;

// Sets an interval, with nothing known of whether its bits are +0.
static void
rangeSet(DfRange *rP, long lo, long hi, int mz)
{
    rP->lo = lo;
    rP->hi = hi;
    rP->mz = mz;
    rP->nz = 0;
}

// Sets an interval to every value a word can hold, -0 included.
static void
rangeFull(DfRange *rP)
{
    rangeSet(rP, -DF_RANGE_MAX, DF_RANGE_MAX, 1);
}

// Returns nonzero when the interval holds no value.
static int
rangeEmpty(const DfRange *rP)
{
    return ( rP->lo > rP->hi );
}

// Returns the larger of a and b.
static long
longMax(long a, long b)
{
    return ( (a > b)?a:b );
}

// Returns the smaller of a and b.
static long
longMin(long a, long b)
{
    return ( (a < b)?a:b );
}

// Returns a word's value by ones' complement, its sign and 17-bit
// magnitude, with *mzP set for -0, whose value is 0.
long
dfRangeValue(unsigned long bits, int *mzP)
{
    bits &= 0777777UL;
    *mzP = ( bits == 0777777UL );
    if( bits & 0400000UL )
    {
        return -(long)( (~bits) & 0377777UL );
    }
    return (long)bits;
}

// Returns nonzero when lo to hi fits the word, since a value outside
// -0377777 to 0377777 cannot be held.
static int
rangeFits(long long lo, long long hi)
{
    return ( (lo >= -DF_RANGE_MAX) && (hi <= DF_RANGE_MAX) );
}

// Returns a new range state for the function's locations.
static DfRangeState *
rangeStateNew(const DfFunc *dP)
{
DfRangeState *stP;

    stP = dfAlloc(sizeof(DfRangeState));
    stP->rP = dfAlloc((size_t)dP->locCount * sizeof(DfRange));
    return stP;
}

// Frees a range state, which can be NULL.
void
dfRangesLeave(DfRangeState *stP)
{
    if( stP )
    {
        free(stP->rP);
        free(stP);
    }
}

// Copies range state fromP into toP, keeping toP's interval array.
static void
rangeCopy(const DfFunc *dP, DfRangeState *toP, const DfRangeState *fromP)
{
DfRange *rP;

    rP = toP->rP;
    *toP = *fromP;
    toP->rP = rP;
    memcpy(toP->rP, fromP->rP, (size_t)dP->locCount * sizeof(DfRange));
}

// Sets what a location holds when nothing is known.
// A register holds anything, the flag clear or set.
// A word holds its type's values when it has a bound.
// Other, and a word no fact can name, hold anything.
static void
rangeForget(const DfFunc *dP, DfRangeState *stP, int l)
{
const DfLoc *lP;

    lP = &dP->locsP[l];
    if( l == DFL_OV )
    {
        rangeSet(&stP->rP[l], 0, 1, 0);
    }
    else if( (l >= DFL_WORDS) && lP->bounded && !lP->rangeNoFact )
    {
        rangeSet(&stP->rP[l], lP->boundLo, lP->boundHi, lP->boundMz);
    }
    else
    {
        rangeFull(&stP->rP[l]);
    }
}

// Keeps a word's interval within its type's values.
// An interval that leaves none, on a path that cannot run, is left at its
// type's.
static void
rangeClamp(const DfFunc *dP, DfRange *rP, int l)
{
const DfLoc *lP;
DfRange r;

    if( l < DFL_WORDS )
    {
        return;
    }
    lP = &dP->locsP[l];
    if( lP->rangeNoFact )
    {
        rangeFull(rP);
        return;
    }
    if( !lP->bounded )
    {
        return;
    }
    r.lo = longMax(rP->lo, lP->boundLo);
    r.hi = longMin(rP->hi, lP->boundHi);
    r.mz = ( rP->mz && lP->boundMz );
    r.nz = rP->nz;
    if( rangeEmpty(&r) )
    {
        rangeSet(&r, lP->boundLo, lP->boundHi, lP->boundMz);
    }
    *rP = r;
}

// Clears AC's relation in the state.
static void
rangeRelNone(DfRangeState *stP)
{
    stP->rel = DFR_NONE;
    stP->relA = -1;
    stP->relB = -1;
    stP->relAc = 0;
    stP->relBc = 0;
    stP->relSign = 0;
    stP->relClamp = -1;
    stP->relExact = 0;
}

// Makes stP the state where the function is entered, at block bP.
// Nothing is known, but the flag is clear.
static void
rangeEntry(const DfFunc *dP, const Block *bP, DfRangeState *stP)
{
int l;
int k;

    memset(stP->rP, 0, (size_t)dP->locCount * sizeof(DfRange));
    stP->reached = 1;
    for( l = 0; l < dP->locCount; l++ )
    {
        rangeForget(dP, stP, l);
    }
    if( gDfRegionP && (bP->id == 0) )
    {
        // A region's first block, its preheader, takes the ranges the
        // entire function's facts give at its start.
        // Any other way into the region, such as an exit's block the rest
        // of the function also reaches, knows nothing.
        for( l = 0; l < DFL_WORDS; l++ )
        {
            if( gDfRegionP->regRangedBits & (1 << l) )
            {
                stP->rP[l] = gDfRegionP->regRanges[l];
            }
        }
        for( l = DFL_WORDS; l < dP->locCount; l++ )
        {
            if( (k = regionNamed(gDfRegionP->rangeNamesPP, gDfRegionP->ranges, dP->locsP[l].nameP)) >= 0 )
            {
                stP->rP[l] = gDfRegionP->rangesP[k];
            }
        }
    }
    else if( !gDfRegionP )
    {
        rangeSet(&stP->rP[DFL_OV], 0, 0, 0);
    }
    rangeRelNone(stP);
    stP->mulStage = 0;
    stP->fromProduct = 0;
}

// Makes stP the state of a block no path has reached yet.
static void
rangeUnreached(const DfFunc *dP, DfRangeState *stP)
{
    memset(stP->rP, 0, (size_t)dP->locCount * sizeof(DfRange));
    stP->reached = 0;
    rangeRelNone(stP);
    stP->mulStage = 0;
    stP->prodNonNeg = 0;
    stP->fromProduct = 0;
    memset(&stP->prod, 0, sizeof(stP->prod));
}

// Returns nonzero when two states give AC the same relation.
static int
rangeRelSame(const DfRangeState *aP, const DfRangeState *bP)
{
    return ( (aP->rel == bP->rel) && (aP->relA == bP->relA) && (aP->relB == bP->relB) && (aP->relAc == bP->relAc) && (aP->relBc == bP->relBc) && (aP->relSign == bP->relSign) && (aP->relClamp == bP->relClamp) && (aP->relExact == bP->relExact) );
}

// Returns nonzero when AC holds word w's value clamped in the state.
// AC is then related by DFR_CLAMP, or holds an exact copy of w's bits that
// is 0 or more and not -0, which clamped is itself.
// So a -0 in w is never on the copy's side, and clamps to 0377777.
static int
rangeClampSide(const DfRangeState *stP, int w)
{
    if( (stP->rel == DFR_CLAMP) && (stP->relA == w) )
    {
        return 1;
    }
    return ( (stP->rel == DFR_COPY) && (stP->relA == w) && stP->relExact && (stP->rP[DFL_AC].lo >= 0) && !stP->rP[DFL_AC].mz );
}

// Returns nonzero when two range states are equal.
static int
rangeStateEqual(const DfFunc *dP, const DfRangeState *aP, const DfRangeState *bP)
{
int l;

    if( aP->reached != bP->reached )
    {
        return 0;
    }
    if( !aP->reached )
    {
        return 1;
    }
    if( !rangeRelSame(aP, bP) || (aP->mulStage != bP->mulStage) || (aP->prodNonNeg != bP->prodNonNeg) || (aP->fromProduct != bP->fromProduct) || (aP->prod.lo != bP->prod.lo) || (aP->prod.hi != bP->prod.hi) )
    {
        return 0;
    }
    for( l = 0; l < dP->locCount; l++ )
    {
        if( (aP->rP[l].lo != bP->rP[l].lo) || (aP->rP[l].hi != bP->rP[l].hi) || (aP->rP[l].mz != bP->rP[l].mz) || (aP->rP[l].nz != bP->rP[l].nz) )
        {
            return 0;
        }
    }
    return 1;
}

// Puts the hull of two states into *toP, what either can hold.
static void
rangeJoin(const DfFunc *dP, DfRangeState *toP, const DfRangeState *fromP)
{
int clampW;
int exact;
int l;

    if( !fromP->reached )
    {
        return;
    }
    if( !toP->reached )
    {
        rangeCopy(dP, toP, fromP);
        return;
    }
    // An unsigned compare's two ways meet clamped, by DFR_CLAMP.
    // AC holds the word's copy where its sign is clear, and 0377777 where
    // it is set.
    clampW = -1;
    if( gDfRangeUcompare && ((toP->rel == DFR_CLAMP) != (fromP->rel == DFR_CLAMP)) )
    {
        l = ( (toP->rel == DFR_CLAMP)?toP->relA:fromP->relA );
        if( rangeClampSide(toP, l) && rangeClampSide(fromP, l) )
        {
            clampW = l;
        }
    }
    for( l = 0; l < dP->locCount; l++ )
    {
        toP->rP[l].lo = longMin(toP->rP[l].lo, fromP->rP[l].lo);
        toP->rP[l].hi = longMax(toP->rP[l].hi, fromP->rP[l].hi);
        toP->rP[l].mz = ( toP->rP[l].mz || fromP->rP[l].mz );
        toP->rP[l].nz = ( toP->rP[l].nz && fromP->rP[l].nz );
    }
    // A copy is exact where both ways have it exact.
    exact = ( toP->relExact && fromP->relExact );
    toP->relExact = fromP->relExact;
    if( !rangeRelSame(toP, fromP) )
    {
        rangeRelNone(toP);
        if( clampW >= 0 )
        {
            toP->rel = DFR_CLAMP;
            toP->relA = clampW;
        }
    }
    else
    {
        toP->relExact = exact;
    }
    if( (toP->mulStage != fromP->mulStage) || (toP->prod.lo != fromP->prod.lo) || (toP->prod.hi != fromP->prod.hi) || (toP->prodNonNeg != fromP->prodNonNeg) )
    {
        toP->mulStage = 0;
    }
    toP->fromProduct = ( toP->fromProduct && fromP->fromProduct );
}

// Returns the bound a word's rising bound hi widens to from old, half the
// word's limit first and the limit only when it rises past that.
// A counter widened to half cannot wrap at the steps taken before a test,
// where those steps total under 0200000, so that test still bounds it.
// Such steps come from a loop rotated to test at its bottom, or unrolled by
// up to 4.
static long
rangeWidenHi(long hi, long old)
{
    if( !gDfRangeWidenMax && (old < DF_RANGE_WIDEN_FIRST) && (hi <= DF_RANGE_WIDEN_FIRST) )
    {
        return DF_RANGE_WIDEN_FIRST;
    }
    return DF_RANGE_MAX;
}

// Widens *newP against the block's last state *oldP.
// A bound still moving out goes to half the word's limit, then to the
// limit, as rangeWidenHi gives, then back within the type's values.
// Each bound widens at most twice and the rounds run until nothing moves,
// so the steps stay sound.
// A word of keepP, which the loop never writes, is left as its ways in give.
static void
rangeWiden(const DfFunc *dP, DfRangeState *newP, const DfRangeState *oldP, const DfWord *keepP)
{
int l;

    if( !newP->reached || !oldP->reached )
    {
        return;
    }
    for( l = 0; l < dP->locCount; l++ )
    {
        if( keepP && setHas(keepP, l) )
        {
            continue;
        }
        // A bound moving in keeps the old one, as a possible -0 stays
        // possible, so the states only grow and settle.
        // Taking a bound moving in would let an isp count's widened low
        // bound climb back a step a round, 131071 rounds to its start, and
        // the function would get no facts.
        // The rounds without widening that follow take back what the loop's
        // test bounds.
        if( newP->rP[l].lo < oldP->rP[l].lo )
        {
            newP->rP[l].lo = ( (l == DFL_OV)?0:-rangeWidenHi(-newP->rP[l].lo, -oldP->rP[l].lo) );
        }
        else
        {
            newP->rP[l].lo = oldP->rP[l].lo;
        }
        if( newP->rP[l].hi > oldP->rP[l].hi )
        {
            newP->rP[l].hi = ( (l == DFL_OV)?1:rangeWidenHi(newP->rP[l].hi, oldP->rP[l].hi) );
        }
        else
        {
            newP->rP[l].hi = oldP->rP[l].hi;
        }
        newP->rP[l].mz = ( newP->rP[l].mz || oldP->rP[l].mz );
        newP->rP[l].nz = ( newP->rP[l].nz && oldP->rP[l].nz );
        rangeClamp(dP, &newP->rP[l], l);
    }
}

// Finds in *rP the interval of the value the instruction at site takes from
// its operand, a constant's, an address's, 0 or more, or a word's.
// Through a pointer, or from a word no fact can name, it is anything.
void
dfRangeOperand(const DfFunc *dP, const DfRangeState *stP, int site, DfRange *rP)
{
const DfSite *sP;
const Operand *oP;
long v;
int mz;

    sP = &dP->sitesP[site];
    oP = sP->insnP->operandP;
    rangeFull(rP);
    if( !oP || oP->indirect || sP->insnP->raw || !sP->insnP->infoP )
    {
        return;
    }
    if( (oP->kind == OPND_IMM) || (oP->kind == OPND_CONST) )
    {
        v = dfRangeValue(oP->bits, &mz);
        rangeSet(rP, v, v, mz);
    }
    else if( (oP->kind == OPND_ADDR) && oP->baseP )
    {
        // A word address has 16 bits, a byte address 17.
        rangeSet(rP, 0, ( oP->byte?DF_RANGE_MAX:0177777L ), 0);
    }
    else if( (sP->insnP->infoP->role == ROLE_MEM) && (sP->memLoc >= 0) && !dP->locsP[sP->memLoc].rangeNoFact )
    {
        *rP = stP->rP[sP->memLoc];
    }
}

// Returns the direct word the instruction at site names, one a fact can
// name, or -1.
static int
rangeWord(const DfFunc *dP, int site)
{
const DfSite *sP;

    sP = &dP->sitesP[site];
    if( !sP->insnP->operandP || sP->insnP->operandP->indirect || (sP->memLoc < 0) || dP->locsP[sP->memLoc].rangeNoFact )
    {
        return -1;
    }
    return sP->memLoc;
}

// Finds the product's interval from the operands' corners.
static void
rangeProduct(const DfRange *aP, const DfRange *bP, DfRange *rP)
{
long long c[4];
long long lo;
long long hi;
int i;

    c[0] = (long long)aP->lo * bP->lo;
    c[1] = (long long)aP->lo * bP->hi;
    c[2] = (long long)aP->hi * bP->lo;
    c[3] = (long long)aP->hi * bP->hi;
    lo = c[0];
    hi = c[0];
    for( i = 1; i < 4; i++ )
    {
        lo = ( (c[i] < lo)?c[i]:lo );
        hi = ( (c[i] > hi)?c[i]:hi );
    }
    // Kept as the word's limits past them, since only whether it fits is
    // asked.
    rP->lo = (long)( (lo < -2 * DF_RANGE_MAX)?(-2 * DF_RANGE_MAX):lo );
    rP->hi = (long)( (hi > 2 * DF_RANGE_MAX)?(2 * DF_RANGE_MAX):hi );
    rP->mz = 0;
    rP->nz = 0;
}

// Finds AC's interval after mul, the product's sign and its magnitude over
// 2^17, the product truncated toward 0 by 2^17, which grows with it.
static void
rangeHigh(const DfRange *aP, const DfRange *bP, DfRange *rP)
{
long long c[4];
long long lo;
long long hi;
int i;

    c[0] = (long long)aP->lo * bP->lo;
    c[1] = (long long)aP->lo * bP->hi;
    c[2] = (long long)aP->hi * bP->lo;
    c[3] = (long long)aP->hi * bP->hi;
    lo = c[0];
    hi = c[0];
    for( i = 1; i < 4; i++ )
    {
        lo = ( (c[i] < lo)?c[i]:lo );
        hi = ( (c[i] > hi)?c[i]:hi );
    }
    // A negative product too small to reach AC leaves -0 there.
    // A zero product is +0.
    rangeSet(rP, (long)(lo / 0400000), (long)(hi / 0400000), ( lo < 0 ));
}

// Shifts one register's interval by count places.
// sal multiplies, sar divides truncating toward 0, so -1 becomes -0, and a
// rotate gives anything.
static void
rangeShift(DfRange *rP, const char *opP, int count)
{
long long lo;
long long hi;

    if( (opP[0] == 's') && (opP[2] == 'l') && (count < 18) )
    {
        lo = (long long)rP->lo * (1LL << count);
        hi = (long long)rP->hi * (1LL << count);
        if( rangeFits(lo, hi) )
        {
            rangeSet(rP, (long)lo, (long)hi, rP->mz);
            return;
        }
    }
    else if( (opP[0] == 's') && (opP[2] == 'r') && (count < 18) )
    {
        rangeSet(rP, rP->lo / (1L << count), rP->hi / (1L << count), ( rP->mz || (rP->lo < 0) ));
        return;
    }
    rangeFull(rP);
}

// Finds the interval of and, ior or xor.
// A mask 0 or more bounds an and.
// Two values 0 or more give one 0 or more below the next power of two.
static void
rangeLogic(const char *opP, const DfRange *aP, const DfRange *bP, DfRange *rP)
{
long top;
long bits;
int aPos;
int bPos;

    aPos = ( (aP->lo >= 0) && !aP->mz );
    bPos = ( (bP->lo >= 0) && !bP->mz );
    if( opP[0] == 'a' )
    {
        if( aPos && bPos )
        {
            rangeSet(rP, 0, longMin(aP->hi, bP->hi), 0);
        }
        else if( aPos || bPos )
        {
            rangeSet(rP, 0, ( aPos?aP->hi:bP->hi ), 0);
        }
        else
        {
            rangeFull(rP);
            rP->mz = ( aP->mz && bP->mz );
        }
        return;
    }
    if( aPos && bPos )
    {
        top = longMax(aP->hi, bP->hi);
        for( bits = 1; (bits - 1) < top; bits <<= 1 )
        {
        }
        rangeSet(rP, 0, bits - 1, 0);
        return;
    }
    rangeFull(rP);
}

// A step's written location and its interval, for the write list.
typedef struct RangeWrite
{
    int loc;
    DfRange r;
} RangeWrite;

// Appends location l and its interval to the write list.
static void
rangePut(RangeWrite *wP, int *nP, int l, const DfRange *rP)
{
    wP[*nP].loc = l;
    wP[*nP].r = *rP;
    (*nP)++;
}

// Returns nonzero for an instruction that is a call, which returns with the
// flag clear.
static int
rangeIsCall(const Insn *iP)
{
    return ( !iP->raw && ((iP->infoP->flags & OPF_CALL) || (iP->flags & INSN_TAIL)) );
}

// Returns nonzero when the instruction at site is its block's first and the
// block is entered only from the one before it, which ends in a spa this
// way does not skip, so AC's sign is set there.
static int
rangeAfterSpa(const DfFunc *dP, int site)
{
const Block *bP;
const Block *pP;
const Insn *iP;

    bP = dP->sitesP[site].blockP;
    if( !bP || (bP->id == 0) || (dP->blockSiteP[bP->id] != site) || bP->isEntry || (bP->predCount != 1) )
    {
        return 0;
    }
    pP = bP->predPP[0];
    if( (pP->id != (bP->id - 1)) || (dP->blockSiteP[pP->id + 1] <= dP->blockSiteP[pP->id]) )
    {
        return 0;
    }
    iP = dP->sitesP[dP->blockSiteP[pP->id + 1] - 1].insnP;
    return ( !iP->raw && iP->infoP && iP->isSkip && (strcmp(iP->infoP->nameP, "spa") == 0) );
}

// Fills the write list with what the instruction at site writes that the
// range facts model, and sets AC's relation and the product's stage after
// it.
// Returns the list's length.
// Every other location it can write is forgotten.
static int
rangeModel(DfFunc *dP, DfRangeState *stP, int site, RangeWrite *wP)
{
const DfSite *sP;
const Insn *iP;
const Operand *oP;
const char *opP;
DfRange ac;
DfRange io;
DfRange m;
DfRange r;
long long lo;
long long hi;
long d;
int keepRel;
int stage;
int count;
int ovf;
int ml;
int n;
int w;

    sP = &dP->sitesP[site];
    iP = sP->insnP;
    oP = iP->operandP;
    opP = iP->infoP->nameP;
    ml = rangeWord(dP, site);
    ac = stP->rP[DFL_AC];
    io = stP->rP[DFL_IO];
    n = 0;
    keepRel = !( iP->infoP->writes & LOC_AC );
    stage = 0;
    stP->fromProduct = 0;
    count = ( (oP && (oP->kind == OPND_SHIFT))?(int)oP->bits:-1 );
    if( (strcmp(opP, "lac") == 0) || (strcmp(opP, "lio") == 0) )
    {
        if( !oP || oP->indirect )
        {
            return 0;
        }
        dfRangeOperand(dP, stP, site, &m);
        rangePut(wP, &n, ( (opP[1] == 'a')?DFL_AC:DFL_IO ), &m);
        if( (opP[1] == 'a') && (ml >= 0) )
        {
            rangeRelNone(stP);
            stP->rel = DFR_COPY;
            stP->relA = ml;
            stP->relExact = 1;
            keepRel = 1;
        }
        else if( gDfRangeUcompare && (opP[1] == 'a') && (oP->kind == OPND_CONST) && (m.lo == DF_RANGE_MAX) && (m.hi == DF_RANGE_MAX) && (stP->rel == DFR_COPY) && (stP->relA >= DFL_WORDS) && rangeAfterSpa(dP, site) )
        {
            // An unsigned compare with a constant makes a word's value whose
            // sign spa found set the largest number, the word's value
            // clamped.
            // Such a value is negative, or -0.
            w = stP->relA;
            rangeRelNone(stP);
            stP->rel = DFR_CLAMP;
            stP->relA = w;
            keepRel = 1;
        }
    }
    else if( (strcmp(opP, "law") == 0) || (strcmp(opP, "cla") == 0) || (strcmp(opP, "clc") == 0) )
    {
        if( opP[0] == 'l' )
        {
            dfRangeOperand(dP, stP, site, &m);
        }
        else
        {
            rangeSet(&m, 0, 0, (opP[1] == 'l') && (opP[2] == 'c'));
        }
        rangePut(wP, &n, DFL_AC, &m);
    }
    else if( strcmp(opP, "cli") == 0 )
    {
        rangeSet(&m, 0, 0, 0);
        rangePut(wP, &n, DFL_IO, &m);
    }
    else if( strcmp(opP, "lai") == 0 )
    {
        rangePut(wP, &n, DFL_AC, &io);
    }
    else if( strcmp(opP, "lia") == 0 )
    {
        rangePut(wP, &n, DFL_IO, &ac);
    }
    else if( strcmp(opP, "swp") == 0 )
    {
        rangePut(wP, &n, DFL_AC, &io);
        rangePut(wP, &n, DFL_IO, &ac);
    }
    else if( (strcmp(opP, "dac") == 0) || (strcmp(opP, "dio") == 0) || (strcmp(opP, "dzm") == 0) )
    {
        if( ml < 0 )
        {
            return 0;
        }
        if( opP[1] == 'a' )
        {
            m = ac;
        }
        else if( opP[1] == 'i' )
        {
            m = io;
        }
        else
        {
            rangeSet(&m, 0, 0, 0);
        }
        rangeClamp(dP, &m, ml);
        rangePut(wP, &n, ml, &m);
        if( opP[1] == 'a' )
        {
            // AC's value is the word's, its bits.
            rangeRelNone(stP);
            stP->rel = DFR_COPY;
            stP->relA = ml;
            stP->relExact = 1;
        }
        else if( (stP->rel != DFR_NONE) && ((stP->relA == ml) || (stP->relB == ml)) )
        {
            rangeRelNone(stP);
        }
        keepRel = 1;
    }
    else if( (strcmp(opP, "add") == 0) || (strcmp(opP, "sub") == 0) )
    {
        dfRangeOperand(dP, stP, site, &m);
        r.nz = 0;
        if( opP[0] == 'a' )
        {
            lo = (long long)ac.lo + m.lo;
            hi = (long long)ac.hi + m.hi;
            // Only -0 + -0 can leave -0.
            r.mz = ( ac.mz && m.mz );
        }
        else
        {
            lo = (long long)ac.lo - m.hi;
            hi = (long long)ac.hi - m.lo;
            // Only (-0) - (+0) leaves -0.
            r.mz = ( ac.mz && (m.lo <= 0) && (m.hi >= 0) );
        }
        ovf = !rangeFits(lo, hi);
        if( ovf )
        {
            rangeFull(&r);
            r.mz = ( (opP[0] == 'a')?(ac.mz && m.mz):(ac.mz && (m.lo <= 0) && (m.hi >= 0)) );
        }
        else
        {
            r.lo = (long)lo;
            r.hi = (long)hi;
        }
        rangePut(wP, &n, DFL_AC, &r);
        // The flag is set on an overflow and otherwise left.
        // Pointer arithmetic, which within C's rules never overflows, leaves
        // it.
        if( iP->flags & INSN_ADDR )
        {
            ovf = 0;
        }
        rangeSet(&r, stP->rP[DFL_OV].lo, ( ovf?1:stP->rP[DFL_OV].hi ), 0);
        rangePut(wP, &n, DFL_OV, &r);
        if( gDfRangeUcompare && (stP->rel == DFR_CLAMP) && (opP[0] == 's') && !ovf && !ac.mz && oP && !oP->indirect && ((ml >= 0) || (m.lo == m.hi)) && (ml != stP->relA) )
        {
            // The clamped word less a word or a constant, whose sign an
            // unsigned compare's skip reads.
            // Neither side is ever above 0377777, so it fits.
            w = stP->relA;
            rangeRelNone(stP);
            stP->rel = DFR_CDIFF;
            stP->relA = w;
            stP->relClamp = w;
            stP->relB = ml;
            stP->relBc = ( (ml < 0)?m.lo:0 );
            keepRel = 1;
        }
        else if( gDfRangeUcompare && (stP->rel == DFR_CDIFF) && (stP->relSign < 2) && !ovf && (ml < 0) && oP && (oP->kind == OPND_CONST) && (m.lo == m.hi) && ((stP->relA < 0) || (stP->relB < 0)) )
        {
            // AC = s(a - b) + K, s the sign relSign gives, is s(a - (b - sK)),
            // so K moves into the constant side.
            d = ( (opP[0] == 'a')?m.lo:-m.lo );
            d = ( (stP->relSign == 0)?d:-d );
            if( stP->relB < 0 )
            {
                stP->relBc -= d;
            }
            else
            {
                stP->relAc += d;
            }
            keepRel = 1;
        }
        else if( (opP[0] == 'a') && oP && (oP->kind == OPND_CONST) && ((oP->bits & 0777777UL) == 0) && (stP->rel == DFR_COPY) )
        {
            // add [0] keeps AC's value, a -0 made +0, so not its bits.
            stP->relExact = 0;
            keepRel = 1;
        }
        else if( (opP[0] == 's') && !ac.mz && oP && !oP->indirect )
        {
            // The difference whose sign a comparison reads, a word or a
            // constant on each side.
            // AC is not -0, so the subtract leaves no -0 to read as negative.
            int relA;
            long relAc;
            int ok;

            ok = 1;
            relA = -1;
            relAc = 0;
            if( stP->rel == DFR_COPY )
            {
                relA = stP->relA;
            }
            else if( ac.lo == ac.hi )
            {
                relAc = ac.lo;
            }
            else
            {
                ok = 0;
            }
            if( ok && ((ml >= 0) || (m.lo == m.hi)) && (ml != relA) )
            {
                rangeRelNone(stP);
                stP->rel = DFR_DIFF;
                stP->relA = relA;
                stP->relAc = relAc;
                stP->relB = ml;
                stP->relBc = ( (ml < 0)?m.lo:0 );
                if( !ovf )
                {
                    stP->relSign = 0;
                }
                else
                {
                    stP->relSign = ( (stP->rP[DFL_OV].hi == 0)?2:3 );
                }
                keepRel = 1;
            }
        }
    }
    else if( (strcmp(opP, "and") == 0) || (strcmp(opP, "ior") == 0) || (strcmp(opP, "xor") == 0) )
    {
        dfRangeOperand(dP, stP, site, &m);
        rangeLogic(opP, &ac, &m, &r);
        rangePut(wP, &n, DFL_AC, &r);
    }
    else if( strcmp(opP, "cma") == 0 )
    {
        rangeSet(&r, -ac.hi, -ac.lo, ( (ac.lo <= 0) && (ac.hi >= 0) ));
        rangePut(wP, &n, DFL_AC, &r);
        if( (stP->rel == DFR_DIFF) && (stP->relSign < 2) )
        {
            // The sign turned over, right again after an overflow.
            stP->relSign = !stP->relSign;
            keepRel = 1;
        }
        else if( gDfRangeUcompare && (stP->rel == DFR_CDIFF) && (stP->relSign < 2) )
        {
            stP->relSign = !stP->relSign;
            keepRel = 1;
        }
        else if( gDfRangeUcompare && (stP->rel == DFR_CLAMP) )
        {
            // 0 less the clamped word, as an unsigned <= or > with a
            // constant takes it before adding the constant.
            // A clamped 0 leaves -0 here, so no skip reads this sign before
            // that add.
            // narrowAc reads no sign of an AC that can be -0.
            w = stP->relA;
            rangeRelNone(stP);
            stP->rel = DFR_CDIFF;
            stP->relA = -1;
            stP->relAc = 0;
            stP->relB = w;
            stP->relClamp = w;
            keepRel = 1;
        }
    }
    else if( (strcmp(opP, "idx") == 0) || (strcmp(opP, "isp") == 0) )
    {
        if( !oP || oP->indirect || (sP->memLoc < 0) )
        {
            return 0;
        }
        dfRangeOperand(dP, stP, site, &m);
        if( m.hi >= DF_RANGE_MAX )
        {
            // 0377777 steps to -0377777.
            // No step leaves -0.
            rangeSet(&r, -DF_RANGE_MAX, DF_RANGE_MAX, 0);
        }
        else
        {
            rangeSet(&r, m.lo + 1, m.hi + 1, 0);
        }
        if( ml >= 0 )
        {
            rangeClamp(dP, &r, ml);
            rangePut(wP, &n, ml, &r);
            rangeRelNone(stP);
            stP->rel = DFR_COPY;
            stP->relA = ml;
            stP->relExact = 1;
            keepRel = 1;
        }
        rangePut(wP, &n, DFL_AC, &r);
    }
    else if( strcmp(opP, "mul") == 0 )
    {
        dfRangeOperand(dP, stP, site, &m);
        rangeProduct(&ac, &m, &stP->prod);
        stP->prodNonNeg = ( ((ac.lo >= 0) && (m.lo >= 0)) || ((ac.hi <= 0) && (m.hi <= 0)) || ((stP->rel == DFR_COPY) && (ml >= 0) && (stP->relA == ml)) );
        if( gDfRangeMulSign )
        {
            stP->prodNonNeg = 1;
        }
        rangeHigh(&ac, &m, &r);
        rangePut(wP, &n, DFL_AC, &r);
        rangeFull(&r);
        rangePut(wP, &n, DFL_IO, &r);
        stage = 1;
    }
    else if( (strcmp(opP, "scl") == 0) && (stP->mulStage == 1) && (count == 9) )
    {
        rangeFull(&r);
        rangePut(wP, &n, DFL_AC, &r);
        rangePut(wP, &n, DFL_IO, &r);
        stage = 2;
    }
    else if( (strcmp(opP, "scl") == 0) && (stP->mulStage == 2) && (count == 8) )
    {
        // The product's low 17 bits with its sign, the product when it
        // fits.
        // A product that cannot be negative is never -0.
        if( rangeFits(stP->prod.lo, stP->prod.hi) )
        {
            rangeSet(&r, stP->prod.lo, stP->prod.hi, 0);
        }
        else if( gDfRangeTrustMul )
        {
            rangeSet(&r, longMax(stP->prod.lo, -DF_RANGE_MAX), longMin(stP->prod.hi, DF_RANGE_MAX), 0);
        }
        else if( stP->prodNonNeg )
        {
            rangeSet(&r, 0, DF_RANGE_MAX, 0);
        }
        else
        {
            rangeFull(&r);
        }
        rangePut(wP, &n, DFL_AC, &r);
        rangeFull(&r);
        rangePut(wP, &n, DFL_IO, &r);
        stP->fromProduct = 1;
    }
    else if( gDfRangeDiv && (strcmp(opP, "scr") == 0) && (count == 9) && (ac.lo >= 0) && !ac.mz && (io.lo >= 0) && !io.mz )
    {
        // An int's dividend a, 0 or more, is in AC, and IO's sign is clear.
        // The pair shifted 17 places right is a as div wants it, a in IO's
        // top 17 bits over a zero AC, whatever IO's other bits are.
        // gen.c's genDiv has a in both.
        stP->prod = ac;
        rangeShift(&ac, "sar", 9);
        rangePut(wP, &n, DFL_AC, &ac);
        rangeFull(&r);
        rangePut(wP, &n, DFL_IO, &r);
        stage = 3;
    }
    else if( gDfRangeDiv && (strcmp(opP, "scr") == 0) && (count == 8) && (stP->mulStage == 3) )
    {
        rangeSet(&r, 0, 0, 0);
        rangePut(wP, &n, DFL_AC, &r);
        rangeFull(&r);
        rangePut(wP, &n, DFL_IO, &r);
        stage = 4;
    }
    else if( gDfRangeDiv && (strcmp(opP, "scl") == 0) && (count == 1) && (ac.lo == 0) && (ac.hi == 0) && !ac.mz && (io.lo >= 0) && !io.mz )
    {
        // An unsigned dividend below 2^17 in IO over a +0 AC, shifted one
        // place left as div wants it.
        // IO's clear sign leaves AC +0.
        stP->prod = io;
        rangePut(wP, &n, DFL_AC, &ac);
        rangeFull(&r);
        rangePut(wP, &n, DFL_IO, &r);
        stage = 4;
    }
    else if( gDfRangeDiv && (strcmp(opP, "div") == 0) && (stP->mulStage == 4) )
    {
        // a / b in AC and a % b in IO, a 0 or more and b 1 or more, a
        // division that never fails, so div skips, as narrowEdge has it.
        // Neither is ever -0, a quotient's sign being a's and b's and a
        // remainder's a's.
        dfRangeOperand(dP, stP, site, &m);
        if( (m.lo >= 1) && !m.mz )
        {
            rangeSet(&r, stP->prod.lo / m.hi, stP->prod.hi / m.lo, 0);
            rangePut(wP, &n, DFL_AC, &r);
            rangeSet(&r, 0, longMin(stP->prod.hi, m.hi - 1), 0);
            rangePut(wP, &n, DFL_IO, &r);
            stage = 5;
        }
    }
    else if( (count >= 0) && (strlen(opP) == 3) && strchr("rs", opP[0]) && strchr("ai", opP[1]) && strchr("lr", opP[2]) )
    {
        // ral rar sal sar on AC, ril rir sil sir on IO.
        r = ( (opP[1] == 'a')?ac:io );
        rangeShift(&r, ( (opP[0] == 'r')?"ral":((opP[2] == 'l')?"sal":"sar") ), count);
        if( opP[0] == 'r' )
        {
            rangeFull(&r);
        }
        rangePut(wP, &n, ( (opP[1] == 'a')?DFL_AC:DFL_IO ), &r);
    }
    else if( strcmp(opP, "szo i spa sma") == 0 )
    {
        // The flag clear, gen.c's CLEAR_OV, never skips, so it has one way
        // out, the flag 0 on it.
        rangeSet(&r, 0, 0, 0);
        rangePut(wP, &n, DFL_OV, &r);
        keepRel = 1;
    }
    else if( strncmp(opP, "szo", 3) == 0 )
    {
        // Either way it skips, the flag is cleared, but on the ways out,
        // which narrowEdge reads first.
        rangePut(wP, &n, DFL_OV, &stP->rP[DFL_OV]);
        keepRel = 1;
    }
    else if( rangeIsCall(iP) )
    {
        // The flag comes back clear.
        rangeSet(&r, 0, 0, 0);
        rangePut(wP, &n, DFL_OV, &r);
    }
    if( !keepRel )
    {
        rangeRelNone(stP);
    }
    stP->mulStage = stage;
    return n;
}

// Runs the state past the instruction at site, with what it models, every
// other location it can write forgotten.
void
dfRangesStep(DfFunc *dP, DfRangeState *stP, int site)
{
const DfSite *sP;
const Insn *iP;
RangeWrite w[4];
int isCall;
int n;
int l;
int i;

    if( !stP->reached )
    {
        return;
    }
    sP = &dP->sitesP[site];
    iP = sP->insnP;
    n = 0;
    // A KEEP instruction is modeled as any other.
    // What keeps it intact is that no rule rewrites it, while what it
    // computes is known.
    // The exception is the words a volatile object can hold, which no range
    // fact names, by rangeNoFact.
    if( !iP->raw && (!(iP->flags & INSN_KEEP) || gDfRangeVolatile) )
    {
        n = rangeModel(dP, stP, site, w);
    }
    else
    {
        rangeRelNone(stP);
        stP->mulStage = 0;
        stP->fromProduct = 0;
    }
    isCall = ( !iP->raw && rangeIsCall(iP) );
    for( l = setNext(sP->mayP, dP->locCount, 0); l >= 0; l = setNext(sP->mayP, dP->locCount, l + 1) )
    {
        if( (stP->rel != DFR_NONE) && ((l == stP->relA) || (l == stP->relB)) )
        {
            // A word of AC's relation written by something else.
            for( i = 0; (i < n) && (w[i].loc != l); i++ )
            {
            }
            if( i == n )
            {
                rangeRelNone(stP);
            }
        }
        if( isCall && gDfRangeOverCall && (l >= DFL_WORDS) )
        {
            continue;
        }
        for( i = 0; (i < n) && (w[i].loc != l); i++ )
        {
        }
        if( i == n )
        {
            rangeForget(dP, stP, l);
            if( l == DFL_AC )
            {
                rangeRelNone(stP);
            }
        }
    }
    if( !iP->raw && (sP->memLoc >= 0) && (dP->locsP[sP->memLoc].cls == DFC_ABS) && (iP->infoP->writes & LOC_MEM) )
    {
        // A word at a number can be any named word.
        for( l = DFL_WORDS; l < dP->locCount; l++ )
        {
            rangeForget(dP, stP, l);
        }
        rangeRelNone(stP);
    }
    for( i = 0; i < n; i++ )
    {
        stP->rP[w[i].loc] = w[i].r;
    }
}

// Finds the interval of a side of AC's difference, its word's or its
// constant.
static void
relSide(const DfRangeState *stP, int l, long c, DfRange *rP)
{
    if( l >= 0 )
    {
        *rP = stP->rP[l];
    }
    else
    {
        rangeSet(rP, c, c, 0);
    }
}

// Narrows a and b by AC's sign, a - b's, as narrowAc's how gives it.
// how is 'p' for a >= b, 'm' for a < b, 'g' for a > b, 'l' for a <= b, and
// any other for a == b.
// Returns zero when no value can take this way, else nonzero.
static int
diffNarrow(int how, DfRange *aP, DfRange *bP)
{
    if( how == 'p' )
    {
        aP->lo = longMax(aP->lo, bP->lo);
        bP->hi = longMin(bP->hi, aP->hi);
    }
    else if( how == 'm' )
    {
        aP->hi = longMin(aP->hi, bP->hi - 1);
        bP->lo = longMax(bP->lo, aP->lo + 1);
    }
    else if( how == 'g' )
    {
        aP->lo = longMax(aP->lo, bP->lo + 1);
        bP->hi = longMin(bP->hi, aP->hi - 1);
    }
    else if( how == 'l' )
    {
        aP->hi = longMin(aP->hi, bP->hi);
        bP->lo = longMax(bP->lo, aP->lo);
    }
    else
    {
        aP->lo = longMax(aP->lo, bP->lo);
        aP->hi = longMin(aP->hi, bP->hi);
        bP->lo = aP->lo;
        bP->hi = aP->hi;
    }
    return ( !rangeEmpty(aP) && !rangeEmpty(bP) );
}

// Narrows a word's interval to *rP's bounds.
// Returns zero when none is left, else nonzero.
static int
rangeNarrowTo(DfRange *xP, const DfRange *rP)
{
    xP->lo = longMax(xP->lo, rP->lo);
    xP->hi = longMin(xP->hi, rP->hi);
    return !rangeEmpty(xP);
}

// Finds in *rP word w's value clamped, as DFR_CLAMP has it.
// It is the value itself where w is 0 or more and not -0, 0377777 where it
// is below 0 or -0, and the hull of the two otherwise.
// A -0 is never on the copy's side, as rangeClampSide has it.
static void
clampSide(const DfRangeState *stP, int w, DfRange *rP)
{
const DfRange *xP;

    xP = &stP->rP[w];
    if( (xP->lo >= 0) && !xP->mz )
    {
        *rP = *xP;
    }
    else if( xP->hi < 0 )
    {
        rangeSet(rP, DF_RANGE_MAX, DF_RANGE_MAX, 0);
    }
    else
    {
        rangeSet(rP, longMax(xP->lo, 0), DF_RANGE_MAX, 0);
    }
    rP->nz = 0;
}

// Narrows word w by its clamped value's new interval *rP.
// Below 0377777, it is no clamp of a negative value or of -0, so w's value
// is the interval's, never -0.
// Otherwise only a w that is 0 or more and not -0 takes the interval's low
// bound.
// Returns zero when no value can take this way, else nonzero.
static int
clampNarrow(DfRangeState *stP, int w, const DfRange *rP)
{
DfRange *xP;

    xP = &stP->rP[w];
    if( rP->hi < DF_RANGE_MAX )
    {
        xP->lo = longMax(xP->lo, longMax(rP->lo, 0));
        xP->hi = longMin(xP->hi, rP->hi);
        xP->mz = 0;
    }
    else if( (xP->lo >= 0) && !xP->mz )
    {
        xP->lo = longMax(xP->lo, rP->lo);
    }
    return !rangeEmpty(xP);
}

// Narrows the state, and the words of AC's relation, by what a skip found
// of AC on one way out of it.
// Returns zero when no value can take this way, else 1.
static int
narrowAc(DfRangeState *stP, int how)
{
DfRange *acP;
DfRange *xP;
DfRange a;
DfRange b;
int mz;

    acP = &stP->rP[DFL_AC];
    mz = acP->mz;
    // how is one of these:
    // - 'p' AC's sign clear.
    // - 'm' AC's sign set.
    // - 'z' AC +0.
    // - 'n' AC not +0, though it can still be -0.
    // - 'g' AC above 0.
    // - 'l' AC 0 or below, -0 included.
    switch( how )
    {
    case 'p':
        acP->lo = longMax(acP->lo, 0);
        acP->mz = 0;
        break;
    case 'm':
        acP->hi = longMin(acP->hi, ( mz?0:-1 ));
        break;
    case 'g':
        acP->lo = longMax(acP->lo, 1);
        acP->mz = 0;
        acP->nz = 1;
        break;
    case 'l':
        acP->hi = longMin(acP->hi, 0);
        break;
    case 'z':
        acP->lo = longMax(acP->lo, 0);
        acP->hi = longMin(acP->hi, 0);
        acP->mz = 0;
        acP->nz = 0;
        break;
    default:
        if( !mz )
        {
            if( acP->lo == 0 )
            {
                acP->lo = 1;
            }
            if( acP->hi == 0 )
            {
                acP->hi = -1;
            }
        }
        acP->nz = 1;
        break;
    }
    if( rangeEmpty(acP) )
    {
        return 0;
    }
    if( stP->rel == DFR_CLAMP )
    {
        // AC is the word's value clamped.
        return clampNarrow(stP, stP->relA, acP);
    }
    if( (stP->rel == DFR_COPY) && (stP->relA >= DFL_WORDS) )
    {
        // The word's value is AC's, which can be +0 where the word is -0.
        xP = &stP->rP[stP->relA];
        switch( how )
        {
        case 'p':
            xP->lo = longMax(xP->lo, 0);
            break;
        case 'm':
            xP->hi = longMin(xP->hi, ( mz?0:-1 ));
            break;
        case 'g':
            xP->lo = longMax(xP->lo, 1);
            xP->mz = 0;
            xP->nz = 1;
            break;
        case 'l':
            xP->hi = longMin(xP->hi, 0);
            break;
        case 'z':
            xP->lo = longMax(xP->lo, 0);
            xP->hi = longMin(xP->hi, 0);
            xP->nz = 0;
            break;
        default:
            if( !mz )
            {
                if( xP->lo == 0 )
                {
                    xP->lo = 1;
                }
                if( xP->hi == 0 )
                {
                    xP->hi = -1;
                }
                xP->mz = 0;
            }
            // AC is the word's value, +0 where the word is +0, so the
            // word is also not +0.
            xP->nz = 1;
            break;
        }
        return !rangeEmpty(xP);
    }
    if( (stP->rel == DFR_DIFF) && (stP->relSign == 0) && (how != 'n') )
    {
        // AC's sign is a - b's, which says a >= b, a < b, or a == b.
        relSide(stP, stP->relA, stP->relAc, &a);
        relSide(stP, stP->relB, stP->relBc, &b);
        if( !diffNarrow(how, &a, &b) )
        {
            return 0;
        }
        if( stP->relA >= 0 )
        {
            stP->rP[stP->relA].lo = a.lo;
            stP->rP[stP->relA].hi = a.hi;
        }
        if( stP->relB >= 0 )
        {
            stP->rP[stP->relB].lo = b.lo;
            stP->rP[stP->relB].hi = b.hi;
        }
    }
    if( (stP->rel == DFR_CDIFF) && (stP->relSign < 2) && (how != 'n') && !mz )
    {
        // As DFR_DIFF's, with AC's sign the opposite of a - b's when
        // relSign is 1, and the clamped word narrowed by clampNarrow.
        // An AC that can be -0, a clamped 0 turned over by cma, says
        // nothing.
        if( stP->relSign == 1 )
        {
            how = ( (how == 'p')?'l':((how == 'm')?'g':((how == 'g')?'m':((how == 'l')?'p':how))) );
        }
        if( stP->relA == stP->relClamp )
        {
            clampSide(stP, stP->relA, &a);
        }
        else
        {
            relSide(stP, stP->relA, stP->relAc, &a);
        }
        if( stP->relB == stP->relClamp )
        {
            clampSide(stP, stP->relB, &b);
        }
        else
        {
            relSide(stP, stP->relB, stP->relBc, &b);
        }
        if( !diffNarrow(how, &a, &b) )
        {
            return 0;
        }
        if( (stP->relA >= 0) && !((stP->relA == stP->relClamp) ? clampNarrow(stP, stP->relA, &a) : rangeNarrowTo(&stP->rP[stP->relA], &a)) )
        {
            return 0;
        }
        if( (stP->relB >= 0) && !((stP->relB == stP->relClamp) ? clampNarrow(stP, stP->relB, &b) : rangeNarrowTo(&stP->rP[stP->relB], &b)) )
        {
            return 0;
        }
    }
    return 1;
}

// Narrows the state on one way out of the skip that ends block bP, skipped
// when the way is past the instruction after the skip.
// Returns zero when no value can take this way, else nonzero.
static int
narrowEdge(DfFunc *dP, const Block *bP, DfRangeState *stP, int skipped)
{
const Insn *iP;
const char *opP;
DfRange m;
DfRange *rP;
int site;
int cond;
int l;

    if( dP->blockSiteP[bP->id + 1] <= dP->blockSiteP[bP->id] )
    {
        return 1;
    }
    site = dP->blockSiteP[bP->id + 1] - 1;
    iP = dP->sitesP[site].insnP;
    // A KEEP skip reads AC as any other, its volatile operand known to be
    // nothing, as dfRangesStep has it.
    if( iP->raw || !iP->infoP || !(iP->infoP->flags & OPF_SKIP) || !iP->isSkip || ((iP->flags & INSN_KEEP) && !gDfRangeVolatile) )
    {
        return 1;
    }
    opP = iP->infoP->nameP;
    if( strcmp(opP, "div") == 0 )
    {
        // A division that cannot fail always skips, so the way into
        // __fdiv is no way.
        return ( skipped || (stP->mulStage != 5) );
    }
    // The skip's condition holds on this way when skipped, or when not
    // skipped under an inverted skip.
    cond = ( skipped != (strstr(opP, " i") != NULL) );
    if( strncmp(opP, "szo", 3) == 0 )
    {
        // The way the flag cannot take is no way.
        // Either way the flag is then clear.
        rP = &stP->rP[DFL_OV];
        if( (cond && (rP->lo > 0)) || (!cond && (rP->hi == 0)) )
        {
            return 0;
        }
        rangeSet(rP, 0, 0, 0);
        if( (stP->rel == DFR_DIFF) && (stP->relSign >= 2) )
        {
            // Clear, the subtract did not overflow and its sign is right.
            // Set, with the flag clear before it, it did, and is wrong.
            // Set, with the flag perhaps set before it, it is not known.
            if( cond )
            {
                stP->relSign = 0;
            }
            else if( stP->relSign == 2 )
            {
                stP->relSign = 1;
            }
            else
            {
                rangeRelNone(stP);
            }
        }
        return 1;
    }
    if( strncmp(opP, "sza sma", 7) == 0 )
    {
        // AC 0 or below, -0 with it, or above 0.
        return narrowAc(stP, ( cond?'l':'g' ));
    }
    if( (strncmp(opP, "spa", 3) == 0) || (strncmp(opP, "sma", 3) == 0) )
    {
        return narrowAc(stP, ( (cond == (opP[1] == 'p'))?'p':'m' ));
    }
    if( strncmp(opP, "sza", 3) == 0 )
    {
        return narrowAc(stP, ( cond?'z':'n' ));
    }
    if( strncmp(opP, "spi", 3) == 0 )
    {
        rP = &stP->rP[DFL_IO];
        if( cond )
        {
            rP->lo = longMax(rP->lo, 0);
            rP->mz = 0;
        }
        else
        {
            rP->hi = longMin(rP->hi, ( rP->mz?0:-1 ));
        }
        return !rangeEmpty(rP);
    }
    if( strcmp(opP, "isp") == 0 )
    {
        // It skips when the word it stepped, also in AC, is 0 or more.
        l = rangeWord(dP, site);
        rP = &stP->rP[DFL_AC];
        if( cond )
        {
            rP->lo = longMax(rP->lo, 0);
        }
        else
        {
            rP->hi = longMin(rP->hi, -1);
        }
        if( l >= 0 )
        {
            stP->rP[l].lo = rP->lo;
            stP->rP[l].hi = rP->hi;
        }
        return !rangeEmpty(rP);
    }
    if( (strcmp(opP, "sas") == 0) || (strcmp(opP, "sad") == 0) )
    {
        // sas skips when AC's bits are the operand's, sad when they differ.
        // The same bits are the same value.
        // Different bits differ in value unless one is -0, so only a
        // constant other than 0 is taken out of AC's interval.
        dfRangeOperand(dP, stP, site, &m);
        l = rangeWord(dP, site);
        rP = &stP->rP[DFL_AC];
        if( cond == (opP[2] == 's') )
        {
            rP->lo = longMax(rP->lo, m.lo);
            rP->hi = longMin(rP->hi, m.hi);
            if( l >= 0 )
            {
                stP->rP[l].lo = rP->lo;
                stP->rP[l].hi = rP->hi;
            }
            if( (stP->rel == DFR_COPY) && (stP->relA >= DFL_WORDS) && !rangeEmpty(rP) )
            {
                stP->rP[stP->relA].lo = longMax(stP->rP[stP->relA].lo, rP->lo);
                stP->rP[stP->relA].hi = longMin(stP->rP[stP->relA].hi, rP->hi);
                if( rangeEmpty(&stP->rP[stP->relA]) )
                {
                    return 0;
                }
            }
        }
        else if( (m.lo == m.hi) && (m.lo != 0) )
        {
            if( rP->lo == m.lo )
            {
                rP->lo++;
            }
            if( rP->hi == m.lo )
            {
                rP->hi--;
            }
        }
        return !rangeEmpty(rP);
    }
    return 1;
}

// Finds in *stP the state on the edge from block bP to block toP, from the
// state after bP's last site.
static void
rangeEdge(DfFunc *dP, const Block *bP, const Block *toP, const DfRangeState *outP, DfRangeState *stP)
{
const Flow *flowP;
int notSkipped;
int skipped;

    rangeCopy(dP, stP, outP);
    if( !stP->reached )
    {
        return;
    }
    flowP = dP->flowP;
    // After a skip the next block is the way the skip does not take, the
    // one after it the way it does.
    notSkipped = ( (bP->id + 1 < flowP->count) && (toP->id == bP->id + 1) );
    skipped = ( (bP->id + 2 < flowP->count) && (toP->id == bP->id + 2) );
    if( notSkipped == skipped )
    {
        return;
    }
    if( !narrowEdge(dP, bP, stP, skipped) )
    {
        rangeUnreached(dP, stP);
    }
}

// Frees the range facts, which can be NULL.
static void
rangesFree(DfRanges *rsP)
{
int b;

    if( !rsP )
    {
        return;
    }
    for( b = 0; b < rsP->count; b++ )
    {
        dfRangesLeave(rsP->inPP[b]);
        dfRangesLeave(rsP->outPP[b]);
    }
    free(rsP->inPP);
    free(rsP->outPP);
    free(rsP);
}

// Sets in *newP, at the head bP of loop lP, each word of keepP to what the
// ways in from outside the loop give it.
// *wayP and *edgeP are the room to join them.
static void
rangeWayIn(DfFunc *dP, const DfRanges *rsP, const Block *bP, const DfLoop *lP, const DfWord *keepP, DfRangeState *newP, DfRangeState *wayP, DfRangeState *edgeP)
{
const Block *predP;
int i;
int l;

    rangeUnreached(dP, wayP);
    if( bP->isEntry )
    {
        rangeEntry(dP, bP, edgeP);
        rangeJoin(dP, wayP, edgeP);
    }
    for( i = 0; i < bP->predCount; i++ )
    {
        predP = bP->predPP[i];
        if( !setHas(lP->inP, predP->id) )
        {
            rangeEdge(dP, predP, bP, rsP->outPP[predP->id], edgeP);
            rangeJoin(dP, wayP, edgeP);
        }
    }
    if( !newP->reached || !wayP->reached )
    {
        return;
    }
    for( l = setNext(keepP, dP->locCount, 0); l >= 0; l = setNext(keepP, dP->locCount, l + 1) )
    {
        newP->rP[l] = wayP->rP[l];
    }
}

// Runs one round over the blocks in the list's order, widening at a block
// of widenAtP once it has changed DF_RANGE_WIDEN times.
// Returns nonzero when a state changed.
static int
rangeRound(DfFunc *dP, DfRanges *rsP, int *updatesP, const char *widenAtP, DfWord **keepPP, const int *headLoopP, int widen, DfRangeState *newP, DfRangeState *edgeP, DfRangeState *wayP, char *doneP)
{
const Flow *flowP;
const Block *bP;
int changed;
int b;
int i;
int s;

    flowP = dP->flowP;
    changed = 0;
    for( b = 0; b < flowP->count; b++ )
    {
        bP = flowP->blocksPP[b];
        rangeUnreached(dP, newP);
        if( bP->isEntry )
        {
            rangeEntry(dP, bP, edgeP);
            rangeJoin(dP, newP, edgeP);
        }
        for( i = 0; i < bP->predCount; i++ )
        {
            rangeEdge(dP, bP->predPP[i], bP, rsP->outPP[bP->predPP[i]->id], edgeP);
            rangeJoin(dP, newP, edgeP);
        }
        // A loop's head, keepPP by its id not NULL, takes the words of that
        // set from its ways in alone, headLoopP by its id its loop's number.
        if( keepPP[b] )
        {
            rangeWayIn(dP, rsP, bP, &dP->loopsP->loopsP[headLoopP[b]], keepPP[b], newP, wayP, edgeP);
        }
        if( widen && widenAtP[b] && (updatesP[b] >= DF_RANGE_WIDEN) )
        {
            rangeWiden(dP, newP, rsP->inPP[b], keepPP[b]);
        }
        // A block of doneP whose state in is unchanged is not run through
        // again, as in dfSolve, since its sites give the state out it holds.
        if( !rangeStateEqual(dP, newP, rsP->inPP[b]) )
        {
            rangeCopy(dP, rsP->inPP[b], newP);
            updatesP[b]++;
            changed = 1;
        }
        else if( doneP[b] )
        {
            continue;
        }
        doneP[b] = 1;
        rangeCopy(dP, newP, rsP->inPP[b]);
        for( s = dP->blockSiteP[b]; s < dP->blockSiteP[b + 1]; s++ )
        {
            dfRangesStep(dP, newP, s);
        }
        if( !rangeStateEqual(dP, newP, rsP->outPP[b]) )
        {
            rangeCopy(dP, rsP->outPP[b], newP);
            changed = 1;
        }
    }
    return changed;
}

// Returns the words the loop's head takes from its ways in alone, newly
// allocated.
// They are each word a fact can name that no site of the loop can write,
// the same question loops.c's loopInvariant asks.
static DfWord *
rangeKeepSet(const DfFunc *dP, const DfLoop *lP)
{
DfWord *keepP;
DfWord *writtenP;
DfWord *exitReadsP;
int i;
int s;
int l;

    writtenP = setNew(dP->words);
    for( i = 0; i < lP->blockCount; i++ )
    {
        for( s = dP->blockSiteP[lP->blocksP[i]]; s < dP->blockSiteP[lP->blocksP[i] + 1]; s++ )
        {
            setOr(writtenP, dP->sitesP[s].mayP, dP->words);
        }
    }
    // -fcontrol-range-keep-written also takes, in an inner loop, a word the
    // loop writes but its exits do not read.
    // An outer counter the inner loop steps then keeps, after it, the range
    // it had before it.
    // An outermost loop, and a word the exits read, stay out.
    // A loop's test, which can read its counter through AC after an idx,
    // would otherwise be decided by the counter's first value and never end.
    exitReadsP = setNew(dP->words);
    if( gDfRangeKeepWritten && (lP->parent >= 0) )
    {
        for( i = 0; i < lP->exitCount; i++ )
        {
            for( s = dP->blockSiteP[lP->exitFromP[i]]; s < dP->blockSiteP[lP->exitFromP[i] + 1]; s++ )
            {
                setOr(exitReadsP, dP->sitesP[s].readsP, dP->words);
            }
        }
        setAnd(writtenP, exitReadsP, dP->words);
    }
    keepP = setNew(dP->words);
    for( l = DFL_WORDS; l < dP->locCount; l++ )
    {
        if( !dP->locsP[l].rangeNoFact && !setHas(writtenP, l) )
        {
            setAdd(keepP, l);
        }
    }
    free(writtenP);
    free(exitReadsP);
    return keepP;
}

// Finds the range facts of the function into dP->rangesP, NULL when they do
// not settle.
void
dfRanges(DfFunc *dP)
{
const Flow *flowP;
DfRanges *rsP;
DfRangeState *newP;
DfRangeState *edgeP;
DfRangeState *wayP;
DfWord **keepPP;
int *headLoopP;
int *updatesP;
char *widenAtP;
char *doneP;
int round;
int b;
int i;

    flowP = dP->flowP;
    rsP = dfAlloc(sizeof(DfRanges));
    rsP->count = flowP->count;
    rsP->inPP = dfAlloc((size_t)(flowP->count + 1) * sizeof(DfRangeState *));
    rsP->outPP = dfAlloc((size_t)(flowP->count + 1) * sizeof(DfRangeState *));
    updatesP = dfAlloc((size_t)(flowP->count + 1) * sizeof(int));
    widenAtP = dfAlloc((size_t)flowP->count + 1);
    doneP = dfAlloc((size_t)flowP->count + 1);
    // Widened are a natural loop's head, where its test then bounds the
    // body, and a block of no natural loop that is entered from later in the
    // list, so a cycle no back edge closes also widens.
    dfLoopsTake(dP);
    for( b = 0; b < flowP->count; b++ )
    {
        rsP->inPP[b] = rangeStateNew(dP);
        rsP->outPP[b] = rangeStateNew(dP);
        rangeUnreached(dP, rsP->inPP[b]);
        rangeUnreached(dP, rsP->outPP[b]);
        if( dP->loopsP->innermostP[b] >= 0 )
        {
            continue;
        }
        for( i = 0; i < flowP->blocksPP[b]->predCount; i++ )
        {
            if( flowP->blocksPP[b]->predPP[i]->id >= b )
            {
                widenAtP[b] = 1;
            }
        }
    }
    keepPP = dfAlloc((size_t)(flowP->count + 1) * sizeof(DfWord *));
    headLoopP = dfAlloc((size_t)(flowP->count + 1) * sizeof(int));
    for( i = 0; i < dP->loopsP->count; i++ )
    {
        widenAtP[dP->loopsP->loopsP[i].head] = 1;
        if( gDfRangeKeep )
        {
            headLoopP[dP->loopsP->loopsP[i].head] = i;
            keepPP[dP->loopsP->loopsP[i].head] = rangeKeepSet(dP, &dP->loopsP->loopsP[i]);
        }
    }
    newP = rangeStateNew(dP);
    edgeP = rangeStateNew(dP);
    wayP = rangeStateNew(dP);
    for( round = 0; round < DF_RANGE_ROUNDS; round++ )
    {
        if( !rangeRound(dP, rsP, updatesP, widenAtP, keepPP, headLoopP, 1, newP, edgeP, wayP, doneP) )
        {
            break;
        }
    }
    if( round == DF_RANGE_ROUNDS )
    {
        rangesFree(rsP);
        rsP = NULL;
    }
    else
    {
        for( round = 0; round < DF_RANGE_NARROW; round++ )
        {
            if( !rangeRound(dP, rsP, updatesP, widenAtP, keepPP, headLoopP, 0, newP, edgeP, wayP, doneP) )
            {
                break;
            }
        }
    }
    dfRangesLeave(newP);
    dfRangesLeave(edgeP);
    dfRangesLeave(wayP);
    for( b = 0; b < flowP->count; b++ )
    {
        free(keepPP[b]);
    }
    free(keepPP);
    free(headLoopP);
    free(updatesP);
    free(widenAtP);
    free(doneP);
    dP->rangesP = rsP;
}

// Returns a copy of the state where block bP starts, newly allocated, or
// NULL when no path reaches it or there are no range facts.
DfRangeState *
dfRangesEnter(DfFunc *dP, const Block *bP)
{
DfRangeState *stP;

    if( !dP->rangesP || !dP->rangesP->inPP[bP->id]->reached )
    {
        return NULL;
    }
    stP = rangeStateNew(dP);
    rangeCopy(dP, stP, dP->rangesP->inPP[bP->id]);
    return stP;
}

// Returns a new state no path reaches, room for dfRangesAt and dfRangesEdge
// to fill.
DfRangeState *
dfRangesNew(DfFunc *dP)
{
DfRangeState *stP;

    stP = rangeStateNew(dP);
    rangeUnreached(dP, stP);
    return stP;
}

// Puts into *stP the state where block bP starts on every path.
// With no range facts, or none reaching it, the state is one where nothing
// is known.
// A caller following one path, such as frames.c's warning, can narrow it
// further.
void
dfRangesAt(DfFunc *dP, const Block *bP, DfRangeState *stP)
{
int l;

    if( dP->rangesP && dP->rangesP->inPP[bP->id]->reached )
    {
        rangeCopy(dP, stP, dP->rangesP->inPP[bP->id]);
        return;
    }
    rangeUnreached(dP, stP);
    stP->reached = 1;
    for( l = 0; l < dP->locCount; l++ )
    {
        rangeForget(dP, stP, l);
    }
}

// Puts into *stP the state on the edge from block bP to block toP, *outP
// being the state after bP's last site.
// Returns zero when no value can take the edge, else nonzero.
int
dfRangesEdge(DfFunc *dP, const Block *bP, const Block *toP, const DfRangeState *outP, DfRangeState *stP)
{
    rangeEdge(dP, bP, toP, outP, stP);
    return stP->reached;
}

// The available expressions.

static void resultFree(DfResult *rP, int count);

// Returns a new empty table of count classes, for opt.c to fill with each
// class's reads and each site's ends.
DfAvail *
dfAvailNew(const DfFunc *dP, int count)
{
DfAvail *aP;
int i;

    aP = dfAlloc(sizeof(DfAvail));
    aP->count = count;
    aP->words = ( (count + DF_WORD_BITS - 1) / DF_WORD_BITS );
    if( aP->words == 0 )
    {
        aP->words = 1;
    }
    aP->namesPP = dfAlloc(((size_t)count + 1) * sizeof(const char *));
    aP->readsPP = dfAlloc(((size_t)count + 1) * sizeof(DfWord *));
    for( i = 0; i < count; i++ )
    {
        aP->readsPP[i] = setNew(dP->words);
    }
    aP->gensPP = dfAlloc(((size_t)dP->siteCount + 1) * sizeof(DfWord *));
    for( i = 0; i < dP->siteCount; i++ )
    {
        aP->gensPP[i] = setNew(aP->words);
    }
    return aP;
}

// Frees an available expressions table, which can be NULL.
static void
availFree(DfAvail *aP, const DfFunc *dP)
{
int i;

    if( !aP )
    {
        return;
    }
    for( i = 0; i < aP->count; i++ )
    {
        free(aP->readsPP[i]);
    }
    for( i = 0; i < dP->siteCount; i++ )
    {
        free(aP->gensPP[i]);
    }
    free(aP->namesPP);
    free(aP->readsPP);
    free(aP->gensPP);
    resultFree(aP->resultP, dP->flowP->count);
    free(aP);
}

// Returns nonzero when the site can write a location class cls reads,
// which ends its availability.
// Under -fcontrol-cse-no-kill none does.
int
dfAvailKills(const DfFunc *dP, const DfAvail *aP, int site, int cls)
{
const DfWord *mayP;
const DfWord *readsP;
int w;

    if( gDfAvailNoKill )
    {
        return 0;
    }
    mayP = dP->sitesP[site].mayP;
    readsP = aP->readsPP[cls];
    for( w = 0; w < dP->words; w++ )
    {
        if( mayP[w] & readsP[w] )
        {
            return 1;
        }
    }
    return 0;
}

// Runs setP forward through one site.
// The classes it can write a read of end, then those a run of which ends at
// it begin.
void
dfAvailStep(const DfFunc *dP, const DfAvail *aP, int site, DfWord *setP)
{
int c;

    for( c = 0; c < aP->count; c++ )
    {
        if( setHas(setP, c) && dfAvailKills(dP, aP, site, c) )
        {
            setP[c / DF_WORD_BITS] &= ~( (DfWord)1 << (c % DF_WORD_BITS) );
        }
    }
    setOr(setP, aP->gensPP[site], aP->words);
}

typedef struct AvailCtx
{
    const DfFunc *dP;
    const DfAvail *aP;
} AvailCtx;

// Finds the classes available out of block bP from those available into
// it.
static void
availTransfer(void *ctxP, const Block *bP, const DfWord *inP, DfWord *outP)
{
const AvailCtx *cP;
int s;

    cP = ctxP;
    setCopy(outP, inP, cP->aP->words);
    for( s = cP->dP->blockSiteP[bP->id]; s < cP->dP->blockSiteP[bP->id + 1]; s++ )
    {
        dfAvailStep(cP->dP, cP->aP, s, outP);
    }
}

// Solves the available expressions of aP's classes, forward, intersection,
// nothing available where the function is entered.
// The function keeps aP.
void
dfAvailable(DfFunc *dP, DfAvail *aP)
{
DfProblem problem;
AvailCtx ctx;
DfWord *noneP;

    noneP = setNew(aP->words);
    ctx.dP = dP;
    ctx.aP = aP;
    problem.forward = 1;
    problem.meet = DF_INTERSECT;
    problem.bits = aP->count;
    problem.boundaryP = noneP;
    problem.transferP = availTransfer;
    problem.ctxP = &ctx;
    aP->resultP = dfSolve(dP->flowP, &problem);
    free(noneP);
    availFree(dP->availP, dP);
    dP->availP = aP;
}

typedef struct PdomCtx
{
    int words;
    const char *endsP;          // by block id, some path from it ends
} PdomCtx;

// Finds block bP's postdominators before it from those after it.
// A block from which no path ends has only itself.
static void
pdomTransfer(void *ctxP, const Block *bP, const DfWord *afterP, DfWord *beforeP)
{
const PdomCtx *cP;

    cP = ctxP;
    if( cP->endsP[bP->id] )
    {
        setCopy(beforeP, afterP, cP->words);
    }
    else
    {
        setClear(beforeP, cP->words);
    }
    setAdd(beforeP, bP->id);
}

// Returns the postdominators by block id, newly allocated.
// inPP holds the blocks every path from the block's start passes through to
// the exit, itself included, and outPP those from its end, its strict
// postdominators.
DfResult *
dfPostdominators(const Flow *flowP)
{
DfProblem problem;
PdomCtx ctx;
DfWord *noneP;
DfResult *rP;
char *endsP;
int changed;
int b;
int i;

    ctx.words = ( (flowP->count + DF_WORD_BITS - 1) / DF_WORD_BITS );
    if( ctx.words == 0 )
    {
        ctx.words = 1;
    }
    // Backward, intersection over the successors, nothing after a block
    // that leaves the function or halts.
    // A block from which no path ends, in a loop that never ends, is
    // postdominated by nothing but itself, as a halt is, so what follows it
    // is never taken as reached from it.
    // The blocks from which some path leaves the function or halts.
    endsP = calloc((size_t)flowP->count + 1, 1);
    if( !endsP )
    {
        diagFatal("out of memory");
    }
    do
    {
        changed = 0;
        for( b = flowP->count - 1; b >= 0; b-- )
        {
            const Block *bP;

            bP = flowP->blocksPP[b];
            if( endsP[b] )
            {
                continue;
            }
            if( bP->toExit || (bP->succCount == 0) )
            {
                endsP[b] = 1;
            }
            for( i = 0; (i < bP->succCount) && !endsP[b]; i++ )
            {
                if( endsP[bP->succPP[i]->id] )
                {
                    endsP[b] = 1;
                }
            }
            changed |= endsP[b];
        }
    } while( changed );
    ctx.endsP = endsP;
    noneP = setNew(ctx.words);
    problem.forward = 0;
    problem.meet = DF_INTERSECT;
    problem.bits = flowP->count;
    problem.boundaryP = noneP;
    problem.transferP = pdomTransfer;
    problem.ctxP = &ctx;
    rP = dfSolve(flowP, &problem);
    free(noneP);
    free(endsP);
    return rP;
}

// Frees a solver's result for a function of count blocks.
void
dfResultFree(DfResult *rP, int count)
{
    resultFree(rP, count);
}

// The dominators and the natural loops.

typedef struct DomCtx
{
    int words;
    int bits;
    const char *seenP;          // by block id, a path from an entry reaches it
} DomCtx;

// Returns the blocks some path from an entry reaches, by block id, newly
// allocated.
static char *
reachedBlocks(const Flow *flowP)
{
const Block **stackPP;
const Block *bP;
char *seenP;
int top;
int b;
int i;

    seenP = dfAlloc((size_t)flowP->count + 1);
    stackPP = dfAlloc(((size_t)flowP->count + 1) * sizeof(Block *));
    top = 0;
    for( b = 0; b < flowP->count; b++ )
    {
        if( flowP->blocksPP[b]->isEntry )
        {
            seenP[b] = 1;
            stackPP[top++] = flowP->blocksPP[b];
        }
    }
    while( top > 0 )
    {
        bP = stackPP[--top];
        for( i = 0; i < bP->succCount; i++ )
        {
            if( !seenP[bP->succPP[i]->id] )
            {
                seenP[bP->succPP[i]->id] = 1;
                stackPP[top++] = bP->succPP[i];
            }
        }
    }
    free(stackPP);
    return seenP;
}

// Finds a block's dominators after it, those before it and itself.
// A block no entry reaches gives every block, so as a predecessor it takes
// nothing from the intersection.
static void
domTransfer(void *ctxP, const Block *bP, const DfWord *beforeP, DfWord *afterP)
{
const DomCtx *cP;

    cP = ctxP;
    if( !cP->seenP[bP->id] )
    {
        setFill(afterP, cP->bits, cP->words);
        return;
    }
    setCopy(afterP, beforeP, cP->words);
    setAdd(afterP, bP->id);
}

// Returns the dominators by block id, newly allocated.
// outPP holds the blocks every path from an entry to the block passes
// through, itself included, and inPP its strict dominators.
DfResult *
dfDominators(const Flow *flowP)
{
DfProblem problem;
DomCtx ctx;
DfWord *noneP;
DfResult *rP;
char *seenP;
int b;
int e;

    ctx.words = ( (flowP->count + DF_WORD_BITS - 1) / DF_WORD_BITS );
    if( ctx.words == 0 )
    {
        ctx.words = 1;
    }
    ctx.bits = flowP->count;
    seenP = reachedBlocks(flowP);
    ctx.seenP = seenP;
    noneP = setNew(ctx.words);
    problem.forward = 1;
    problem.meet = DF_INTERSECT;
    problem.bits = flowP->count;
    problem.boundaryP = noneP;
    problem.transferP = domTransfer;
    problem.ctxP = &ctx;
    rP = dfSolve(flowP, &problem);
    // A block no path from an entry reaches is dominated by itself alone.
    // Under the control every block is dominated by the entries and itself
    // alone.
    for( b = 0; b < flowP->count; b++ )
    {
        if( seenP[b] && !gDfDomEntryOnly )
        {
            continue;
        }
        setClear(rP->inPP[b], ctx.words);
        if( seenP[b] && !flowP->blocksPP[b]->isEntry )
        {
            for( e = 0; e < flowP->count; e++ )
            {
                if( flowP->blocksPP[e]->isEntry )
                {
                    setAdd(rP->inPP[b], e);
                }
            }
        }
        setCopy(rP->outPP[b], rP->inPP[b], ctx.words);
        setAdd(rP->outPP[b], b);
    }
    free(noneP);
    free(seenP);
    return rP;
}

// Returns nonzero when block a dominates block b.
// A block dominates itself.
int
dfDominates(const DfResult *domP, int a, int b)
{
    return setHas(domP->outPP[b], a);
}

// Returns block b's immediate dominator, or -1 for none.
// It is the strict dominator every other one dominates, the one with the
// most dominators.
int
dfIdom(const Flow *flowP, const DfResult *domP, int b)
{
int best;
int bestCount;
int count;
int a;
int k;

    best = -1;
    bestCount = -1;
    for( a = 0; a < flowP->count; a++ )
    {
        if( !setHas(domP->inPP[b], a) )
        {
            continue;
        }
        count = 0;
        for( k = 0; k < flowP->count; k++ )
        {
            count += setHas(domP->outPP[a], k);
        }
        if( count > bestCount )
        {
            best = a;
            bestCount = count;
        }
    }
    return best;
}

// Returns the loop statement whose head label begins block bP, or NULL.
// The head is a while's or a for's test, or a do's body.
static const GenLoop *
loopStatement(const Block *bP)
{
const GenLoop *gP;
const Insn *iP;
const char *wantP;

    for( iP = bP->firstP; iP; iP = iP->nextP )
    {
        if( iP->labelP )
        {
            for( gP = genLoops(); gP; gP = gP->nextP )
            {
                wantP = ( (gP->nodeP->kind == N_DO)?gP->bodyP:gP->testP );
                if( strcmp(wantP, iP->labelP) == 0 )
                {
                    return gP;
                }
            }
        }
        if( iP->opP || (iP == bP->lastP) )
        {
            break;
        }
    }
    return NULL;
}

// Returns the list of count ints, grown, with value appended.
static int *
intsAppend(int *listP, int count, int value)
{
    listP = realloc(listP, ((size_t)count + 1) * sizeof(int));
    if( !listP )
    {
        diagFatal("out of memory");
    }
    listP[count] = value;
    return listP;
}

// Builds one head's natural loop from its back edges' sources.
// The loop is the blocks that reach a source without passing the head, the
// head included.
static void
loopBuild(const Flow *flowP, const char *seenP, int words, DfLoop *lP, const int *sourcesP, int sources)
{
const Block **stackPP;
const Block *bP;
const Block *hP;
int outside;
int top;
int b;
int i;

    hP = flowP->blocksPP[lP->head];
    lP->inP = setNew(words);
    setAdd(lP->inP, lP->head);
    stackPP = dfAlloc(((size_t)flowP->count + 1) * sizeof(Block *));
    top = 0;
    for( i = 0; i < sources; i++ )
    {
        if( !setHas(lP->inP, sourcesP[i]) )
        {
            setAdd(lP->inP, sourcesP[i]);
            stackPP[top++] = flowP->blocksPP[sourcesP[i]];
        }
    }
    while( top > 0 )
    {
        bP = stackPP[--top];
        for( i = 0; i < bP->predCount; i++ )
        {
            b = bP->predPP[i]->id;
            if( seenP[b] && !setHas(lP->inP, b) )
            {
                setAdd(lP->inP, b);
                stackPP[top++] = bP->predPP[i];
            }
        }
    }
    free(stackPP);
    for( b = 0; b < flowP->count; b++ )
    {
        if( !setHas(lP->inP, b) )
        {
            continue;
        }
        lP->blocksP = intsAppend(lP->blocksP, lP->blockCount++, b);
        bP = flowP->blocksPP[b];
        for( i = 0; i < bP->succCount; i++ )
        {
            if( !setHas(lP->inP, bP->succPP[i]->id) )
            {
                lP->exitFromP = intsAppend(lP->exitFromP, lP->exitCount, b);
                lP->exitToP = intsAppend(lP->exitToP, lP->exitCount, bP->succPP[i]->id);
                lP->exitCount++;
            }
        }
    }
    // The preheader is the head's one way in from outside, when that block
    // goes nowhere else, as with gen.c's jmp to a while's or a for's test.
    lP->pre = -1;
    outside = 0;
    for( i = 0; i < hP->predCount; i++ )
    {
        b = hP->predPP[i]->id;
        if( seenP[b] && !setHas(lP->inP, b) )
        {
            outside++;
            lP->pre = b;
        }
    }
    // A setjmp's return has none, since code put before it would run after
    // the jsp, where each longjmp also returns, over setjmp's value.
    if( (outside != 1) || (flowP->blocksPP[lP->pre]->succCount != 1) || flowP->blocksPP[lP->pre]->toExit || hP->setjmpRet )
    {
        lP->pre = -1;
    }
    lP->stmtP = loopStatement(hP);
}

// Returns a function's natural loops from its dominators, by their heads'
// ids, newly allocated.
// An edge from a block a path from an entry reaches to a block that
// dominates it is a back edge.
DfLoops *
dfLoops(const Flow *flowP, const DfResult *domP)
{
DfLoops *lsP;
DfLoop *lP;
const Block *bP;
char *seenP;
int *sourcesP;
int *firstP;
int *backP;
int sources;
int words;
int pass;
int h;
int b;
int i;
int j;

    backP = NULL;
    words = ( (flowP->count + DF_WORD_BITS - 1) / DF_WORD_BITS );
    if( words == 0 )
    {
        words = 1;
    }
    seenP = reachedBlocks(flowP);
    lsP = dfAlloc(sizeof(DfLoops));
    lsP->innermostP = dfAlloc(((size_t)flowP->count + 1) * sizeof(int));
    // A cycle no back edge closes (a goto into a loop's middle) is no
    // natural loop.
    // The back edges are found from each block's successors, once each,
    // not by trying every block against every head, which grows with a
    // function's blocks squared.
    // Once both passes are done, firstP[h] to firstP[h + 1] in backP are the
    // blocks whose edge returns to head h, in their order.
    firstP = dfAlloc(((size_t)flowP->count + 2) * sizeof(int));
    for( pass = 0; pass < 2; pass++ )
    {
        for( b = 0; b < flowP->count; b++ )
        {
            bP = flowP->blocksPP[b];
            if( !seenP[b] )
            {
                continue;
            }
            for( i = 0; i < bP->succCount; i++ )
            {
                h = bP->succPP[i]->id;
                for( j = 0; (j < i) && (bP->succPP[j]->id != h); j++ )
                {
                }
                if( (j < i) || !dfDominates(domP, h, b) )
                {
                    continue;
                }
                if( pass == 0 )
                {
                    firstP[h + 2]++;
                }
                else
                {
                    backP[firstP[h + 1]++] = b;
                }
            }
        }
        if( pass == 0 )
        {
            // firstP[h + 2] counts head h's back edges.
            // Summed, firstP[h + 1] is where its blocks start, moved on as
            // they are written.
            for( h = 0; h < flowP->count; h++ )
            {
                firstP[h + 2] += firstP[h + 1];
            }
            backP = dfAlloc(((size_t)firstP[flowP->count + 1] + 1) * sizeof(int));
        }
    }
    for( h = 0; h < flowP->count; h++ )
    {
        sources = firstP[h + 1] - firstP[h];
        sourcesP = backP + firstP[h];
        if( sources == 0 )
        {
            continue;
        }
        lsP->loopsP = realloc(lsP->loopsP, ((size_t)lsP->count + 1) * sizeof(DfLoop));
        if( !lsP->loopsP )
        {
            diagFatal("out of memory");
        }
        lP = &lsP->loopsP[lsP->count++];
        memset(lP, 0, sizeof(*lP));
        lP->head = h;
        loopBuild(flowP, seenP, words, lP, sourcesP, sources);
    }
    free(backP);
    free(firstP);
    free(seenP);
    // Each loop's parent is the smallest other loop holding its head.
    for( i = 0; i < lsP->count; i++ )
    {
        lP = &lsP->loopsP[i];
        lP->parent = -1;
        for( j = 0; j < lsP->count; j++ )
        {
            if( (j != i) && setHas(lsP->loopsP[j].inP, lP->head)
                && (lsP->loopsP[j].blockCount > lP->blockCount)
                && ((lP->parent < 0) || (lsP->loopsP[j].blockCount < lsP->loopsP[lP->parent].blockCount)) )
            {
                lP->parent = j;
            }
        }
    }
    for( i = 0; i < lsP->count; i++ )
    {
        lP = &lsP->loopsP[i];
        lP->depth = 1;
        for( j = lP->parent; j >= 0; j = lsP->loopsP[j].parent )
        {
            lP->depth++;
        }
    }
    for( b = 0; b < flowP->count; b++ )
    {
        lsP->innermostP[b] = -1;
        for( i = 0; i < lsP->count; i++ )
        {
            if( setHas(lsP->loopsP[i].inP, b)
                && ((lsP->innermostP[b] < 0) || (lsP->loopsP[i].depth > lsP->loopsP[lsP->innermostP[b]].depth)) )
            {
                lsP->innermostP[b] = i;
            }
        }
    }
    return lsP;
}

// Frees a function's loops, which can be NULL.
void
dfLoopsFree(DfLoops *lsP)
{
int i;

    if( !lsP )
    {
        return;
    }
    for( i = 0; i < lsP->count; i++ )
    {
        free(lsP->loopsP[i].blocksP);
        free(lsP->loopsP[i].inP);
        free(lsP->loopsP[i].exitFromP);
        free(lsP->loopsP[i].exitToP);
    }
    free(lsP->loopsP);
    free(lsP->innermostP);
    free(lsP);
}

// Finds the dominators and the loops of a function's analyses, once.
void
dfLoopsTake(DfFunc *dP)
{
    if( !dP->domP )
    {
        dP->domP = dfDominators(dP->flowP);
        dP->loopsP = dfLoops(dP->flowP, dP->domP);
    }
}

// The analyses.

// Returns a function's locations and its sites' effects, which every
// analysis rests on, newly allocated.
DfFunc *
dfBuild(const Flow *flowP)
{
DfFunc *dP;

    dP = dfAlloc(sizeof(DfFunc));
    dP->flowP = flowP;
    dP->fn = flowP->fn;
    buildLocations(dP);
    buildSites(dP);
    return dP;
}

// Solves the liveness, on the locations and sites dfBuild made.
void
dfLiveness(DfFunc *dP)
{
DfProblem problem;

    problem.forward = 0;
    problem.meet = DF_UNION;
    problem.bits = dP->locCount;
    problem.boundaryP = dP->exitLiveP;
    problem.transferP = liveTransfer;
    problem.ctxP = dP;
    dP->liveP = dfSolve(dP->flowP, &problem);
}

// Returns a function's locations, its sites' effects, and every analysis,
// for -dump-ir, newly allocated.
DfFunc *
dfAnalyze(const Flow *flowP)
{
DfFunc *dP;

    dP = dfBuild(flowP);
    dfLiveness(dP);
    dfFrameLiveness(dP);
    reaching(dP);
    dfFacts(dP);
    dfLoopsTake(dP);
    dfRanges(dP);
    return dP;
}

// Frees a solver's result, which can be NULL, for count blocks.
static void
resultFree(DfResult *rP, int count)
{
int b;

    if( !rP )
    {
        return;
    }
    for( b = 0; b < count; b++ )
    {
        free(rP->inPP[b]);
        free(rP->outPP[b]);
    }
    free(rP->inPP);
    free(rP->outPP);
    free(rP);
}

// Frees what dfBuild and the analyses allocated.
// The graph belongs to the tree and is not freed.
void
dfFree(DfFunc *dP)
{
int s;

    for( s = 0; s < dP->siteCount; s++ )
    {
        free(dP->sitesP[s].readsP);
        free(dP->sitesP[s].freadsP);
    }
    free(dP->sitesP);
    free(dP->blockSiteP);
    free(dP->exitLiveP);
    free(dP->defLocP);
    free(dP->defSiteP);
    resultFree(dP->liveP, dP->flowP->count);
    resultFree(dP->fliveP, dP->flowP->count);
    free(dP->frameP);
    resultFree(dP->reachP, dP->flowP->count);
    factsFree(dP->factsP, dP->flowP->count);
    availFree(dP->availP, dP);
    resultFree(dP->domP, dP->flowP->count);
    dfLoopsFree(dP->loopsP);
    rangesFree(dP->rangesP);
    free(dP->locsP);
    free(dP->locNextP);
    free(dP->locHeadsP);
    free(dP);
}

// -dump-ir.

// Returns the location at place i of the dump's order, AC, IO, the flag,
// the words as first named, then other.
static int
dumpOrder(const DfFunc *dP, int i)
{
    if( i < DFL_OTHER )
    {
        return i;
    }
    if( i == dP->locCount - 1 )
    {
        return DFL_OTHER;
    }
    return ( i + 1 );
}

// Writes the locations live in the set, in the dump's order, as
// "live NAME.N in: AC F3p1".
static void
dumpLive(FILE *outP, const DfFunc *dP, const Block *bP, const char *sideP, const DfWord *setP)
{
int any;
int i;
int l;

    fprintf(outP, "  live %s.%d %s:", dP->flowP->nameP, bP->id, sideP);
    any = 0;
    for( i = 0; i < dP->locCount; i++ )
    {
        l = dumpOrder(dP, i);
        if( setHas(setP, l) )
        {
            fprintf(outP, " %s", dP->locsP[l].nameP);
            any = 1;
        }
    }
    fprintf(outP, "%s\n", any?"":" none");
}

// Writes the frame words live, in the same order, as
// "flive NAME.N in: F3r F3p1".
static void
dumpFlive(FILE *outP, const DfFunc *dP, const Block *bP, const char *sideP, const DfWord *setP)
{
int any;
int i;
int l;

    fprintf(outP, "  flive %s.%d %s:", dP->flowP->nameP, bP->id, sideP);
    any = 0;
    for( i = 0; i < dP->locCount; i++ )
    {
        l = dumpOrder(dP, i);
        if( setHas(setP, l) && setHas(dP->frameP, l) )
        {
            fprintf(outP, " %s", dP->locsP[l].nameP);
            any = 1;
        }
    }
    fprintf(outP, "%s\n", any?"":" none");
}

// Writes each location's definitions in the set, entry's first, as
// "c_g{entry 1.2}".
// A location only the entry's reaches is left out.
static void
dumpReach(FILE *outP, const DfFunc *dP, const Block *bP, const char *sideP, const DfWord *setP)
{
const DfSite *sP;
int any;
int own;
int i;
int l;
int d;

    fprintf(outP, "  reach %s.%d %s:", dP->flowP->nameP, bP->id, sideP);
    any = 0;
    for( i = 0; i < dP->locCount; i++ )
    {
        l = dumpOrder(dP, i);
        own = 0;
        for( d = dP->locCount; d < dP->defCount; d++ )
        {
            if( (dP->defLocP[d] == l) && setHas(setP, d) )
            {
                own = 1;
                break;
            }
        }
        if( !own )
        {
            continue;
        }
        fprintf(outP, " %s{", dP->locsP[l].nameP);
        if( setHas(setP, l) )
        {
            fprintf(outP, "entry ");
        }
        own = 0;
        for( d = dP->locCount; d < dP->defCount; d++ )
        {
            if( (dP->defLocP[d] == l) && setHas(setP, d) )
            {
                sP = &dP->sitesP[dP->defSiteP[d]];
                fprintf(outP, "%s%d.%d", own?" ":"", sP->blockP->id, sP->ordinal);
                own = 1;
            }
        }
        fprintf(outP, "}");
        any = 1;
    }
    fprintf(outP, "%s\n", any?"":" none");
}

// Returns a location's place in the dump's order.
static int
dumpRank(const DfFunc *dP, int l)
{
    if( l < DFL_OTHER )
    {
        return l;
    }
    if( l == DFL_OTHER )
    {
        return ( dP->locCount - 1 );
    }
    return ( l - 1 );
}

// Returns a fact's place in a facts line, by its first location, a value
// before a copy, then by its value or its other location.
static long
factRank(const DfFunc *dP, int f)
{
const DfFacts *fP;

    fP = dP->factsP;
    if( fP->kindP[f] == FACT_CONST )
    {
        return ( ((long)dumpRank(dP, fP->aP[f]) * 2 * DF_FACT_MAX) + fP->bP[f] );
    }
    return ( ((long)dumpRank(dP, fP->aP[f]) * 2 * DF_FACT_MAX) + DF_FACT_MAX + dumpRank(dP, fP->bP[f]) );
}

// Writes the facts in a set, "AC=05" a value, "AC=@F3a1+0" an address,
// "AC=F2a3" a copy, or "unreached" for a set no path from the entry can
// hold.
static void
dumpFacts(FILE *outP, DfFunc *dP, const Block *bP, const char *sideP, const DfWord *setP)
{
DfFacts *fP;
const DfValue *vP;
int *listP;
int count;
int f;
int i;
int j;
int t;

    fP = dP->factsP;
    fprintf(outP, "  facts %s.%d %s:", dP->flowP->nameP, bP->id, sideP);
    if( !stateFromSet(dP, setP, fP->solvedBits, fP->scratchP) )
    {
        fprintf(outP, " unreached\n");
        return;
    }
    listP = dfAlloc((size_t)(fP->solvedBits + 1) * sizeof(int));
    count = 0;
    for( f = 0; f < fP->solvedBits; f++ )
    {
        if( setHas(setP, f) )
        {
            // Insertion by rank, since the lines are short.
            for( i = count; (i > 0) && (factRank(dP, listP[i - 1]) > factRank(dP, f)); i-- )
            {
                listP[i] = listP[i - 1];
            }
            listP[i] = f;
            count++;
        }
    }
    for( j = 0; j < count; j++ )
    {
        t = listP[j];
        if( fP->kindP[t] == FACT_CONST )
        {
            vP = &fP->valuesP[fP->bP[t]];
            if( vP->isBits )
            {
                fprintf(outP, " %s=0%lo", dP->locsP[fP->aP[t]].nameP, vP->bits);
            }
            else
            {
                fprintf(outP, " %s=%s", dP->locsP[fP->aP[t]].nameP, vP->keyP);
            }
        }
        else
        {
            fprintf(outP, " %s=%s", dP->locsP[fP->aP[t]].nameP, dP->locsP[fP->bP[t]].nameP);
        }
    }
    fprintf(outP, "%s\n", (count > 0)?"":" none");
    free(listP);
}

// Writes the available classes in a set, by their names, in class order,
// the order their first runs come in the code.
static void
dumpAvail(FILE *outP, const DfFunc *dP, const Block *bP, const char *sideP, const DfWord *setP)
{
int count;
int c;

    fprintf(outP, "  avail %s.%d %s:", dP->flowP->nameP, bP->id, sideP);
    count = 0;
    for( c = 0; c < dP->availP->count; c++ )
    {
        if( setHas(setP, c) )
        {
            fprintf(outP, " %s", dP->availP->namesPP[c]);
            count++;
        }
    }
    fprintf(outP, "%s\n", (count > 0)?"":" none");
}

// Writes one side of a difference, its word's name or its constant, in
// decimal.
static void
dumpRelSide(FILE *outP, const DfFunc *dP, int l, long c)
{
    if( l >= 0 )
    {
        fprintf(outP, "%s", dP->locsP[l].nameP);
    }
    else
    {
        fprintf(outP, "%ld", c);
    }
}

// Writes the range facts of a state, each location narrower than nothing
// known, then AC's relation, or "unreached" for a state no path reaches.
// Nothing known is a bounded word's type's values.
static void
dumpRanges(FILE *outP, const DfFunc *dP, const Block *bP, const char *sideP, const DfRangeState *stP)
{
DfRangeState *nothingP;
const DfRange *rP;
int any;
int i;
int l;

    fprintf(outP, "  range %s.%d %s:", dP->flowP->nameP, bP->id, sideP);
    if( !stP->reached )
    {
        fprintf(outP, " unreached\n");
        return;
    }
    nothingP = rangeStateNew(dP);
    any = 0;
    for( i = 0; i < dP->locCount; i++ )
    {
        l = dumpOrder(dP, i);
        rangeForget(dP, nothingP, l);
        rP = &stP->rP[l];
        if( (rP->lo == nothingP->rP[l].lo) && (rP->hi == nothingP->rP[l].hi) && (rP->mz == nothingP->rP[l].mz) && !rP->nz )
        {
            continue;
        }
        // In decimal, "F3a1=0..99", a point "AC=5", "/-0" when it can be
        // -0, "/nz" when its bits are known not to be +0.
        if( rP->lo == rP->hi )
        {
            fprintf(outP, " %s=%ld%s%s", dP->locsP[l].nameP, rP->lo, rP->mz?"/-0":"", rP->nz?"/nz":"");
        }
        else
        {
            fprintf(outP, " %s=%ld..%ld%s%s", dP->locsP[l].nameP, rP->lo, rP->hi, rP->mz?"/-0":"", rP->nz?"/nz":"");
        }
        any = 1;
    }
    // "rel=F3a1" is a copy and "rel=F3a1-100" a difference, with "!" after
    // it when its sign is the opposite one, "?" when not yet known.
    // A clamped word shows as "clamp(F3a1)".
    if( stP->rel == DFR_COPY )
    {
        fprintf(outP, " rel=%s", dP->locsP[stP->relA].nameP);
        any = 1;
    }
    else if( stP->rel == DFR_CLAMP )
    {
        fprintf(outP, " rel=clamp(%s)", dP->locsP[stP->relA].nameP);
        any = 1;
    }
    else if( (stP->rel == DFR_DIFF) || (stP->rel == DFR_CDIFF) )
    {
        fprintf(outP, " rel=");
        fprintf(outP, "%s", ( ((stP->rel == DFR_CDIFF) && (stP->relA == stP->relClamp))?"clamp(":"" ));
        dumpRelSide(outP, dP, stP->relA, stP->relAc);
        fprintf(outP, "%s-", ( ((stP->rel == DFR_CDIFF) && (stP->relA == stP->relClamp))?")":"" ));
        fprintf(outP, "%s", ( ((stP->rel == DFR_CDIFF) && (stP->relB == stP->relClamp))?"clamp(":"" ));
        dumpRelSide(outP, dP, stP->relB, stP->relBc);
        fprintf(outP, "%s", ( ((stP->rel == DFR_CDIFF) && (stP->relB == stP->relClamp))?")":"" ));
        fprintf(outP, "%s", (stP->relSign == 0)?"":((stP->relSign == 1)?"!":"?"));
        any = 1;
    }
    fprintf(outP, "%s\n", any?"":" none");
    dfRangesLeave(nothingP);
}

// Writes the block's dominator line, "dom NAME.N: D", with "-" for none.
// At a loop's head it also writes
// "loop NAME.K head H blocks ... exits A->B ... pre P in J stmt KIND:LINE",
// "-" for a part it lacks.
static void
dumpDom(FILE *outP, const DfFunc *dP, const Block *bP)
{
const char *nameP;
const DfLoop *lP;
int idom;
int k;
int i;

    nameP = dP->flowP->nameP;
    idom = dfIdom(dP->flowP, dP->domP, bP->id);
    if( idom < 0 )
    {
        fprintf(outP, "dom %s.%d: -\n", nameP, bP->id);
    }
    else
    {
        fprintf(outP, "dom %s.%d: %d\n", nameP, bP->id, idom);
    }
    for( k = 0; dP->loopsP && (k < dP->loopsP->count); k++ )
    {
        lP = &dP->loopsP->loopsP[k];
        if( lP->head != bP->id )
        {
            continue;
        }
        fprintf(outP, "loop %s.%d head %d blocks", nameP, k, lP->head);
        for( i = 0; i < lP->blockCount; i++ )
        {
            fprintf(outP, " %d", lP->blocksP[i]);
        }
        fprintf(outP, " exits");
        for( i = 0; i < lP->exitCount; i++ )
        {
            fprintf(outP, " %d->%d", lP->exitFromP[i], lP->exitToP[i]);
        }
        if( lP->exitCount == 0 )
        {
            fprintf(outP, " -");
        }
        if( lP->pre < 0 )
        {
            fprintf(outP, " pre -");
        }
        else
        {
            fprintf(outP, " pre %d", lP->pre);
        }
        if( lP->parent < 0 )
        {
            fprintf(outP, " in -");
        }
        else
        {
            fprintf(outP, " in %d", lP->parent);
        }
        if( lP->stmtP )
        {
            fprintf(outP, " stmt %s:%d\n", treeNodeName(lP->stmtP->nodeP->kind), lP->stmtP->nodeP->loc.line);
        }
        else
        {
            fprintf(outP, " stmt -\n");
        }
    }
}

// Writes a block's sets after its line, at its start and at its end, then
// its dominator and loop lines.
// The sets are the live words, live frame words, reaching definitions,
// facts, available expressions and range facts.
void
dfDumpBlock(FILE *outP, const DfFunc *dP, const Block *bP)
{
    dumpLive(outP, dP, bP, "in", dP->liveP->inPP[bP->id]);
    dumpLive(outP, dP, bP, "out", dP->liveP->outPP[bP->id]);
    if( dP->fliveP )
    {
        dumpFlive(outP, dP, bP, "in", dP->fliveP->inPP[bP->id]);
        dumpFlive(outP, dP, bP, "out", dP->fliveP->outPP[bP->id]);
    }
    dumpReach(outP, dP, bP, "in", dP->reachP->inPP[bP->id]);
    dumpReach(outP, dP, bP, "out", dP->reachP->outPP[bP->id]);
    if( dP->factsP )
    {
        dumpFacts(outP, (DfFunc *)dP, bP, "in", dP->factsP->resultP->inPP[bP->id]);
        dumpFacts(outP, (DfFunc *)dP, bP, "out", dP->factsP->resultP->outPP[bP->id]);
    }
    if( dP->availP && (dP->availP->count > 0) )
    {
        dumpAvail(outP, dP, bP, "in", dP->availP->resultP->inPP[bP->id]);
        dumpAvail(outP, dP, bP, "out", dP->availP->resultP->outPP[bP->id]);
    }
    if( dP->rangesP )
    {
        dumpRanges(outP, dP, bP, "in", dP->rangesP->inPP[bP->id]);
        dumpRanges(outP, dP, bP, "out", dP->rangesP->outPP[bP->id]);
    }
    if( dP->domP )
    {
        dumpDom(outP, dP, bP);
    }
}
