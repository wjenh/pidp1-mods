// dataflow.h - c1's dataflow framework over a function's flow graph.
// One iterative solver, forward or backward, carries the analyses built on
// it over the locations a function's instructions name.
// They are liveness, the frame liveness, reaching definitions and the value
// facts.
// Beside them are the dominators and natural loops, and the range facts,
// each word's interval, which have a separate solver, since an interval is
// no set of bits and a skip narrows each of its two ways out.

#ifndef DATAFLOW_H
#define DATAFLOW_H

#include <stdio.h>

#include "emit.h"
#include "ir.h"

// A set is an array of words of bits.
typedef unsigned long DfWord;

#define DF_WORD_BITS ((int)(sizeof(DfWord) * 8))

typedef enum DfMeet
{
    DF_UNION,                   // a may analysis, over some path
    DF_INTERSECT                // a must analysis, over every path
} DfMeet;

// A problem for the solver.
// It names its direction, its meet, the size of its sets, the boundary set
// and its transfer through a block.
// The boundary set is where the graph is entered, at an entry block going
// forward, after a block that may leave the function going backward.
typedef struct DfProblem
{
    int forward;
    DfMeet meet;
    int bits;
    const DfWord *boundaryP;
    void (*transferP)(void *ctxP, const Block *bP, const DfWord *inP, DfWord *outP);
    void *ctxP;
} DfProblem;

// The solution holds, by block id, the set before its first entry and after
// its last, whichever the direction.
typedef struct DfResult
{
    int bits;
    int words;
    DfWord **inPP;
    DfWord **outPP;
} DfResult;

// The fixed locations, then a function's words from DFL_WORDS on.
enum
{
    DFL_AC = 0,
    DFL_IO = 1,
    DFL_OV = 2,
    DFL_OTHER = 3,              // any word no operand of the function names
    DFL_WORDS = 4
};

// What a location is.
typedef enum DfClass
{
    DFC_REG,                    // AC, IO, the overflow flag
    DFC_OTHER,                  // every word not named
    DFC_OWN,                    // a word of this function's frame
    DFC_FRAME,                  // a word of another function's frame
    DFC_STATIC,                 // a static object's word
    DFC_RUNTIME,                // a run-time word
    DFC_ABS                     // a word at a numeric address
} DfClass;

typedef struct DfLoc
{
    const char *nameP;          // "AC", "F3p1", "c_a+03", "other"
    DfClass cls;
    const char *baseP;          // the name the word is built on
    long offset;                // and the words past it
    int fn;                     // a frame word's function
    char part;                  // and its part (r p a t z q b s)
    int escaped;                // its address is taken, so a pointer or a
                                // call may reach it
    int fescaped;               // the same for the frame liveness, where a
                                // floating routine's data word, whose use
                                // is modeled, is no escape
    int isVolatile;             // a device may change it
    int shared;                 // a break handler writes it
    int noFact;                 // no value fact may name it (volatile,
                                // shared, named by a KEEP instruction, at a
                                // number, or other)
    int keepNamed;              // a KEEP instruction names it
    int bounded;                // a scalar C object's word whose type
                                // bounds it for the range facts, boundLo to
                                // boundHi, -0 only when boundMz
    long boundLo;
    long boundHi;
    int boundMz;
    int boundClash;             // two operands gave it different bounds
    int unread;                 // another function's parameter word that
                                // no code reads
} DfLoc;

// One instruction, or one __asm statement, and what it does to the
// locations: what it may read, what it surely writes, and what it may
// write (the sure writes among them).
typedef struct DfSite
{
    Insn *insnP;
    const Block *blockP;
    int ordinal;                // its place in its block, from 1
    DfWord *readsP;
    DfWord *mustP;
    DfWord *mayP;
    int firstDef;               // its first definition (reaching), one for
                                // each location in mayP, in location order
    int memLoc;                 // the word its operand names, directly or
                                // through "i W"; -1 none
    DfWord *freadsP;            // for the frame liveness (dfFrameLiveness),
    DfWord *fmustP;             // the frame words it reads and surely writes
} DfSite;

struct DfFacts;

// The available expressions, over classes of expressions opt.c finds.
// Each class has the locations its runs read, and each site the classes a
// run of which ends there.
// A class is available where a run of it has ended on every path, with no
// site since that may write a location it reads.
typedef struct DfAvail
{
    int count;                  // the classes
    int words;                  // the words of a class set
    const char **namesPP;       // by class, its name in the dump
    DfWord **readsPP;           // by class, the locations it reads
    DfWord **gensPP;            // by site, the classes whose run ends there
    DfResult *resultP;          // by block, available at its start and end
} DfAvail;

struct GenLoop;

// A natural loop is the blocks that reach a back edge's source without
// passing its head, a back edge being an edge to a block that dominates its
// source.
// The loops of one head are one loop.
typedef struct DfLoop
{
    int head;                   // its head block's id
    int blockCount;
    int *blocksP;               // its blocks' ids, ascending
    DfWord *inP;                // the same, as a set of block ids
    int exitCount;
    int *exitFromP;             // its exits, each an edge from a block in it
    int *exitToP;               // to one outside it
    int pre;                    // its preheader, the head's one way in from
                                // outside, a block whose only successor is
                                // the head; -1 none
    int parent;                 // the innermost loop holding it; -1 none
    int depth;                  // 1 for an outermost loop
    const struct GenLoop *stmtP;  // the loop statement that wrote it, NULL
                                // for a goto loop
} DfLoop;

// A function's natural loops, by their heads' ids.
typedef struct DfLoops
{
    int count;
    DfLoop *loopsP;
    int *innermostP;            // by block id, the innermost loop holding
                                // it, -1 none
} DfLoops;

// A function's analyses.
typedef struct DfFunc
{
    const Flow *flowP;
    int fn;                     // its number, F<fn>; -1 none
    int locCount;
    DfLoc *locsP;
    int words;                  // the words of a location set
    int siteCount;
    DfSite *sitesP;
    int *blockSiteP;            // by block id, its first site; [count] the
                                // sites' count
    DfWord *exitLiveP;          // live where the function is left
    int defCount;               // definitions, one entry definition for
                                // each location, numbered as the location,
                                // then each site's
    int *defLocP;               // a definition's location
    int *defSiteP;              // and its site, -1 the entry's
    DfResult *liveP;
    DfResult *fliveP;           // the frame liveness, when taken
                                // (dfFrameLiveness)
    DfWord *frameP;             // and the frame words it is over
    DfResult *reachP;
    int *locHeadsP;             // the locations by hash, for dfLocOf
    int *locNextP;
    struct DfFacts *factsP;     // the value facts, when taken
    DfAvail *availP;            // the available expressions, when taken;
                                // dfFree frees it
    DfResult *domP;             // the dominators, when taken (dfDominators)
    DfLoops *loopsP;            // the natural loops, when taken (dfLoops)
    struct DfRanges *rangesP;   // the range facts, when taken (dfRanges);
                                // NULL also when they could not be solved
} DfFunc;

// The range facts give a value's interval, lo to hi within -0377777 to
// 0377777, whether its bits may be -0, and whether they are known not to
// be +0.
// A -0 is 0 by value, so a -0 sits in an interval holding 0.
// An interval holding 0 cannot say a value is not +0, which an unsigned's
// zero test can.
typedef struct DfRange
{
    long lo;
    long hi;
    int mz;
    int nz;
} DfRange;

#define DF_RANGE_MAX 0377777L

// What AC's value is known to be beside its interval, a copy of a word's
// value or a difference whose sign decides a comparison.
typedef enum DfRel
{
    DFR_NONE,
    DFR_COPY,                   // AC's value is word a's (its bits too, but
                                // a -0 made +0)
    DFR_DIFF                    // AC is a - b, a and b each a word, or a
                                // constant when the word is -1
} DfRel;

// The state of the range facts at one point.
typedef struct DfRangeState
{
    int reached;                // zero when no path from the entry reaches it
    DfRange *rP;                // by location
    DfRel rel;
    int relA;                   // DFR_COPY's word; DFR_DIFF's a, -1 a
                                // constant
    int relB;                   // DFR_DIFF's b, -1 a constant
    long relAc;                 // the constants
    long relBc;
    int relSign;                // for DFR_DIFF, 0 when AC's sign is the true
                                // difference's, 1 the opposite (the
                                // subtract overflowed, cma not yet run), 2
                                // not known (it may have overflowed and
                                // szo has not yet said)
    int mulStage;               // after mul 1, after its scl 9s 2
    DfRange prod;               // the product mul made, by value
    int prodNonNeg;             // it cannot be negative
    int fromProduct;            // AC holds a product's word, kept by the
                                // two scl
} DfRangeState;

// The value facts' state at one point of a block holds a value number for
// each location, the same number for the same bits.
// A constant's number is fixed by its value, so two locations known to hold
// the same constant have the same number.
typedef struct DfState DfState;

// Controls, each breaking one effect.
// They make a call read no word, a store through a pointer write no word, a
// call keep every fact about a word, and no site kill an available
// expression.
extern int gDfCallReadsNothing;
extern int gDfPtrStoreWritesNothing;
extern int gDfCallKeepsFacts;
extern int gDfAvailNoKill;
// Controls of the frame liveness.
// With the first a call reads no callee's parameter word; with the second a
// floating routine's data word is not modeled, so the words it loads and
// stores are read and written by no site.
extern int gDfFliveCallReadsNone;
extern int gDfFliveFloatNone;
// Set by opt.c's add swap while it takes the frame liveness.
// The recursion stack's push then reads and its pop writes no frame word, so
// a word saved by a push and put back by its pop is live before the push
// only where it is live after the pop.
// This is sound for a value's death.
// What the pop puts back is what the push read, and a pop that leaves a
// word unrestored leaves it a value the store did not give it.
extern int gDfFliveStackThrough;
// Set by frames.c while it finds a member of a cycle's saved run.
// For lP, a word of frame fn, it gives 1 when the word is in that frame's
// run, which a push of F<fn>r to F<fn>z reads and a pop of it surely
// writes, 0 when it is not, and -1 when the run is not known, the whole
// frame then taken.
// NULL means every frame is whole.
extern int (*gDfRunWordP)(int fn, const DfLoc *lP);
// A control making every block dominated by the entry and itself alone, so
// no back edge and no loop is found.
extern int gDfDomEntryOnly;
// Controls of the range facts.
// They make a call forget nothing, take every product to fit a word, and
// take a product of operands of opposite signs as never negative.
extern int gDfRangeOverCall;
extern int gDfRangeTrustMul;
extern int gDfRangeMulSign;
// A word a loop never writes taken at the loop's head from its ways in,
// not widened (-fno-range-keep turns it off); the control takes the same
// way a word an inner loop writes but its exits do not read.
extern int gDfRangeKeep;
extern int gDfRangeKeepWritten;
// A control widening a moving bound straight to the word's limit, not to
// half of it first, so a counter tested after its step loses its range.
extern int gDfRangeWidenMax;

// A loop's region cut from its function as a list of its own, for the
// induction pass's trials (loops.c), whose rounds tidy the region alone.
// Its exits go on into the rest of the function, not to the caller, and
// its entry comes from that rest, so while gDfRegionP is set:
// - left, every word is live but the function's own words, which are live
//   when named in liveNamesPP, and the registers, live when their bit
//   (1 << DFL_AC, DFL_IO, DFL_OV) is in regsLive;
// - entered, no value fact is known, and each word named in rangeNamesPP
//   holds its range of rangesP, each register of regRangedBits its range
//   of regRanges, every other word its type's bounds;
// - a word named in wordNamesPP escapes, for the frame liveness too, or is
//   named by a KEEP instruction, as wordFlagsP's DF_REGION_ bits say, since
//   the whole function's code, much of it not in the region, decides these.
// The name lists are sorted by strcmp.
// The liveness at the exits is the one the rounds take over the whole
// function, IO live where it returns; the common subexpressions, which take
// IO dead there in a function whose result is in AC alone, take it dead at
// the region's exits when cseIoDead.
typedef struct DfRegion
{
    const char **liveNamesPP;
    int liveNames;
    int regsLive;
    int cseIoDead;
    const char **rangeNamesPP;
    DfRange *rangesP;
    int ranges;
    DfRange regRanges[DFL_WORDS];
    int regRangedBits;
    const char **wordNamesPP;
    int *wordFlagsP;
    int wordNames;
} DfRegion;
enum
{
    DF_REGION_ESCAPED = 01,
    DF_REGION_FESCAPED = 02,
    DF_REGION_KEEP_NAMED = 04
};
extern const DfRegion *gDfRegionP;

DfResult *dfSolve(const Flow *flowP, const DfProblem *pP);
DfFunc *dfBuild(const Flow *flowP);
void dfLiveness(DfFunc *dP);
void dfFrameLiveness(DfFunc *dP);
void dfFacts(DfFunc *dP);
DfFunc *dfAnalyze(const Flow *flowP);
void dfFree(DfFunc *dP);
int dfLocOf(const DfFunc *dP, const Operand *oP);
void dfLiveAfter(const DfFunc *dP, int site, DfWord *liveP);
void dfDumpBlock(FILE *outP, const DfFunc *dP, const Block *bP);

DfAvail *dfAvailNew(const DfFunc *dP, int count);
void dfAvailable(DfFunc *dP, DfAvail *aP);
int dfAvailKills(const DfFunc *dP, const DfAvail *aP, int site, int cls);
void dfAvailStep(const DfFunc *dP, const DfAvail *aP, int site, DfWord *setP);
DfResult *dfPostdominators(const Flow *flowP);
DfResult *dfDominators(const Flow *flowP);
int dfDominates(const DfResult *domP, int a, int b);
int dfIdom(const Flow *flowP, const DfResult *domP, int b);
DfLoops *dfLoops(const Flow *flowP, const DfResult *domP);
void dfLoopsFree(DfLoops *lP);
void dfLoopsTake(DfFunc *dP);
void dfResultFree(DfResult *rP, int count);

DfState *dfFactsEnter(DfFunc *dP, const Block *bP);
void dfFactsStep(DfFunc *dP, DfState *stP, int site);
void dfFactsLeave(DfState *stP);
int dfFactsLoc(const DfState *stP, int loc);
int dfFactsOperand(DfFunc *dP, DfState *stP, int site);
int dfFactsBitsVn(DfFunc *dP, unsigned long bits);
int dfFactsBits(const DfFunc *dP, int vn, unsigned long *bitsP);

void dfRanges(DfFunc *dP);
DfRangeState *dfRangesEnter(DfFunc *dP, const Block *bP);
void dfRangesStep(DfFunc *dP, DfRangeState *stP, int site);
void dfRangesLeave(DfRangeState *stP);
DfRangeState *dfRangesNew(DfFunc *dP);
void dfRangesAt(DfFunc *dP, const Block *bP, DfRangeState *stP);
int dfRangesEdge(DfFunc *dP, const Block *bP, const Block *toP, const DfRangeState *outP, DfRangeState *stP);
void dfRangeOperand(const DfFunc *dP, const DfRangeState *stP, int site, DfRange *rP);
long dfRangeValue(unsigned long bits, int *mzP);

#endif
