// frames.c - c1's frame sharing.
// A function's frame words are given slots by their liveness, two words
// that are never live at once sharing one, found by an exact search that
// proves its minimum or stops at a step limit.
// It runs above -O0, once the passes and the peephole are done with the
// function's code, so no later change to the code can make two words that
// share a slot live at once.
//
// The words are layout.c's, F<n>r, F<n>p0, the parameters, the variable
// arguments' word, the automatics and the temporaries.
// A block is placed whole, its words a run of slots.
// The pointer entry's words of a recursive function, F<n>q, F<n>b and
// F<n>s, which no push saves, keep separate words after F<n>z.
// A member of a cycle's saved run is its words live after a call within
// its cycle, with its return word.
// They are colored first, into the lowest slots, the return word at slot 0
// where the push starts and F<n>z after them.
// The member's other words follow, into any slot they can share.
//
// Two words interfere where both are live at one point.
// That is a point where dataflow.c's frame liveness has one of the words
// live, or where it is written, since a dead store still writes its slot.
// For a block whose address escapes, it is any point after the code first
// names the block.
// Each point's live words are one clique, so the most words live at one
// point is a lower bound on the slots.
// The search is DSATUR with branch and bound, and a frame it cannot shrink
// is written unshared.
//
// Once the program is placed, the frames of each bank share one area
// (framesShare), by one graph a bank.
// The graph holds each function's edges, and an edge at each call from
// every word live after it to every word of every function the call can
// reach.
// It also holds an edge from every word at break level to every word of
// main's level.
// Every F<n>... name is kept, several labels to a word.
// A bank holding a frame the search could not take is written each frame
// after its function's code.

#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "dataflow.h"
#include "frames.h"
#include "opt.h"
#include "sizes.h"
#include "types.h"

int gFramesShare = 1;
long gFramesSteps = 200000;
int gFramesNoEscapeRange = 0;
int gFramesByteShared = 0;
int gFramesNoCallEdges = 0;
int gFramesNoTailReturn = 0;
int gFramesNoInlinedPtr = 0;
int gFramesRunSplit = 0;
int gFramesCycleNoEdges = 0;
int gFramesBreakMain = 0;
int gFramesPushShort = 0;
int gFramesCoalesce = 1;
int gFramesCoalesceInterfering = 0;

// A set of nodes, as words of bits.
typedef unsigned long FrSet;

#define FR_BITS ((int)(sizeof(FrSet) * 8))

// A word or a block of the frame.
typedef struct FrNode
{
    const char *labelP;
    const char *commentP;       // its C name, or NULL
    int width;
    int isParam;                // its caller writes it
    int escaped;                // its address escapes, as fescaped says
    int located;                // some location is a word of it
    int tempFirst;              // for a run of temporaries, the first's
                                // index, F<n>t<tempFirst>, else 0
    int alone;                  // volatile, or named by a KEEP instruction,
                                // so it shares no slot in the bank either
} FrNode;

// A function's graph.
typedef struct FrGraph
{
    int count;
    FrNode *nodesP;
    int words;                  // the words of a node set
    FrSet *adjP;                // [node * words], its neighbors
    int total;                  // the frame's words before sharing
    long bound;                 // the most words live at one point
    long boundFree;             // the same without the words kept alone
    int pBase;                  // the node of F<n>p1, then the variable
    int aBase;                  // arguments' word, F<n>a1 and F<n>t1
    int tBase;
    int hasP0;                  // F<n>p0 is node 1
    int params;                 // F<n>p1 .. F<n>p<params>, with the
                                // variable arguments' word
    int locals;
    int temps;
    int *tNodeP;                // [1..temps], the node of each temporary,
    int *tAddP;                 // and its word in the node
    const char *whyP;           // when not shared, the frame name it does
    long whyOffset;             // not know, and the word of it named
    FrSet *runP;                // a member of a cycle's saved run's nodes,
                                // NULL for none
    long runBound;              // the most of its words live at one point
} FrGraph;

// A frame word of another function that this one names, such as a callee's
// parameter, by its function's number, the name it is built on and the
// words past it.
// framesShare finds it in that function's graph once every function has
// one.
typedef struct FrRef
{
    int fn;
    const char *baseP;
    long offset;
} FrRef;

// Words live at one point of the function, some of them other functions'.
typedef struct FrClique
{
    FrSet *ownP;                // [graph words], the function's nodes
    FrSet *refP;                // [refWords], the other functions' words
    struct FrClique *nextP;
} FrClique;

enum { FR_CALL_NONE, FR_CALL_DIRECT, FR_CALL_PTR };

// A call of a C function, by its callee or through a pointer, and the words
// live after it.
typedef struct FrCall
{
    FuncInfo *calleeP;          // NULL through a pointer
    int tail;                   // a tail call
    FrSet *ownP;
    FrSet *refP;
    struct FrCall *nextP;
} FrCall;

// What the bank's sharing needs of a function whose frame the function's
// search took, kept in FuncInfo's framesP.
typedef struct FrInfo FrInfo;
struct FrInfo
{
    FrGraph graph;
    int *slotP;                 // each node's slot in the function's frame
    int slots;                  // and the frame's slots
    int runLen;                 // for a member of a cycle's saved run, the
                                // slots a push moves, from F<n>r at slot 0
                                // to F<n>z.
                                // It is 0 when the run is never pushed, and
                                // -1 for any other function.
    FrRef *refsP;
    int refCount;
    int refWords;
    FrClique *cliquesP;
    FrCall *callsP;
    int inArea;                 // written in its bank's area
    int areaBank;               // and that bank
    const FrameSlot *groupP;    // the labels of its jda entry's separate
    int groupCount;             // word when a coalesced group left with its
                                // first parameter, by frSplitGroup, or NULL
};

// A function's -dump-ir lines, kept until the program is written.
typedef struct FrDump
{
    const char *nameP;
    char *textP;
    struct FrDump *nextP;
} FrDump;

static FrDump *gDumpsP = NULL;
static FrDump *gDumpTailP = NULL;

// Returns size bytes of zeroed memory, at least one.
// Out of memory is fatal.
static void *
frAlloc(size_t size)
{
void *p;

    p = calloc(1, (size ? size : 1));
    if( !p )
    {
        diagFatal("out of memory");
    }
    return p;
}

// Adds bit to the set.
static void
frAdd(FrSet *sP, int bit)
{
    sP[bit / FR_BITS] |= ( (FrSet)1 << (bit % FR_BITS) );
}

// Returns 1 when bit is in the set, else 0.
static int
frHas(const FrSet *sP, int bit)
{
    return ( (sP[bit / FR_BITS] >> (bit % FR_BITS)) & 1 );
}

// Adds every bit of set bP to set aP.
static void
frOr(FrSet *aP, const FrSet *bP, int words)
{
int k;

    for( k = 0; k < words; k++ )
    {
        aP[k] |= bP[k];
    }
}

// Returns 1 when bit is in the dataflow set, else 0.
static int
dfHas(const DfWord *sP, int bit)
{
    return ( (sP[bit / DF_WORD_BITS] >> (bit % DF_WORD_BITS)) & 1 );
}

// The nodes.

// Returns a name formatted from fmtP with a and b, allocated by treeAlloc.
static const char *
frName(const char *fmtP, int a, int b)
{
char *nameP;

    nameP = treeAlloc(48);
    snprintf(nameP, 48, fmtP, a, b);
    return nameP;
}

// Returns K for the name F<n>t<K> of fnP's temporaries, else 0.
static int
tempIndex(const FuncInfo *fnP, const char *nameP)
{
char prefix[32];
size_t length;
const char *cP;
int index;

    snprintf(prefix, sizeof(prefix), "F%dt", fnP->number);
    length = strlen(prefix);
    if( !nameP || (strncmp(nameP, prefix, length) != 0) )
    {
        return 0;
    }
    index = 0;
    for( cP = nameP + length; (*cP >= '0') && (*cP <= '9'); cP++ )
    {
        index = (index * 10) + (*cP - '0');
    }
    return ( ((cP > nameP + length) && (*cP == '\0'))?index:0 );
}

// Groups the temporaries into runs, each one node, and returns their count.
// A value of several words, a long or a float, takes consecutive
// temporaries named by its first and an offset.
// F<n>t3+1 is F<n>t4's word.
static int
tempRuns(const FuncInfo *fnP, FrGraph *gP, const DfFunc *dP)
{
const DfLoc *lP;
int *endP;
int runs;
int last;
int k;
int l;

    // Every temporary a location reaches through another's name is one node
    // with it, its words kept in order.
    // endP[K] is the last temporary named from K.
    endP = frAlloc((size_t)(gP->temps + 2) * sizeof(int));
    gP->tNodeP = frAlloc((size_t)(gP->temps + 2) * sizeof(int));
    gP->tAddP = frAlloc((size_t)(gP->temps + 2) * sizeof(int));
    for( k = 1; k <= gP->temps; k++ )
    {
        endP[k] = k;
    }
    for( l = DFL_WORDS; l < dP->locCount; l++ )
    {
        lP = &dP->locsP[l];
        k = tempIndex(fnP, lP->baseP);
        if( (k >= 1) && (k <= gP->temps) && (lP->offset > 0) && (k + lP->offset <= gP->temps) && (k + lP->offset > endP[k]) )
        {
            endP[k] = (int)(k + lP->offset);
        }
    }
    runs = 0;
    last = 0;
    for( k = 1; k <= gP->temps; k++ )
    {
        if( k > last )
        {
            runs++;
        }
        gP->tNodeP[k] = runs;
        if( endP[k] > last )
        {
            last = endP[k];
        }
    }
    free(endP);
    return runs;
}

// Builds the frame's nodes, its words and blocks in the order of layout.c's
// layoutWriteFrame.
static void
buildNodes(FuncInfo *fnP, FrGraph *gP, const DfFunc *dP)
{
Type *typeP;
Param *pP;
FrNode *nP;
int variadic;
int runs;
int n;
int i;

    typeP = fnP->defP->typeP;
    variadic = ( typeP->isVariadic?1:0 );
    gP->hasP0 = ( typeIsStructOrUnion(typeP->baseP)?1:0 );
    gP->params = fnP->paramCount + variadic;
    gP->locals = fnP->localCount;
    gP->temps = fnP->tempCount;
    gP->pBase = 1 + gP->hasP0;
    gP->aBase = gP->pBase + gP->params;
    gP->tBase = gP->aBase + gP->locals;
    runs = tempRuns(fnP, gP, dP);
    gP->count = gP->tBase + runs;
    gP->nodesP = frAlloc((size_t)gP->count * sizeof(FrNode));
    nP = gP->nodesP;
    nP[0].labelP = frName("F%dr", fnP->number, 0);
    nP[0].width = 1;
    if( gP->hasP0 )
    {
        nP[1].labelP = frName("F%dp0", fnP->number, 0);
        nP[1].commentP = "the result's address";
        nP[1].width = 1;
        nP[1].isParam = 1;
    }
    pP = typeP->paramsP;
    for( i = 1; i <= fnP->paramCount; i++ )
    {
        n = gP->pBase + i - 1;
        nP[n].labelP = layoutParamWord(fnP, i);
        nP[n].commentP = ( (pP && pP->nameP)?pP->nameP:NULL );
        nP[n].width = ( pP?layoutWords(pP->typeP):1 );
        nP[n].isParam = 1;
        pP = ( pP?pP->nextP:NULL );
    }
    if( variadic )
    {
        n = gP->pBase + fnP->paramCount;
        nP[n].labelP = frName("F%dp%d", fnP->number, fnP->paramCount + 1);
        nP[n].commentP = "the variable arguments' address";
        nP[n].width = 1;
        nP[n].isParam = 1;
    }
    for( i = 1; i <= fnP->localCount; i++ )
    {
        n = gP->aBase + i - 1;
        nP[n].labelP = layoutLocalWord(fnP, i);
        nP[n].commentP = fnP->localNamesPP[i - 1];
        nP[n].width = ( (fnP->localWordsP[i - 1] > 0)?fnP->localWordsP[i - 1]:1 );
    }
    for( i = 1; i <= fnP->tempCount; i++ )
    {
        // tNodeP holds the run's number, from 1, until here, where it
        // becomes the run's node.
        n = gP->tBase + gP->tNodeP[i] - 1;
        gP->tNodeP[i] = n;
        if( !nP[n].labelP )
        {
            nP[n].labelP = frName("F%dt%d", fnP->number, i);
            nP[n].tempFirst = i;
        }
        gP->tAddP[i] = nP[n].width;
        nP[n].width++;
    }
    gP->total = 0;
    for( n = 0; n < gP->count; n++ )
    {
        gP->total += nP[n].width;
    }
}

enum { FR_IGNORE = -1, FR_UNKNOWN = -2 };

// Returns the node a frame name of the function names, such as "F5a3".
// *addP is the named word's place in the node, for a temporary in a run.
// Returns FR_IGNORE for F<n>z and the pointer entry's words, and
// FR_UNKNOWN for a name that is none of the frame's, which is then not
// shared.
static int
nodeOf(const FuncInfo *fnP, const FrGraph *gP, const char *nameP, long *addP)
{
const char *cP;
long number;
long index;
char part;

    *addP = 0;
    if( !nameP || (nameP[0] != 'F') )
    {
        return FR_UNKNOWN;
    }
    cP = nameP + 1;
    number = 0;
    while( (*cP >= '0') && (*cP <= '9') )
    {
        number = (number * 10) + (*cP - '0');
        cP++;
    }
    if( (cP == nameP + 1) || (number != fnP->number) )
    {
        return FR_UNKNOWN;
    }
    part = *cP++;
    index = -1;
    if( (*cP >= '0') && (*cP <= '9') )
    {
        index = 0;
        while( (*cP >= '0') && (*cP <= '9') )
        {
            index = (index * 10) + (*cP - '0');
            cP++;
        }
    }
    // A parameter's or an automatic's label can carry its C name.
    if( ((part == 'p') || (part == 'a'))?!layoutNameTail(cP):(*cP != '\0') )
    {
        return FR_UNKNOWN;
    }
    switch( part )
    {
    case 'r':
        return ( (index < 0)?0:FR_UNKNOWN );
    case 'z':
    case 'q':
    case 'b':
    case 's':
        return ( (index < 0)?FR_IGNORE:FR_UNKNOWN );
    case 'p':
        if( index == 0 )
        {
            return ( gP->hasP0?1:FR_UNKNOWN );
        }
        return ( ((index >= 1) && (index <= gP->params))?(int)(gP->pBase + index - 1):FR_UNKNOWN );
    case 'a':
        return ( ((index >= 1) && (index <= gP->locals))?(int)(gP->aBase + index - 1):FR_UNKNOWN );
    case 't':
        if( (index < 1) || (index > gP->temps) )
        {
            return FR_UNKNOWN;
        }
        *addP = gP->tAddP[index];
        return gP->tNodeP[index];
    default:
        return FR_UNKNOWN;
    }
}

// Returns nonzero when baseP is a scalar parameter or automatic of fnP
// stored in one char, its value in the low half of a separate word.
static int
isByteScalar(const FuncInfo *fnP, const char *baseP)
{
Symbol *symP;
int i;

    // Match each name's word, since a callee inlined twice names its
    // symbols twice.
    for( i = 0; i < fnP->namedCount; i++ )
    {
        symP = fnP->namedPP[i];
        if( fnP->namedWordsPP[i] && (strcmp(fnP->namedWordsPP[i], baseP) == 0) )
        {
            return typeIsByte(symP->typeP);
        }
    }
    return 0;
}

// Finds each location's node, -1 for no word of the function's frame, and
// its index among infoP's references to other functions' run words, -1
// for none.
// Returns nonzero when every frame word is one of the nodes' words.
static int
mapLocations(const FuncInfo *fnP, FrGraph *gP, const DfFunc *dP, int *locNodeP, int *locRefP, FrInfo *infoP)
{
const DfLoc *lP;
FrRef *rP;
long word;
int n;
int l;

    for( l = 0; l < dP->locCount; l++ )
    {
        locNodeP[l] = -1;
        locRefP[l] = -1;
        lP = &dP->locsP[l];
        if( (l < DFL_WORDS) || ((lP->cls != DFC_OWN) && (lP->cls != DFC_FRAME)) )
        {
            continue;
        }
        if( lP->fn != fnP->number )
        {
            if( (lP->fn >= 0) && lP->part && strchr("rpat", lP->part) && lP->baseP )
            {
                rP = &infoP->refsP[infoP->refCount];
                rP->fn = lP->fn;
                rP->baseP = lP->baseP;
                rP->offset = lP->offset;
                locRefP[l] = infoP->refCount++;
            }
            continue;
        }
        n = nodeOf(fnP, gP, lP->baseP, &word);
        word += lP->offset;
        if( n == FR_IGNORE )
        {
            continue;
        }
        if( n == FR_UNKNOWN )
        {
            gP->whyP = lP->baseP;
            gP->whyOffset = lP->offset;
            return 0;
        }
        if( ((word == gP->nodesP[n].width) || (word == -1)) && lP->escaped )
        {
            // The address just past a block, or just before it, is a loop's
            // end pointer, counting up or down.
            // It is no word of the block, since C never reads through it,
            // but its address escapes.
            gP->nodesP[n].escaped = 1;
            continue;
        }
        if( (word < 0) || (word >= gP->nodesP[n].width) )
        {
            gP->whyP = lP->baseP;
            gP->whyOffset = lP->offset;
            return 0;
        }
        locNodeP[l] = n;
        gP->nodesP[n].located = 1;
        // A store through a char scalar's address writes the low half
        // alone, but a read of the variable loads the entire word and
        // counts on the high half being 0.
        // That holds only while no other value ever lands in the word, so
        // once its address escapes, its word shares no slot.
        if( lP->isVolatile || lP->keepNamed
            || (lP->fescaped && !gFramesByteShared && isByteScalar(fnP, lP->baseP)) )
        {
            gP->nodesP[n].alone = 1;
        }
        if( lP->fescaped )
        {
            gP->nodesP[n].escaped = 1;
        }
    }
    return 1;
}

// The graph.

// What the graph is built from, by site.
typedef struct FrSites
{
    FrSet *namesP;              // [site * words], escaped nodes it names
    FrSet *regionP;             // [site * words], escaped nodes named on
                                // some path to it, itself included
    char *allP;                 // it can write every word
    char *popP;                 // a pop of the recursion stack
} FrSites;

// Returns nonzero for a call of the recursion stack's pop.
static int
isPop(const Insn *iP)
{
const Operand *oP;

    oP = iP->operandP;
    if( !iP->infoP || !(iP->infoP->flags & OPF_CALL) || !oP || (oP->kind != OPND_ROUTINE) || !oP->baseP )
    {
        return 0;
    }
    return ( (strcmp(oP->baseP, "__pop") == 0) || (strcmp(oP->baseP, "__popx") == 0) );
}

// Adds to the site's names the escaped node that one entry of a site, the
// instruction or a data word after it, names as a frame word or address.
// Returns zero for a name the frame does not know, else 1.
static int
noteName(const FuncInfo *fnP, FrGraph *gP, const Insn *iP, FrSet *namesP)
{
const Operand *oP;
long word;
int n;

    oP = iP->operandP;
    if( !oP || (oP->nameClass != NAME_FRAME) || (oP->fn != fnP->number) || !oP->baseP || (oP->kind == OPND_COUNT) )
    {
        return 1;
    }
    n = nodeOf(fnP, gP, oP->baseP, &word);
    if( n == FR_IGNORE )
    {
        return 1;
    }
    if( n == FR_UNKNOWN )
    {
        gP->whyP = oP->baseP;
        gP->whyOffset = 0;
        return 0;
    }
    if( (oP->kind == OPND_ADDR) && !gP->nodesP[n].located )
    {
        // An address naming none of the block's words is still the block's.
        gP->nodesP[n].escaped = 1;
    }
    frAdd(namesP, n);
    return 1;
}

// Finds each site's names and what it writes.
// Returns zero for a name the frame does not know, else 1.
static int
siteNames(const FuncInfo *fnP, FrGraph *gP, const DfFunc *dP, FrSites *fsP)
{
const Flow *flowP;
const Block *bP;
const Insn *iP;
const DfSite *sP;
int site;
int last;
int b;
int s;

    flowP = dP->flowP;
    for( b = 0; b < flowP->count; b++ )
    {
        bP = flowP->blocksPP[b];
        site = -1;
        last = dP->blockSiteP[b + 1];
        s = dP->blockSiteP[b];
        for( iP = bP->firstP; iP; iP = iP->nextP )
        {
            if( (s < last) && (iP == dP->sitesP[s].insnP) )
            {
                site = s;
                s++;
            }
            if( (site >= 0) && !iP->deleted && !iP->commentP && !noteName(fnP, gP, iP, &fsP->namesP[(size_t)site * gP->words]) )
            {
                return 0;
            }
            if( iP == bP->lastP )
            {
                break;
            }
        }
    }
    for( s = 0; s < dP->siteCount; s++ )
    {
        sP = &dP->sitesP[s];
        iP = sP->insnP;
        if( iP->raw || (iP->infoP && (iP->infoP->writes & LOC_ALL)) || (iP->operandP && (iP->operandP->kind == OPND_OPAQUE)) )
        {
            // An IOT, an opaque operand and an __asm statement can write
            // every word.
            fsP->allP[s] = 1;
        }
        if( !iP->raw && isPop(iP) )
        {
            fsP->popP[s] = 1;
        }
    }
    return 1;
}

// Finds the escaped nodes named on some path to each block's start and to
// each site, its names included, forward to a fixed point.
// A store through a pointer can write such a node there whatever the
// liveness says.
static void
regions(const FrGraph *gP, const DfFunc *dP, FrSites *fsP, FrSet *inP, FrSet *escParamsP)
{
const Flow *flowP;
const Block *bP;
FrSet *curP;
FrSet *outP;
int words;
int changed;
int b;
int s;
int k;
int p;

    flowP = dP->flowP;
    words = gP->words;
    curP = frAlloc((size_t)words * sizeof(FrSet));
    outP = frAlloc((size_t)flowP->count * words * sizeof(FrSet));
    // An escaped parameter's region starts at the entries, its caller
    // having written it.
    do
    {
        changed = 0;
        for( b = 0; b < flowP->count; b++ )
        {
            bP = flowP->blocksPP[b];
            memset(curP, 0, (size_t)words * sizeof(FrSet));
            if( bP->isEntry )
            {
                frOr(curP, escParamsP, words);
            }
            for( p = 0; p < bP->predCount; p++ )
            {
                frOr(curP, &outP[(size_t)bP->predPP[p]->id * words], words);
            }
            memcpy(&inP[(size_t)b * words], curP, (size_t)words * sizeof(FrSet));
            for( s = dP->blockSiteP[b]; s < dP->blockSiteP[b + 1]; s++ )
            {
                frOr(curP, &fsP->namesP[(size_t)s * words], words);
                memcpy(&fsP->regionP[(size_t)s * words], curP, (size_t)words * sizeof(FrSet));
            }
            for( k = 0; k < words; k++ )
            {
                if( curP[k] != outP[(size_t)b * words + k] )
                {
                    outP[(size_t)b * words + k] = curP[k];
                    changed = 1;
                }
            }
        }
    } while( changed );
    free(curP);
    free(outP);
}

// Adds the nodes of a set of locations to setP.
static void
nodesOfLocs(const DfFunc *dP, const int *locNodeP, const DfWord *locsP, FrSet *setP)
{
int l;

    for( l = DFL_WORDS; l < dP->locCount; l++ )
    {
        if( (locNodeP[l] >= 0) && dfHas(locsP, l) )
        {
            frAdd(setP, locNodeP[l]);
        }
    }
}

// Adds the other functions' words of a set of locations to setP.
static void
refsOfLocs(const DfFunc *dP, const int *locRefP, const DfWord *locsP, FrSet *setP)
{
int l;

    for( l = DFL_WORDS; l < dP->locCount; l++ )
    {
        if( (locRefP[l] >= 0) && dfHas(locsP, l) )
        {
            frAdd(setP, locRefP[l]);
        }
    }
}

// Returns nonzero when the set holds any bit.
static int
frAny(const FrSet *sP, int words)
{
int k;

    for( k = 0; k < words; k++ )
    {
        if( sP[k] )
        {
            return 1;
        }
    }
    return 0;
}

// Returns a newly allocated copy of the set.
static FrSet *
frCopy(const FrSet *sP, int words)
{
FrSet *cP;

    cP = frAlloc((size_t)words * sizeof(FrSet));
    memcpy(cP, sP, (size_t)words * sizeof(FrSet));
    return cP;
}

// Keeps a set of words live at once that holds other functions' words,
// unless it is the one kept last.
static void
keepClique(FrInfo *infoP, const FrSet *ownP, const FrSet *refP)
{
FrClique *cP;
int ow;
int rw;

    ow = infoP->graph.words;
    rw = infoP->refWords;
    cP = infoP->cliquesP;
    if( cP && (memcmp(cP->ownP, ownP, (size_t)ow * sizeof(FrSet)) == 0) && (memcmp(cP->refP, refP, (size_t)rw * sizeof(FrSet)) == 0) )
    {
        return;
    }
    cP = frAlloc(sizeof(FrClique));
    cP->ownP = frCopy(ownP, ow);
    cP->refP = frCopy(refP, rw);
    cP->nextP = infoP->cliquesP;
    infoP->cliquesP = cP;
}

// Returns nonzero when an operand as written, "c___c1_fscall" or
// "i [c___c1_fscall:B]", names __c1_fscall's entry.
static int
callsFsCall(const char *textP)
{
static const char name[] = "c___c1_fscall";
char c;

    if( !textP )
    {
        return 0;
    }
    if( (textP[0] == 'i') && (textP[1] == ' ') && (textP[2] == '[') )
    {
        textP += 3;
    }
    if( strncmp(textP, name, sizeof(name) - 1) != 0 )
    {
        return 0;
    }
    c = textP[sizeof(name) - 1];
    return ( (c == '\0') || (c == ':') || (c == ']') );
}

// Returns what a call instruction calls.
// FR_CALL_DIRECT is a jsp, a tail call's jmp or an %%ovcall, *calleePP
// the C function.
// FR_CALL_PTR is a call through a pointer, and FR_CALL_NONE a call of a
// run-time routine or no call.
static int
callTarget(const Insn *iP, FuncInfo **calleePP)
{
const Operand *oP;
FuncInfo *fnP;

    *calleePP = NULL;
    if( iP->raw || !iP->infoP || !((iP->infoP->flags & OPF_CALL) || (iP->flags & INSN_TAIL)) )
    {
        return FR_CALL_NONE;
    }
    oP = iP->operandP;
    // devio.am1's disk layer calls the C block routine from inside
    // __c1_fscall, so a call of it, near or far, is a call of that routine.
    // The routine's words must not share a slot with a word held across the
    // call.
    if( gProgram.dkfsP && oP && callsFsCall(oP->textP) )
    {
        *calleePP = gProgram.dkfsP;
        return FR_CALL_DIRECT;
    }
    if( (iP->infoP->flags & OPF_INDIRECT) || (oP && oP->indirect) )
    {
        return FR_CALL_PTR;
    }
    // No other run-time routine calls back into C but at the program's end,
    // in exit, __fault or main's return, after which no word is read.
    if( !oP || (oP->kind != OPND_ENTRY) || !oP->baseP )
    {
        return FR_CALL_NONE;
    }
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->defP && (strcmp(fnP->labelP, oP->baseP) == 0) )
        {
            *calleePP = fnP;
            return FR_CALL_DIRECT;
        }
    }
    return FR_CALL_NONE;
}

// Keeps a call of calleeP, NULL through a pointer, with the words live
// after it.
// tail is nonzero for a tail call.
static void
keepCall(FrInfo *infoP, FuncInfo *calleeP, int tail, const FrSet *ownP, const FrSet *refP)
{
FrCall *cP;

    cP = frAlloc(sizeof(FrCall));
    cP->calleeP = calleeP;
    cP->tail = tail;
    cP->ownP = frCopy(ownP, infoP->graph.words);
    cP->refP = frCopy(refP, infoP->refWords);
    cP->nextP = infoP->callsP;
    infoP->callsP = cP;
}

// Records that the nodes of setP are live at one point, so each meets every
// other and their weight is a bound.
static void
clique(FrGraph *gP, const FrSet *setP)
{
long weight;
long free;
long run;
int n;

    weight = 0;
    free = 0;
    run = 0;
    for( n = 0; n < gP->count; n++ )
    {
        if( frHas(setP, n) )
        {
            weight += gP->nodesP[n].width;
            if( !gP->nodesP[n].alone )
            {
                free += gP->nodesP[n].width;
            }
            if( gP->runP && frHas(gP->runP, n) )
            {
                run += gP->nodesP[n].width;
            }
            frOr(&gP->adjP[(size_t)n * gP->words], setP, gP->words);
        }
    }
    if( weight > gP->bound )
    {
        gP->bound = weight;
    }
    if( free > gP->boundFree )
    {
        gP->boundFree = free;
    }
    if( run > gP->runBound )
    {
        gP->runBound = run;
    }
}

// Builds the interference graph from the frame liveness.
// Keeps in infoP the points where other functions' words are live with the
// function's, and its calls.
// Returns zero when the frame cannot be shared, else nonzero.
static int
buildGraph(const FuncInfo *fnP, FrGraph *gP, const DfFunc *dP, FrInfo *infoP)
{
const Flow *flowP;
const Block *bP;
const DfSite *sP;
FrSites sites;
FuncInfo *calleeP;
FrSet *inP;
FrSet *escParamsP;
FrSet *paramsP;
FrSet *setP;
FrSet *refSetP;
DfWord *liveP;
int *locNodeP;
int *locRefP;
int words;
int lw;
int rw;
int ok;
int b;
int s;
int n;
int k;

    flowP = dP->flowP;
    words = gP->words = ( (gP->count + FR_BITS - 1) / FR_BITS );
    gP->adjP = frAlloc((size_t)gP->count * words * sizeof(FrSet));
    locNodeP = frAlloc((size_t)(dP->locCount + 1) * sizeof(int));
    locRefP = frAlloc((size_t)(dP->locCount + 1) * sizeof(int));
    infoP->refsP = frAlloc((size_t)(dP->locCount + 1) * sizeof(FrRef));
    if( !mapLocations(fnP, gP, dP, locNodeP, locRefP, infoP) )
    {
        free(locNodeP);
        free(locRefP);
        return 0;
    }
    rw = infoP->refWords = ( (infoP->refCount + FR_BITS) / FR_BITS );
    refSetP = frAlloc((size_t)rw * sizeof(FrSet));
    memset(&sites, 0, sizeof(sites));
    sites.namesP = frAlloc((size_t)(dP->siteCount + 1) * words * sizeof(FrSet));
    sites.regionP = frAlloc((size_t)(dP->siteCount + 1) * words * sizeof(FrSet));
    sites.allP = frAlloc((size_t)(dP->siteCount + 1));
    sites.popP = frAlloc((size_t)(dP->siteCount + 1));
    inP = frAlloc((size_t)(flowP->count + 1) * words * sizeof(FrSet));
    escParamsP = frAlloc((size_t)words * sizeof(FrSet));
    paramsP = frAlloc((size_t)words * sizeof(FrSet));
    setP = frAlloc((size_t)words * sizeof(FrSet));
    lw = dP->words;
    liveP = frAlloc((size_t)(lw + 1) * sizeof(DfWord));
    ok = siteNames(fnP, gP, dP, &sites);
    if( ok )
    {
        for( n = 0; n < gP->count; n++ )
        {
            if( gP->nodesP[n].isParam )
            {
                frAdd(paramsP, n);
                if( gP->nodesP[n].escaped )
                {
                    frAdd(escParamsP, n);
                }
            }
        }
        // Only the escaped nodes' names start a region.
        for( s = 0; s < dP->siteCount; s++ )
        {
            for( n = 0; n < gP->count; n++ )
            {
                if( !gP->nodesP[n].escaped || gFramesNoEscapeRange )
                {
                    sites.namesP[(size_t)s * words + (n / FR_BITS)] &= ~( (FrSet)1 << (n % FR_BITS) );
                }
            }
        }
        if( gFramesNoEscapeRange )
        {
            memset(escParamsP, 0, (size_t)words * sizeof(FrSet));
        }
        regions(gP, dP, &sites, inP, escParamsP);
        for( b = 0; b < flowP->count; b++ )
        {
            bP = flowP->blocksPP[b];
            memcpy(liveP, dP->fliveP->outPP[b], (size_t)lw * sizeof(DfWord));
            for( s = dP->blockSiteP[b + 1] - 1; s >= dP->blockSiteP[b]; s-- )
            {
                sP = &dP->sitesP[s];
                // The clique after the site is what is live, what it names
                // or has been named, and what it writes.
                // A pop writes no word for this purpose, since it puts back
                // what its push saved, and the push reads every word of the
                // run, so for each word live after the pop that is its value.
                memset(setP, 0, (size_t)words * sizeof(FrSet));
                memset(refSetP, 0, (size_t)rw * sizeof(FrSet));
                nodesOfLocs(dP, locNodeP, liveP, setP);
                refsOfLocs(dP, locRefP, liveP, refSetP);
                frOr(setP, &sites.regionP[(size_t)s * words], words);
                if( sites.allP[s] )
                {
                    for( n = 0; n < gP->count; n++ )
                    {
                        frAdd(setP, n);
                    }
                    for( n = 0; n < infoP->refCount; n++ )
                    {
                        frAdd(refSetP, n);
                    }
                }
                else if( !sites.popP[s] )
                {
                    nodesOfLocs(dP, locNodeP, sP->fmustP, setP);
                    refsOfLocs(dP, locRefP, sP->fmustP, refSetP);
                }
                clique(gP, setP);
                if( frAny(refSetP, rw) )
                {
                    keepClique(infoP, setP, refSetP);
                }
                if( callTarget(sP->insnP, &calleeP) != FR_CALL_NONE )
                {
                    // A call surely writes no frame word, so what is in the
                    // set is live after it.
                    keepCall(infoP, calleeP, (sP->insnP->flags & INSN_TAIL), setP, refSetP);
                }
                for( k = 0; k < lw; k++ )
                {
                    liveP[k] = ( (liveP[k] & ~sP->fmustP[k]) | sP->freadsP[k] );
                }
            }
            // At the block's start meet what is live there and, at an
            // entry, every parameter, which its caller has written.
            memset(setP, 0, (size_t)words * sizeof(FrSet));
            memset(refSetP, 0, (size_t)rw * sizeof(FrSet));
            nodesOfLocs(dP, locNodeP, liveP, setP);
            refsOfLocs(dP, locRefP, liveP, refSetP);
            frOr(setP, &inP[(size_t)b * words], words);
            if( bP->isEntry )
            {
                frOr(setP, paramsP, words);
            }
            clique(gP, setP);
            if( frAny(refSetP, rw) )
            {
                keepClique(infoP, setP, refSetP);
            }
        }
        for( n = 0; n < gP->count; n++ )
        {
            gP->adjP[(size_t)n * words + (n / FR_BITS)] &= ~( (FrSet)1 << (n % FR_BITS) );
            if( gP->nodesP[n].width > gP->bound )
            {
                gP->bound = gP->nodesP[n].width;
            }
            if( !gP->nodesP[n].alone && (gP->nodesP[n].width > gP->boundFree) )
            {
                gP->boundFree = gP->nodesP[n].width;
            }
            if( gP->runP && frHas(gP->runP, n) && (gP->nodesP[n].width > gP->runBound) )
            {
                gP->runBound = gP->nodesP[n].width;
            }
        }
    }
    free(locNodeP);
    free(locRefP);
    free(refSetP);
    free(sites.namesP);
    free(sites.regionP);
    free(sites.allP);
    free(sites.popP);
    free(inP);
    free(escParamsP);
    free(paramsP);
    free(setP);
    free(liveP);
    return ok;
}

// The search.

typedef struct FrSearch
{
    int count;
    const int *widthP;          // each node's words
    int **nbPP;                 // each node's neighbors
    int *degP;
    int slots;                  // the columns of cntP, the frame's words
    int *offP;                  // each node's first slot, -1 unplaced
    int *cntP;                  // [node * slots], its placed neighbors
                                // covering each slot
    int *satP;                  // the distinct slots they cover
    int cur;                    // the slots in use, the highest end placed
    int best;
    int *bestP;
    long bound;
    long steps;
    long limit;
    int stopped;
    const int *limitP;          // [node], the slot its end must not pass,
                                // 0 for none.
                                // NULL means no limit at all.
} FrSearch;

// Places node v at slot o, counting the slots it covers for its neighbors.
static void
place(FrSearch *sP, int v, int o)
{
int w;
int i;
int u;
int k;

    w = sP->widthP[v];
    sP->offP[v] = o;
    for( i = 0; i < sP->degP[v]; i++ )
    {
        u = sP->nbPP[v][i];
        for( k = o; k < o + w; k++ )
        {
            if( sP->cntP[(size_t)u * sP->slots + k]++ == 0 )
            {
                sP->satP[u]++;
            }
        }
    }
}

// Takes node v off its slot, undoing place.
static void
unplace(FrSearch *sP, int v)
{
int o;
int w;
int i;
int u;
int k;

    o = sP->offP[v];
    w = sP->widthP[v];
    for( i = 0; i < sP->degP[v]; i++ )
    {
        u = sP->nbPP[v][i];
        for( k = o; k < o + w; k++ )
        {
            if( --sP->cntP[(size_t)u * sP->slots + k] == 0 )
            {
                sP->satP[u]--;
            }
        }
    }
    sP->offP[v] = -1;
}

// Returns nonzero when v fits at o, no placed neighbor covering any of its
// slots.
static int
fits(const FrSearch *sP, int v, int o)
{
const int *cP;
int k;

    cP = &sP->cntP[(size_t)v * sP->slots];
    for( k = o; k < o + sP->widthP[v]; k++ )
    {
        if( cP[k] )
        {
            return 0;
        }
    }
    return 1;
}

// Returns the node to place next, by the most distinct slots among its
// placed neighbors, then the widest, then the most neighbors, then the
// first.
static int
choose(const FrSearch *sP)
{
int best;
int v;

    best = -1;
    for( v = 0; v < sP->count; v++ )
    {
        if( sP->offP[v] >= 0 )
        {
            continue;
        }
        if( (best < 0)
            || (sP->satP[v] > sP->satP[best])
            || ((sP->satP[v] == sP->satP[best]) && (sP->widthP[v] > sP->widthP[best]))
            || ((sP->satP[v] == sP->satP[best]) && (sP->widthP[v] == sP->widthP[best]) && (sP->degP[v] > sP->degP[best])) )
        {
            best = v;
        }
    }
    return best;
}

// Tries each slot for the next node, recursively, keeping the best
// placement found until the bound is met or the step limit stops it.
static void
search(FrSearch *sP, int placed)
{
int old;
int v;
int w;
int o;

    if( placed == sP->count )
    {
        if( sP->cur < sP->best )
        {
            sP->best = sP->cur;
            memcpy(sP->bestP, sP->offP, (size_t)sP->count * sizeof(int));
        }
        return;
    }
    v = choose(sP);
    w = sP->widthP[v];
    for( o = 0; o + w < sP->best; o++ )
    {
        if( sP->limitP && sP->limitP[v] && (o + w > sP->limitP[v]) )
        {
            break;
        }
        if( !fits(sP, v, o) )
        {
            continue;
        }
        if( sP->steps >= sP->limit )
        {
            sP->stopped = 1;
            return;
        }
        sP->steps++;
        old = sP->cur;
        place(sP, v, o);
        if( o + w > sP->cur )
        {
            sP->cur = o + w;
        }
        search(sP, placed + 1);
        unplace(sP, v);
        sP->cur = old;
        if( sP->stopped || (sP->best <= sP->bound) )
        {
            return;
        }
    }
}

// Searches for the fewest slots for count nodes of widthP words, their
// neighbors in adjP, words sets a node, from a valid start in slotP.
// Returns the slots, each node's slot left in slotP.
// *provedP is nonzero when the search proved them the fewest.
static int
searchSlots(int count, const int *widthP, const FrSet *adjP, int words, long bound, int startSlots, int pinFirst,
                       const int *limitP, int *slotP, int *provedP)
{
FrSearch s;
int least;
int n;
int m;

    // The start has startSlots slots.
    // Node 0 stays at slot 0 when pinFirst.
    // Each node ends at or before its limitP slot where that is not 0, and
    // limitP is NULL for no limit.
    *provedP = 1;
    if( (count == 0) || (bound >= startSlots) )
    {
        return startSlots;
    }
    memset(&s, 0, sizeof(s));
    s.count = count;
    s.widthP = widthP;
    s.slots = startSlots;
    s.bound = bound;
    s.limit = gFramesSteps;
    s.best = startSlots;
    s.bestP = slotP;
    s.limitP = limitP;
    s.nbPP = frAlloc((size_t)count * sizeof(int *));
    s.degP = frAlloc((size_t)count * sizeof(int));
    s.offP = frAlloc((size_t)count * sizeof(int));
    s.satP = frAlloc((size_t)count * sizeof(int));
    s.cntP = frAlloc((size_t)count * s.slots * sizeof(int));
    for( n = 0; n < count; n++ )
    {
        s.offP[n] = -1;
        for( m = 0; m < count; m++ )
        {
            if( frHas(&adjP[(size_t)n * words], m) )
            {
                s.degP[n]++;
            }
        }
        s.nbPP[n] = frAlloc((size_t)(s.degP[n] + 1) * sizeof(int));
        s.degP[n] = 0;
        for( m = 0; m < count; m++ )
        {
            if( frHas(&adjP[(size_t)n * words], m) )
            {
                s.nbPP[n][s.degP[n]++] = m;
            }
        }
    }
    if( pinFirst )
    {
        place(&s, 0, 0);
        s.cur = widthP[0];
        search(&s, 1);
    }
    else
    {
        search(&s, 0);
    }
    *provedP = !s.stopped;
    for( n = 0; n < count; n++ )
    {
        free(s.nbPP[n]);
    }
    free(s.nbPP);
    free(s.degP);
    free(s.offP);
    free(s.satP);
    free(s.cntP);
    // A best stopped short can leave slot 0 free, so every slot moves down.
    least = s.best;
    for( n = 0; n < count; n++ )
    {
        if( slotP[n] < least )
        {
            least = slotP[n];
        }
    }
    for( n = 0; n < count; n++ )
    {
        slotP[n] -= least;
    }
    return ( s.best - least );
}

// Colors a function's graph from layout.c's order, a word each, leaving
// each node's slot in slotP.
// Returns the slots.
// A recursive function's return word stays at slot 0 under pinReturn.
static int
color(const FrGraph *gP, int pinReturn, int *slotP, int *provedP)
{
int *widthP;
int slots;
int k;
int n;

    widthP = frAlloc((size_t)(gP->count + 1) * sizeof(int));
    k = 0;
    for( n = 0; n < gP->count; n++ )
    {
        widthP[n] = gP->nodesP[n].width;
        slotP[n] = k;
        k += widthP[n];
    }
    slots = searchSlots(gP->count, widthP, gP->adjP, gP->words, gP->bound, gP->total, pinReturn, NULL, slotP, provedP);
    free(widthP);
    return slots;
}

// Puts each node at its place in layout.c's order, a word each, in slotP.
// Returns the frame's words.
static int
identity(const FrGraph *gP, int *slotP)
{
int k;
int n;

    k = 0;
    for( n = 0; n < gP->count; n++ )
    {
        slotP[n] = k;
        k += gP->nodesP[n].width;
    }
    return k;
}

// The saved run.

// The function whose run framesColor is finding, its graph and the run so
// far, for dataflow.c's pushes and pops through gDfRunWordP.
static FuncInfo *gRunFnP = NULL;
static const FrGraph *gRunGraphP = NULL;
static const FrSet *gRunSetP = NULL;

// Returns 1 when the word lP of frame fn is in the run, 0 when it is not,
// and -1 for any other frame's word, whose run is not known.
// It is gDfRunWordP while a run is found.
// A word of the function's frame is in the run when its node is.
static int
runWord(int fn, const DfLoc *lP)
{
long add;
int n;

    if( !gRunFnP || (fn != gRunFnP->number) )
    {
        return -1;
    }
    n = nodeOf(gRunFnP, gRunGraphP, lP->baseP, &add);
    if( n < 0 )
    {
        // A word of no node of the frame's is taken as saved.
        return 1;
    }
    return frHas(gRunSetP, n);
}

// Returns the run's first data word after a push or a pop, past __popx's
// count of the words it drops, or NULL when there is none.
static const Insn *
runFirstWord(const Insn *iP)
{
const Insn *jP;
int skip;

    skip = ( (strcmp(iP->operandP->baseP, "__popx") == 0)?1:0 );
    for( jP = iP->nextP; jP; jP = jP->nextP )
    {
        if( jP->commentP || jP->deleted )
        {
            continue;
        }
        if( !jP->opP || jP->raw || (jP->opP[0] != '\0') )
        {
            return NULL;
        }
        if( skip == 0 )
        {
            return jP;
        }
        skip--;
    }
    return NULL;
}

// Returns nonzero for a pop of the recursion stack into fnP's frame.
// *blockP is the node of a struct result's block the pop leaves
// unrestored, else -1.
// The pop of the words above the block starts just past it.
static int
ownPop(const FuncInfo *fnP, const FrGraph *gP, const Insn *iP, int *blockP)
{
const Insn *wordP;
const Operand *oP;
long add;
int n;

    *blockP = -1;
    if( iP->raw || !isPop(iP) || !(wordP = runFirstWord(iP)) || !(oP = wordP->operandP) )
    {
        return 0;
    }
    if( (oP->nameClass != NAME_FRAME) || (oP->fn != fnP->number) || !oP->baseP )
    {
        return 0;
    }
    n = nodeOf(fnP, gP, oP->baseP, &add);
    if( (n > 0) && ((add + oP->offset) == gP->nodesP[n].width) )
    {
        *blockP = n;
    }
    return 1;
}

// Puts into aboveP the struct result blocks fnP's pops leave unrestored.
// Each needs a word of the run after it, so the pop of the words above it
// moves at least one, as genRestore requires.
static void
runAbove(const FuncInfo *fnP, const FrGraph *gP, FrSet *aboveP)
{
const Insn *iP;
int block;

    for( iP = fnP->codeP; iP; iP = iP->nextP )
    {
        if( !iP->deleted && !iP->commentP && ownPop(fnP, gP, iP, &block) && (block >= 0) )
        {
            frAdd(aboveP, block);
        }
    }
}

// Puts into setP the nodes whose address escapes, from the code's address
// operands and the locations' escapes.
// A pointer or a callee can read these words, so they are kept in the run.
static void
runEscaped(const FuncInfo *fnP, const FrGraph *gP, const DfFunc *dP, FrSet *setP)
{
const Insn *iP;
const Operand *oP;
const DfLoc *lP;
long add;
int n;
int l;

    for( iP = fnP->codeP; iP; iP = iP->nextP )
    {
        if( iP->deleted || iP->commentP || iP->raw || !iP->opP || (iP->opP[0] == '\0') )
        {
            // A data word's address is its routine's, such as a push's or
            // a pop's run or a floating routine's operand, and is modeled.
            continue;
        }
        oP = iP->operandP;
        if( oP && (oP->kind == OPND_ADDR) && (oP->nameClass == NAME_FRAME) && (oP->fn == fnP->number) && oP->baseP
            && ((n = nodeOf(fnP, gP, oP->baseP, &add)) >= 0) )
        {
            frAdd(setP, n);
        }
    }
    for( l = DFL_WORDS; l < dP->locCount; l++ )
    {
        lP = &dP->locsP[l];
        if( ((lP->cls == DFC_OWN) || (lP->cls == DFC_FRAME)) && (lP->fn == fnP->number) && lP->fescaped
            && ((n = nodeOf(fnP, gP, lP->baseP, &add)) >= 0) )
        {
            frAdd(setP, n);
        }
    }
}

// Finds the node of each location that is a word of fnP's frame, else -1.
static void
ownLocNodes(const FuncInfo *fnP, const FrGraph *gP, const DfFunc *dP, int *locNodeP)
{
const DfLoc *lP;
long word;
int n;
int l;

    for( l = 0; l < dP->locCount; l++ )
    {
        locNodeP[l] = -1;
        lP = &dP->locsP[l];
        if( (l < DFL_WORDS) || ((lP->cls != DFC_OWN) && (lP->cls != DFC_FRAME)) || (lP->fn != fnP->number) )
        {
            continue;
        }
        n = nodeOf(fnP, gP, lP->baseP, &word);
        word += lP->offset;
        if( (n >= 0) && (word >= 0) && (word < gP->nodesP[n].width) )
        {
            locNodeP[l] = n;
        }
    }
}

// Puts into runP the nodes live after each of fnP's calls within its cycle
// that is not a tail call.
// Such a call is a direct call of a member, a call through a pointer, which
// can enter the cycle, or the pop after a call of fnP itself.
static void
runLive(FuncInfo *fnP, const FrGraph *gP, const DfFunc *dP, const int *locNodeP, FrSet *runP)
{
const Flow *flowP;
const DfSite *sP;
FuncInfo *calleeP;
DfWord *liveP;
int block;
int kind;
int lw;
int b;
int s;
int k;

    flowP = dP->flowP;
    lw = dP->words;
    liveP = frAlloc((size_t)(lw + 1) * sizeof(DfWord));
    for( b = 0; b < flowP->count; b++ )
    {
        memcpy(liveP, dP->fliveP->outPP[b], (size_t)lw * sizeof(DfWord));
        for( s = dP->blockSiteP[b + 1] - 1; s >= dP->blockSiteP[b]; s-- )
        {
            sP = &dP->sitesP[s];
            if( ownPop(fnP, gP, sP->insnP, &block) )
            {
                // The liveness takes the run as written at the pop.
                nodesOfLocs(dP, locNodeP, liveP, runP);
            }
            else
            {
                kind = callTarget(sP->insnP, &calleeP);
                if( (kind == FR_CALL_PTR) || ((kind == FR_CALL_DIRECT) && progSameCycle(fnP, calleeP) && !(sP->insnP->flags & INSN_TAIL)) )
                {
                    nodesOfLocs(dP, locNodeP, liveP, runP);
                }
            }
            for( k = 0; k < lw; k++ )
            {
                liveP[k] = ( (liveP[k] & ~sP->fmustP[k]) | sP->freadsP[k] );
            }
        }
    }
    free(liveP);
}

// Returns the saved run of fnP, a member of a cycle, newly allocated.
// The run is its return word, its escaped nodes, each struct result block a
// pop leaves unrestored, and every node live after one of its calls within
// the cycle that is not a tail call.
// *flowPP and *dPP are replaced by the last round's, whose pushes and pops
// of the run read and write it alone.
static FrSet *
findRun(FuncInfo *fnP, const FrGraph *gP, const Flow **flowPP, DfFunc **dPP, const FrSet *aboveP)
{
FrSet *runP;
FrSet *nextP;
int *locNodeP;
int words;

    words = gP->words;
    runP = frAlloc((size_t)words * sizeof(FrSet));
    nextP = frAlloc((size_t)words * sizeof(FrSet));
    frAdd(runP, 0);
    frOr(runP, aboveP, words);
    runEscaped(fnP, gP, *dPP, runP);
    gRunFnP = fnP;
    gRunGraphP = gP;
    gRunSetP = runP;
    gDfRunWordP = runWord;
    // From the return word, the escaped nodes and the blocks up, the frame
    // liveness is solved again each round with the last round's run, a
    // push of the run reading the run alone, until the run stops growing.
    // A word that only a later push of the run reads is then not kept by
    // that push alone.
    for( ;; )
    {
        dfFree(*dPP);
        *flowPP = irBuildFlow(fnP->labelP, fnP->number, fnP->codeP);
        *dPP = dfBuild(*flowPP);
        dfFrameLiveness(*dPP);
        locNodeP = frAlloc((size_t)((*dPP)->locCount + 1) * sizeof(int));
        ownLocNodes(fnP, gP, *dPP, locNodeP);
        memcpy(nextP, runP, (size_t)words * sizeof(FrSet));
        runLive(fnP, gP, *dPP, locNodeP, nextP);
        free(locNodeP);
        if( memcmp(nextP, runP, (size_t)words * sizeof(FrSet)) == 0 )
        {
            break;
        }
        memcpy(runP, nextP, (size_t)words * sizeof(FrSet));
    }
    gDfRunWordP = NULL;
    gRunFnP = NULL;
    gRunGraphP = NULL;
    gRunSetP = NULL;
    free(nextP);
    return runP;
}

// Colors a member of a cycle's graph with its saved run first, the run's
// nodes alone, the return word at slot 0, in the fewest slots.
// It then colors every node, the run's kept within those slots, so the run
// is shortened first.
// Returns the frame's slots, each node's slot in slotP, and the run's slots
// in *runLenP.
static int
colorRun(const FrGraph *gP, const FrSet *runP, int *slotP, int *runLenP, int *provedP)
{
FrSet *adjP;
int *idxP;
int *posP;
int *widthP;
int *subSlotP;
int *limitP;
long bound;
int runSlots;
int slots;
int proved;
int start;
int total;
int sw;
int k;
int n;
int i;
int j;

    idxP = frAlloc((size_t)(gP->count + 1) * sizeof(int));
    posP = frAlloc((size_t)(gP->count + 1) * sizeof(int));
    k = 0;
    for( n = 0; n < gP->count; n++ )
    {
        posP[n] = -1;
        if( frHas(runP, n) )
        {
            // Node 0, the return word, first.
            posP[n] = k;
            idxP[k++] = n;
        }
    }
    sw = ( (k + FR_BITS - 1) / FR_BITS );
    widthP = frAlloc((size_t)(gP->count + 1) * sizeof(int));
    subSlotP = frAlloc((size_t)(k + 1) * sizeof(int));
    adjP = frAlloc((size_t)(k + 1) * (sw + 1) * sizeof(FrSet));
    total = 0;
    for( i = 0; i < k; i++ )
    {
        n = idxP[i];
        widthP[i] = gP->nodesP[n].width;
        subSlotP[i] = total;
        total += widthP[i];
        for( j = 0; j < k; j++ )
        {
            if( frHas(&gP->adjP[(size_t)n * gP->words], idxP[j]) )
            {
                frAdd(&adjP[(size_t)i * sw], j);
            }
        }
    }
    runSlots = searchSlots(k, widthP, adjP, sw, gP->runBound, total, 1, NULL, subSlotP, &proved);

    // Every node, from the run's slots and the rest side by side after
    // them.
    // Other nodes can take slots inside the run, since a deeper call writes
    // them only between the push and the pop that puts the run back, and
    // none of them is live after the pop.
    limitP = frAlloc((size_t)(gP->count + 1) * sizeof(int));
    start = runSlots;
    for( n = 0; n < gP->count; n++ )
    {
        widthP[n] = gP->nodesP[n].width;
        if( posP[n] >= 0 )
        {
            slotP[n] = subSlotP[posP[n]];
            limitP[n] = runSlots;
        }
        else
        {
            slotP[n] = start;
            start += widthP[n];
            limitP[n] = 0;
        }
    }
    // A run proved the fewest is also a bound on the frame.
    bound = gP->bound;
    if( proved && (runSlots > bound) )
    {
        bound = runSlots;
    }
    slots = searchSlots(gP->count, widthP, gP->adjP, gP->words, bound, start, 1, limitP, slotP, provedP);
    *provedP = ( *provedP && proved );
    *runLenP = runSlots;
    free(idxP);
    free(posP);
    free(widthP);
    free(subSlotP);
    free(adjP);
    free(limitP);
    return slots;
}

// The function.

// Keeps a function's dump text by its name, replacing any kept before.
static void
dumpKeep(const char *nameP, char *textP)
{
FrDump *dP;

    for( dP = gDumpsP; dP; dP = dP->nextP )
    {
        if( strcmp(dP->nameP, nameP) == 0 )
        {
            free(dP->textP);
            dP->textP = textP;
            return;
        }
    }
    dP = treeAlloc(sizeof(FrDump));
    dP->nameP = treeStrdup(nameP);
    dP->textP = textP;
    if( gDumpTailP )
    {
        gDumpTailP->nextP = dP;
    }
    else
    {
        gDumpsP = dP;
    }
    gDumpTailP = dP;
}

// Holds fnP's place among the dumps, in the order its code was generated,
// before genAll colors the frames callees first.
void
framesDumpReserve(const FuncInfo *fnP)
{
    if( gIrDump )
    {
        dumpKeep(fnP->labelP, NULL);
    }
}

// Keeps the dump's lines for one function, its frame, then each word's
// slot, and for a member of a cycle its saved run, the slots a push moves.
static void
dumpFrame(const FuncInfo *fnP, const FrGraph *gP, const int *slotP, int slots, int proved, int shared, int runLen)
{
FILE *outP;
char *textP;
size_t size;
int n;

    textP = NULL;
    size = 0;
    outP = open_memstream(&textP, &size);
    if( !outP )
    {
        diagFatal("out of memory");
    }
    if( !shared )
    {
        // The name it could not place, so a refusal can be traced.
        fprintf(outP, "frame %s: %d words, not shared (%s+%ld)\n", fnP->labelP, gP->total, gP->whyP?gP->whyP:"?", gP->whyOffset);
    }
    else
    {
        fprintf(outP, "frame %s: %d slots of %d words, bound %ld, %s\n", fnP->labelP, slots, gP->total, gP->bound, proved?"minimum":"limit");
        for( n = 0; n < gP->count; n++ )
        {
            if( gP->nodesP[n].width > 1 )
            {
                fprintf(outP, "slot %s: %s %d+%d\n", fnP->labelP, gP->nodesP[n].labelP, slotP[n], gP->nodesP[n].width);
            }
            else
            {
                fprintf(outP, "slot %s: %s %d\n", fnP->labelP, gP->nodesP[n].labelP, slotP[n]);
            }
        }
        if( runLen >= 0 )
        {
            fprintf(outP, "run %s: %d of %d slots\n", fnP->labelP, runLen, slots);
        }
    }
    fclose(outP);
    dumpKeep(fnP->labelP, textP);
}

// Frees a function graph's arrays.
static void
freeGraph(FrGraph *gP)
{
    free(gP->nodesP);
    free(gP->adjP);
    free(gP->tNodeP);
    free(gP->tAddP);
}

// Returns the FrameSlot of each frame word layout.c writes, newly
// allocated, their number in *countP.
// There is a node each, but a run of temporaries a word each at its place
// in the run, and F<n>z, of no width, at zSlot when that is not -1.
static FrameSlot *
slotsOf(const FuncInfo *fnP, const FrGraph *gP, const int *slotP, int zSlot, int *countP)
{
FrameSlot *fsP;
const FrNode *nP;
int count;
int n;
int k;

    count = 0;
    for( n = 0; n < gP->count; n++ )
    {
        count += ( gP->nodesP[n].tempFirst?gP->nodesP[n].width:1 );
    }
    fsP = treeAlloc((size_t)(count + 1) * sizeof(FrameSlot));
    count = 0;
    for( n = 0; n < gP->count; n++ )
    {
        nP = &gP->nodesP[n];
        if( !nP->tempFirst )
        {
            fsP[count].labelP = nP->labelP;
            fsP[count].commentP = nP->commentP;
            fsP[count].width = nP->width;
            fsP[count].slot = slotP[n];
            count++;
            continue;
        }
        for( k = 0; k < nP->width; k++ )
        {
            fsP[count].labelP = ( (k == 0)?nP->labelP:frName("F%dt%d", fnP->number, nP->tempFirst + k) );
            fsP[count].commentP = NULL;
            fsP[count].width = 1;
            fsP[count].slot = slotP[n] + k;
            fsP[count].inRun = ( (nP->width > 1)?1:0 );
            count++;
        }
    }
    if( zSlot >= 0 )
    {
        fsP[count].labelP = frName("F%dz", fnP->number, 0);
        fsP[count].commentP = NULL;
        fsP[count].width = 0;
        fsP[count].slot = zSlot;
        count++;
    }
    *countP = count;
    return fsP;
}

// Gives fnP's frame words their slots, after its code is final.
// It does nothing at -O0 or under -fno-share.
// A frame no smaller is left a word each.
void
framesColor(FuncInfo *fnP)
{
FrInfo *infoP;
FrGraph *gP;
const Flow *flowP;
DfFunc *dP;
FrSet *aboveP;
int slots;
int size;
int runLen;
int proved;
int n;

    fnP->frameSlots = 0;
    fnP->slotsP = NULL;
    fnP->slotCount = 0;
    fnP->framesP = NULL;
    if( (gGenOpt == OPT_O0) || !gFramesShare || !fnP->defP || !fnP->codeP )
    {
        return;
    }
    infoP = frAlloc(sizeof(FrInfo));
    gP = &infoP->graph;
    flowP = irBuildFlow(fnP->labelP, fnP->number, fnP->codeP);
    dP = dfBuild(flowP);
    dfFrameLiveness(dP);
    // The nodes after the locations, which show the runs of temporaries.
    buildNodes(fnP, gP, dP);
    gP->words = ( (gP->count + FR_BITS - 1) / FR_BITS );
    aboveP = frAlloc((size_t)gP->words * sizeof(FrSet));
    if( fnP->recursive )
    {
        runAbove(fnP, gP, aboveP);
        if( !gGenPushLive )
        {
            // Without gGenPushLive's push of the live words alone, the run
            // is the entire frame.
            gP->runP = frAlloc((size_t)gP->words * sizeof(FrSet));
            for( n = 0; n < gP->count; n++ )
            {
                frAdd(gP->runP, n);
            }
        }
        else if( fnP->runEmpty )
        {
            gP->runP = frAlloc((size_t)gP->words * sizeof(FrSet));
        }
        else
        {
            gP->runP = findRun(fnP, gP, &flowP, &dP, aboveP);
        }
    }
    if( !buildGraph(fnP, gP, dP, infoP) )
    {
        dfFree(dP);
        if( gIrDump )
        {
            dumpFrame(fnP, gP, NULL, gP->total, 1, 0, -1);
        }
        freeGraph(gP);
        free(gP->runP);
        free(aboveP);
        free(infoP->refsP);
        free(infoP);
        return;
    }
    dfFree(dP);
    infoP->slotP = frAlloc((size_t)(gP->count + 1) * sizeof(int));
    runLen = -1;
    if( !fnP->recursive )
    {
        slots = color(gP, 0, infoP->slotP, &proved);
    }
    else if( !gGenPushLive )
    {
        slots = color(gP, 1, infoP->slotP, &proved);
        runLen = slots;
    }
    else if( fnP->runEmpty )
    {
        // A member whose every call within its cycle is a tail call, as
        // gen.c's findEmptyRuns finds, is never pushed.
        // F<n>z only marks the return word's slot.
        slots = color(gP, 0, infoP->slotP, &proved);
        runLen = 0;
    }
    else
    {
        slots = colorRun(gP, gP->runP, infoP->slotP, &runLen, &proved);
    }
    if( runLen > 0 )
    {
        // A word of the run after each struct result's block a pop leaves
        // unrestored, so the pop of the words above it moves at least one.
        for( n = 0; n < gP->count; n++ )
        {
            if( frHas(aboveP, n) && (infoP->slotP[n] + gP->nodesP[n].width + 1 > runLen) )
            {
                runLen = infoP->slotP[n] + gP->nodesP[n].width + 1;
            }
        }
        if( gFramesPushShort && (runLen >= 2) )
        {
            runLen--;
        }
    }
    size = ( (runLen > slots)?runLen:slots );
    if( size > gP->total )
    {
        // With no room above a block, the frame falls back to layout.c's
        // order, whose temporary after the blocks is there for it, and the
        // run is the entire frame.
        slots = size = identity(gP, infoP->slotP);
        runLen = size;
        proved = 1;
    }
    infoP->slots = size;
    infoP->runLen = runLen;
    if( (size < gP->total) || ((runLen >= 0) && (runLen < size)) )
    {
        fnP->slotsP = slotsOf(fnP, gP, infoP->slotP, runLen, &fnP->slotCount);
        fnP->frameSlots = size;
    }
    optCountsSet(fnP->labelP, OPT_SHARE_SAVED, (long)(gP->total - size));
    optCountsSet(fnP->labelP, OPT_SHARE_GAP, proved?0L:(long)(slots - gP->bound));
    if( gIrDump )
    {
        dumpFrame(fnP, gP, infoP->slotP, size, proved, 1, runLen);
    }
    free(aboveP);
    // Kept for the bank's sharing by framesShare.
    fnP->framesP = infoP;
}

// The "may be used uninitialized" warning.

// The forward problem's state, the candidates being a scalar automatic's
// words.
typedef struct FrUninit
{
    DfFunc *dP;
    const DfWord *candP;
} FrUninit;

// Returns nonzero when a site can write every word, as an __asm line, an
// IOT or an operand the recognizer does not know can.
// It ends the candidates there, so an __asm block that writes a variable
// draws no warning after it.
static int
writesAll(const Insn *iP)
{
    if( iP->raw || !iP->infoP )
    {
        return 1;
    }
    return ( (iP->infoP->writes & LOC_ALL) || (iP->operandP && (iP->operandP->kind == OPND_OPAQUE)) );
}

// Returns 1 for a call of the recursion stack's push, 2 for one of its
// pops, or 0 for anything else.
static int
stackCall(const Insn *iP)
{
const Operand *oP;

    oP = iP->operandP;
    if( iP->raw || !iP->infoP || !(iP->infoP->flags & OPF_CALL) || !oP || (oP->kind != OPND_ROUTINE) || !oP->baseP )
    {
        return 0;
    }
    if( strcmp(oP->baseP, "__push") == 0 )
    {
        return 1;
    }
    return ( ((strcmp(oP->baseP, "__pop") == 0) || (strcmp(oP->baseP, "__popx") == 0))?2:0 );
}

// Returns nonzero when a site's frame reads are a C read of the words it
// names.
// A site that reads every word is not, nor is the recursion stack's push or
// pop, which only move the words.
static int
readsAsC(const Insn *iP)
{
const Operand *oP;

    if( iP->raw || !iP->infoP || (iP->infoP->reads & LOC_ALL) )
    {
        return 0;
    }
    oP = iP->operandP;
    if( oP && (oP->kind == OPND_OPAQUE) )
    {
        return 0;
    }
    return ( stackCall(iP) == 0 );
}

// Steps one site forward, the candidates it can write becoming written.
// popKeeps says a pop leaves them as they are, since it puts back what the
// push before it saved.
static void
uninitStep(const DfFunc *dP, const DfSite *sP, const DfWord *candP, DfWord *setP, int popKeeps)
{
int w;

    if( popKeeps && !gFramesUninitCallWrites && (stackCall(sP->insnP) == 2) )
    {
        return;
    }
    if( writesAll(sP->insnP) )
    {
        for( w = 0; w < dP->words; w++ )
        {
            setP[w] = 0;
        }
        return;
    }
    for( w = 0; w < dP->words; w++ )
    {
        setP[w] &= ~(sP->fmustP[w] | (sP->mayP[w] & candP[w]));
    }
}

// Steps forward through a block, leaving the candidates still unwritten
// after it.
static void
uninitTransfer(void *ctxP, const Block *bP, const DfWord *inP, DfWord *outP)
{
FrUninit *uP;
DfFunc *dP;
int s;

    uP = ctxP;
    dP = uP->dP;
    memcpy(outP, inP, (size_t)dP->words * sizeof(DfWord));
    for( s = dP->blockSiteP[bP->id]; s < dP->blockSiteP[bP->id + 1]; s++ )
    {
        uninitStep(dP, &dP->sitesP[s], uP->candP, outP, 1);
    }
}

// The constants on each path.
// The single set above never asks which way a skip goes, so a variable
// written under a test and read under the same test is warned.
// Where the single set warns, the problem runs again over paths.
// A block's state is a short list of paths.
// Each is a set of the candidates maybe unwritten, along with a valuation
// in which each of the function's words is known to hold one value or not
// known.
// A path takes a skip's way out only when the range facts, narrowed by its
// valuation, let a value take it.
// A path is dropped only where what it knows decides the skip, so only a
// warning on a path that cannot run goes.
// The code is not touched.

// The most paths a block keeps.
// Past that many its paths become one, its sets joined and no word known,
// which is the single set's answer.
#define FR_UNINIT_PATHS 8
// The rounds before the paths are given up and the single set's warnings
// kept.
#define FR_UNINIT_ROUNDS 200

// Set by -fcontrol-uninit-no-paths, the single set's warnings alone.
int gFramesUninitNoPaths = 0;

// Set by -fcontrol-uninit-call-writes, a call that can enter the function
// again taken as writing its variables.
int gFramesUninitCallWrites = 0;

typedef struct FrPath
{
    DfWord *setP;               // the candidates maybe unwritten
    DfRange *valP;              // by tracked word, its value, lo > hi when
                                // not known
} FrPath;

typedef struct FrPaths
{
    int count;
    int max;
    FrPath *pathsP;
} FrPaths;

typedef struct FrWalk
{
    DfFunc *dP;
    const DfWord *candP;
    int *trackP;                // the tracked words' locations
    int tracks;
    DfRangeState *stP;          // room for one path through a block
    DfRangeState *edgeP;        // and on one of its edges
    DfRange *savedP;            // by tracked word, its value at the last
                                // push
} FrWalk;

// Returns nonzero when a path's value of a word is known.
static int
valKnown(const DfRange *rP)
{
    return ( rP->lo <= rP->hi );
}

// Marks a path's value of a word as not known.
static void
valUnknown(DfRange *rP)
{
    rP->lo = 1;
    rP->hi = 0;
    rP->mz = 0;
    rP->nz = 0;
}

// Returns nonzero when two values are the same.
static int
valSame(const DfRange *aP, const DfRange *bP)
{
    return ( (aP->lo == bP->lo) && (aP->hi == bP->hi) && (aP->mz == bP->mz) && (aP->nz == bP->nz) );
}

// Adds a path holding copies of setP and valP to the list.
static void
pathsAdd(const FrWalk *wP, FrPaths *psP, const DfWord *setP, const DfRange *valP)
{
FrPath *pP;

    if( psP->count >= psP->max )
    {
        psP->max = (psP->max * 2) + 8;
        psP->pathsP = realloc(psP->pathsP, ((size_t)psP->max * sizeof(FrPath)));
        if( !psP->pathsP )
        {
            diagFatal("out of memory");
        }
    }
    pP = &psP->pathsP[psP->count++];
    pP->setP = frAlloc((size_t)wP->dP->words * sizeof(DfWord));
    memcpy(pP->setP, setP, (size_t)wP->dP->words * sizeof(DfWord));
    pP->valP = frAlloc((size_t)(wP->tracks + 1) * sizeof(DfRange));
    memcpy(pP->valP, valP, (size_t)wP->tracks * sizeof(DfRange));
}

// Removes path i, the last moving into its place.
static void
pathsRemove(FrPaths *psP, int i)
{
    free(psP->pathsP[i].setP);
    free(psP->pathsP[i].valP);
    psP->pathsP[i] = psP->pathsP[--psP->count];
}

// Removes every path of the list.
static void
pathsClear(FrPaths *psP)
{
    while( psP->count > 0 )
    {
        pathsRemove(psP, psP->count - 1);
    }
}

// Returns nonzero when two paths have the same valuation.
static int
pathValsSame(const FrWalk *wP, const FrPath *aP, const FrPath *bP)
{
int t;

    for( t = 0; t < wP->tracks; t++ )
    {
        if( !valSame(&aP->valP[t], &bP->valP[t]) )
        {
            return 0;
        }
    }
    return 1;
}

// Returns nonzero when path aP covers path bP.
// Every value bP knows, aP knows or leaves unknown, and every candidate bP
// can leave unwritten, aP can.
static int
pathCovers(const FrWalk *wP, const FrPath *aP, const FrPath *bP)
{
int w;
int t;

    for( w = 0; w < wP->dP->words; w++ )
    {
        if( bP->setP[w] & ~aP->setP[w] )
        {
            return 0;
        }
    }
    for( t = 0; t < wP->tracks; t++ )
    {
        if( valKnown(&aP->valP[t]) && !valSame(&aP->valP[t], &bP->valP[t]) )
        {
            return 0;
        }
    }
    return 1;
}

// Joins path bP into path aP.
// The result holds the candidates either can leave unwritten, each word
// known where both know the same value.
static void
pathJoin(const FrWalk *wP, FrPath *aP, const FrPath *bP)
{
int w;
int t;

    for( w = 0; w < wP->dP->words; w++ )
    {
        aP->setP[w] |= bP->setP[w];
    }
    for( t = 0; t < wP->tracks; t++ )
    {
        if( !valSame(&aP->valP[t], &bP->valP[t]) )
        {
            valUnknown(&aP->valP[t]);
        }
    }
}

// Merges the paths so no two have one valuation and none covers another.
static void
pathsMerge(const FrWalk *wP, FrPaths *psP)
{
int i;
int j;

    // Paths of one valuation are one path, their sets joined.
    for( i = 0; i < psP->count; i++ )
    {
        for( j = i + 1; j < psP->count; )
        {
            if( pathValsSame(wP, &psP->pathsP[i], &psP->pathsP[j]) )
            {
                pathJoin(wP, &psP->pathsP[i], &psP->pathsP[j]);
                pathsRemove(psP, j);
            }
            else
            {
                j++;
            }
        }
    }
    // A path another covers adds nothing.
    // No two cover each other, since their valuations differ.
    for( i = 0; i < psP->count; )
    {
        for( j = 0; j < psP->count; j++ )
        {
            if( (j != i) && pathCovers(wP, &psP->pathsP[j], &psP->pathsP[i]) )
            {
                break;
            }
        }
        if( j < psP->count )
        {
            pathsRemove(psP, i);
        }
        else
        {
            i++;
        }
    }
}

// Brings a block's paths to a canonical form, so two lists of the same
// paths compare the same, and keeps them within FR_UNINIT_PATHS.
static void
pathsTidy(const FrWalk *wP, FrPaths *psP)
{
FrPath *pP;
int i;
int w;

    // A path whose candidates are all written can warn of none, and none
    // becomes unwritten again.
    for( i = 0; i < psP->count; )
    {
        pP = &psP->pathsP[i];
        for( w = 0; (w < wP->dP->words) && !pP->setP[w]; w++ )
        {
        }
        if( w == wP->dP->words )
        {
            pathsRemove(psP, i);
        }
        else
        {
            i++;
        }
    }
    pathsMerge(wP, psP);
    if( psP->count > FR_UNINIT_PATHS )
    {
        // Too many paths, as when a loop's counter makes a path a turn,
        // become one path for the block, each word known where every path
        // agrees.
        pP = &psP->pathsP[0];
        while( psP->count > 1 )
        {
            pathJoin(wP, pP, &psP->pathsP[psP->count - 1]);
            pathsRemove(psP, psP->count - 1);
        }
    }
}

// Returns nonzero when two tidied lists hold the same paths.
static int
pathsSame(const FrWalk *wP, const FrPaths *aP, const FrPaths *bP)
{
int i;
int j;

    if( aP->count != bP->count )
    {
        return 0;
    }
    for( i = 0; i < aP->count; i++ )
    {
        for( j = 0; j < bP->count; j++ )
        {
            if( pathValsSame(wP, &aP->pathsP[i], &bP->pathsP[j])
                && (memcmp(aP->pathsP[i].setP, bP->pathsP[j].setP, (size_t)wP->dP->words * sizeof(DfWord)) == 0) )
            {
                break;
            }
        }
        if( j == bP->count )
        {
            return 0;
        }
    }
    return 1;
}

// Returns nonzero when block bP starts at label textP.
static int
blockHasLabel(const Block *bP, const char *textP)
{
const Insn *iP;

    for( iP = bP->firstP; iP; iP = iP->nextP )
    {
        if( !iP->deleted && iP->labelP && (strcmp(iP->labelP, textP) == 0) )
        {
            return 1;
        }
        if( (iP == bP->lastP) || (!iP->deleted && iP->opP) )
        {
            break;
        }
    }
    return 0;
}

// Returns the site of a switch's add when block bP ends in its jump table,
// or -1.
// gen.c's genJumpTable writes the table as add [T+0N], dac t, jmp i t.
static int
tableAddSite(const DfFunc *dP, const Block *bP)
{
const DfSite *sP;
int last;

    last = dP->blockSiteP[bP->id + 1] - 1;
    if( last - 2 < dP->blockSiteP[bP->id] )
    {
        return -1;
    }
    sP = &dP->sitesP[last];
    if( sP->insnP->raw || (sP->insnP->targetCount <= 0) || (sP->memLoc < 0) )
    {
        return -1;
    }
    if( dP->sitesP[last - 2].insnP->raw || !dP->sitesP[last - 2].insnP->opP || (strcmp(dP->sitesP[last - 2].insnP->opP, "add") != 0)
        || (dP->sitesP[last - 1].memLoc != sP->memLoc) )
    {
        return -1;
    }
    return last - 2;
}

// Narrows *edgeP to a jump table's way into block toBP.
// *beforeP is AC's relation and *acP its interval before the table's add.
// At the add's site the switch's AC is v - min - N for the table's N
// entries, entry k = v - min going to its case's label.
// Where AC is then word a less a constant, the word is also narrowed.
// Returns zero when no entry for toBP is in AC's interval, else 1.
static int
tableEdge(const DfFunc *dP, const Block *bP, const Block *toBP, int addSite, const DfRangeState *beforeP, const DfRange *acP, DfRangeState *edgeP)
{
const Insn *jumpP;
DfRange *rP;
long n;
long klo;
long khi;
long k;
long lo;
long hi;

    jumpP = dP->sitesP[dP->blockSiteP[bP->id + 1] - 1].insnP;
    n = jumpP->targetCount;
    klo = n;
    khi = -1;
    for( k = 0; k < n; k++ )
    {
        if( (k - n >= acP->lo) && (k - n <= acP->hi) && blockHasLabel(toBP, jumpP->targetsPP[k]) )
        {
            klo = ( (k < klo)?k:klo );
            khi = k;
        }
    }
    if( khi < 0 )
    {
        return 0;
    }
    if( (beforeP->rel == DFR_DIFF) && (beforeP->relSign == 0) && (beforeP->relB < 0) && (beforeP->relA >= DFL_WORDS)
        && (beforeP->relA != dP->sitesP[addSite + 1].memLoc) )
    {
        lo = (klo - n) + beforeP->relBc;
        hi = (khi - n) + beforeP->relBc;
        rP = &edgeP->rP[beforeP->relA];
        rP->lo = ( (lo > rP->lo)?lo:rP->lo );
        rP->hi = ( (hi < rP->hi)?hi:rP->hi );
        if( rP->lo > rP->hi )
        {
            return 0;
        }
    }
    return 1;
}

// Steps a path's state and its unwritten candidates past the site.
// *pushedP is set while a push of this block awaits its pop.
// Notes:
// - A pop gives each word it writes the value the push saved.
// - A pop whose push is in another block, as a conditional argument makes
//   it, or outside a push within it, is taken as writing what it restores,
//   so what is not known here draws no warning.
static void
pathStep(FrWalk *wP, DfRangeState *stP, int site, DfWord *setP, int *pushedP)
{
const DfSite *sP;
int stack;
int t;

    sP = &wP->dP->sitesP[site];
    stack = stackCall(sP->insnP);
    if( stack == 1 )
    {
        for( t = 0; t < wP->tracks; t++ )
        {
            wP->savedP[t] = stP->rP[wP->trackP[t]];
        }
    }
    dfRangesStep(wP->dP, stP, site);
    uninitStep(wP->dP, sP, wP->candP, setP, *pushedP);
    if( (stack == 2) && *pushedP && !gFramesUninitCallWrites )
    {
        for( t = 0; t < wP->tracks; t++ )
        {
            if( dfHas(sP->mayP, wP->trackP[t]) )
            {
                stP->rP[wP->trackP[t]] = wP->savedP[t];
            }
        }
    }
    if( stack != 0 )
    {
        *pushedP = ( stack == 1 );
    }
}

// Runs path pP through block bP and, when a value can take its edge to
// block toBP, adds the path there to *toP.
// setP and valP are room for the work.
static void
pathEdge(FrWalk *wP, const Block *bP, const FrPath *pP, const Block *toBP, FrPaths *toP, DfWord *setP, DfRange *valP)
{
DfFunc *dP;
DfRangeState *stP;
DfRangeState before;
DfRange beforeAc;
const DfRange *rP;
int addSite;
int pushed;
int s;
int t;

    dP = wP->dP;
    pushed = 0;
    stP = wP->stP;
    addSite = tableAddSite(dP, bP);
    memset(&before, 0, sizeof(before));
    memset(&beforeAc, 0, sizeof(beforeAc));
    // What every path knows where the block starts, then what this one
    // knows besides.
    dfRangesAt(dP, bP, stP);
    for( t = 0; t < wP->tracks; t++ )
    {
        if( valKnown(&pP->valP[t]) )
        {
            stP->rP[wP->trackP[t]] = pP->valP[t];
        }
    }
    memcpy(setP, pP->setP, (size_t)dP->words * sizeof(DfWord));
    for( s = dP->blockSiteP[bP->id]; s < dP->blockSiteP[bP->id + 1]; s++ )
    {
        if( s == addSite )
        {
            // Only AC's interval and its relation are kept, the words being
            // read from the edge's state.
            before = *stP;
            before.rP = NULL;
            beforeAc = stP->rP[DFL_AC];
        }
        pathStep(wP, stP, s, setP, &pushed);
    }
    if( !dfRangesEdge(dP, bP, toBP, stP, wP->edgeP) )
    {
        return;
    }
    if( (addSite >= 0) && before.reached && !tableEdge(dP, bP, toBP, addSite, &before, &beforeAc, wP->edgeP) )
    {
        return;
    }
    for( t = 0; t < wP->tracks; t++ )
    {
        rP = &wP->edgeP->rP[wP->trackP[t]];
        if( rP->lo == rP->hi )
        {
            valP[t] = *rP;
        }
        else
        {
            valUnknown(&valP[t]);
        }
    }
    pathsAdd(wP, toP, setP, valP);
}

// Finds the paths at each block's start into inP, by block id.
// The entry's path leaves the candidates of bootP unwritten and knows no
// word.
// A block keeps the paths it had, so its list only grows coarser.
// Returns zero when the paths do not settle, else nonzero.
static int
pathsSolve(FrWalk *wP, const Flow *flowP, const DfWord *bootP, FrPaths *inP)
{
FrPaths newPaths;
FrPaths swap;
const Block *bP;
const Block *predP;
DfWord *setP;
DfRange *valP;
int changed;
int round;
int b;
int i;
int k;
int t;

    memset(&newPaths, 0, sizeof(newPaths));
    setP = frAlloc((size_t)wP->dP->words * sizeof(DfWord));
    valP = frAlloc((size_t)(wP->tracks + 1) * sizeof(DfRange));
    changed = 1;
    for( round = 0; changed && (round < FR_UNINIT_ROUNDS); round++ )
    {
        changed = 0;
        for( b = 0; b < flowP->count; b++ )
        {
            bP = flowP->blocksPP[b];
            pathsClear(&newPaths);
            for( i = 0; i < inP[bP->id].count; i++ )
            {
                pathsAdd(wP, &newPaths, inP[bP->id].pathsP[i].setP, inP[bP->id].pathsP[i].valP);
            }
            if( bP->isEntry )
            {
                for( t = 0; t < wP->tracks; t++ )
                {
                    valUnknown(&valP[t]);
                }
                pathsAdd(wP, &newPaths, bootP, valP);
            }
            for( k = 0; k < bP->predCount; k++ )
            {
                predP = bP->predPP[k];
                for( i = 0; i < inP[predP->id].count; i++ )
                {
                    pathEdge(wP, predP, &inP[predP->id].pathsP[i], bP, &newPaths, setP, valP);
                }
            }
            // A word dead where the block starts decides no skip after it, so
            // what a path knows of it only parts paths, as a finished loop's
            // counter would.
            for( i = 0; i < newPaths.count; i++ )
            {
                for( t = 0; t < wP->tracks; t++ )
                {
                    if( dfHas(wP->dP->frameP, wP->trackP[t]) && !dfHas(wP->dP->fliveP->inPP[bP->id], wP->trackP[t]) )
                    {
                        valUnknown(&newPaths.pathsP[i].valP[t]);
                    }
                }
            }
            pathsTidy(wP, &newPaths);
            if( !pathsSame(wP, &newPaths, &inP[bP->id]) )
            {
                swap = inP[bP->id];
                inP[bP->id] = newPaths;
                newPaths = swap;
                changed = 1;
            }
        }
    }
    pathsClear(&newPaths);
    free(newPaths.pathsP);
    free(setP);
    free(valP);
    return !changed;
}

// Where the single set gave firstP[l] a read for a candidate, sets it to
// the first read in the code that a path meets it unwritten at, or -1 for
// none.
// The single set's reads are kept when the paths do not settle.
static void
uninitPaths(DfFunc *dP, const Flow *flowP, const DfWord *candP, int *firstP)
{
FrWalk walk;
FrPaths *inP;
DfWord *bootP;
DfWord *setP;
const DfLoc *lP;
const DfSite *sP;
const Block *bP;
int any;
int pushed;
int b;
int i;
int s;
int l;

    bootP = frAlloc((size_t)dP->words * sizeof(DfWord));
    any = 0;
    for( l = DFL_WORDS; l < dP->locCount; l++ )
    {
        if( dfHas(candP, l) && (firstP[l] >= 0) )
        {
            // A candidate the single set never warns of is written on every
            // path, which the paths cannot change.
            bootP[l / DF_WORD_BITS] |= (1UL << (l % DF_WORD_BITS));
            any = 1;
        }
    }
    if( !any )
    {
        free(bootP);
        return;
    }
    dfRanges(dP);
    memset(&walk, 0, sizeof(walk));
    walk.dP = dP;
    walk.candP = candP;
    walk.trackP = frAlloc((size_t)(dP->locCount + 1) * sizeof(int));
    for( l = DFL_WORDS; l < dP->locCount; l++ )
    {
        lP = &dP->locsP[l];
        if( (lP->cls == DFC_OWN) && (lP->fn == dP->fn) && !lP->noFact )
        {
            walk.trackP[walk.tracks++] = l;
        }
    }
    walk.stP = dfRangesNew(dP);
    walk.edgeP = dfRangesNew(dP);
    walk.savedP = frAlloc((size_t)(walk.tracks + 1) * sizeof(DfRange));
    inP = frAlloc((size_t)(flowP->count + 1) * sizeof(FrPaths));
    if( pathsSolve(&walk, flowP, bootP, inP) )
    {
        setP = frAlloc((size_t)dP->words * sizeof(DfWord));
        for( l = DFL_WORDS; l < dP->locCount; l++ )
        {
            if( dfHas(bootP, l) )
            {
                firstP[l] = -1;
            }
        }
        for( b = 0; b < flowP->count; b++ )
        {
            bP = flowP->blocksPP[b];
            for( i = 0; i < inP[bP->id].count; i++ )
            {
                memcpy(setP, inP[bP->id].pathsP[i].setP, (size_t)dP->words * sizeof(DfWord));
                pushed = 0;
                for( s = dP->blockSiteP[bP->id]; s < dP->blockSiteP[bP->id + 1]; s++ )
                {
                    sP = &dP->sitesP[s];
                    if( readsAsC(sP->insnP) )
                    {
                        for( l = DFL_WORDS; l < dP->locCount; l++ )
                        {
                            if( dfHas(setP, l) && dfHas(sP->freadsP, l) && ((firstP[l] < 0) || (s < firstP[l])) )
                            {
                                firstP[l] = s;
                            }
                        }
                    }
                    uninitStep(dP, sP, candP, setP, pushed);
                    if( stackCall(sP->insnP) != 0 )
                    {
                        pushed = ( stackCall(sP->insnP) == 1 );
                    }
                }
            }
        }
        free(setP);
    }
    for( b = 0; b < flowP->count; b++ )
    {
        pathsClear(&inP[b]);
        free(inP[b].pathsP);
    }
    free(inP);
    dfRangesLeave(walk.stP);
    dfRangesLeave(walk.edgeP);
    free(walk.trackP);
    free(walk.savedP);
    free(bootP);
}

// The variables already warned of, so a function's copies, at the break
// level and in overlays, and a second generation warn once.
static Symbol **gUninitPP = NULL;
static int gUninitCount = 0;
static int gUninitCap = 0;

// Returns nonzero when symP was already warned of, else records it and
// returns 0.
static int
uninitWarned(Symbol *symP)
{
int i;

    for( i = 0; i < gUninitCount; i++ )
    {
        if( gUninitPP[i] == symP )
        {
            return 1;
        }
    }
    if( gUninitCount >= gUninitCap )
    {
        gUninitCap = (gUninitCap * 2) + 16;
        gUninitPP = realloc(gUninitPP, ((size_t)gUninitCap * sizeof(Symbol *)));
        if( !gUninitPP )
        {
            diagFatal("out of memory");
        }
    }
    gUninitPP[gUninitCount++] = symP;
    return 0;
}

// Returns the automatic of fnP whose frame word base is, when it is a
// scalar the warning can name, else NULL.
static Symbol *
uninitSymbol(const FuncInfo *fnP, const char *baseP)
{
Symbol *symP;
int i;

    // A callee's automatic inlined here is for the callee's code to warn
    // about, once.
    for( i = 0; i < fnP->namedCount; i++ )
    {
        symP = fnP->namedPP[i];
        if( fnP->namedWordsPP[i] && (strcmp(fnP->namedWordsPP[i], baseP) == 0) )
        {
            if( fnP->namedInlinedP[i] || symP->isParam || symP->isComplit || !typeIsScalar(symP->typeP)
                || (symP->typeP->quals & Q_VOLATILE) )
            {
                return NULL;
            }
            return symP;
        }
    }
    return NULL;
}

// Warns, in gcc's words, "'x' may be used uninitialized" for each scalar
// automatic of fnP that a C read can meet before any write.
// The warning is at the first read in the code that meets it unwritten,
// above -O0 only.
void
framesWarnUninit(FuncInfo *fnP)
{
const Flow *flowP;
DfFunc *dP;
DfProblem problem;
DfResult *rP;
FrUninit u;
DfWord *candP;
DfWord *setP;
DfWord *badP;
Symbol **symPP;
int *firstP;
const DfLoc *lP;
const DfSite *sP;
const Block *bP;
SrcLoc loc;
int any;
int b;
int s;
int l;

    if( (gGenOpt == OPT_O0) || gCheckNoLocalWarnings || !fnP->defP || !fnP->codeP )
    {
        return;
    }
    // Code after a call that ends in longjmp is not reached from it, though
    // the optimizer keeps that code.
    gProgJumpsAway = 1;
    flowP = irBuildFlow(fnP->labelP, fnP->number, fnP->codeP);
    gProgJumpsAway = 0;
    // Nor does a call write its variables, though the optimizer has one that
    // can enter the function again write its words.
    gDfCallKeepsOwn = !gFramesUninitCallWrites;
    dP = dfBuild(flowP);
    gDfCallKeepsOwn = 0;
    dfFrameLiveness(dP);
    candP = frAlloc((size_t)dP->words * sizeof(DfWord));
    badP = frAlloc((size_t)dP->words * sizeof(DfWord));
    symPP = frAlloc((size_t)(dP->locCount + 1) * sizeof(Symbol *));
    firstP = frAlloc((size_t)(dP->locCount + 1) * sizeof(int));
    // This is a forward problem from the entry, a candidate unwritten until
    // a site surely writes it, or, for the candidates, possibly writes it.
    // It runs whether or not the frames are shared.
    // An escaped, volatile or KEEP-named word is no candidate, nor are
    // arrays and structs, whose writes through computed addresses are never
    // sure.
    any = 0;
    for( l = DFL_WORDS; l < dP->locCount; l++ )
    {
        lP = &dP->locsP[l];
        if( (lP->cls != DFC_OWN) || (lP->fn != fnP->number) || (lP->part != 'a') || !lP->baseP )
        {
            continue;
        }
        if( lP->fescaped || lP->isVolatile || lP->keepNamed || lP->shared )
        {
            // Every word of its variable is then left out.
            // A floating routine's data word is no escape, so a double is a
            // candidate as an int is.
            badP[l / DF_WORD_BITS] |= (1UL << (l % DF_WORD_BITS));
        }
        symPP[l] = uninitSymbol(fnP, lP->baseP);
    }
    for( l = DFL_WORDS; l < dP->locCount; l++ )
    {
        int k;

        if( !symPP[l] || (badP[l / DF_WORD_BITS] & (1UL << (l % DF_WORD_BITS))) )
        {
            continue;
        }
        for( k = DFL_WORDS; k < dP->locCount; k++ )
        {
            if( (symPP[k] == symPP[l]) && (badP[k / DF_WORD_BITS] & (1UL << (k % DF_WORD_BITS))) )
            {
                break;
            }
        }
        if( k < dP->locCount )
        {
            continue;
        }
        candP[l / DF_WORD_BITS] |= (1UL << (l % DF_WORD_BITS));
        firstP[l] = -1;
        any = 1;
    }
    if( any )
    {
        u.dP = dP;
        u.candP = candP;
        problem.forward = 1;
        problem.meet = DF_UNION;
        problem.bits = dP->locCount;
        problem.boundaryP = candP;
        problem.transferP = uninitTransfer;
        problem.ctxP = &u;
        rP = dfSolve(flowP, &problem);
        setP = frAlloc((size_t)dP->words * sizeof(DfWord));
        for( b = 0; b < flowP->count; b++ )
        {
            bP = flowP->blocksPP[b];
            memcpy(setP, rP->inPP[bP->id], (size_t)dP->words * sizeof(DfWord));
            for( s = dP->blockSiteP[bP->id]; s < dP->blockSiteP[bP->id + 1]; s++ )
            {
                sP = &dP->sitesP[s];
                if( readsAsC(sP->insnP) )
                {
                    for( l = DFL_WORDS; l < dP->locCount; l++ )
                    {
                        if( (firstP[l] < 0) && dfHas(setP, l) && dfHas(sP->freadsP, l) && dfHas(candP, l) )
                        {
                            firstP[l] = s;
                        }
                    }
                }
                uninitStep(dP, sP, candP, setP, 1);
            }
        }
        if( !gFramesUninitNoPaths )
        {
            uninitPaths(dP, flowP, candP, firstP);
        }
        // Warn in the variables' order, each at its first read in the code.
        for( l = DFL_WORDS; l < dP->locCount; l++ )
        {
            if( !dfHas(candP, l) || (firstP[l] < 0) || uninitWarned(symPP[l]) )
            {
                continue;
            }
            sP = &dP->sitesP[firstP[l]];
            loc = ( sP->insnP->nodeP?sP->insnP->nodeP->loc:symPP[l]->loc );
            diagWarning(loc, "'%s' may be used uninitialized", symPP[l]->nameP);
        }
        free(setP);
        dfResultFree(rP, flowP->count);
    }
    free(candP);
    free(badP);
    free(symPP);
    free(firstP);
    dfFree(dP);
}

// The bank's area.

// A bank's frames, shared by framesShare.
typedef struct FrBank
{
    int frames;                 // some function's frame is placed in it
    int shared;                 // its area is written
    const char *whyP;           // when not shared, a function whose frame
                                // its search did not take, or whose word
                                // another names unknown
    int size;                   // the area's slots
    int start;                  // the frames' slots side by side
    int unshared;               // their words before any sharing
    long bound;
    int proved;
    FrameSlot *slotsP;          // every word's label at its slot, and
    int slotCount;              // F<n>z's
    char *movedP;               // [s] set for slot s moved to a jda entry
                                // by framesTakeWord, or NULL for none
    const char **mergedPP;      // the words coalescing merged a copy of,
    int mergedCount;            // by label, which keep their slot
    int mergedMax;
    const char **pairPP;        // each coalesced copy's two words, by
    int pairCount;              // label, a pair at a time
    int pairMax;
} FrBank;

static FrBank *gFrBanksP = NULL;
static int gFrBankCount = 0;

// The control -fcontrol-jda-split-merged lets a first parameter that
// coalescing merged a copy of still take a separate word, leaving its
// value.
int gFramesJdaSplitMerged = 0;

// The control -fcontrol-jda-move-run lets a slot holding a word of a run
// of temporaries move to a jda entry, parting the run's words.
int gFramesJdaMoveRun = 0;

// A first parameter merged by coalescing leaves its slot with every word
// coalesced with it, to a separate word at the jda entry.
// -fno-jda-group clears it.
// Its control -fcontrol-jda-group-moved lets the group take, off a slot
// moved to another function's entry, that function's first parameter.
// The other function's jda then stores where its code does not read.
int gFramesJdaGroup = 1;
int gFramesJdaGroupMoved = 0;

// The program's functions by frIndex and by number, and what each reaches.
// That is every function its calls can enter, through pointers and
// overlays, transitively, and the targets of its calls through pointers.
static FuncInfo **gFrFnsPP = NULL;
static int gFrFnCount = 0;
static FuncInfo **gFrByNumberPP = NULL;
static int gFrMaxNumber = -1;
static int gFrReachWords = 0;
static FrSet *gFrReachP = NULL;
static FrSet *gFrPtrP = NULL;

// One bank's graph while it is built.
typedef struct FrWork
{
    int bank;
    int single;
    int *entryOfP;              // [frIndex], its entry, or -1
    FuncInfo **fnsPP;           // [entry], the functions in the graph
    int *baseP;                 // [entry], its first node
    int *blockP;                // [entry], its saved run one node, the
                                // block, its first
    int *blockWidthP;           // [entry], the block's slots
    int *nodeCountP;            // [entry], its nodes in the bank's graph
    int **mapPP;                // [entry][function's node], its bank node,
                                // less the entry's first, 0 the block's
                                // words
    int *ownNodeP;              // [node], its function's graph's node, -1
                                // for a block
    int entries;
    int count;                  // the nodes
    int words;
    int *widthP;                // [node]
    int *ownerP;                // [node], its entry
    char *aloneP;               // [node], it keeps a separate slot
    FrSet *adjP;                // [node * words]
    int *listP;                 // scratch, a set's nodes
    int *markP;                 // [node], scratch, a stamp
    int stamp;
    FrSet *nodesP;              // [words], scratch, a set's nodes
    long *cliqueMaxP;           // [frIndex], the heaviest set of its words
                                // live at once, in the bank
    long *boundP;               // [frIndex], the bound below it, -1
                                // unknown, -2 being found
    int failed;
} FrWork;

// Returns the bank whose area holds fnP's frame, 0 under single.
static int
frBankOf(const FuncInfo *fnP, int single)
{
    return ( single?0:fnP->bank );
}

// Returns what fnP's search kept for the bank's sharing, or NULL.
static FrInfo *
frInfo(const FuncInfo *fnP)
{
    return fnP->framesP;
}

// Returns the bank node of word n of entry e's function's graph.
// *offP is its place in the node, for a member of a cycle's words in its
// block.
static int
frNode(const FrWork *wP, int e, int n, int *offP)
{
    if( wP->blockP[e] && (wP->mapPP[e][n] == 0) )
    {
        *offP = frInfo(wP->fnsPP[e])->slotP[n];
        return wP->baseP[e];
    }
    *offP = 0;
    return ( wP->baseP[e] + wP->mapPP[e][n] );
}

// Maps entry e's nodes in the bank's graph.
// A member of a cycle with a saved run has its run as one block.
// The block holds every word its search put at a slot before F<n>z and any
// word then reaching past it, so each word outside the block starts after
// it.
// The other words are single nodes, as any function's.
static void
frMapEntry(FrWork *wP, int e)
{
const FrInfo *infoP;
const FrGraph *gP;
int *mapP;
int width;
int changed;
int next;
int n;

    infoP = frInfo(wP->fnsPP[e]);
    gP = &infoP->graph;
    mapP = frAlloc((size_t)(gP->count + 1) * sizeof(int));
    wP->mapPP[e] = mapP;
    if( !wP->blockP[e] )
    {
        for( n = 0; n < gP->count; n++ )
        {
            mapP[n] = n;
        }
        wP->nodeCountP[e] = gP->count;
        return;
    }
    // The run is saved and restored whole around a call into the member,
    // so it is placed whole, its words where its search put them.
    // The pop would write back over a word of another function inside its
    // range that is live across a call into it.
    width = infoP->runLen;
    do
    {
        changed = 0;
        for( n = 0; n < gP->count; n++ )
        {
            if( (infoP->slotP[n] < width) && (infoP->slotP[n] + gP->nodesP[n].width > width) )
            {
                width = infoP->slotP[n] + gP->nodesP[n].width;
                changed = 1;
            }
        }
    } while( changed );
    wP->blockWidthP[e] = width;
    next = 1;
    for( n = 0; n < gP->count; n++ )
    {
        mapP[n] = ( (infoP->slotP[n] < width)?0:next++ );
    }
    wP->nodeCountP[e] = next;
}

// Returns the bank node of another function's word, or -1 when its frame
// is not in the bank's graph or the name is no word of it.
// In the latter case the graph fails when the function is in it.
static int
frRefNode(FrWork *wP, const FrRef *rP)
{
FuncInfo *gP;
FrInfo *infoP;
long add;
long word;
int off;
int e;
int n;

    gP = ( ((rP->fn >= 0) && (rP->fn <= gFrMaxNumber))?gFrByNumberPP[rP->fn]:NULL );
    if( !gP || ((e = wP->entryOfP[gP->frIndex]) < 0) )
    {
        return -1;
    }
    infoP = frInfo(gP);
    n = nodeOf(gP, &infoP->graph, rP->baseP, &add);
    if( n == FR_IGNORE )
    {
        return -1;
    }
    word = add + rP->offset;
    if( (n == FR_UNKNOWN) || (word < 0) || (word > infoP->graph.nodesP[n].width) )
    {
        wP->failed = 1;
        return -1;
    }
    if( word == infoP->graph.nodesP[n].width )
    {
        // The address past a block is no word of it.
        return -1;
    }
    return frNode(wP, e, n, &off);
}

// Puts into wP->listP the bank's nodes of function fnP's words in ownP and
// refP, without repeats, and returns their count.
// The weight of those not kept alone goes in *weightP.
static int
frMapSet(FrWork *wP, const FuncInfo *fnP, const FrSet *ownP, const FrSet *refP, long *weightP)
{
const FrInfo *infoP;
int count;
int off;
int e;
int u;
int n;

    infoP = frInfo(fnP);
    wP->stamp++;
    count = 0;
    *weightP = 0;
    e = wP->entryOfP[fnP->frIndex];
    for( n = 0; (e >= 0) && (n < infoP->graph.count); n++ )
    {
        if( frHas(ownP, n) )
        {
            u = frNode(wP, e, n, &off);
            if( wP->markP[u] != wP->stamp )
            {
                wP->markP[u] = wP->stamp;
                wP->listP[count++] = u;
                *weightP += ( wP->aloneP[u]?0:wP->widthP[u] );
            }
        }
    }
    for( n = 0; n < infoP->refCount; n++ )
    {
        if( frHas(refP, n) && ((u = frRefNode(wP, &infoP->refsP[n])) >= 0) && (wP->markP[u] != wP->stamp) )
        {
            wP->markP[u] = wP->stamp;
            wP->listP[count++] = u;
            *weightP += ( wP->aloneP[u]?0:wP->widthP[u] );
        }
    }
    return count;
}

// Adds an edge between bank nodes u and v, unless they are one node.
static void
frEdge(FrWork *wP, int u, int v)
{
    if( u != v )
    {
        frAdd(&wP->adjP[(size_t)u * wP->words], v);
        frAdd(&wP->adjP[(size_t)v * wP->words], u);
    }
}

// Puts into setP, by frIndex bits, the functions a call of fnP can enter.
static void
frCallReach(const FuncInfo *fnP, const FrCall *cP, FrSet *setP)
{
const FrSet *fromP;
int k;
int t;

    memset(setP, 0, (size_t)gFrReachWords * sizeof(FrSet));
    if( cP->calleeP )
    {
        frAdd(setP, cP->calleeP->frIndex);
        frOr(setP, &gFrReachP[(size_t)cP->calleeP->frIndex * gFrReachWords], gFrReachWords);
        return;
    }
    fromP = &gFrPtrP[(size_t)fnP->frIndex * gFrReachWords];
    for( t = 0; t < gFrFnCount; t++ )
    {
        if( frHas(fromP, t) )
        {
            frAdd(setP, t);
            for( k = 0; k < gFrReachWords; k++ )
            {
                setP[k] |= gFrReachP[(size_t)t * gFrReachWords + k];
            }
        }
    }
}

// Puts into wP->nodesP the bank's nodes of the functions in setP but fnP.
static void
frReachNodes(FrWork *wP, const FuncInfo *fnP, const FrSet *setP)
{
int e;
int n;
int i;

    memset(wP->nodesP, 0, (size_t)wP->words * sizeof(FrSet));
    for( e = 0; e < wP->entries; e++ )
    {
        i = wP->fnsPP[e]->frIndex;
        if( (wP->fnsPP[e] != fnP) && frHas(setP, i) )
        {
            for( n = wP->baseP[e]; n < wP->baseP[e] + wP->nodeCountP[e]; n++ )
            {
                frAdd(wP->nodesP, n);
            }
        }
    }
}

// Returns nonzero for a call within fnP's cycle.
// Any deeper call into fnP saves the words live after such a call, so
// -fcontrol-share-cycle-no-edges drops its edges.
static int
frInCycle(FuncInfo *fnP, const FrCall *cP)
{
    return ( cP->calleeP && progSameCycle(fnP, cP->calleeP) );
}

// Takes fnP's automatics, under -fcontrol-share-no-call-edges, out of a
// call's set in wP->listP, count long, so they meet nothing the call
// reaches.
// Returns the count kept.
static int
frDropAutos(const FrWork *wP, const FuncInfo *fnP, int count)
{
const FrGraph *gP;
int kept;
int e;
int n;
int j;

    // Its return word, parameters and temporaries keep their edges, so
    // every call still comes back and the program runs to its end, the
    // control's wrong answer showing.
    gP = &frInfo(fnP)->graph;
    e = wP->entryOfP[fnP->frIndex];
    kept = 0;
    for( j = 0; j < count; j++ )
    {
        n = wP->ownNodeP[wP->listP[j]];
        if( (wP->ownerP[wP->listP[j]] != e) || wP->blockP[e] || (n < gP->aBase) || (n >= gP->tBase) )
        {
            wP->listP[kept++] = wP->listP[j];
        }
    }
    return kept;
}

// Adds the edges every function's sets of words live at once give.
// At each of its calls it adds edges from the words live after the call to
// every word the call can reach.
// It keeps the heaviest set of each function in the bank.
static void
frSetEdges(FrWork *wP)
{
const FrInfo *infoP;
const FrClique *qP;
const FrCall *cP;
FuncInfo *fnP;
FrSet *reachP;
long weight;
int count;
int i;
int j;
int v;

    reachP = frAlloc((size_t)gFrReachWords * sizeof(FrSet));
    for( i = 0; i < gFrFnCount; i++ )
    {
        fnP = gFrFnsPP[i];
        if( !(infoP = frInfo(fnP)) )
        {
            continue;
        }
        for( qP = infoP->cliquesP; qP; qP = qP->nextP )
        {
            count = frMapSet(wP, fnP, qP->ownP, qP->refP, &weight);
            for( j = 0; j < count; j++ )
            {
                for( v = j + 1; v < count; v++ )
                {
                    frEdge(wP, wP->listP[j], wP->listP[v]);
                }
            }
            if( weight > wP->cliqueMaxP[i] )
            {
                wP->cliqueMaxP[i] = weight;
            }
        }
        for( cP = infoP->callsP; cP; cP = cP->nextP )
        {
            if( gFramesCycleNoEdges && frInCycle(fnP, cP) )
            {
                continue;
            }
            count = frMapSet(wP, fnP, cP->ownP, cP->refP, &weight);
            if( gFramesNoCallEdges )
            {
                count = frDropAutos(wP, fnP, count);
            }
            if( count == 0 )
            {
                continue;
            }
            frCallReach(fnP, cP, reachP);
            frReachNodes(wP, fnP, reachP);
            for( j = 0; j < count; j++ )
            {
                frOr(&wP->adjP[(size_t)wP->listP[j] * wP->words], wP->nodesP, wP->words);
            }
            for( v = 0; v < wP->count; v++ )
            {
                if( frHas(wP->nodesP, v) )
                {
                    for( j = 0; j < count; j++ )
                    {
                        frAdd(&wP->adjP[(size_t)v * wP->words], wP->listP[j]);
                    }
                }
            }
        }
    }
    free(reachP);
}

// Returns the most words live at once below function i.
// That is its heaviest set, or at one of its calls into another component,
// the words live after the call with the most below each function it can
// enter.
// Each such set is a clique of the bank's graph, so no assignment has fewer
// slots.
static long
frBound(FrWork *wP, int i)
{
const FrInfo *infoP;
const FrCall *cP;
FuncInfo *fnP;
FrSet *reachP;
long best;
long below;
long weight;
int count;
int clash;
int e;
int j;
int t;

    if( wP->boundP[i] >= 0 )
    {
        return wP->boundP[i];
    }
    if( wP->boundP[i] == -2 )
    {
        return 0;
    }
    wP->boundP[i] = -2;
    fnP = gFrFnsPP[i];
    best = wP->cliqueMaxP[i];
    e = wP->entryOfP[i];
    infoP = frInfo(fnP);
    if( e >= 0 )
    {
        // The function's words not kept alone, its search's bound without
        // them, or its block's width.
        weight = infoP->graph.boundFree;
        if( wP->blockP[e] && !wP->aloneP[wP->baseP[e]] && (wP->blockWidthP[e] > weight) )
        {
            weight = wP->blockWidthP[e];
        }
        if( weight > best )
        {
            best = weight;
        }
    }
    reachP = frAlloc((size_t)gFrReachWords * sizeof(FrSet));
    for( cP = (infoP?infoP->callsP:NULL); cP; cP = cP->nextP )
    {
        if( frInCycle(fnP, cP) )
        {
            continue;
        }
        count = frMapSet(wP, fnP, cP->ownP, cP->refP, &weight);
        frCallReach(fnP, cP, reachP);
        // A word live after the call that is a word of a function it
        // enters would count twice.
        clash = 0;
        for( j = 0; j < count; j++ )
        {
            clash |= frHas(reachP, wP->fnsPP[wP->ownerP[wP->listP[j]]]->frIndex);
        }
        if( clash )
        {
            continue;
        }
        below = 0;
        for( t = 0; t < gFrFnCount; t++ )
        {
            if( frHas(reachP, t) && (!cP->calleeP || (t == cP->calleeP->frIndex)) && !progSameCycle(fnP, gFrFnsPP[t]) )
            {
                long b;

                b = frBound(wP, t);
                if( b > below )
                {
                    below = b;
                }
            }
        }
        if( weight + below > best )
        {
            best = weight + below;
        }
    }
    free(reachP);
    wP->boundP[i] = best;
    return best;
}

// Makes the return word live after each tail call that will be written as an
// overlay call.
// The jump that a tail call is reads the return word and is done with it.
// An overlay's call comes back, to a jmp i through that word, which nothing
// the overlay reaches may then have used.
// Which calls those are is known only once the overlays are made, after each
// function's own search.
// A function in an overlay calls another by its stub, whose word is its own.
static void
frTailReturns(void)
{
FuncInfo *fnP;
FrInfo *infoP;
FrCall *cP;
int i;

    for( i = 0; i < gFrFnCount; i++ )
    {
        fnP = gFrFnsPP[i];
        infoP = frInfo(fnP);
        if( !infoP || fnP->ovlP || fnP->copied || gFramesNoTailReturn )
        {
            continue;
        }
        for( cP = infoP->callsP; cP; cP = cP->nextP )
        {
            if( cP->tail && cP->calleeP && cP->calleeP->ovlP && cP->calleeP->ovlP->automatic )
            {
                frAdd(cP->ownP, 0);
            }
        }
    }
}

// Finds the targets of each function's calls through pointers, gFrPtrP, by
// the types they call.
// A call inlined is made by the caller's code, so the callee's targets are
// also the caller's.
static void
frPtrTargets(void)
{
const struct Mark *markP;
const PtrCall *pP;
FuncInfo *callerP;
FuncInfo *calleeP;
int words;
int i;
int j;

    words = gFrReachWords;
    for( i = 0; i < gFrFnCount; i++ )
    {
        for( pP = gFrFnsPP[i]->ptrCallsP; pP; pP = pP->nextP )
        {
            for( j = 0; j < gFrFnCount; j++ )
            {
                if( progPtrTarget(gFrFnsPP[j], pP->typeP) )
                {
                    frAdd(&gFrPtrP[(size_t)i * words], j);
                }
            }
        }
    }
    if( gFramesNoInlinedPtr )
    {
        return;
    }
    // inlineNext gives a callee's choices before its callers', so one pass
    // brings targets up through bodies nested to any depth.
    for( markP = inlineNext(NULL, &callerP, &calleeP); markP; markP = inlineNext(markP, &callerP, &calleeP) )
    {
        frOr(&gFrPtrP[(size_t)callerP->frIndex * words], &gFrPtrP[(size_t)calleeP->frIndex * words], words);
    }
}

// Finds what each function can reach, gFrReachP, and the targets of its
// calls through pointers, gFrPtrP.
// The call graph's edges, with each frame's calls, are closed.
static void
frReach(void)
{
FuncInfo *fnP;
FuncInfo *tP;
const CallEdge *eP;
const FrCall *cP;
FrSet *rP;
int words;
int changed;
int ptr;
int i;
int j;
int k;

    words = gFrReachWords = ( (gFrFnCount + FR_BITS) / FR_BITS );
    gFrReachP = frAlloc((size_t)(gFrFnCount + 1) * words * sizeof(FrSet));
    gFrPtrP = frAlloc((size_t)(gFrFnCount + 1) * words * sizeof(FrSet));
    frPtrTargets();
    for( i = 0; i < gFrFnCount; i++ )
    {
        fnP = gFrFnsPP[i];
        rP = &gFrReachP[(size_t)i * words];
        for( eP = fnP->callsP; eP; eP = eP->nextP )
        {
            if( eP->calleeP->defP )
            {
                frAdd(rP, eP->calleeP->frIndex);
            }
        }
        ptr = 0;
        for( cP = (fnP->framesP?fnP->framesP->callsP:NULL); cP; cP = cP->nextP )
        {
            if( cP->calleeP )
            {
                frAdd(rP, cP->calleeP->frIndex);
            }
            else
            {
                ptr = 1;
            }
        }
        if( ptr && !frAny(&gFrPtrP[(size_t)i * words], words) )
        {
            // A call through a pointer the call graph did not see can reach
            // any function whose address is taken.
            for( j = 0; j < gFrFnCount; j++ )
            {
                tP = gFrFnsPP[j];
                if( tP->addrTaken )
                {
                    frAdd(&gFrPtrP[(size_t)i * words], j);
                }
            }
        }
        frOr(rP, &gFrPtrP[(size_t)i * words], words);
    }
    do
    {
        changed = 0;
        for( i = 0; i < gFrFnCount; i++ )
        {
            rP = &gFrReachP[(size_t)i * words];
            for( j = 0; j < gFrFnCount; j++ )
            {
                if( !frHas(rP, j) )
                {
                    continue;
                }
                for( k = 0; k < words; k++ )
                {
                    if( gFrReachP[(size_t)j * words + k] & ~rP[k] )
                    {
                        rP[k] |= gFrReachP[(size_t)j * words + k];
                        changed = 1;
                    }
                }
            }
        }
    } while( changed );
}

// Adds a FrameSlot list to the bank's.
static void
frAppendSlots(FrBank *bkP, const FrameSlot *sP, int count)
{
FrameSlot *newP;

    newP = treeAlloc((size_t)(bkP->slotCount + count + 1) * sizeof(FrameSlot));
    if( bkP->slotCount )
    {
        memcpy(newP, bkP->slotsP, (size_t)bkP->slotCount * sizeof(FrameSlot));
    }
    memcpy(&newP[bkP->slotCount], sP, (size_t)count * sizeof(FrameSlot));
    bkP->slotsP = newP;
    bkP->slotCount += count;
}

// Coalescing.

// Returns the bank node of the frame word an operand names directly, when
// it is a word of a function in the bank's graph, one word wide, outside
// any block and not kept alone.
// Returns -1 for anything else.
static int
frWordNode(const FrWork *wP, const Operand *oP)
{
FuncInfo *fnP;
FrInfo *infoP;
long add;
int off;
int e;
int n;
int u;

    if( !oP || oP->indirect || (oP->kind != OPND_FRAME) || (oP->nameClass != NAME_FRAME) || !oP->baseP || (oP->offset != 0) )
    {
        return -1;
    }
    fnP = ( ((oP->fn >= 0) && (oP->fn <= gFrMaxNumber))?gFrByNumberPP[oP->fn]:NULL );
    if( !fnP || ((e = wP->entryOfP[fnP->frIndex]) < 0) )
    {
        return -1;
    }
    infoP = frInfo(fnP);
    n = nodeOf(fnP, &infoP->graph, oP->baseP, &add);
    if( (n < 0) || (add != 0) || (infoP->graph.nodesP[n].width != 1) )
    {
        return -1;
    }
    u = frNode(wP, e, n, &off);
    if( (wP->ownNodeP[u] < 0) || wP->aloneP[u] || (wP->widthP[u] != 1) )
    {
        return -1;
    }
    return u;
}

// The nodes coalesced into one, as each node's group, by the group's first
// node, and the next node of its group, a ring.
typedef struct FrGroups
{
    int *headP;
    int *ringP;
} FrGroups;

// Returns nonzero when the control -fcontrol-coalesce-interfering takes the
// edge between x and y, two functions' words, a call's edge, as none.
// Each function's edges stand, so the copies it merges wrongly are the
// ones across a call.
static int
frControlSkips(const FrWork *wP, int x, int y)
{
    return ( gFramesCoalesceInterfering && (wP->ownerP[x] != wP->ownerP[y]) );
}

// Returns nonzero when a node of group g meets a node of group h, except
// by an edge the control drops.
static int
groupsMeet(const FrWork *wP, const FrGroups *grP, int g, int h)
{
int x;
int y;

    x = g;
    do
    {
        y = h;
        do
        {
            if( frHas(&wP->adjP[(size_t)x * wP->words], y) && !frControlSkips(wP, x, y) )
            {
                return 1;
            }
            y = grP->ringP[y];
        } while( y != h );
        x = grP->ringP[x];
    } while( x != g );
    return 0;
}

// Returns nonzero when every node of group g can take slot s.
// No neighbor outside g holds the slot, except one in h by an edge the
// control drops.
static int
groupFits(const FrWork *wP, const FrGroups *grP, const int *posP, int g, int h, int s)
{
int x;
int y;

    x = g;
    do
    {
        for( y = 0; y < wP->count; y++ )
        {
            if( !frHas(&wP->adjP[(size_t)x * wP->words], y) || (grP->headP[y] == g) )
            {
                continue;
            }
            if( (grP->headP[y] == h) && frControlSkips(wP, x, y) )
            {
                continue;
            }
            if( (posP[y] <= s) && (s < posP[y] + wP->widthP[y]) )
            {
                return 0;
            }
        }
        x = grP->ringP[x];
    } while( x != g );
    return 1;
}

// Moves group g to slot s and joins it to group h.
// When h is g, it only moves the group.
static void
groupJoin(FrGroups *grP, int *posP, int g, int h, int s)
{
int x;
int next;

    x = g;
    do
    {
        posP[x] = s;
        grP->headP[x] = h;
        x = grP->ringP[x];
    } while( x != g );
    if( g == h )
    {
        return;
    }
    next = grP->ringP[h];
    grP->ringP[h] = grP->ringP[g];
    grP->ringP[g] = next;
}

// Returns nonzero for an instruction that loads AC without reading it, so a
// lac before it is dead.
// That is a lac, a law, a cla, or a jsp, which loads its return address.
// Under the parking's coalescing, gOptParkCoalesce, it is also an idx, an
// isp or a lai.
static int
frReloadsAc(const Insn *iP)
{
    if( (strcmp(iP->opP, "lac") == 0) || (strcmp(iP->opP, "law") == 0) || ((strcmp(iP->opP, "cla") == 0) && !iP->argP)
        || (strncmp(iP->opP, "jsp", 3) == 0) )
    {
        return 1;
    }
    return ( gOptParkCoalesce
             && ((strcmp(iP->opP, "idx") == 0) || (strcmp(iP->opP, "isp") == 0) || ((strcmp(iP->opP, "lai") == 0) && !iP->argP)) );
}

// Returns nonzero for an instruction that can skip the next.
static int
frSkips(const Insn *iP)
{
    return ( iP->raw || iP->isSkip || (iP->infoP && (iP->infoP->flags & OPF_SKIP)) );
}

// Notes the word labelP as one a copy was coalesced away for.
// Its slot holds another word's value, so framesTakeWord never moves it off
// the slot alone.
static void
frMerged(FrBank *bkP, const char *labelP)
{
const char **newPP;
int i;

    for( i = 0; i < bkP->mergedCount; i++ )
    {
        if( strcmp(bkP->mergedPP[i], labelP) == 0 )
        {
            return;
        }
    }
    if( bkP->mergedCount >= bkP->mergedMax )
    {
        bkP->mergedMax = ( (bkP->mergedMax > 0)?(bkP->mergedMax * 2):16 );
        newPP = frAlloc((size_t)bkP->mergedMax * sizeof(const char *));
        if( bkP->mergedCount > 0 )
        {
            memcpy(newPP, bkP->mergedPP, (size_t)bkP->mergedCount * sizeof(const char *));
        }
        free(bkP->mergedPP);
        bkP->mergedPP = newPP;
    }
    bkP->mergedPP[bkP->mergedCount++] = labelP;
}

// Notes a coalesced copy's two words, aP and bP, in bank area bkP, so
// frSplitGroup can find a first parameter's group.
static void
frPair(FrBank *bkP, const char *aP, const char *bP)
{
const char **newPP;

    if( (bkP->pairCount + 2) > bkP->pairMax )
    {
        bkP->pairMax = ( (bkP->pairMax > 0)?(bkP->pairMax * 2):32 );
        newPP = frAlloc((size_t)bkP->pairMax * sizeof(const char *));
        if( bkP->pairCount > 0 )
        {
            memcpy(newPP, bkP->pairPP, (size_t)bkP->pairCount * sizeof(const char *));
        }
        free(bkP->pairPP);
        bkP->pairPP = newPP;
    }
    bkP->pairPP[bkP->pairCount++] = aP;
    bkP->pairPP[bkP->pairCount++] = bP;
}

// Sweeps fnP's copies once, in its code's order, coalescing each it can
// once the bank's search has placed every node.
// It takes the copies the IO parking left to coalescing when parked is set,
// the others when not.
// Returns the copies coalesced.
static int
coalesceCopies(FrWork *wP, FrGroups *grP, int *posP, int slots, FuncInfo *fnP, int parked)
{
// A copy is lac a / dac b in one block, a and b each a word of the graph,
// with no skip before either and no node of a's group meeting one of b's.
// For each, b's group moves to a's slot, or a's to b's, where no neighbor
// of the group moved holds it.
// Otherwise both move to the lowest slot neither group's neighbors hold.
// The slots stay as many as the search found, so the minimum it proved
// stands.
// a and b then share a slot, b holding a's value from a's store to b's
// last read, a span in which neither meets any other word.
// The dac b then stores what the word holds and is deleted.
// The lac a also goes when the next instruction loads AC without reading
// it, as frReloadsAc finds.
Insn *iP;
Insn *prevP;
Insn *nextP;
int prevAfterSkip;
int afterSkip;
int skips;
int count;
int done;
int g;
int h;
int s;
int u;
int v;

    count = 0;
    prevP = NULL;
    prevAfterSkip = 0;
    skips = 0;
    for( iP = fnP->codeP; iP; iP = iP->nextP )
    {
        if( iP->deleted || iP->commentP || (iP->raw == 2) )
        {
            continue;
        }
        if( !iP->opP )
        {
            // A label is a way in, so no copy spans it.
            prevP = NULL;
            continue;
        }
        if( !iP->raw && (iP->opP[0] == '\0') )
        {
            // A call's data word.
            prevP = NULL;
            continue;
        }
        afterSkip = skips;
        skips = frSkips(iP);
        done = 0;
        if( prevP && !prevAfterSkip && !afterSkip && !iP->raw && !prevP->raw && (strcmp(prevP->opP, "lac") == 0) && (strcmp(iP->opP, "dac") == 0)
            && !((iP->flags | prevP->flags) & (INSN_KEEP | INSN_TAIL)) && (((prevP->flags & INSN_PARK) != 0) == (parked != 0)) )
        {
            u = frWordNode(wP, prevP->operandP);
            v = frWordNode(wP, iP->operandP);
            g = ( (u >= 0)?grP->headP[u]:-1 );
            h = ( (v >= 0)?grP->headP[v]:-1 );
            if( (g >= 0) && (h >= 0) )
            {
                if( g == h )
                {
                    done = 1;
                }
                else if( groupsMeet(wP, grP, g, h) )
                {
                    done = 0;
                }
                else if( groupFits(wP, grP, posP, h, g, posP[g]) )
                {
                    groupJoin(grP, posP, h, g, posP[g]);
                    done = 1;
                }
                else if( groupFits(wP, grP, posP, g, h, posP[h]) )
                {
                    groupJoin(grP, posP, g, h, posP[h]);
                    done = 1;
                }
                else
                {
                    // Both move to the lowest slot each can take.
                    for( s = 0; (s < slots) && !done; s++ )
                    {
                        if( groupFits(wP, grP, posP, g, h, s) && groupFits(wP, grP, posP, h, g, s) )
                        {
                            groupJoin(grP, posP, g, g, s);
                            groupJoin(grP, posP, h, g, s);
                            done = 1;
                        }
                    }
                }
            }
        }
        if( done )
        {
            frMerged(&gFrBanksP[wP->bank], prevP->operandP->baseP);
            frMerged(&gFrBanksP[wP->bank], iP->operandP->baseP);
            frPair(&gFrBanksP[wP->bank], prevP->operandP->baseP, iP->operandP->baseP);
            iP->deleted = 1;
            count++;
            for( nextP = iP->nextP; nextP && (nextP->deleted || nextP->commentP); nextP = nextP->nextP )
            {
            }
            if( nextP && nextP->opP && !nextP->raw && frReloadsAc(nextP) )
            {
                prevP->deleted = 1;
            }
            // The dac is deleted, so what follows comes after the lac, or
            // after what comes before it when the lac is also deleted.
            prevP = NULL;
            continue;
        }
        prevAfterSkip = afterSkip;
        prevP = iP;
    }
    return count;
}

// Coalesces the copies of every function in the bank's graph, from the
// placement in posP, and sets each function's count of copies coalesced.
static void
coalesceBank(FrWork *wP, int *posP, int slots)
{
FrGroups groups;
long *countP;
int parked;
int e;
int u;

    groups.headP = frAlloc((size_t)wP->count * sizeof(int));
    groups.ringP = frAlloc((size_t)wP->count * sizeof(int));
    countP = frAlloc((size_t)(wP->entries + 1) * sizeof(long));
    for( u = 0; u < wP->count; u++ )
    {
        groups.headP[u] = u;
        groups.ringP[u] = u;
    }
    // Every function's copies come first, then those the IO parking left,
    // marked INSN_PARK on the lac by opt.c's parkOne.
    // Every copy the code has without the parking is then taken unchanged,
    // and no copy the parking left moves a slot one of the bank's other
    // copies would take.
    for( parked = 0; parked < 2; parked++ )
    {
        for( e = 0; e < wP->entries; e++ )
        {
            countP[e] += coalesceCopies(wP, &groups, posP, slots, wP->fnsPP[e], parked);
        }
    }
    for( e = 0; e < wP->entries; e++ )
    {
        optCountsSet(wP->fnsPP[e]->labelP, OPT_COPY_COALESCED, countP[e]);
    }
    free(groups.headP);
    free(groups.ringP);
    free(countP);
}

// Shares the frames of bank b by building its graph, searching it from the
// frames side by side, and keeping the area's slots.
// A bank holding a frame its search did not take, or a word of one
// unknown, is left unshared.
static void
shareBank(int b, int single)
{
FrBank *bkP;
FrWork w;
FuncInfo *fnP;
FrInfo *infoP;
FrameSlot *fsP;
FrameSlot zero;
int *posP;
int *slotP;
long mainMax;
long breakMax;
long bound;
long alone;
long widest;
int start;
int slots;
int proved;
int count;
int size;
int off;
int inBlock;
int e;
int f;
int n;
int m;
int u;
int v;

    bkP = &gFrBanksP[b];
    memset(&w, 0, sizeof(w));
    w.bank = b;
    w.single = single;
    w.entryOfP = frAlloc((size_t)(gFrFnCount + 1) * sizeof(int));
    w.fnsPP = frAlloc((size_t)(gFrFnCount + 1) * sizeof(FuncInfo *));
    w.baseP = frAlloc((size_t)(gFrFnCount + 1) * sizeof(int));
    w.blockP = frAlloc((size_t)(gFrFnCount + 1) * sizeof(int));
    w.blockWidthP = frAlloc((size_t)(gFrFnCount + 1) * sizeof(int));
    w.nodeCountP = frAlloc((size_t)(gFrFnCount + 1) * sizeof(int));
    w.mapPP = frAlloc((size_t)(gFrFnCount + 1) * sizeof(int *));
    for( f = 0; f < gFrFnCount; f++ )
    {
        w.entryOfP[f] = -1;
        fnP = gFrFnsPP[f];
        // A function inlined at every call is not written, so it has no
        // frame.
        if( !fnP->reachable || !fnP->codeP || fnP->dropped || (frBankOf(fnP, single) != b) )
        {
            continue;
        }
        bkP->frames = 1;
        if( fnP->copied )
        {
            // Its one frame serves every overlay it is copied into.
            continue;
        }
        if( fnP->sigSet )
        {
            // A signal handler can reach the function, so its frame, pushed
            // whole around the handler's call, keeps separate words, written
            // after its code.
            continue;
        }
        if( !frInfo(fnP) )
        {
            bkP->whyP = fnP->nameP;
            continue;
        }
        w.entryOfP[f] = w.entries;
        w.fnsPP[w.entries] = fnP;
        w.blockP[w.entries] = ( fnP->recursive && (frInfo(fnP)->runLen > 0) && !gFramesRunSplit );
        w.baseP[w.entries] = w.count;
        frMapEntry(&w, w.entries);
        w.count += w.nodeCountP[w.entries];
        bkP->unshared += frInfo(fnP)->graph.total;
        w.entries++;
    }
    if( bkP->whyP || (w.entries == 0) )
    {
        return;
    }

    // The nodes, and each function's edges.
    w.words = ( (w.count + FR_BITS - 1) / FR_BITS );
    w.widthP = frAlloc((size_t)w.count * sizeof(int));
    w.ownerP = frAlloc((size_t)w.count * sizeof(int));
    w.ownNodeP = frAlloc((size_t)w.count * sizeof(int));
    w.aloneP = frAlloc((size_t)w.count);
    w.adjP = frAlloc((size_t)w.count * w.words * sizeof(FrSet));
    w.listP = frAlloc((size_t)w.count * sizeof(int));
    w.markP = frAlloc((size_t)w.count * sizeof(int));
    w.nodesP = frAlloc((size_t)w.words * sizeof(FrSet));
    w.cliqueMaxP = frAlloc((size_t)(gFrFnCount + 1) * sizeof(long));
    w.boundP = frAlloc((size_t)(gFrFnCount + 1) * sizeof(long));
    posP = frAlloc((size_t)w.count * sizeof(int));
    start = 0;
    for( e = 0; e < w.entries; e++ )
    {
        infoP = frInfo(w.fnsPP[e]);
        for( n = 0; n < infoP->graph.count; n++ )
        {
            u = frNode(&w, e, n, &off);
            inBlock = ( w.blockP[e] && (w.mapPP[e][n] == 0) );
            w.ownerP[u] = e;
            w.ownNodeP[u] = ( inBlock?-1:n );
            w.widthP[u] = ( inBlock?w.blockWidthP[e]:infoP->graph.nodesP[n].width );
            w.aloneP[u] |= ( infoP->graph.nodesP[n].alone?1:0 );
            // The start is the frames side by side, each as its search left
            // it.
            // A word outside a block starts after the block.
            posP[u] = start + ( inBlock?0:infoP->slotP[n] );
            for( m = n + 1; m < infoP->graph.count; m++ )
            {
                if( frHas(&infoP->graph.adjP[(size_t)n * infoP->graph.words], m) )
                {
                    frEdge(&w, u, frNode(&w, e, m, &off));
                }
            }
        }
        start += infoP->slots;
    }
    bkP->start = start;

    // Every function's words live at once, its calls, and the break level.
    frSetEdges(&w);
    if( w.failed )
    {
        bkP->whyP = "a frame word another function names";
        return;
    }
    for( u = 0; (u < w.count) && !gFramesBreakMain; u++ )
    {
        for( v = u + 1; v < w.count; v++ )
        {
            if( w.fnsPP[w.ownerP[u]]->atBreak != w.fnsPP[w.ownerP[v]]->atBreak )
            {
                frEdge(&w, u, v);
            }
        }
    }
    // A volatile word, or one a KEEP instruction names, keeps a separate
    // slot, in the bank as in its function.
    for( e = 0; e < w.entries; e++ )
    {
        infoP = frInfo(w.fnsPP[e]);
        for( n = 0; n < infoP->graph.count; n++ )
        {
            if( infoP->graph.nodesP[n].alone )
            {
                u = frNode(&w, e, n, &off);
                for( v = 0; v < w.count; v++ )
                {
                    frEdge(&w, u, v);
                }
            }
        }
    }
    for( u = 0; u < w.count; u++ )
    {
        w.adjP[(size_t)u * w.words + (u / FR_BITS)] &= ~( (FrSet)1 << (u % FR_BITS) );
    }

    // The bound is main's level's plus the break level's, which meet.
    for( f = 0; f < gFrFnCount; f++ )
    {
        w.boundP[f] = -1;
    }
    mainMax = 0;
    breakMax = 0;
    for( f = 0; f < gFrFnCount; f++ )
    {
        bound = frBound(&w, f);
        if( gFrFnsPP[f]->atBreak )
        {
            breakMax = ( (bound > breakMax)?bound:breakMax );
        }
        else
        {
            mainMax = ( (bound > mainMax)?bound:mainMax );
        }
    }
    bound = ( gFramesBreakMain?((mainMax > breakMax)?mainMax:breakMax):(mainMax + breakMax) );
    // The words kept alone meet each other and every other word, and the
    // sets above were weighed without them.
    alone = 0;
    widest = 0;
    for( u = 0; u < w.count; u++ )
    {
        if( w.aloneP[u] )
        {
            alone += w.widthP[u];
        }
        else if( w.widthP[u] > widest )
        {
            widest = w.widthP[u];
        }
    }
    bound += alone;
    if( alone + widest > bound )
    {
        bound = alone + widest;
    }
    if( bound > start )
    {
        bound = start;
    }

    slots = searchSlots(w.count, w.widthP, w.adjP, w.words, bound, start, 0, NULL, posP, &proved);
    if( gFramesCoalesce )
    {
        coalesceBank(&w, posP, slots);
    }

    // Lay out the area, each function's words at their slots, a member of a
    // cycle with F<n>z after its run.
    size = slots;
    for( e = 0; e < w.entries; e++ )
    {
        fnP = w.fnsPP[e];
        infoP = frInfo(fnP);
        slotP = frAlloc((size_t)(infoP->graph.count + 1) * sizeof(int));
        for( n = 0; n < infoP->graph.count; n++ )
        {
            u = frNode(&w, e, n, &off);
            slotP[n] = posP[u] + off;
        }
        fsP = slotsOf(fnP, &infoP->graph, slotP, -1, &count);
        frAppendSlots(bkP, fsP, count);
        if( fnP->recursive )
        {
            memset(&zero, 0, sizeof(zero));
            zero.labelP = frName("F%dz", fnP->number, 0);
            zero.width = 0;
            zero.slot = slotP[0] + infoP->runLen;
            frAppendSlots(bkP, &zero, 1);
            size = ( (zero.slot > size)?zero.slot:size );
        }
        free(slotP);
        infoP->inArea = 1;
        infoP->areaBank = b;
        // The function's gap gives way to the bank's.
        optCountsSet(fnP->labelP, OPT_SHARE_GAP, 0L);
    }
    bkP->shared = 1;
    bkP->size = size;
    bkP->bound = bound;
    bkP->proved = proved;
    free(posP);
}

// Puts into *runP the words a push of fnP's run moves.
// Puts into *frameP its frame's words, a word each or its slots, which a
// push of the entire frame would move.
static void
pushWords(FuncInfo *fnP, int *runP, int *frameP)
{
    *frameP = ( (fnP->framesP && (fnP->framesP->slots > 0))?fnP->framesP->slots:layoutFrameWords(fnP) );
    *runP = ( (fnP->framesP && (fnP->framesP->runLen >= 0))?fnP->framesP->runLen:*frameP );
}

// Sets each function's -opt-counts push-words-dropped.
// That is the words of the callee's frame each push of a run leaves out,
// and every word of the frame of each member of its cycle it calls whose
// run is empty, which is never pushed.
static void
countPushes(void)
{
FuncInfo *fnP;
FuncInfo *calleeP;
const Insn *iP;
const Insn *wordP;
const Operand *oP;
long dropped;
int run;
int frame;

    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !fnP->reachable || !fnP->defP || !fnP->codeP || fnP->dropped )
        {
            continue;
        }
        dropped = 0;
        for( iP = fnP->codeP; iP; iP = iP->nextP )
        {
            if( iP->deleted || iP->commentP || iP->raw || !iP->infoP )
            {
                continue;
            }
            oP = iP->operandP;
            if( (iP->infoP->flags & OPF_CALL) && oP && (oP->kind == OPND_ROUTINE) && oP->baseP && (strcmp(oP->baseP, "__push") == 0) )
            {
                wordP = runFirstWord(iP);
                oP = ( wordP?wordP->operandP:NULL );
                if( oP && (oP->nameClass == NAME_FRAME) && (oP->part == 'r') )
                {
                    for( calleeP = gProgram.funcsP; calleeP && !(calleeP->defP && (calleeP->number == oP->fn)); calleeP = calleeP->nextP )
                    {
                    }
                    if( calleeP )
                    {
                        pushWords(calleeP, &run, &frame);
                        dropped += ( frame - run );
                    }
                }
                continue;
            }
            if( (callTarget(iP, &calleeP) == FR_CALL_DIRECT) && (calleeP != fnP) && calleeP->runEmpty && progSameCycle(fnP, calleeP) )
            {
                pushWords(calleeP, &run, &frame);
                dropped += frame;
            }
        }
        optCountsSet(fnP->labelP, OPT_PUSH_DROPPED, dropped);
    }
}

// Shares the frames of each of bankCount banks, or under single the entire
// program in bank 0, once the program is placed.
// It shares nothing at -O0 or under -fno-share.
void
framesShare(int bankCount, int single)
{
char name[32];
FuncInfo *fnP;
int b;
int i;

    gFrBanksP = frAlloc((size_t)(bankCount + 1) * sizeof(FrBank));
    gFrBankCount = bankCount;
    if( gGenOpt != OPT_O0 )
    {
        countPushes();
    }
    if( (gGenOpt == OPT_O0) || !gFramesShare )
    {
        return;
    }
    gFrFnCount = 0;
    gFrMaxNumber = -1;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->defP )
        {
            gFrFnCount++;
            gFrMaxNumber = ( (fnP->number > gFrMaxNumber)?fnP->number:gFrMaxNumber );
        }
    }
    gFrFnsPP = frAlloc((size_t)(gFrFnCount + 1) * sizeof(FuncInfo *));
    gFrByNumberPP = frAlloc((size_t)(gFrMaxNumber + 2) * sizeof(FuncInfo *));
    i = 0;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        fnP->frIndex = -1;
        if( fnP->defP )
        {
            fnP->frIndex = i;
            gFrFnsPP[i++] = fnP;
            if( fnP->number >= 0 )
            {
                gFrByNumberPP[fnP->number] = fnP;
            }
        }
    }
    frReach();
    frTailReturns();
    for( b = 0; b < bankCount; b++ )
    {
        shareBank(b, single);
        snprintf(name, sizeof(name), "frames of bank %d", bankNumber(b));
        optCountsSet(name, OPT_SHARE_SAVED, gFrBanksP[b].shared?(long)(gFrBanksP[b].start - gFrBanksP[b].size):0L);
        optCountsSet(name, OPT_SHARE_GAP, (gFrBanksP[b].shared && !gFrBanksP[b].proved)?(long)(gFrBanksP[b].size - gFrBanksP[b].bound):0L);
    }
}

// Returns nonzero when fnP's frame is written in its bank's area, not after
// its code.
int
framesInArea(const FuncInfo *fnP)
{
    return ( fnP->framesP && fnP->framesP->inArea );
}

// Returns the slot of the one-word label labelP among count slots, when it
// can be moved out of them to a jda entry, else -1.
static int
movableSlot(const FrameSlot *slotsP, int count, const char *labelP, const char *movedP)
{
const FrameSlot *sP;
char returnName[32];
size_t len;
int s;
int r;
int i;
int j;

    // Every label on the slot must be one word wide, so none is the width-0
    // F<n>z that marks a saved run's end.
    // No wider block can lie over the slot, and no word of a run of
    // temporaries can be on it.
    // A long's or a float's temporaries are written a word each but named
    // from the run's first, so F<n>t1+01 is the next slot's word.
    // The slot must not be inside a member of a cycle's saved run, F<n>r up
    // to F<n>z, which a push moves as one range, nor moved already.
    s = -1;
    for( i = 0; i < count; i++ )
    {
        if( strcmp(slotsP[i].labelP, labelP) == 0 )
        {
            s = ( (slotsP[i].width == 1)?slotsP[i].slot:-1 );
            // A label split off, by its function or in another's group, is
            // not on the slot, and the slot is not its.
            if( gFramesJdaGroup && slotsP[i].split )
            {
                s = -1;
            }
            break;
        }
    }
    if( (s < 0) || (movedP && movedP[s]) )
    {
        return -1;
    }
    for( i = 0; i < count; i++ )
    {
        sP = &slotsP[i];
        if( (sP->slot == s) && (sP->width != 1) )
        {
            return -1;
        }
        if( (sP->slot == s) && sP->inRun && !gFramesJdaMoveRun )
        {
            return -1;
        }
        if( (sP->width > 1) && (sP->slot < s) && (s < sP->slot + sP->width) )
        {
            return -1;
        }
        len = strlen(sP->labelP);
        if( (sP->width != 0) || (len < 2) || (sP->labelP[len - 1] != 'z') || (len >= sizeof(returnName)) )
        {
            continue;
        }
        // At a saved run's end, F<n>z, its F<n>r is the run's first slot.
        snprintf(returnName, sizeof(returnName), "%.*sr", (int)(len - 1), sP->labelP);
        for( j = 0; j < count; j++ )
        {
            if( strcmp(slotsP[j].labelP, returnName) == 0 )
            {
                r = slotsP[j].slot;
                if( (r <= s) && (s < sP->slot) )
                {
                    return -1;
                }
                break;
            }
        }
    }
    return s;
}

// Returns the slots among count on slot s, newly allocated, their number in
// *countP, except those frSplitLabel split off.
static const FrameSlot *
slotsOn(const FrameSlot *slotsP, int count, int s, int *countP)
{
FrameSlot *outP;
int n;
int i;

    outP = frAlloc((size_t)(count + 1) * sizeof(FrameSlot));
    n = 0;
    for( i = 0; i < count; i++ )
    {
        if( (slotsP[i].slot == s) && !slotsP[i].split )
        {
            outP[n++] = slotsP[i];
        }
    }
    *countP = n;
    return outP;
}

// Returns nonzero when coalescing merged a copy of the word labelP, as
// frMerged noted.
static int
frIsMerged(const FrBank *bkP, const char *labelP)
{
int i;

    for( i = 0; i < bkP->mergedCount; i++ )
    {
        if( strcmp(bkP->mergedPP[i], labelP) == 0 )
        {
            return 1;
        }
    }
    return 0;
}

// Returns nonzero when coalescing merged a copy of fnP's word labelP.
// Its slot then also holds another word's value, so the IO parking's late
// pass, opt.c's optParkLate, keeps its store.
int
framesMerged(const FuncInfo *fnP, const char *labelP)
{
const FrInfo *infoP;

    infoP = frInfo(fnP);
    if( !gFrBanksP || !infoP || !infoP->inArea )
    {
        return 0;
    }
    return frIsMerged(&gFrBanksP[infoP->areaBank], labelP);
}

// Marks the one-word label labelP among count slots as split, leaving its
// slot, which keeps its other labels and its place.
// The placement the dump shows stands.
// Returns 0 when labelP is not a one-word label among them, else 1.
static int
frSplitLabel(FrameSlot *slotsP, int count, const char *labelP)
{
int i;

    for( i = 0; i < count; i++ )
    {
        if( strcmp(slotsP[i].labelP, labelP) == 0 )
        {
            break;
        }
    }
    if( (i >= count) || (slotsP[i].width != 1) || slotsP[i].split )
    {
        return 0;
    }
    slotsP[i].split = 1;
    return 1;
}

// Returns the slot labelP is on among count slots, or -1.
static int
frSlotOf(const FrameSlot *slotsP, int count, const char *labelP)
{
int i;

    for( i = 0; i < count; i++ )
    {
        if( strcmp(slotsP[i].labelP, labelP) == 0 )
        {
            return slotsP[i].slot;
        }
    }
    return -1;
}

// Frees the slot of labelP, a jda candidate's first parameter in bank area
// bkP.
// It moves the one wider word that keeps movableSlot from moving the slot
// to the entry, to new words after the area's last.
// Returns labelP's slot once freed, or -1 with nothing changed.
static int
frMoveWide(FrBank *bkP, const char *labelP, int gain)
{
FrameSlot *sP;
FuncInfo *ownerP;
char name[64];
char *movedP;
long number;
int width;
int old;
int s;
int k;
int i;

    // The wider word is a long, a float or a struct over the slot, not a
    // run of temporaries, not in a cycle's saved run, and with no copy of
    // it coalesced away.
    // No other word shares the new words, so the sharing holds unchanged.
    // It is worth it when the calls the jda takes, gain, each a word less in
    // the area's bank, outnumber the words added.
    s = frSlotOf(bkP->slotsP, bkP->slotCount, labelP);
    if( s < 0 )
    {
        return -1;
    }
    k = -1;
    for( i = 0; i < bkP->slotCount; i++ )
    {
        sP = &bkP->slotsP[i];
        if( (sP->width > 1) && (sP->slot <= s) && (s < sP->slot + sP->width) )
        {
            if( k >= 0 )
            {
                return -1;
            }
            k = i;
        }
    }
    if( k < 0 )
    {
        return -1;
    }
    sP = &bkP->slotsP[k];
    width = sP->width;
    if( (gain <= width) || sP->inRun || sP->split || frIsMerged(bkP, sP->labelP) )
    {
        return -1;
    }
    // A member of a cycle's word can be in its saved run, which a push
    // moves as one range.
    number = strtol(sP->labelP + 1, NULL, 10);
    ownerP = ( ((number >= 0) && (number <= gFrMaxNumber))?gFrByNumberPP[number]:NULL );
    if( !ownerP || ownerP->recursive )
    {
        return -1;
    }
    old = sP->slot;
    sP->slot = bkP->size;
    if( movableSlot(bkP->slotsP, bkP->slotCount, labelP, bkP->movedP) != s )
    {
        sP->slot = old;
        return -1;
    }
    if( bkP->movedP )
    {
        movedP = frAlloc((size_t)(bkP->size + width + 1));
        memcpy(movedP, bkP->movedP, (size_t)(bkP->size + 1));
        free(bkP->movedP);
        bkP->movedP = movedP;
    }
    bkP->size += width;
    // The slots are not the fewest the search found.
    bkP->proved = 0;
    snprintf(name, sizeof(name), "frames of bank %d", bankNumber((int)(bkP - gFrBanksP)));
    optCountsSet(name, OPT_SHARE_SAVED, (long)(bkP->start - bkP->size));
    optCountsSet(name, OPT_SHARE_GAP, (long)(bkP->size - bkP->bound));
    return s;
}

// Splits labelP, fnP's first parameter, a word coalescing merged a copy of,
// off its slot in bank area bkP to a separate word at fnP's jda entry.
// Every word coalescing joined to it goes with it, so a copy deleted
// between two of them still finds its value.
// Returns 1, or 0 with nothing changed when one of them cannot leave.
// Notes:
// - The group is the closure of the coalesced pairs through labelP, all on
//   its slot.
// - None of them can be wider than a word, a run's word, split off already,
//   or a word of a cycle's member, whose saved run a push moves as one
//   range.
// - Off a slot moved to another function's entry, none can be that
//   function's first parameter, which its jda stores.
static int
frSplitGroup(FuncInfo *fnP, FrBank *bkP, const char *labelP)
{
FrameSlot *outP;
const FrameSlot *sP;
FuncInfo *ownerP;
const char **groupPP;
long number;
int count;
int grew;
int slot;
int inA;
int inB;
int i;
int j;
int k;

    groupPP = frAlloc((size_t)(bkP->pairCount + 2) * sizeof(const char *));
    groupPP[0] = labelP;
    count = 1;
    do
    {
        grew = 0;
        for( i = 0; (i + 1) < bkP->pairCount; i += 2 )
        {
            inA = 0;
            inB = 0;
            for( k = 0; k < count; k++ )
            {
                inA |= ( strcmp(groupPP[k], bkP->pairPP[i]) == 0 );
                inB |= ( strcmp(groupPP[k], bkP->pairPP[i + 1]) == 0 );
            }
            if( inA != inB )
            {
                groupPP[count++] = ( inA?bkP->pairPP[i + 1]:bkP->pairPP[i] );
                grew = 1;
            }
        }
    }
    while( grew );
    slot = frSlotOf(bkP->slotsP, bkP->slotCount, labelP);
    for( k = 0; k < count; k++ )
    {
        for( j = 0; j < bkP->slotCount; j++ )
        {
            if( strcmp(bkP->slotsP[j].labelP, groupPP[k]) == 0 )
            {
                break;
            }
        }
        if( j >= bkP->slotCount )
        {
            free(groupPP);
            return 0;
        }
        sP = &bkP->slotsP[j];
        number = strtol(sP->labelP + 1, NULL, 10);
        ownerP = ( ((number >= 0) && (number <= gFrMaxNumber))?gFrByNumberPP[number]:NULL );
        if( (sP->slot != slot) || (sP->width != 1) || sP->inRun || sP->split || !ownerP || ownerP->recursive )
        {
            free(groupPP);
            return 0;
        }
        if( !gFramesJdaGroupMoved && (k > 0) && bkP->movedP && (slot >= 0) && (slot < bkP->size) && bkP->movedP[slot]
            && ownerP->jdaEntry && (strcmp(sP->labelP, layoutParam(ownerP, 1)) == 0) )
        {
            free(groupPP);
            return 0;
        }
    }
    outP = frAlloc((size_t)(count + 1) * sizeof(FrameSlot));
    for( k = 0; k < count; k++ )
    {
        for( j = 0; j < bkP->slotCount; j++ )
        {
            if( strcmp(bkP->slotsP[j].labelP, groupPP[k]) == 0 )
            {
                outP[k].commentP = bkP->slotsP[j].commentP;
                break;
            }
        }
        frSplitLabel(bkP->slotsP, bkP->slotCount, groupPP[k]);
        outP[k].labelP = groupPP[k];
        outP[k].width = 1;
    }
    free(groupPP);
    fnP->framesP->groupP = outP;
    fnP->framesP->groupCount = count;
    return 1;
}

// Gives the word labelP of fnP's frame, its first parameter's, to fnP's jda
// entry, once the frames are shared.
// Returns 1 for a slot moved, 2 for a separate word, 0 for neither.
int
framesTakeWord(FuncInfo *fnP, const char *labelP, int gain)
{
FrBank *bkP;
int s;

    // The slot the word is on moves, with every label on it, when
    // movableSlot allows.
    // It moves out of its bank's area, out of fnP's slots, or out of fnP's
    // frame written a word each, and is written as the word at fnP's label
    // instead.
    // A jda then stores where the parameter's dac stored and the sharing
    // holds unchanged, so this costs no word.
    // Otherwise, when no copy of it was coalesced away, labelP alone leaves
    // its slot, the slot staying for its other labels.
    // A word that shares its slot by coalescing holds another word's value.
    // labelP then takes a separate word at the entry, a word more, which
    // each call that becomes a jda gives back.
    // For a word coalesced with others, in a bank's area, frMoveWide can
    // move a wider word over the slot away, when gain, the calls the jda
    // takes, outnumber its words.
    // The slot then moves whole.
    // Failing that, frSplitGroup moves the word with all those coalesced
    // with it to one separate word.
    // The group comes last because the wider word's move also frees the
    // slot for the other functions whose words are on it, where the group's
    // word frees nothing.
    // Tried first, the group would cost a word in programs the move serves.
    // framesEntryWord gives the word's labels once every function's entry
    // is decided, since a later separate word leaves a slot moved before.
    if( fnP->framesP )
    {
        fnP->framesP->groupP = NULL;
        fnP->framesP->groupCount = 0;
    }
    if( framesInArea(fnP) )
    {
        if( !gFrBanksP || (fnP->framesP->areaBank >= gFrBankCount) || !gFrBanksP[fnP->framesP->areaBank].shared )
        {
            return 0;
        }
        bkP = &gFrBanksP[fnP->framesP->areaBank];
        s = movableSlot(bkP->slotsP, bkP->slotCount, labelP, bkP->movedP);
        if( (s < 0) || (s >= bkP->size) )
        {
            if( (gFramesJdaSplitMerged || !frIsMerged(bkP, labelP)) && frSplitLabel(bkP->slotsP, bkP->slotCount, labelP) )
            {
                fnP->jdaSplit = 1;
                return 2;
            }
            // For a word coalesced with others, a wider word can move
            // instead, else the word leaves with its group.
            s = frMoveWide(bkP, labelP, gain);
            if( (s < 0) || (s >= bkP->size) )
            {
                if( gFramesJdaGroup && frIsMerged(bkP, labelP) && frSplitGroup(fnP, bkP, labelP) )
                {
                    fnP->jdaSplit = 1;
                    return 2;
                }
                return 0;
            }
        }
        if( !bkP->movedP )
        {
            bkP->movedP = frAlloc((size_t)(bkP->size + 1));
        }
        bkP->movedP[s] = 1;
        return 1;
    }
    if( fnP->frameSlots > 0 )
    {
        s = movableSlot(fnP->slotsP, fnP->slotCount, labelP, fnP->slotMovedP);
        if( (s >= 0) && (s < fnP->frameSlots) )
        {
            if( !fnP->slotMovedP )
            {
                fnP->slotMovedP = frAlloc((size_t)(fnP->frameSlots + 1));
            }
            fnP->slotMovedP[s] = 1;
            return 1;
        }
        // A function's slots outside a bank's area are never coalesced.
        if( !frSplitLabel(fnP->slotsP, fnP->slotCount, labelP) )
        {
            return 0;
        }
        fnP->jdaSplit = 1;
        return 2;
    }
    // With a word each, as layout.c's writeWords writes the frame, F<n>p1
    // moves alone.
    fnP->jdaWordMoved = 1;
    return 1;
}

// Returns the labels of fnP's jda entry word, labelP's as framesTakeWord
// gave it, their number in *countP.
// They are every label still on the slot moved, newly allocated, or labelP
// alone for a separate word or a frame a word each.
const FrameSlot *
framesEntryWord(FuncInfo *fnP, const char *labelP, int *countP)
{
FrBank *bkP;
FrameSlot *oneP;
Param *pP;
int s;

    if( !fnP->jdaWordMoved && !fnP->jdaSplit )
    {
        if( framesInArea(fnP) )
        {
            bkP = &gFrBanksP[fnP->framesP->areaBank];
            s = frSlotOf(bkP->slotsP, bkP->slotCount, labelP);
            return slotsOn(bkP->slotsP, bkP->slotCount, s, countP);
        }
        s = frSlotOf(fnP->slotsP, fnP->slotCount, labelP);
        return slotsOn(fnP->slotsP, fnP->slotCount, s, countP);
    }
    if( fnP->jdaSplit && fnP->framesP && fnP->framesP->groupP )
    {
        *countP = fnP->framesP->groupCount;
        return fnP->framesP->groupP;
    }
    oneP = frAlloc(sizeof(FrameSlot));
    oneP->labelP = labelP;
    pP = fnP->defP->typeP->paramsP;
    oneP->commentP = ( (pP && pP->nameP)?pP->nameP:NULL );
    oneP->width = 1;
    oneP->slot = 0;
    *countP = 1;
    return oneP;
}

// Writes bank b's area, when its frames are shared, its slots with every
// label on its slot, then the pointer entries' words of its members of
// cycles, which no save covers.
// -size counts the area in bss.
void
framesWriteArea(FILE *outP, int b)
{
FrBank *bkP;
FuncInfo *fnP;

    if( !gFrBanksP || (b >= gFrBankCount) || !gFrBanksP[b].shared )
    {
        return;
    }
    bkP = &gFrBanksP[b];
    // The heading's __frames<b> names the area in the output.
    fprintf(outP, "\n// __frames%d\n", b);
    sizeMark(outP, SIZE_BSS);
    fprintf(outP, "// the frames of bank %d, shared: %d slots for %d words\n", bankNumber(b), bkP->size, bkP->unshared);
    layoutWriteSlots(outP, bkP->slotsP, bkP->slotCount, bkP->size, bkP->movedP);
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( framesInArea(fnP) && (fnP->framesP->areaBank == b) )
        {
            layoutWriteEntryWords(outP, fnP);
        }
    }
    sizeMark(outP, SIZE_TEXT);
    fprintf(outP, "\n");
}

// Writes -map's line for bank b's frames, the area's slots, the frames'
// words unshared and shared each alone, the bound, and whether the search
// proved the slots the fewest.
void
framesMapLine(FILE *outP, int b)
{
FrBank *bkP;

    if( !gFrBanksP || (b >= gFrBankCount) || !gFrBanksP[b].frames )
    {
        return;
    }
    bkP = &gFrBanksP[b];
    if( !bkP->shared )
    {
        if( bkP->whyP )
        {
            fprintf(outP, "  frames: not shared (%s)\n", bkP->whyP);
        }
        return;
    }
    if( bkP->proved )
    {
        fprintf(outP, "  frames: %d slots for %d words (%d each shared alone), bound %ld, minimum\n", bkP->size, bkP->unshared,
                bkP->start, bkP->bound);
    }
    else
    {
        fprintf(outP, "  frames: %d slots for %d words (%d each shared alone), bound %ld, %ld over it\n", bkP->size, bkP->unshared,
                bkP->start, bkP->bound, (long)(bkP->size - bkP->bound));
    }
}

// Writes the dump's lines for the banks' areas, each bank's, then each
// word's place in it, by slot.
static void
dumpAreas(FILE *outP)
{
const FrBank *bkP;
const FrameSlot *sP;
int b;
int i;
int s;

    for( b = 0; gFrBanksP && (b < gFrBankCount); b++ )
    {
        bkP = &gFrBanksP[b];
        if( !bkP->frames )
        {
            continue;
        }
        if( !bkP->shared )
        {
            fprintf(outP, "area %d: not shared (%s)\n", b, bkP->whyP?bkP->whyP:"?");
            continue;
        }
        fprintf(outP, "area %d: %d slots of %d words, bound %ld, %s\n", b, bkP->size, bkP->start, bkP->bound,
                bkP->proved?"minimum":"limit");
        for( s = 0; s <= bkP->size; s++ )
        {
            for( i = 0; i < bkP->slotCount; i++ )
            {
                sP = &bkP->slotsP[i];
                if( sP->slot != s )
                {
                    continue;
                }
                if( sP->width != 1 )
                {
                    fprintf(outP, "place %d: %s %d+%d\n", b, sP->labelP, sP->slot, sP->width);
                }
                else
                {
                    fprintf(outP, "place %d: %s %d\n", b, sP->labelP, sP->slot);
                }
            }
        }
    }
}

// Writes every function's -dump-ir frame lines, in the order first
// generated, then the banks' areas.
void
framesDumpWrite(FILE *outP)
{
FrDump *dP;

    for( dP = gDumpsP; dP; dP = dP->nextP )
    {
        // A place held for a function whose frame was never colored.
        if( dP->textP )
        {
            fputs(dP->textP, outP);
        }
    }
    dumpAreas(outP);
}
