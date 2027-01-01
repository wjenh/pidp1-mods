// opt.c - c1's passes on the intermediate form, run on each function's list
// after gen.c has written it and before the peephole pass, above -O0 only.
//
// Constant and copy propagation rests on dataflow.c's value facts, which
// hold on every path into a block, so what is known at a label is kept.
// It deletes a load of what the register already holds and a store of what
// the word already holds, and makes a load of a known constant cla, cli,
// law n or law i n.
// It folds an operation of AC on known operands, an add or a subtract only
// when it cannot set the overflow flag.
// It decides a skip whose register is known, and deletes the instructions
// of a block no edge reaches, its labels kept.
// The dead code rests on dataflow.c's liveness.
// An instruction that only writes AC, IO, the overflow flag or a word it
// names directly, none of them live after it, is deleted, and the liveness
// taken again, so a store nothing reads goes and then the loads that fed
// it.
// An add or a subtract whose sum is dead goes though it may set the flag.
// The common subexpressions rest on gen.c's value runs and dataflow.c's
// available expressions.
// A run computing an expression already computed on every path, with
// nothing since that may change what it reads, becomes lac t, each earlier
// run that reaches it storing dac t.
// The default takes it only where that is no worse in time or words on
// every path, -O where the path through both is faster, and -Os where fewer
// words result.
// Every other rewrite is no worse in time or in words, so every level above
// -O0 takes it.
// A KEEP instruction is never touched where a path reaches it, and an
// instruction a skip may pass over is never deleted, only rewritten in its
// one word.
//
// The IO parking runs once the rest are done, after the loop passes, which
// move code.
// Last, an add [0] just before an add or a mul is deleted (add0Next), since
// either of them makes a -0 operand +0 itself.
//
// The arithmetic is the machine's, from the F15D handbook, written here
// apart from interp.c's, so the interpreter stays a second check on it.

#include <stdlib.h>
#include <string.h>

#include "dataflow.h"
#include "diag.h"
#include "frames.h"
#include "gen.h"
#include "loops.h"
#include "opt.h"
#include "tree.h"
#include "types.h"

int gOptPropagate = 1;
int gOptDeadCode = 1;
int gOptCounts = 0;
int gOptFoldNegZero = 0;
int gOptDeadIgnoreEscape = 0;
int gOptCse = 1;
int gOptCseStaleLoads = 0;
int gOptCseDeadRuns = 0;
int gOptFloatInlineKeep = 0;
int gOptIoPark = 1;
int gOptParkOverIo = 0;
int gOptParkCoalesce = 1;
int gOptParkLateMerged = 0;
int gOptAddSwap = 1;
int gOptAddSwapLive = 0;
int gOptDzm = 1;
int gOptDzmLive = 0;
int gOptConstPair = 1;
int gOptAndPair = 1;
int gOptAndPairIor = 0;
int gOptPairRunsKept = 0;
int gOptByteReuse = 1;
int gOptByteReuseNoIo = 0;
int gOptByteReload = 1;
int gOptByteReloadStale = 0;
int gOptByteReloadTemp = 1;
int gOptByteReloadTempFirst = 0;
int gOptCmaCancel = 1;
int gOptCopyDelete = 1;
int gOptOperandConst = 1;
int gOptLaiLoad = 1;
int gOptSymOffset = 1;
int gOptAddrHeld = 1;
int gOptAddrHeldStale = 0;
int gOptJmpNext = 1;
int gOptAdd0Next = 1;
int gOptCopyRename = 1;
int gOptCopyRenameAnyBank = 0;
int gOptPostStep = 1;
int gOptPostStepAny = 0;
int gOptPartTrim = 1;
int gOptPartTrimLive = 0;
int gOptPartFill = 1;
int gOptPartFillLive = 0;

#define WORD_MASK 0777777UL
#define WORD_SIGN 0400000UL

// The most rounds of a pass over one function.
// Each round rebuilds the graph and the facts and rewrites what they show.
// A function stops changing well before this.
// The common subexpressions take one class a round, and the propagation
// and the dead code a round or two after each to tidy it.
// The range facts' threading also takes a jump or a few a round, so a large
// function, such as one with every fd.c call inlined into main, can reach
// the cap.
#define OPT_ROUNDS 32
int gOptRounds = OPT_ROUNDS;

// The changes the induction variables' pass may keep in one function, each
// a loop's.
// A function with more loops keeps the first ones.
#define OPT_LOOP_CHANGES 64

// The values the IO parking may park in one function, each with a separate
// graph and liveness.
// A function with more keeps the rest in words.
#define OPT_PARK_MAX 256

// The machine's arithmetic.

// Returns the sum with its end-around carry, a carry out of the sign bit
// added back in.
static unsigned long
endAround(unsigned long s)
{
    if( s > WORD_MASK )
    {
        s = ( (s + 1) & WORD_MASK );
    }
    return s;
}

// Computes add, the ones' complement sum, a -0 result made +0, the flag set
// when like-signed operands give the other sign.
// The sum -0 + -0 gives -0 made +0, where the handbook does not say whether
// the flag is set, so it returns zero for no result.
int
optAdd(unsigned long a, unsigned long b, unsigned long *resultP, int *overflowP)
{
unsigned long s;
int same;

    a &= WORD_MASK;
    b &= WORD_MASK;
    s = endAround(a + b);
    same = ( (a & WORD_SIGN) == (b & WORD_SIGN) );
    if( s == WORD_MASK )
    {
        if( same )
        {
            return 0;
        }
        s = 0;
    }
    *overflowP = ( same && ((s & WORD_SIGN) != (a & WORD_SIGN)) );
    *resultP = s;
    return 1;
}

// Computes sub, AC minus the operand, the complement of the complement of
// AC plus the operand, so the result is -0 only for (-0) - (+0), as the
// handbook has it.
// The flag is set when unlike-signed operands give a result whose sign is
// not AC's.
int
optSub(unsigned long a, unsigned long b, unsigned long *resultP, int *overflowP)
{
unsigned long s;

    a &= WORD_MASK;
    b &= WORD_MASK;
    s = ( (~endAround((~a & WORD_MASK) + b)) & WORD_MASK );
    *overflowP = ( ((a & WORD_SIGN) != (b & WORD_SIGN)) && ((s & WORD_SIGN) != (a & WORD_SIGN)) );
    *resultP = s;
    return 1;
}

// Returns the result of idx and isp, the word plus 1, -1 made +0, with no
// flag.
unsigned long
optIndex(unsigned long a)
{
unsigned long s;

    s = endAround((a & WORD_MASK) + 1);
    return ( (s == WORD_MASK)?0:s );
}

// Computes a shift or rotate of one register by count places into *resultP.
// A rotate turns all 18 bits.
// A shift keeps the sign and fills the bits it empties with it.
// Returns zero for a mnemonic that is no shift or rotate.
int
optShift(const char *opP, unsigned long a, int count, unsigned long *resultP)
{
unsigned long sign;
unsigned long mag;
int i;

    a &= WORD_MASK;
    sign = ( a & WORD_SIGN );
    mag = ( a & (WORD_SIGN - 1) );
    for( i = 0; i < count; i++ )
    {
        if( strcmp(opP, "ral") == 0 )
        {
            a = ( ((a << 1) | (a >> 17)) & WORD_MASK );
        }
        else if( strcmp(opP, "rar") == 0 )
        {
            a = ( (a >> 1) | ((a & 1) << 17) );
        }
        else if( strcmp(opP, "sal") == 0 )
        {
            mag = ( ((mag << 1) | (sign?1:0)) & (WORD_SIGN - 1) );
        }
        else if( strcmp(opP, "sar") == 0 )
        {
            mag = ( (mag >> 1) | (sign?(WORD_SIGN >> 1):0) );
        }
        else
        {
            return 0;
        }
    }
    if( (opP[0] == 's') )
    {
        a = ( sign | mag );
    }
    *resultP = a;
    return 1;
}

// Computes and, ior or xor on the bits into *resultP.
// Returns zero for any other mnemonic.
int
optLogic(const char *opP, unsigned long a, unsigned long b, unsigned long *resultP)
{
    if( strcmp(opP, "and") == 0 )
    {
        *resultP = ( a & b & WORD_MASK );
    }
    else if( strcmp(opP, "ior") == 0 )
    {
        *resultP = ( (a | b) & WORD_MASK );
    }
    else if( strcmp(opP, "xor") == 0 )
    {
        *resultP = ( (a ^ b) & WORD_MASK );
    }
    else
    {
        return 0;
    }
    return 1;
}

// The counts.

// Each function's counts.
// A function generated again, as for several banks, replaces its first
// counts.
typedef struct FnCounts
{
    const char *nameP;
    long counts[OPT_RULE_COUNT];
    struct FnCounts *nextP;
} FnCounts;

static FnCounts *gCountsP = NULL;
static long gFnCounts[OPT_RULE_COUNT];
// gCountsP again, open addressed by name, so a program of thousands of
// functions finds a function's counts without a walk.
static FnCounts **gCountsByNamePP = NULL;
static unsigned gCountsCap = 0;  // a power of two, or 0 with none
static unsigned gCountsCount = 0;

// Returns the slot of nameP in gCountsByNamePP, the one holding its counts
// or the empty one they would take.
static unsigned
countsSlot(const char *nameP)
{
unsigned mask;
unsigned i;

    mask = gCountsCap - 1;
    for( i = (progTextHash(nameP) & mask); gCountsByNamePP[i]; i = ((i + 1) & mask) )
    {
        if( strcmp(gCountsByNamePP[i]->nameP, nameP) == 0 )
        {
            break;
        }
    }
    return i;
}

// Returns a function's counts, made at their first use.
static FnCounts *
countsOf(const char *nameP)
{
FnCounts *cP;
unsigned i;

    if( gCountsCap > 0 )
    {
        cP = gCountsByNamePP[countsSlot(nameP)];
        if( cP )
        {
            return cP;
        }
    }
    cP = treeAlloc(sizeof(FnCounts));
    cP->nameP = treeStrdup(nameP);
    cP->nextP = gCountsP;
    gCountsP = cP;
    gCountsCount++;
    if( (gCountsCount * 2) > gCountsCap )
    {
        free(gCountsByNamePP);
        gCountsCap = ( (gCountsCap > 0)?(gCountsCap * 2):256 );
        gCountsByNamePP = calloc(gCountsCap, sizeof(FnCounts *));
        if( !gCountsByNamePP )
        {
            diagFatal("out of memory");
        }
        for( cP = gCountsP; cP; cP = cP->nextP )
        {
            gCountsByNamePP[countsSlot(cP->nameP)] = cP;
        }
        return gCountsP;
    }
    i = countsSlot(nameP);
    gCountsByNamePP[i] = cP;
    return cP;
}

// Copies the counts of the function just optimized into its record.
static void
countsRecord(const char *nameP)
{
    memcpy(countsOf(nameP)->counts, gFnCounts, sizeof(gFnCounts));
}

// Sets one rule's count for a function, for a rule counted after its
// passes, as frames.c does once the peephole is done.
// The next generation of the function sets it again.
void
optCountsSet(const char *nameP, int rule, long value)
{
    countsOf(nameP)->counts[rule] = value;
}

// Adds to one rule's count for a function, for a rule a later pass adds to,
// such as the IO parking's late pass once the frames are shared.
void
optCountsAdd(const char *nameP, int rule, long value)
{
    countsOf(nameP)->counts[rule] += value;
}

// Writes -opt-counts, each rule's count over the program, one line a rule.
void
optCountsWrite(FILE *outP)
{
static const char *const namesPP[OPT_RULE_COUNT] =
{
    "propagate-load-deleted", "propagate-store-deleted",
    "propagate-load-constant", "propagate-folded",
    "propagate-skip-never", "propagate-skip-always",
    "propagate-unreached", "dead-code-deleted",
    "add-swapped", "zero-dzm", "const-pair-folded",
    "cma-canceled", "propagate-copy-deleted",
    "cse-reused", "cse-stored",
    "range-mul-normalize-deleted", "range-normalize-deleted",
    "range-mul-shifted", "range-compare-fixed",
    "range-unsigned-wrap-deleted", "range-unsigned-short",
    "range-mod-pow2-and", "range-div-const-mul",
    "range-cla-zero-deleted", "range-skip-decided",
    "loop-pointer-stepped", "loop-end-sas", "loop-end-isp",
    "loop-indirect-copy", "loop-invariant-hoisted",
    "loop-unrolled", "share-words-saved", "share-gap-words",
    "push-words-dropped", "cycle-tail-call", "io-parked",
    "copy-coalesced", "const-param", "jda-functions", "jda-calls",
    "park-coalesced", "inline-once", "inline-small", "inline-hint",
    "inline-speed", "inline-funcs-dropped", "printf-split",
    "printf-engine-dropped", "string-tails", "string-words-saved",
    "tail-merged", "tail-words-saved", "factor-routines",
    "factor-calls", "factor-words-saved", "factor-steps",
    "noreturn-functions", "loop-end-guarded", "loop-word-stepped",
    "loop-end-pointer", "compare-skip-combined",
    "compare-normalize-dropped", "compare-operand-swapped",
    "operand-element-direct", "range-mul-two-step",
    "propagate-operand-constant", "propagate-load-io",
    "const-offset-folded", "cse-held-reused", "loop-body-entered",
    "loop-trade-taken", "negzero-static-own", "loop-invariant-load",
    "and-pair-folded", "byte-address-reused", "byte-reloaded",
    "round-dropped", "float-reload", "float-inline", "byte-reload-temp", "skip-jmp-next-deleted",
    "test-threaded", "add0-next-deleted", "copy-renamed",
    "range-sar-zero", "post-step-moved", "part-trimmed",
    "part-filled"
};
FnCounts *cP;
long total;
int r;

    for( r = 0; r < OPT_RULE_COUNT; r++ )
    {
        total = 0;
        for( cP = gCountsP; cP; cP = cP->nextP )
        {
            total += cP->counts[r];
        }
        fprintf(outP, "c1: -opt-counts: %s %ld\n", namesPP[r], total);
    }
}

// The list.

// Marks each instruction the word before it may skip, one after a skip, an
// instruction gen.c wrote as one (jsp __ldiv) or an __asm word.
// A call's data words are the call's, and labels move no word.
static void
markSkipped(Insn *codeP)
{
Insn *iP;
int prevSkips;

    prevSkips = 0;
    for( iP = codeP; iP; iP = iP->nextP )
    {
        if( iP->deleted || iP->commentP || !iP->opP )
        {
            continue;
        }
        if( iP->raw == 2 )
        {
            continue;
        }
        if( !iP->raw && (iP->opP[0] == '\0') )
        {
            continue;
        }
        iP->afterSkip = prevSkips;
        prevSkips = ( iP->raw || iP->isSkip || (iP->infoP->flags & OPF_SKIP) );
    }
}

// Returns the next entry that is not deleted or a comment, or NULL for none.
static Insn *
nextEntry(Insn *iP)
{
    for( iP = iP->nextP; iP && (iP->deleted || iP->commentP); iP = iP->nextP )
    {
    }
    return iP;
}

// The unreached blocks.

// Returns nonzero when nameP is one of the count names in namesPP.
static int
nameIn(const char *const *namesPP, int count, const char *nameP)
{
int i;

    for( i = 0; i < count; i++ )
    {
        if( strcmp(namesPP[i], nameP) == 0 )
        {
            return 1;
        }
    }
    return 0;
}

// Deletes the instructions of every block no edge reaches from an entry,
// keeping the labels so every name still assembles.
// Returns the number of instructions deleted.
static int
deleteUnreached(const Flow *flowP)
{
const char **namedPP;
const Block *bP;
Block **stackPP;
char *reachedP;
Insn *iP;
int named;
int namedCap;
int depth;
int deleted;
int keep;
int b;
int i;

    // A block whose label an operand holds as an address counts as
    // reached.
    // So does the block after a halt, since the console's continue runs it.
    // A function with an __asm statement is left as it is.
    // A KEEP instruction no path reaches goes with its block, since its
    // volatile access never happens.
    // A block left for it could end in a skip whose next word, in a block of
    // its own, was deleted.
    // Only the block of a trial's jmp to its sink stays, and it ends in that
    // jmp.
    for( b = 0; b < flowP->count; b++ )
    {
        if( flowP->blocksPP[b]->isAsm )
        {
            return 0;
        }
    }
    named = 0;
    namedCap = 16;
    namedPP = malloc((size_t)namedCap * sizeof(const char *));
    reachedP = calloc((size_t)flowP->count + 1, 1);
    stackPP = malloc(((size_t)flowP->count + 1) * sizeof(Block *));
    if( !namedPP || !reachedP || !stackPP )
    {
        diagFatal("out of memory");
    }
    for( iP = flowP->codeP; iP; iP = iP->nextP )
    {
        if( iP->deleted || !iP->opP || iP->raw || !iP->operandP || (iP->operandP->nameClass != NAME_LABEL) || (iP->operandP->kind == OPND_LABEL) )
        {
            continue;
        }
        if( named >= namedCap )
        {
            namedCap *= 2;
            namedPP = realloc(namedPP, (size_t)namedCap * sizeof(const char *));
            if( !namedPP )
            {
                diagFatal("out of memory");
            }
        }
        namedPP[named++] = iP->operandP->baseP;
    }
    depth = 0;
    for( b = 0; b < flowP->count; b++ )
    {
        bP = flowP->blocksPP[b];
        keep = bP->isEntry;
        for( iP = bP->firstP; iP && !keep && !iP->opP; iP = iP->nextP )
        {
            if( !iP->commentP && !iP->deleted && nameIn(namedPP, named, iP->labelP) )
            {
                keep = 1;
            }
        }
        if( (b > 0) && flowP->blocksPP[b - 1]->lastP->opP && (strcmp(flowP->blocksPP[b - 1]->lastP->opP, "hlt") == 0) )
        {
            keep = 1;
        }
        if( keep )
        {
            reachedP[b] = 1;
            stackPP[depth++] = flowP->blocksPP[b];
        }
    }
    while( depth > 0 )
    {
        bP = stackPP[--depth];
        for( i = 0; i < bP->succCount; i++ )
        {
            if( !reachedP[bP->succPP[i]->id] )
            {
                reachedP[bP->succPP[i]->id] = 1;
                stackPP[depth++] = bP->succPP[i];
            }
        }
    }
    deleted = 0;
    for( b = 0; b < flowP->count; b++ )
    {
        if( reachedP[b] )
        {
            continue;
        }
        bP = flowP->blocksPP[b];
        keep = 0;
        for( iP = bP->firstP; iP; iP = iP->nextP )
        {
            if( !iP->deleted && iP->opP && (iP->flags & INSN_SINK) )
            {
                keep = 1;
            }
            if( iP == bP->lastP )
            {
                break;
            }
        }
        if( keep )
        {
            continue;
        }
        for( iP = bP->firstP; iP; iP = iP->nextP )
        {
            if( !iP->deleted && !iP->commentP && iP->opP )
            {
                iP->deleted = 1;
                if( iP->opP[0] != '\0' )
                {
                    deleted++;
                }
            }
            if( iP == bP->lastP )
            {
                break;
            }
        }
    }
    free(namedPP);
    free(reachedP);
    free(stackPP);
    return deleted;
}

// The propagation.

// What the propagation does to one instruction.
typedef enum Action
{
    ACT_NONE,
    ACT_DELETE,                 // the instruction deleted
    ACT_REWRITE,                // its mnemonic and operand replaced
    ACT_NEVER,                  // a skip that never skips, deleted
    ACT_ALWAYS                  // one that always skips, deleted with
                                // the instruction it skips
} Action;

// Returns nonzero when the state before it decides the skip at site, and
// then sets *skipsP to whether it skips.
// A skip on the overflow flag is decided only with the flag known clear,
// since either way szo clears it, and only then does deleting it leave the
// flag as it was.
static int
skipDecided(DfFunc *dP, DfState *stP, int site, int *skipsP)
{
const char *opP;
unsigned long a;
unsigned long b;
int invert;
int cond;
int v;
int ac;

    opP = dP->sitesP[site].insnP->infoP->nameP;
    invert = ( strstr(opP, " i") != NULL );
    ac = dfFactsLoc(stP, DFL_AC);
    if( strncmp(opP, "sza sma", 7) == 0 )
    {
        // The combined skip tests AC +0 or its sign set.
        if( !dfFactsBits(dP, ac, &a) )
        {
            return 0;
        }
        cond = ( (a == 0) || ((a & WORD_SIGN) != 0) );
    }
    else if( (strncmp(opP, "sza", 3) == 0) || (strncmp(opP, "spa", 3) == 0) || (strncmp(opP, "sma", 3) == 0) )
    {
        if( !dfFactsBits(dP, ac, &a) )
        {
            return 0;
        }
        if( opP[1] == 'z' )
        {
            cond = ( a == 0 );
        }
        else if( opP[1] == 'p' )
        {
            cond = ( (a & WORD_SIGN) == 0 );
        }
        else
        {
            cond = ( (a & WORD_SIGN) != 0 );
        }
    }
    else if( strncmp(opP, "spi", 3) == 0 )
    {
        if( !dfFactsBits(dP, dfFactsLoc(stP, DFL_IO), &a) )
        {
            return 0;
        }
        cond = ( (a & WORD_SIGN) == 0 );
    }
    else if( strncmp(opP, "szo", 3) == 0 )
    {
        if( !dfFactsBits(dP, dfFactsLoc(stP, DFL_OV), &a) || (a != 0) )
        {
            return 0;
        }
        cond = 1;
    }
    else if( (strcmp(opP, "sad") == 0) || (strcmp(opP, "sas") == 0) )
    {
        v = dfFactsOperand(dP, stP, site);
        if( !v || !ac )
        {
            return 0;
        }
        if( v == ac )
        {
            cond = 1;
        }
        else if( dfFactsBits(dP, v, &a) && dfFactsBits(dP, ac, &b) )
        {
            // Two different patterns differ.
            // An address constant's number is not known, so only patterns
            // are known to differ.
            cond = 0;
        }
        else
        {
            return 0;
        }
        // sad skips when they differ, sas when they are the same.
        if( opP[2] == 'd' )
        {
            cond = !cond;
        }
        invert = 0;
    }
    else
    {
        return 0;
    }
    *skipsP = ( invert?!cond:cond );
    return 1;
}

// Returns nonzero when the instruction a skip at iP would pass over may be
// deleted with it, being one word with no label before it, no data words
// after it and no KEEP.
static int
skippedDeletable(Insn *iP)
{
Insn *jP;
Insn *kP;

    jP = nextEntry(iP);
    if( !jP || !jP->opP || jP->raw || (jP->opP[0] == '\0') || (jP->flags & (INSN_KEEP | INSN_TAIL)) || (jP->infoP->words != 1) )
    {
        return 0;
    }
    kP = nextEntry(jP);
    return ( !kP || !kP->opP || kP->raw || (kP->opP[0] != '\0') );
}

// Folds add, sub, and, ior or xor of the known bits b on AC's known value
// into the result's load, cla or law, where one serves and an add or a
// subtract does not overflow.
// Returns nonzero when it does.
static int
foldKnown(const char *opP, DfFunc *dP, int ac, unsigned long b, const char **opPP, char *argP, size_t size)
{
unsigned long a;
unsigned long r;
int ovf;

    if( !dfFactsBits(dP, ac, &a) )
    {
        return 0;
    }
    if( (opP[0] == 'a') && (opP[1] == 'd') )
    {
        if( !optAdd(a, b, &r, &ovf) || ovf )
        {
            return 0;
        }
    }
    else if( opP[0] == 's' )
    {
        if( !optSub(a, b, &r, &ovf) || ovf )
        {
            return 0;
        }
    }
    else if( !optLogic(opP, a, b, &r) )
    {
        return 0;
    }
    return irLoadForm(r, opPP, argP, size);
}

// Rewrites an operation whose operand is a word known to hold the bits b,
// AC's value not known, its operand made b's pool literal, so the constant
// rules see it and the word's store may die.
static Action
operandConst(Insn *iP, const char *opP, int word, int canDelete, unsigned long b, const char **opPP, char *argP, size_t size, OptRule *ruleP)
{
    if( !gOptOperandConst || !word )
    {
        return ACT_NONE;
    }
    b &= WORD_MASK;
    *ruleP = OPT_OPERAND_CONST;
    // Of +0, a subtract, an ior and an xor leave AC as it is and go, and an
    // and leaves +0.
    // An add of +0 is left to the range facts, which know whether AC may be
    // -0.
    if( (b == 0) && ((strcmp(opP, "sub") == 0) || (strcmp(opP, "ior") == 0) || (strcmp(opP, "xor") == 0)) )
    {
        return ( canDelete?ACT_DELETE:ACT_NONE );
    }
    if( (b == 0) && (strcmp(opP, "and") == 0) )
    {
        *opPP = "cla";
        argP[0] = '\0';
        return ACT_REWRITE;
    }
    *opPP = iP->infoP->nameP;
    snprintf(argP, size, "[0%06lo]", b);
    return ACT_REWRITE;
}

// Returns what to do with the instruction at site, from the state before
// it.
// Puts a rewrite's mnemonic in *opPP, its operand in argP, and the rule in
// *ruleP.
static Action
decide(DfFunc *dP, DfState *stP, int site, const char **opPP, char *argP, size_t size, OptRule *ruleP)
{
const DfSite *sP;
Insn *iP;
const Operand *oP;
const char *opP;
unsigned long a;
unsigned long b;
unsigned long r;
int canDelete;
int direct;
int word;
int skips;
int v;
int ac;
int io;

    sP = &dP->sitesP[site];
    iP = sP->insnP;
    if( iP->raw || (iP->flags & (INSN_KEEP | INSN_TAIL)) )
    {
        return ACT_NONE;
    }
    oP = iP->operandP;
    opP = iP->infoP->nameP;
    ac = dfFactsLoc(stP, DFL_AC);
    io = dfFactsLoc(stP, DFL_IO);
    canDelete = !iP->afterSkip;
    direct = ( oP && !oP->indirect );
    word = ( direct && (sP->memLoc >= 0) && !dP->locsP[sP->memLoc].noFact && ((oP->kind == OPND_FRAME) || (oP->kind == OPND_STATIC) || (oP->kind == OPND_RUNTIME)) );

    // The loads.
    if( (strcmp(opP, "lac") == 0) || (strcmp(opP, "law") == 0) || (strcmp(opP, "cla") == 0) || (strcmp(opP, "clc") == 0) )
    {
        if( opP[0] == 'l' )
        {
            v = ( direct?dfFactsOperand(dP, stP, site):0 );
        }
        else
        {
            v = dfFactsBitsVn(dP, ( (opP[2] == 'a')?0:WORD_MASK ));
        }
        if( v && (v == ac) && canDelete )
        {
            *ruleP = OPT_LOAD_DELETED;
            return ACT_DELETE;
        }
        if( (strcmp(opP, "lac") == 0) && word && dfFactsBits(dP, v, &a) && irLoadForm(a, opPP, argP, size) )
        {
            *ruleP = OPT_LOAD_CONSTANT;
            return ACT_REWRITE;
        }
        // A word IO holds, as after dio t, is loaded by lai, 5 us and no
        // memory reference, so the store may die.
        if( gOptLaiLoad && (strcmp(opP, "lac") == 0) && v && (v == io) )
        {
            *opPP = "lai";
            argP[0] = '\0';
            *ruleP = OPT_LOAD_IO;
            return ACT_REWRITE;
        }
        return ACT_NONE;
    }
    if( (strcmp(opP, "lio") == 0) || (strcmp(opP, "cli") == 0) )
    {
        v = ( (opP[1] == 'i')?(direct?dfFactsOperand(dP, stP, site):0):dfFactsBitsVn(dP, 0) );
        if( v && (v == io) && canDelete )
        {
            *ruleP = OPT_LOAD_DELETED;
            return ACT_DELETE;
        }
        if( (opP[1] == 'i') && word && dfFactsBits(dP, v, &a) && (a == 0) )
        {
            *opPP = "cli";
            argP[0] = '\0';
            *ruleP = OPT_LOAD_CONSTANT;
            return ACT_REWRITE;
        }
        return ACT_NONE;
    }
    // A copy of one register into the other, which holds its bits already,
    // is deleted here, while the dead code can still take what fed it.
    // An example is the IO parking's lai before a lia the group after it
    // wrote.
    // The peephole's deletion comes too late.
    if( gOptCopyDelete && ((strcmp(opP, "lia") == 0) || (strcmp(opP, "lai") == 0)) && !iP->argP )
    {
        if( ac && (ac == io) && canDelete )
        {
            *ruleP = OPT_COPY_DELETED;
            return ACT_DELETE;
        }
        return ACT_NONE;
    }

    // The stores.
    if( (strcmp(opP, "dac") == 0) || (strcmp(opP, "dio") == 0) || (strcmp(opP, "dzm") == 0) )
    {
        if( !word || !canDelete )
        {
            return ACT_NONE;
        }
        v = ( (opP[1] == 'a')?ac:((opP[1] == 'i')?io:dfFactsBitsVn(dP, 0)) );
        if( v == dfFactsLoc(stP, sP->memLoc) )
        {
            *ruleP = OPT_STORE_DELETED;
            return ACT_DELETE;
        }
        return ACT_NONE;
    }

    // AC's operations on known operands.
    if( (strcmp(opP, "add") == 0) || (strcmp(opP, "sub") == 0) || (strcmp(opP, "and") == 0) || (strcmp(opP, "ior") == 0) || (strcmp(opP, "xor") == 0) )
    {
        if( !direct || !(v = dfFactsOperand(dP, stP, site)) || !dfFactsBits(dP, v, &b) )
        {
            return ACT_NONE;
        }
        if( foldKnown(opP, dP, ac, b, opPP, argP, size) )
        {
            *ruleP = OPT_FOLDED;
            return ACT_REWRITE;
        }
        return operandConst(iP, opP, word, canDelete, b, opPP, argP, size, ruleP);
    }
    if( (strcmp(opP, "cma") == 0) || (strcmp(opP, "ral") == 0) || (strcmp(opP, "rar") == 0) || (strcmp(opP, "sal") == 0) || (strcmp(opP, "sar") == 0) )
    {
        if( !dfFactsBits(dP, ac, &a) )
        {
            return ACT_NONE;
        }
        if( opP[0] == 'c' )
        {
            r = ( (~a) & WORD_MASK );
        }
        else if( !oP || (oP->kind != OPND_SHIFT) || !optShift(opP, a, (int)oP->bits, &r) )
        {
            return ACT_NONE;
        }
        if( irLoadForm(r, opPP, argP, size) )
        {
            *ruleP = OPT_FOLDED;
            return ACT_REWRITE;
        }
        return ACT_NONE;
    }

    // The skips.
    if( (iP->infoP->flags & OPF_SKIP) && iP->isSkip && canDelete && skipDecided(dP, stP, site, &skips) )
    {
        if( !skips )
        {
            *ruleP = OPT_SKIP_NEVER;
            return ACT_NEVER;
        }
        if( skippedDeletable(iP) )
        {
            *ruleP = OPT_SKIP_ALWAYS;
            return ACT_ALWAYS;
        }
    }
    // A product or a compare with a word known constant.
    if( word && ((strcmp(opP, "mul") == 0) || (strcmp(opP, "sad") == 0) || (strcmp(opP, "sas") == 0)) && (v = dfFactsOperand(dP, stP, site)) && dfFactsBits(dP, v, &b) )
    {
        return operandConst(iP, opP, word, canDelete, b, opPP, argP, size, ruleP);
    }
    return ACT_NONE;
}

// Runs one round of the propagation over the function's reached blocks.
// Returns the number of instructions changed.
static int
propagate(DfFunc *dP)
{
const Flow *flowP;
const Block *bP;
DfState *stP;
Insn *iP;
const char *opP;
char arg[32];
OptRule rule;
Action action;
int changed;
int b;
int s;

    flowP = dP->flowP;
    changed = 0;
    for( b = 0; b < flowP->count; b++ )
    {
        bP = flowP->blocksPP[b];
        if( bP->isAsm || !(stP = dfFactsEnter(dP, bP)) )
        {
            continue;
        }
        for( s = dP->blockSiteP[b]; s < dP->blockSiteP[b + 1]; s++ )
        {
            iP = dP->sitesP[s].insnP;
            action = ACT_NONE;
            rule = OPT_LOAD_DELETED;
            if( !iP->deleted )
            {
                action = decide(dP, stP, s, &opP, arg, sizeof(arg), &rule);
            }
            // The state follows the instruction as it was, since each
            // rewrite computes the same.
            dfFactsStep(dP, stP, s);
            switch( action )
            {
            case ACT_NONE:
                continue;
            case ACT_DELETE:
            case ACT_NEVER:
                iP->deleted = 1;
                break;
            case ACT_REWRITE:
                emitSetInsn(iP, opP, ( arg[0]?treeStrdup(arg):NULL ));
                break;
            case ACT_ALWAYS:
                iP->deleted = 1;
                nextEntry(iP)->deleted = 1;
                break;
            }
            gFnCounts[rule]++;
            changed++;
        }
        dfFactsLeave(stP);
    }
    return changed;
}

// The dead code.

// Clears location l in the set.
static void
setDrop(DfWord *sP, int l)
{
    sP[l / DF_WORD_BITS] &= ~( (DfWord)1 << (l % DF_WORD_BITS) );
}

// Returns nonzero when location l is in the set.
static int
setHas(const DfWord *sP, int l)
{
    return ( (sP[l / DF_WORD_BITS] >> (l % DF_WORD_BITS)) & 1 );
}

// Returns nonzero when the instruction at sP does nothing but write AC, IO,
// the overflow flag or the one word its operand names directly, so it may go
// when none of them is live after it.
// A flag clear counts only when clears is set.
static int
deadCandidate(const DfFunc *dP, const DfSite *sP, int clears)
{
const Insn *iP;
const OpInfo *infoP;
const Operand *oP;

    iP = sP->insnP;
    infoP = iP->infoP;
    oP = iP->operandP;
    // Not a call, an IOT, a jump, a skip, an __asm line or a data word.
    // No store through a pointer, nor to a word no fact may name, such as a
    // volatile, shared or KEEP-named word, or one at a number.
    // Nothing that writes nothing, such as nop, nothing a skip may pass
    // over, and no KEEP.
    if( iP->deleted || iP->raw || !infoP || !iP->opP || (iP->opP[0] == '\0') || iP->afterSkip || iP->isSkip || (iP->flags & (INSN_KEEP | INSN_TAIL)) )
    {
        return 0;
    }
    // In the rounds a clear after a sum that may overflow is dead wherever a
    // later clear kills the flag, such as a counter's step after it in a
    // loop.
    // Deleting it would leave that later clear the one the range facts
    // cannot drop, in the step the induction variables must recognize.
    // So the rounds leave the clears to the range facts, and one sweep at
    // the end takes those still dead.
    if( !clears && (strcmp(infoP->nameP, "szo i spa sma") == 0) )
    {
        return 0;
    }
    if( (infoP->flags & (OPF_SKIP | OPF_JUMP | OPF_CALL | OPF_IOT)) || ((infoP->reads | infoP->writes) & LOC_ALL) || (infoP->writes == 0) || (infoP->words != 1) )
    {
        return 0;
    }
    if( oP && (oP->kind == OPND_OPAQUE) )
    {
        return 0;
    }
    if( (infoP->writes & LOC_MEM) && (!oP || oP->indirect || (sP->memLoc < 0) || dP->locsP[sP->memLoc].noFact) )
    {
        return 0;
    }
    return 1;
}

// Judges a word of the function's frame whose address is taken by its
// direct loads alone, so a read through a pointer, a call's read and the
// function's exit do not keep a store to it.
// This is a control.
static void
ignoreEscapes(DfFunc *dP)
{
int l;
int s;

    for( l = DFL_WORDS; l < dP->locCount; l++ )
    {
        if( (dP->locsP[l].cls != DFC_OWN) || !dP->locsP[l].escaped )
        {
            continue;
        }
        setDrop(dP->exitLiveP, l);
        for( s = 0; s < dP->siteCount; s++ )
        {
            if( dP->sitesP[s].memLoc != l )
            {
                setDrop(dP->sitesP[s].readsP, l);
            }
        }
    }
}

// Marks changed each run whose value one round of the dead code deleted,
// that is, whose last write of AC it deleted (INSN_DYING).
static void
runsDying(void)
{
const GenRun *gP;
const Insn *iP;
int lost;

    // The first copy of (-p) - (-p), its value unused, may keep the dac of
    // its first operand, a store no rule may delete.
    // What is left then has two sites or more and loads all its expression
    // names, so the common subexpressions would store the -p in AC after it
    // as the difference.
    // A write of AC left later in the run gives the value again, so what was
    // deleted before that write is no part of it.
    for( gP = genRuns(); gP; gP = gP->nextP )
    {
        lost = 0;
        for( iP = gP->beforeP->nextP; iP; iP = iP->nextP )
        {
            if( iP->flags & INSN_DYING )
            {
                lost = 1;
            }
            else if( !iP->deleted && (iP->raw || (iP->infoP && (iP->infoP->writes & (LOC_AC | LOC_ALL)))) )
            {
                lost = 0;
            }
            if( iP == gP->lastP )
            {
                break;
            }
        }
        if( lost )
        {
            genRunChanged(gP);
        }
    }
}

// Runs one round of the dead code, each block walked back from what is live
// at its end.
// An instruction none of whose writes is live is deleted and left out of
// the walk, so what fed it in the block may go in the same walk.
// clears is as for deadCandidate.
// Returns the number of instructions deleted.
static int
deleteDead(DfFunc *dP, int clears)
{
const Flow *flowP;
const DfSite *sP;
DfWord *liveP;
DfWord live;
int ignoreOv;
int deleted;
int dying;
int words;
int dead;
int b;
int s;
int w;

    flowP = dP->flowP;
    words = dP->words;
    liveP = malloc((size_t)words * sizeof(DfWord));
    if( !liveP )
    {
        diagFatal("out of memory");
    }
    // The live sets at the blocks' ends were taken before any deletion,
    // which only takes reads away, so they can only be larger than the true
    // sets, a store kept, never one wrongly deleted.
    deleted = 0;
    dying = 0;
    for( b = 0; b < flowP->count; b++ )
    {
        if( flowP->blocksPP[b]->isAsm )
        {
            continue;
        }
        memcpy(liveP, dP->liveP->outPP[b], (size_t)words * sizeof(DfWord));
        for( s = dP->blockSiteP[b + 1] - 1; s >= dP->blockSiteP[b]; s-- )
        {
            sP = &dP->sitesP[s];
            if( !sP->insnP->raw && (strcmp(sP->insnP->opP, "hlt") == 0) )
            {
                // A halt reads everything, since the operator reads the
                // registers and the console's continue runs what follows.
                memset(liveP, 0xff, (size_t)words * sizeof(DfWord));
            }
            if( deadCandidate(dP, sP, clears) )
            {
                // An add's or a subtract's possible write of the flag
                // does not keep it.
                ignoreOv = ( (strcmp(sP->insnP->opP, "add") == 0) || (strcmp(sP->insnP->opP, "sub") == 0) );
                dead = 1;
                for( w = 0; w < words; w++ )
                {
                    live = ( sP->mayP[w] & liveP[w] );
                    if( ignoreOv && (w == (DFL_OV / DF_WORD_BITS)) )
                    {
                        live &= ~( (DfWord)1 << (DFL_OV % DF_WORD_BITS) );
                    }
                    if( live )
                    {
                        dead = 0;
                    }
                }
                if( dead )
                {
                    sP->insnP->deleted = 1;
                    if( setHas(sP->mayP, DFL_AC) )
                    {
                        sP->insnP->flags |= INSN_DYING;
                        dying++;
                    }
                    deleted++;
                    continue;
                }
            }
            for( w = 0; w < words; w++ )
            {
                liveP[w] = ( (liveP[w] & ~sP->mustP[w]) | sP->readsP[w] );
            }
        }
    }
    free(liveP);
    if( dying > 0 )
    {
        if( !gOptCseDeadRuns )
        {
            runsDying();
        }
        for( s = 0; s < dP->siteCount; s++ )
        {
            dP->sitesP[s].insnP->flags &= ~INSN_DYING;
        }
    }
    return deleted;
}

// The IO parking.
// A value stored to an automatic or a temporary and read back only by loads
// later in its block, with nothing between touching IO, is kept in IO, the
// store made lia and each load lai, 5 us saved at each, and the word, when
// no other value uses it, is left to share its slot.

// Returns nonzero when the instruction at sP is a plain direct one of
// mnemonic opP naming location l, with no KEEP, no skip before it, and not
// an __asm line.
static int
plainOn(const DfFunc *dP, const DfSite *sP, const char *opP, int l)
{
const Insn *iP;

    iP = sP->insnP;
    if( iP->deleted || iP->raw || !iP->infoP || !iP->opP || (strcmp(iP->opP, opP) != 0) )
    {
        return 0;
    }
    if( iP->afterSkip || iP->isSkip || (iP->flags & (INSN_KEEP | INSN_TAIL)) )
    {
        return 0;
    }
    if( !iP->operandP || iP->operandP->indirect || (iP->operandP->kind == OPND_OPAQUE) )
    {
        return 0;
    }
    return ( sP->memLoc == l ) && ( dfLocOf(dP, iP->operandP) == l );
}

// Puts the frame words live after site (dfFrameLiveness) into liveP.
static void
fliveAfter(const DfFunc *dP, int site, DfWord *liveP)
{
const DfSite *sP;
int s;
int w;

    sP = &dP->sitesP[site];
    memcpy(liveP, dP->fliveP->outPP[sP->blockP->id], (size_t)dP->words * sizeof(DfWord));
    for( s = dP->blockSiteP[sP->blockP->id + 1] - 1; s > site; s-- )
    {
        for( w = 0; w < dP->words; w++ )
        {
            liveP[w] = ( (liveP[w] & ~dP->sitesP[s].fmustP[w]) | dP->sitesP[s].freadsP[w] );
        }
    }
}

// Returns nonzero for a word the parking may take, an automatic or a
// temporary of the function's frame that no pointer, device, break or KEEP
// may reach.
static int
parkable(const DfLoc *lP)
{
    return ( (lP->cls == DFC_OWN) && ((lP->part == 'a') || (lP->part == 't')) && !lP->escaped && !lP->fescaped && !lP->noFact && !lP->keepNamed && !lP->isVolatile && !lP->shared );
}

// Returns nonzero when the value of t, location l, stored at site s and read
// last by its one load at site load, is copied by the next instruction, a
// plain dac, into a parameter b of another function.
// No site from the store to the load may read, write or hold b live.
static int
parkCopies(DfFunc *dP, int s, int load, int last, int l, DfWord *liveP)
{
const DfSite *cP;
const DfLoc *lP;
char firstName[32];
int w;
int k;

    // Such a copy lac t / dac b is one coalescing may take once the bank's
    // frames are placed (frames.c's coalesceBank), since t and b then meet
    // nowhere in this function, and t meets another function's word only
    // here, as t is live across no call.
    // It is never a function's first parameter, whose store a jda takes.
    // liveP is a scratch set.
    if( load + 1 >= last )
    {
        return 0;
    }
    cP = &dP->sitesP[load + 1];
    w = cP->memLoc;
    if( (w < DFL_WORDS) || (w == l) || !plainOn(dP, cP, "dac", w) )
    {
        return 0;
    }
    lP = &dP->locsP[w];
    if( (lP->cls != DFC_FRAME) || (lP->part != 'p') || lP->escaped || lP->fescaped || lP->noFact || lP->keepNamed || lP->isVolatile || lP->shared )
    {
        // A word of this function's frame may be read only into IO after
        // the copy, which the rounds after the parking then delete with its
        // load and store, so parked, the copy may cost nothing.
        return 0;
    }
    // F<n>p1, and the parameter's C name after it.
    snprintf(firstName, sizeof(firstName), "F%dp1", lP->fn);
    if( lP->baseP && (lP->offset == 0) && (strncmp(lP->baseP, firstName, strlen(firstName)) == 0)
        && layoutNameTail(lP->baseP + strlen(firstName)) )
    {
        // A first parameter's store is a jda's (gen.c's genJdaEntries), the
        // lai / dac F<n>p1 / jsp made lai / jda.
        // A copy coalesced onto the word may hold its slot where it cannot
        // move to the entry.
        return 0;
    }
    for( k = s; k < load; k++ )
    {
        fliveAfter(dP, k, liveP);
        if( setHas(liveP, w) )
        {
            return 0;
        }
        if( (k > s) && (setHas(dP->sitesP[k].readsP, w) || setHas(dP->sitesP[k].mayP, w)) )
        {
            return 0;
        }
    }
    return 1;
}

// Parks one value in IO, the store dac t made lia and each lac t after it in
// its block that reads its value made lai, 5 us saved at each.
// Returns nonzero when one was parked.
static int
parkOne(DfFunc *dP, int late, const FuncInfo *fnP, int *mergedP)
{
const DfSite *sP;
const DfSite *tP;
const Insn *iP;
DfWord *liveP;
DfWord *scratchP;
int loads[64];
int defer;
int count;
int last;
int b;
int s;
int t;
int l;
int k;

    // IO must be dead after the store, with nothing from the store to the
    // last load writing or reading IO, naming t otherwise, or being a call,
    // an IOT, a skip, an __asm line or an opaque operand.
    // One value is parked a call, since the liveness is stale once IO holds
    // one.
    liveP = malloc((size_t)dP->words * sizeof(DfWord));
    scratchP = malloc((size_t)dP->words * sizeof(DfWord));
    if( !liveP || !scratchP )
    {
        diagFatal("out of memory");
    }
    // A value read by one load and copied by it into a frame word
    // (parkCopies) is left to coalescing instead, its dac and lac marked
    // INSN_PARK, when the frames will be shared and coalesced.
    // A coalesced copy deletes the dac b, a word and 10 us, against the
    // parking's 10 us and no word.
    // Under late (optParkLate) only the marked stores are looked at, each
    // parked unless coalescing merged t, whose slot then holds the copy's
    // value.
    // fnP is then the function, and *mergedP counts those left.
    defer = ( !late && gOptParkCoalesce && gFramesShare && gFramesCoalesce );
    for( b = 0; b < dP->flowP->count; b++ )
    {
        if( dP->flowP->blocksPP[b]->isAsm )
        {
            continue;
        }
        last = dP->blockSiteP[b + 1];
        for( s = dP->blockSiteP[b]; s < last; s++ )
        {
            sP = &dP->sitesP[s];
            l = sP->memLoc;
            if( ((sP->insnP->flags & INSN_PARK) != 0) != (late != 0) )
            {
                // Left to coalescing already, or not left at all.
                continue;
            }
            if( late )
            {
                // Looked at once, whatever it gives.
                sP->insnP->flags &= ~INSN_PARK;
                if( (l >= DFL_WORDS) && dP->locsP[l].baseP && framesMerged(fnP, dP->locsP[l].baseP) && !gOptParkLateMerged )
                {
                    (*mergedP)++;
                    continue;
                }
            }
            if( (l < DFL_WORDS) || !parkable(&dP->locsP[l]) || !plainOn(dP, sP, "dac", l) )
            {
                continue;
            }
            dfLiveAfter(dP, s, liveP);
            if( setHas(liveP, DFL_IO) )
            {
                continue;
            }
            count = 0;
            for( t = s + 1; t < last; t++ )
            {
                tP = &dP->sitesP[t];
                iP = tP->insnP;
                if( plainOn(dP, tP, "lac", l) )
                {
                    if( count >= (int)(sizeof(loads) / sizeof(loads[0])) )
                    {
                        break;
                    }
                    loads[count++] = t;
                    continue;
                }
                if( setHas(tP->readsP, l) || setHas(tP->mayP, l) )
                {
                    break;
                }
                if( (setHas(tP->readsP, DFL_IO) || setHas(tP->mayP, DFL_IO)) && !gOptParkOverIo )
                {
                    break;
                }
                if( iP->raw || !iP->infoP || iP->isSkip || iP->afterSkip || (iP->flags & INSN_TAIL) )
                {
                    break;
                }
                if( (iP->infoP->flags & (OPF_SKIP | OPF_JUMP | OPF_CALL | OPF_IOT)) || ((iP->infoP->reads | iP->infoP->writes) & LOC_ALL) )
                {
                    break;
                }
                if( iP->operandP && (iP->operandP->kind == OPND_OPAQUE) )
                {
                    break;
                }
            }
            if( count == 0 )
            {
                continue;
            }
            // The value must die at its last load, nothing past the range
            // reading the store's value from the word.
            // The frame liveness says so where the liveness cannot, since a
            // call of the function itself reads its parameters, not every
            // word of its frame.
            fliveAfter(dP, loads[count - 1], liveP);
            if( setHas(liveP, l) )
            {
                continue;
            }
            if( defer && (count == 1) && parkCopies(dP, s, loads[0], last, l, scratchP) )
            {
                sP->insnP->flags |= INSN_PARK;
                dP->sitesP[loads[0]].insnP->flags |= INSN_PARK;
                continue;
            }
            emitSetInsn(sP->insnP, "lia", NULL);
            for( k = 0; k < count; k++ )
            {
                emitSetInsn(dP->sitesP[loads[k]].insnP, "lai", NULL);
            }
            free(liveP);
            free(scratchP);
            return 1;
        }
    }
    free(liveP);
    free(scratchP);
    return 0;
}

// Returns nonzero for a run-time routine that never touches IO, each known
// by its name or its break-level copy's.
// These are the recursion stack's routines (stack.am1) and the block copy
// and clear (block.am1).
static int
ioFreeRoutine(const char *nameP)
{
static const char *const namesPP[] = { "__push", "__pop", "__popx", "__mcpy", "__mclr", NULL };
int k;

    for( k = 0; namesPP[k]; k++ )
    {
        if( (strcmp(nameP, namesPP[k]) == 0)
            || ((strncmp(nameP, "__B", 3) == 0) && (strcmp(nameP + 3, namesPP[k] + 2) == 0)) )
        {
            return 1;
        }
    }
    return 0;
}

// Returns nonzero for a call, a tail call's jmp included, whose routine reads
// nothing in IO, where the liveness takes every call to read both registers.
int
optCallReadsNoIo(const Insn *iP)
{
const Operand *oP;

    // A direct call of a C function reads neither register, since its
    // arguments are in its frame's words.
    // Any other routine's call and a call through a pointer still read IO.
    oP = iP->operandP;
    if( iP->raw || !iP->infoP || !oP || !oP->baseP || oP->indirect || (iP->infoP->flags & OPF_INDIRECT) )
    {
        return 0;
    }
    if( !(iP->infoP->flags & OPF_CALL) && !(iP->flags & INSN_TAIL) )
    {
        return 0;
    }
    return ( (oP->kind == OPND_ENTRY) || ((oP->kind == OPND_ROUTINE) && ioFreeRoutine(oP->baseP)) );
}

// Takes IO's liveness as the parking needs it, sharper than the liveness's
// rule that every call reads both registers.
static void
parkIoLiveness(DfFunc *dP)
{
int s;

    // A function whose result is in AC alone leaves IO dead where it
    // returns, as the common subexpressions take it.
    if( genResultInAc() )
    {
        setDrop(dP->exitLiveP, DFL_IO);
    }
    for( s = 0; s < dP->siteCount; s++ )
    {
        if( optCallReadsNoIo(dP->sitesP[s].insnP) )
        {
            setDrop(dP->sitesP[s].readsP, DFL_IO);
        }
    }
    dfLiveness(dP);
}

// Parks every value the rule finds, the list's graph and liveness built
// again after each.
// Returns the number of values parked.
static int
ioPark(const char *nameP, int fn, Insn *codeP)
{
const Flow *flowP;
DfFunc *dP;
int parked;
int found;

    parked = 0;
    do
    {
        flowP = irBuildFlow(nameP, fn, codeP);
        markSkipped(codeP);
        dP = dfBuild(flowP);
        parkIoLiveness(dP);
        dfFrameLiveness(dP);
        found = parkOne(dP, 0, NULL, NULL);
        dfFree(dP);
        parked += found;
    } while( found && (parked < OPT_PARK_MAX) );
    return parked;
}

// Returns nonzero when the list holds a store the IO parking left to
// coalescing.
int
optParkMarked(const Insn *codeP)
{
const Insn *iP;

    for( iP = codeP; iP; iP = iP->nextP )
    {
        if( !iP->deleted && (iP->flags & INSN_PARK) )
        {
            return 1;
        }
    }
    return 0;
}

// Runs the IO parking's late pass, once the bank's frames are placed and
// their copies coalesced (gen.c's genParkLate).
// Returns the number of values parked.
int
optParkLate(const char *nameP, int fn, Insn *codeP, const FuncInfo *fnP)
{
const Flow *flowP;
DfFunc *dP;
Insn *iP;
int parked;
int merged;
int found;

    // Each value the parking left to coalescing whose word coalescing did
    // not merge is parked as it would have been, on the code as it will be
    // written, the rule's every test made again on it, so a value
    // coalescing could not take costs no more than with coalescing off.
    // The marks are cleared.
    parked = 0;
    merged = 0;
    while( optParkMarked(codeP) && (parked < OPT_PARK_MAX) )
    {
        flowP = irBuildFlow(nameP, fn, codeP);
        markSkipped(codeP);
        dP = dfBuild(flowP);
        parkIoLiveness(dP);
        dfFrameLiveness(dP);
        found = parkOne(dP, 1, fnP, &merged);
        dfFree(dP);
        parked += found;
        if( !found )
        {
            break;
        }
    }
    for( iP = codeP; iP; iP = iP->nextP )
    {
        iP->flags &= ~INSN_PARK;
    }
    optCountsAdd(nameP, OPT_IO_PARKED, (long)parked);
    optCountsAdd(nameP, OPT_PARK_COALESCED, (long)merged);
    return parked;
}

// The add's operands swapped.

// Returns nonzero when an unsigned group (loops.c) names iP apart from its
// run of instructions, as B's operation, the lio naming A or the compare's
// parts.
static int
groupNamesApart(const Insn *codeP, const Insn *iP)
{
const UnsGroup *uP;
const Insn *gP;
int k;

    for( gP = codeP; gP; gP = gP->nextP )
    {
        uP = gP->unsP;
        if( !uP )
        {
            continue;
        }
        if( (iP == uP->bInsnP) || (iP == uP->aInsnP) )
        {
            return 1;
        }
        for( k = 0; k < (int)(sizeof(uP->partsPP) / sizeof(uP->partsPP[0])); k++ )
        {
            if( iP == uP->partsPP[k] )
            {
                return 1;
            }
        }
    }
    return 0;
}

// Returns nonzero when an unsigned group (loops.c) names iP, an instruction
// from its first to its last entry or one it names apart (groupNamesApart).
// The short forms read the code by those records, so no instruction of
// one is rewritten here.
static int
groupNames(const Insn *codeP, const Insn *iP)
{
const UnsGroup *uP;
const Insn *gP;
const Insn *xP;

    if( groupNamesApart(codeP, iP) )
    {
        return 1;
    }
    for( gP = codeP; gP; gP = gP->nextP )
    {
        uP = gP->unsP;
        if( !uP )
        {
            continue;
        }
        for( xP = uP->firstP; xP; xP = xP->nextP )
        {
            if( xP == iP )
            {
                return 1;
            }
            if( xP == uP->lastP )
            {
                break;
            }
        }
    }
    return 0;
}

// Rewrites a value stored only to be added to a load,
// `dac a; lac b; add a`, the three one after another in a block, as add b.
// That is a store and a load fewer, 2 words and 20 us.
// Returns the number of adds rewritten.
static int
addSwap(DfFunc *dP, const Insn *codeP)
{
const DfSite *sP;
const DfSite *tP;
const DfSite *aP;
const Insn *iP;
DfWord *liveP;
int swapped;
int last;
int b;
int s;
int l;

    // The add is the machine's ones' complement sum, the same with its
    // operands either way round, the overflow flag included (optAdd), so AC
    // and the flag after it are unchanged.
    // a is an automatic or a temporary of the function's frame that nothing
    // else reaches (parkable), dead after the add by the frame liveness.
    // That liveness takes the recursion stack's push and pop as the
    // identity, gDfFliveStackThrough, so a word a push saves is not live for
    // that alone.
    // b is a plain direct load of another word.
    // None of the three has a KEEP or a skip before it, and no unsigned group
    // names any of them.
    // Then no word is left that a reads, and the frames give it none.
    // Under the control, gOptAddSwapLive, a's liveness is not asked, so a
    // value read again later is lost.
    liveP = malloc((size_t)dP->words * sizeof(DfWord));
    if( !liveP )
    {
        diagFatal("out of memory");
    }
    swapped = 0;
    for( b = 0; b < dP->flowP->count; b++ )
    {
        if( dP->flowP->blocksPP[b]->isAsm )
        {
            continue;
        }
        last = dP->blockSiteP[b + 1];
        for( s = dP->blockSiteP[b]; (s + 2) < last; s++ )
        {
            sP = &dP->sitesP[s];
            tP = &dP->sitesP[s + 1];
            aP = &dP->sitesP[s + 2];
            l = sP->memLoc;
            if( (l < DFL_WORDS) || !parkable(&dP->locsP[l]) || !plainOn(dP, sP, "dac", l) || !plainOn(dP, aP, "add", l) )
            {
                continue;
            }
            if( (sP->insnP->flags | aP->insnP->flags) & INSN_PARK )
            {
                continue;
            }
            iP = tP->insnP;
            if( iP->deleted || iP->raw || !iP->infoP || !iP->opP || (strcmp(iP->opP, "lac") != 0) || !iP->argP )
            {
                continue;
            }
            if( iP->afterSkip || iP->isSkip || (iP->flags & (INSN_KEEP | INSN_TAIL | INSN_PARK)) )
            {
                continue;
            }
            if( !iP->operandP || iP->operandP->indirect || (iP->operandP->kind == OPND_OPAQUE) )
            {
                continue;
            }
            if( (tP->memLoc == l) || setHas(tP->readsP, l) || setHas(tP->mayP, l) )
            {
                continue;
            }
            if( !gOptAddSwapLive )
            {
                fliveAfter(dP, s + 2, liveP);
                if( setHas(liveP, l) )
                {
                    continue;
                }
            }
            if( groupNames(codeP, sP->insnP) || groupNames(codeP, iP) || groupNames(codeP, aP->insnP) )
            {
                continue;
            }
            emitSetInsn(aP->insnP, "add", iP->argP);
            sP->insnP->deleted = 1;
            tP->insnP->deleted = 1;
            swapped++;
            // The three are spent.
            // The next may start after the add.
            s += 2;
        }
    }
    free(liveP);
    return swapped;
}

// The store of 0, x = 0 as dzm x.

// Returns nonzero when iP is a word the zero rewrite may take or delete.
// It must be an instruction of opcode opP with no skip before it and none
// itself, no KEEP, TAIL or PARK, not an __asm line and not named by an
// unsigned group.
static int
zeroPlain(const Insn *codeP, const Insn *iP, const char *opP)
{
    if( iP->deleted || iP->raw || !iP->infoP || !iP->opP || (strcmp(iP->opP, opP) != 0) )
    {
        return 0;
    }
    if( iP->afterSkip || iP->isSkip || (iP->flags & (INSN_KEEP | INSN_TAIL | INSN_PARK)) )
    {
        return 0;
    }
    return !groupNames(codeP, iP);
}

// Rewrites a zero stored where AC is not read after it, cla then one or
// more dac one after another in a block, AC dead after the last.
// Each dac becomes a dzm and the cla is deleted, a word and 5 us fewer.
// Returns the number of cla deleted.
static int
zeroDzm(DfFunc *dP, const Insn *codeP)
{
const Flow *flowP;
DfWord *liveP;
char *acAfterP;
int rewritten;
int last;
int b;
int s;
int t;
int k;
int w;

    // dzm stores +0, as cla's AC did, through the same operand, direct or
    // not.
    // Neither touches IO or the overflow flag.
    // It runs only in the last rounds, with clears set, since the loop
    // passes read a counter's start from its cla (loops.c).
    // Under the control, gOptDzmLive, AC's liveness is not asked, so a zero
    // read again from AC is lost.
    flowP = dP->flowP;
    liveP = malloc((size_t)dP->words * sizeof(DfWord));
    acAfterP = malloc((size_t)dP->siteCount + 1);
    if( !liveP || !acAfterP )
    {
        diagFatal("out of memory");
    }
    rewritten = 0;
    for( b = 0; b < flowP->count; b++ )
    {
        if( flowP->blocksPP[b]->isAsm )
        {
            continue;
        }
        last = dP->blockSiteP[b + 1];
        memcpy(liveP, dP->liveP->outPP[b], (size_t)dP->words * sizeof(DfWord));
        for( s = last - 1; s >= dP->blockSiteP[b]; s-- )
        {
            if( !dP->sitesP[s].insnP->raw && (strcmp(dP->sitesP[s].insnP->opP, "hlt") == 0) )
            {
                // A halt reads AC, as in the dead code.
                memset(liveP, 0xff, (size_t)dP->words * sizeof(DfWord));
            }
            acAfterP[s] = (char)setHas(liveP, DFL_AC);
            for( w = 0; w < dP->words; w++ )
            {
                liveP[w] = ( (liveP[w] & ~dP->sitesP[s].mustP[w]) | dP->sitesP[s].readsP[w] );
            }
        }
        for( s = dP->blockSiteP[b]; s < last; s++ )
        {
            if( !zeroPlain(codeP, dP->sitesP[s].insnP, "cla") || dP->sitesP[s].insnP->argP )
            {
                continue;
            }
            for( t = s + 1; (t < last) && zeroPlain(codeP, dP->sitesP[t].insnP, "dac"); t++ )
            {
            }
            if( (t == s + 1) || (!gOptDzmLive && acAfterP[t - 1]) )
            {
                continue;
            }
            dP->sitesP[s].insnP->deleted = 1;
            for( k = s + 1; k < t; k++ )
            {
                emitSetInsn(dP->sitesP[k].insnP, "dzm", dP->sitesP[k].insnP->argP);
            }
            rewritten++;
            // The next cla may be at t.
            s = t - 1;
        }
    }
    free(acAfterP);
    free(liveP);
    return rewritten;
}

// The small folds.

// Returns nonzero when iP is a word the small folds may take, an instruction
// with no skip before it and none itself, no KEEP, TAIL or PARK, and not an
// __asm line.
// Notes:
// - The caller asks groupNamesApart last, once the pair's opcodes match,
//   since it walks the entire list.
//   Asking it of every pair makes a large function's compile at -O several
//   times as long.
static int
smallPlain(const Insn *iP)
{
    if( iP->deleted || iP->raw || !iP->infoP || !iP->opP || (iP->opP[0] == '\0') )
    {
        return 0;
    }
    return !( iP->afterSkip || iP->isSkip || (iP->flags & (INSN_KEEP | INSN_TAIL | INSN_PARK)) );
}

// Returns nonzero when neither of a matched pair is one an unsigned group
// names apart.
static int
pairFree(const Insn *codeP, const Insn *iP, const Insn *jP)
{
    // Inside a group's run either may go, since each fold leaves AC as it
    // was, which is all a short form needs of the instructions it replaces
    // (loops.c's unsIntact).
    // A group whose first instruction a fold deleted keeps its code
    // (unsAnchor).
    return ( !groupNamesApart(codeP, iP) && !groupNamesApart(codeP, jP) );
}

// Puts the bits of iP's operand in *bitsP when it is a direct pool literal.
// Returns zero when it is not.
static int
poolBits(const Insn *iP, unsigned long *bitsP)
{
const Operand *oP;

    oP = iP->operandP;
    if( !oP || oP->indirect || (oP->kind != OPND_CONST) )
    {
        return 0;
    }
    *bitsP = ( oP->bits & WORD_MASK );
    return 1;
}

// Folds lac [k] and an and, ior or xor of a pool literal [m] into one load
// of the result, cla or law where one serves.
// It also folds an add or a subtract of one that does not overflow, the
// flag left as it was.
// Returns nonzero when folded.
static int
constPair(const Insn *codeP, Insn *iP, Insn *jP)
{
const char *opP;
const char *formP;
char form[32];
unsigned long a;
unsigned long b;
unsigned long r;
int ovf;

    if( !smallPlain(iP) || !smallPlain(jP) || (strcmp(iP->opP, "lac") != 0) || !poolBits(iP, &a) || !poolBits(jP, &b) )
    {
        return 0;
    }
    opP = jP->infoP->nameP;
    if( strcmp(opP, "add") == 0 )
    {
        if( !optAdd(a, b, &r, &ovf) || ovf )
        {
            return 0;
        }
    }
    else if( strcmp(opP, "sub") == 0 )
    {
        if( !optSub(a, b, &r, &ovf) || ovf )
        {
            return 0;
        }
    }
    else if( (strcmp(opP, "and") != 0) && (strcmp(opP, "ior") != 0) && (strcmp(opP, "xor") != 0) )
    {
        return 0;
    }
    else if( !optLogic(opP, a, b, &r) )
    {
        return 0;
    }
    if( !pairFree(codeP, iP, jP) )
    {
        return 0;
    }
    if( irLoadForm(r, &formP, form, sizeof(form)) )
    {
        emitSetInsn(iP, formP, ( form[0]?treeStrdup(form):NULL ));
    }
    else
    {
        snprintf(form, sizeof(form), "[0%06lo]", (r & WORD_MASK));
        emitSetInsn(iP, "lac", treeStrdup(form));
    }
    jP->deleted = 1;
    return 1;
}

// Folds `and [a]; and [b]`, both pool literals, into one and of a & b, or
// cla where a & b is 0.
// With jP NULL, it makes an and [0] alone cla.
// Returns nonzero when folded.
static int
andPair(const Insn *codeP, Insn *iP, Insn *jP)
{
unsigned long a;
unsigned long b;
unsigned long r;
char form[32];

    // cla clears AC as the pair did, and neither and nor cla touches IO or
    // the flag.
    // So a word's two halves cleared one after the other,
    // `lac w; and [0777]; and [0777000]; dac w`, become `lac w; cla; dac w`,
    // which the dead code and the zero rewrite make dzm w.
    if( !smallPlain(iP) || (strcmp(iP->opP, "and") != 0) || !poolBits(iP, &a) )
    {
        return 0;
    }
    if( !jP )
    {
        if( (a != 0) || groupNamesApart(codeP, iP) )
        {
            return 0;
        }
        emitSetInsn(iP, "cla", NULL);
        return 1;
    }
    if( !smallPlain(jP) || (strcmp(jP->opP, "and") != 0) || !poolBits(jP, &b) || !pairFree(codeP, iP, jP) )
    {
        return 0;
    }
    r = ( gOptAndPairIor?(a | b):(a & b) );
    if( r == 0 )
    {
        emitSetInsn(iP, "cla", NULL);
    }
    else
    {
        snprintf(form, sizeof(form), "[0%06lo]", (r & WORD_MASK));
        emitSetInsn(iP, "and", treeStrdup(form));
    }
    jP->deleted = 1;
    return 1;
}

// Returns nonzero when the run (gen.c's GenRun) holds xP.
static int
inRun(const GenRun *gP, const Insn *xP)
{
const Insn *iP;

    for( iP = gP->beforeP->nextP; iP; iP = iP->nextP )
    {
        if( iP == xP )
        {
            return 1;
        }
        if( iP == gP->lastP )
        {
            break;
        }
    }
    return 0;
}

// Marks changed each run that holds one of iP and jP and not the other.
// A fold of the two into one changes what that run computes, and the common
// subexpressions would still take it for its expression.
static void
runsSplit(const Insn *iP, const Insn *jP)
{
const GenRun *gP;

    // gS[i].b's address, add [c_gS] the last of the run gS + 3i and add [01]
    // after it, folded to add [c_gS+01], would be reused as gS[i].a's.
    for( gP = genRuns(); gP; gP = gP->nextP )
    {
        if( inRun(gP, iP) != inRun(gP, jP) )
        {
            genRunChanged(gP);
        }
    }
}

// Folds lac or add of an address literal [base+j], then add of a pool
// literal [k], k small and positive, into one literal [base+j+k], the add
// deleted.
// Returns nonzero when folded.
static int
symOffset(const Insn *codeP, Insn *iP, Insn *jP)
{
const Operand *oP;
unsigned long k;
long offset;
char form[256];

    // An address and a member's offset never wrap, so the flag stays as it
    // was.
    // A run the fold splits is no run (runsSplit).
    if( !smallPlain(iP) || !smallPlain(jP) || (strcmp(jP->opP, "add") != 0) || !poolBits(jP, &k) || (k == 0) || (k > 07777) )
    {
        return 0;
    }
    if( (strcmp(iP->opP, "lac") != 0) && (strcmp(iP->opP, "add") != 0) )
    {
        return 0;
    }
    oP = iP->operandP;
    if( !oP || oP->indirect || (oP->kind != OPND_ADDR) || oP->byte || !oP->baseP || !iP->argP || (iP->argP[0] != '[') )
    {
        return 0;
    }
    if( !pairFree(codeP, iP, jP) )
    {
        return 0;
    }
    offset = oP->offset + (long)k;
    if( offset > 0 )
    {
        snprintf(form, sizeof(form), "[%s+0%lo]", oP->baseP, (unsigned long)offset);
    }
    else if( offset < 0 )
    {
        snprintf(form, sizeof(form), "[%s-0%lo]", oP->baseP, (unsigned long)(-offset));
    }
    else
    {
        snprintf(form, sizeof(form), "[%s]", oP->baseP);
    }
    runsSplit(iP, jP);
    emitSetInsn(iP, iP->opP, treeStrdup(form));
    jP->deleted = 1;
    return 1;
}

// Returns nonzero for `cma; cma`, which leaves AC as it was and IO and the
// flag untouched, so both go.
static int
cmaPair(const Insn *codeP, const Insn *iP, const Insn *jP)
{
    return ( smallPlain(iP) && smallPlain(jP) && (strcmp(iP->opP, "cma") == 0) && (strcmp(jP->opP, "cma") == 0) && !iP->argP && !jP->argP
             && pairFree(codeP, iP, jP) );
}

// Returns nonzero for a jsp to float.am1's routine named by nameP without
// its leading "__", or to its break-level copy (__B...).
static int
floatJsp(const Insn *iP, const char *nameP)
{
const Operand *oP;

    oP = iP->operandP;
    if( (strcmp(iP->opP, "jsp") != 0) || !oP || (oP->kind != OPND_ROUTINE) || oP->indirect || !oP->baseP )
    {
        return 0;
    }
    return ( ((strncmp(oP->baseP, "__", 2) == 0) && (strcmp(oP->baseP + 2, nameP) == 0))
             || ((strncmp(oP->baseP, "__B", 3) == 0) && (strcmp(oP->baseP + 3, nameP) == 0)) );
}

// Returns nonzero for jsp __frnd, then a jsp to __frnd, __ffst or __ffsti.
// Each rounds FA to a float as __frnd does, so the first changes nothing, as
// at an inlined float function's return before its caller's rounding or
// store.
static int
roundPair(const Insn *codeP, const Insn *iP, const Insn *jP)
{
int rounds;

    // Under -fpcheck the second stops where the first would have.
    // -fcontrol-round-pair-any takes a jsp to any of float.am1's routines as
    // the second, a double's store (__fst) included.
    if( !smallPlain(iP) || !smallPlain(jP) || !floatJsp(iP, "frnd") )
    {
        return 0;
    }
    rounds = ( floatJsp(jP, "frnd") || floatJsp(jP, "ffst") || floatJsp(jP, "ffsti") );
    if( gGenRoundPairAny && (strcmp(jP->opP, "jsp") == 0) && jP->operandP && (jP->operandP->kind == OPND_ROUTINE)
        && jP->operandP->baseP && (strncmp(jP->operandP->baseP, "__f", 3) == 0) )
    {
        rounds = 1;
    }
    return ( rounds && pairFree(codeP, iP, jP) );
}

// The most words a function may have with its doubles' loads and stores
// inline, half a bank.
#define FLOAT_INLINE_MAX 2048

// Whether doubles are loaded and stored inline, and whether any was in the
// last generation.
static int gFloatAllowed = 1;
static int gFloatMade = 0;

// Turns the inline loads and stores of doubles on or off.
// banks.c and c1.c turn them off for a program that does not fit with them,
// and generate it again.
void
optFloatAllow(int on)
{
    gFloatAllowed = on;
}

// Returns nonzero while the inline loads and stores are allowed.
int
optFloatAllowed(void)
{
    return gFloatAllowed;
}

// Forgets that any was made, before the program is generated.
void
optFloatReset(void)
{
    gFloatMade = 0;
}

// Returns nonzero when giving up the inline loads and stores makes the
// program smaller, since the last generation made some.
int
optFloatMade(void)
{
    return ( gFloatMade && !gOptFloatInlineKeep );
}

// Returns the data word of a call of one of float.am1's loads or stores,
// or NULL.
static Insn *
floatData(Insn *iP)
{
    iP = nextEntry(iP);
    return ( (iP && iP->opP && (iP->opP[0] == '\0') && !iP->raw && iP->argP)?iP:NULL );
}

// Returns nonzero for a store of FA, then a load of FA with the same object
// as the same type, which finds in FA what it would load.
// __ffst leaves FA rounded, as __ffld would load it.
static int
floatReload(const Insn *codeP, Insn *iP, Insn *jP)
{
const Insn *toP;
const Insn *fromP;

    if( !smallPlain(iP) || !smallPlain(jP)
        || !((floatJsp(iP, "fst") && floatJsp(jP, "fld")) || (floatJsp(iP, "ffst") && floatJsp(jP, "ffld"))) )
    {
        return 0;
    }
    toP = floatData(iP);
    fromP = floatData(jP);
    if( !toP || !fromP || ((toP->flags | fromP->flags) & INSN_KEEP)
        || (!gGenFloatReloadAny && (strcmp(toP->argP, fromP->argP) != 0)) )
    {
        return 0;
    }
    return pairFree(codeP, iP, jP);
}

// Makes each load of FA with a double named in memory, and each such store
// of FA, its six words, `lac x; dac __faE` and the two words after.
// FA is a double's three words, so that is all __fld and __fst do.
// A function this would take past FLOAT_INLINE_MAX words keeps its calls,
// since a function must fit in a bank.
// Returns the number made so.
static int
floatInline(Insn *codeP)
{
Insn *iP;
Insn *dataP;
Insn *atP;
const char *fromP;
const char *toP;
char far[16];
char object[256];
char near[256];
int load;
int count;
int words;
int k;

    markSkipped(codeP);
    words = 0;
    for( iP = codeP; iP; iP = iP->nextP )
    {
        if( iP->opP && !iP->deleted && !iP->commentP )
        {
            words++;
            // Six words for the call's two.
            words += ( (floatJsp(iP, "fld") || floatJsp(iP, "fst"))?4:0 );
        }
    }
    if( words > FLOAT_INLINE_MAX )
    {
        return 0;
    }
    count = 0;
    for( iP = codeP; iP; iP = iP->nextP )
    {
        if( !smallPlain(iP) )
        {
            continue;
        }
        load = floatJsp(iP, "fld");
        if( !load && !floatJsp(iP, "fst") )
        {
            continue;
        }
        dataP = floatData(iP);
        if( !dataP || (dataP->flags & INSN_KEEP) || (strlen(dataP->argP) >= (sizeof(near) - 8)) )
        {
            continue;
        }
        atP = dataP;
        for( k = 0; k < 3; k++ )
        {
            // FA's words are __faE, __faH and __faL, or the break level's
            // copies of them.
            snprintf(far, sizeof(far), "%sfa%c", (iP->operandP->baseP[2] == 'B')?"__B":"__", "EHL"[k]);
            strcpy(object, dataP->argP);
            strcpy(near, object);
            if( k > 0 )
            {
                snprintf(near, sizeof(near), "%.240s+0%o", object, k);
                irNoteOffset(treeStrdup(near), treeStrdup(object), k);
            }
            fromP = load?near:far;
            toP = load?far:near;
            atP = emitInsertAfter(atP, "lac", fromP);
            atP = emitInsertAfter(atP, "dac", toP);
        }
        iP->deleted = 1;
        dataP->deleted = 1;
        iP = atP;
        count++;
    }
    return count;
}

// Folds the pairs one after another in a block.
// With offsets set, it folds only an address and a member's offset
// (gOptSymOffset).
// Returns the number of pairs rewritten.
static int
smallFolds(DfFunc *dP, const Insn *codeP, int offsets)
{
Insn *iP;
Insn *jP;
int changed;
int last;
int b;
int s;

    // The pairs are a constant load and an operation on a constant
    // (gOptConstPair), two ands of constants and an and [0] alone
    // (gOptAndPair), `cma; cma` (gOptCmaCancel), a rounding before another
    // (gGenRoundOnce, gen.h), and FA loaded with what was just stored from it
    // (gGenFloatReload).
    // The rounds fold an address and a member's offset only once the common
    // subexpressions have taken what they will, since a fold across a run's
    // edge leaves it no run (runsSplit).
    changed = 0;
    for( b = 0; b < dP->flowP->count; b++ )
    {
        if( dP->flowP->blocksPP[b]->isAsm )
        {
            continue;
        }
        last = dP->blockSiteP[b + 1];
        for( s = dP->blockSiteP[b]; (s + 1) < last; s++ )
        {
            iP = dP->sitesP[s].insnP;
            jP = dP->sitesP[s + 1].insnP;
            if( offsets )
            {
                if( !symOffset(codeP, iP, jP) )
                {
                    continue;
                }
                gFnCounts[OPT_SYM_OFFSET]++;
            }
            else if( gOptConstPair && constPair(codeP, iP, jP) )
            {
                gFnCounts[OPT_CONST_PAIR]++;
            }
            else if( gOptAndPair && andPair(codeP, iP, jP) )
            {
                gFnCounts[OPT_AND_PAIR]++;
            }
            else if( gOptCmaCancel && cmaPair(codeP, iP, jP) )
            {
                iP->deleted = 1;
                jP->deleted = 1;
                gFnCounts[OPT_CMA_CANCELED]++;
            }
            else if( gGenFloatReload && floatReload(codeP, iP, jP) )
            {
                // FA still holds the value.
                floatData(jP)->deleted = 1;
                jP->deleted = 1;
                gFnCounts[OPT_FLOAT_RELOAD]++;
            }
            else if( gGenRoundOnce && roundPair(codeP, iP, jP) )
            {
                // The second rounds.
                // It may start the next pair.
                iP->deleted = 1;
                if( !gOptPairRunsKept )
                {
                    runsSplit(iP, jP);
                }
                gFnCounts[OPT_ROUND_DROPPED]++;
                changed++;
                continue;
            }
            else
            {
                continue;
            }
            // A pair across a run's edge changes what the run computes.
            // A shift's run ending and [077] and the and [04] after it fold
            // to and [04] in the run, which the common subexpressions would
            // then reuse for the same shift's and [020] elsewhere.
            if( !offsets && !gOptPairRunsKept )
            {
                runsSplit(iP, jP);
            }
            changed++;
            // The pair is spent.
            // The next may start after it.
            s++;
        }
        // An and [0] alone, which a pair folded in an earlier round or an
        // operand known constant may leave.
        for( s = dP->blockSiteP[b]; !offsets && gOptAndPair && (s < last); s++ )
        {
            if( andPair(codeP, dP->sitesP[s].insnP, NULL) )
            {
                gFnCounts[OPT_AND_PAIR]++;
                changed++;
            }
        }
    }
    return changed;
}

// Returns nonzero for a skip that only reads.
// These are AC's or IO's tests (sza, spa, sma, spi, combined, either sense)
// and sad or sas.
// szo clears the flag and isp writes its word, so deleting either would
// change what follows.
// The jump rules (emit.c) also use it, for a pair the tail merge leaves.
int
optSkipReadsOnly(const char *nameP)
{
static const char *const testsPP[] = { "sza", "spa", "sma", "spi", "i", NULL };
char word[8];
size_t n;
int t;

    if( (strcmp(nameP, "sad") == 0) || (strcmp(nameP, "sas") == 0) )
    {
        return 1;
    }
    while( *nameP != '\0' )
    {
        n = strcspn(nameP, " ");
        if( (n == 0) || (n >= sizeof(word)) )
        {
            return 0;
        }
        memcpy(word, nameP, n);
        word[n] = '\0';
        for( t = 0; testsPP[t] && (strcmp(word, testsPP[t]) != 0); t++ )
        {
        }
        if( !testsPP[t] )
        {
            return 0;
        }
        nameP += n;
        nameP += strspn(nameP, " ");
    }
    return 1;
}

// Returns nonzero when jP is a plain jmp to one of the labels just after it.
static int
jumpsToNext(Insn *jP)
{
Insn *lP;

    if( (strcmp(jP->opP, "jmp") != 0) || !jP->argP || (jP->flags & (INSN_KEEP | INSN_TAIL)) )
    {
        return 0;
    }
    for( lP = nextEntry(jP); lP && !lP->opP && lP->labelP; lP = nextEntry(lP) )
    {
        if( strcmp(lP->labelP, jP->argP) == 0 )
        {
            return 1;
        }
    }
    return 0;
}

// Deletes a skip and the jmp it passes over to a label of the word just
// after that jmp, since both paths reach that word.
// Also deletes a jmp to the next word that no skip passes over.
// Returns the number of instructions deleted.
static int
skipJumpNext(Insn *codeP)
{
Insn *iP;
Insn *jP;
int changed;

    // A test whose arms the dead code emptied leaves such a pair, inlined
    // with constant arguments or not.
    // The code is `sza i; jmp L1; jmp L2; L1, L2`, once the jmp to L2, a jump
    // to the next word no skip passes over, also goes.
    // The peephole deletes that one at every level, but only after these
    // rounds, and never the jmp a skip passes over.
    // It is therefore deleted here first, where the pair it leaves is found
    // in the next round, and the load that fed the skip, then dead, goes in
    // the round after.
    // The skip must only read, and no skip may pass over it (afterSkip, which
    // markSkipped set this round).
    // The jmp must be the very next entry, a separate word
    // (skippedDeletable).
    changed = 0;
    for( iP = codeP; iP; iP = iP->nextP )
    {
        if( iP->deleted || iP->commentP || !iP->opP || iP->raw || !iP->infoP )
        {
            continue;
        }
        if( !iP->afterSkip && jumpsToNext(iP) )
        {
            iP->deleted = 1;
            changed++;
            continue;
        }
        if( !iP->isSkip || iP->afterSkip || (iP->flags & INSN_KEEP) || (iP->infoP->flags & (OPF_CALL | OPF_IOT | OPF_JUMP))
            || !(iP->infoP->flags & OPF_SKIP) || !optSkipReadsOnly(iP->infoP->nameP) || !skippedDeletable(iP) )
        {
            continue;
        }
        jP = nextEntry(iP);
        if( jumpsToNext(jP) )
        {
            iP->deleted = 1;
            jP->deleted = 1;
            gFnCounts[OPT_SKIP_JMP_NEXT]++;
            changed += 2;
        }
    }
    return changed;
}

// The common subexpressions.

// One of gen.c's value runs as the pass sees it (opt.h).
typedef OptRun Run;

// A function's runs, their classes and where each instruction's site is.
typedef struct Cse
{
    DfFunc *dP;
    Run *runsP;
    int count;
    int classes;
    Insn **keysPP;              // the sites by instruction, hashed
    int *keySiteP;
    int keySize;
} Cse;

// The temporaries the common subexpressions and the loop passes took in
// this function, in order.
#define OPT_TEMPS_MAX 256
static const char *gCseTempsPP[OPT_TEMPS_MAX];
static int gCseTemps = 0;

// Notes a temporary a loop pass took (loops.c), given back at the end when
// nothing names it, as the common subexpressions' are.
void
optNoteTemp(const char *nameP)
{
    if( gCseTemps < OPT_TEMPS_MAX )
    {
        gCseTempsPP[gCseTemps++] = nameP;
    }
}

// Gives back each temporary the rewrites took that no code names, the last
// first, while it is the frame's last.
// Such a temporary is one the propagation found AC holding and whose store
// the dead code took.
static void
cseDropTemps(const Insn *codeP)
{
const Insn *iP;
int used;

    while( gCseTemps > 0 )
    {
        used = 0;
        for( iP = codeP; iP && !used; iP = iP->nextP )
        {
            if( !iP->deleted && iP->argP && (strcmp(iP->argP, gCseTempsPP[gCseTemps - 1]) == 0) )
            {
                used = 1;
            }
        }
        if( used || !genDropTemp(gCseTempsPP[gCseTemps - 1]) )
        {
            break;
        }
        gCseTemps--;
    }
    gCseTemps = 0;
}

// Returns a hash of the pointer p.
static unsigned long
ptrHash(const void *p)
{
    return ( ((unsigned long)(size_t)p >> 4) * 2654435761UL );
}

// Builds the map of the instructions' sites, hashed by the instruction.
static void
siteMapBuild(Cse *cP)
{
unsigned long h;
int s;

    cP->keySize = 64;
    while( cP->keySize < (cP->dP->siteCount * 2) )
    {
        cP->keySize *= 2;
    }
    cP->keysPP = calloc((size_t)cP->keySize, sizeof(Insn *));
    cP->keySiteP = calloc((size_t)cP->keySize, sizeof(int));
    if( !cP->keysPP || !cP->keySiteP )
    {
        diagFatal("out of memory");
    }
    for( s = 0; s < cP->dP->siteCount; s++ )
    {
        h = ( ptrHash(cP->dP->sitesP[s].insnP) & (unsigned long)(cP->keySize - 1) );
        while( cP->keysPP[h] )
        {
            h = ( (h + 1) & (unsigned long)(cP->keySize - 1) );
        }
        cP->keysPP[h] = cP->dP->sitesP[s].insnP;
        cP->keySiteP[h] = s;
    }
}

// Returns the instruction's site, or -1 for one that is none, such as a
// label, a comment, a data word or a deleted instruction.
static int
siteOf(const Cse *cP, const Insn *iP)
{
unsigned long h;

    h = ( ptrHash(iP) & (unsigned long)(cP->keySize - 1) );
    while( cP->keysPP[h] )
    {
        if( cP->keysPP[h] == iP )
        {
            return cP->keySiteP[h];
        }
        h = ( (h + 1) & (unsigned long)(cP->keySize - 1) );
    }
    return -1;
}

// Returns nonzero for the kinds an expression a run computes may be made of.
// These are the arithmetic, the bitwise operators, conversions,
// indirection, members and addresses, over constants and variables, with
// nothing volatile.
// Every one computes the same bits from the same objects, wherever it
// stands.
static int
exprOk(const Node *nP)
{
    if( !nP )
    {
        return 1;
    }
    if( nP->typeP && (nP->typeP->quals & Q_VOLATILE) )
    {
        return 0;
    }
    switch( (int)nP->kind )
    {
    case N_CONST:
        return 1;
    case N_IDENT:
        return ( nP->symP && ((nP->symP->kind == SYM_VAR) || (nP->symP->kind == SYM_FUNC)) && !(nP->symP->typeP && (nP->symP->typeP->quals & Q_VOLATILE)) );
    case N_NEG:
    case N_COMPL:
    case N_ADDR:
    case N_DEREF:
    case N_MEMBER:
    case N_CAST:
    case N_CONV:
        return exprOk(nP->aP);
    case N_MUL:
    case N_DIV:
    case N_MOD:
    case N_ADD:
    case N_SUB:
    case N_SHL:
    case N_SHR:
    case N_BAND:
    case N_BXOR:
    case N_BOR:
        return ( exprOk(nP->aP) && exprOk(nP->bP) );
    default:
        return 0;
    }
}

// Returns the words variable symP names in run gP's expression, those it had
// in gP's inlined body (GenRun's namesPP), else its assembly name.
static const char *
runName(const GenRun *gP, const Symbol *symP)
{
int i;

    for( i = 0; i < gP->names; i++ )
    {
        if( gP->symsPP[i] == symP )
        {
            return gP->namesPP[i];
        }
    }
    return symP->asmNameP;
}

// Returns nonzero when two expressions exprOk accepts, of runs aRunP and
// bRunP, are the same in kinds, types, conversions, and the constants and
// objects at the leaves.
// They are compared on the tree, not on the code written for them.
static int
sameExpr(const GenRun *aRunP, const Node *aP, const GenRun *bRunP, const Node *bP)
{
const char *aNameP;
const char *bNameP;

    if( !aP || !bP )
    {
        return ( aP == bP );
    }
    // One node in two inlined bodies is two expressions.
    if( (aP == bP) && (aRunP->names == 0) && (bRunP->names == 0) )
    {
        return 1;
    }
    if( (aP->kind != bP->kind) || (aP->op != bP->op) )
    {
        return 0;
    }
    if( (aP->typeP != bP->typeP) && !((aP->typeP && bP->typeP) && (typeUnqualified(aP->typeP)->kind == typeUnqualified(bP->typeP)->kind) && typeCompatible(typeUnqualified(aP->typeP), typeUnqualified(bP->typeP))) )
    {
        return 0;
    }
    switch( (int)aP->kind )
    {
    case N_CONST:
        return ( aP->bits == bP->bits );
    case N_IDENT:
        if( aP->symP != bP->symP )
        {
            return 0;
        }
        if( !aP->symP || (aP->symP->kind != SYM_VAR) )
        {
            return 1;
        }
        // A variable is the same one when it is the same symbol with the
        // same words, so two inlined bodies of one callee never meet.
        aNameP = runName(aRunP, aP->symP);
        bNameP = runName(bRunP, bP->symP);
        return ( (aNameP == bNameP) || (aNameP && bNameP && (strcmp(aNameP, bNameP) == 0)) );
    case N_MEMBER:
        return ( (aP->memberP == bP->memberP) && sameExpr(aRunP, aP->aP, bRunP, bP->aP) );
    default:
        return ( sameExpr(aRunP, aP->aP, bRunP, bP->aP) && sameExpr(aRunP, aP->bP, bRunP, bP->bP) );
    }
}

// Writes an expression as C, for the dump, as "(i*i)" or "*(p+1)".
static void
exprText(const Node *nP, char *bufP, size_t size)
{
static const char *const opsPP[] = { "*", "/", "%", "+", "-", "<<", ">>" };
char a[200];
char b[200];
const char *opP;

    a[0] = '\0';
    b[0] = '\0';
    if( !nP )
    {
        snprintf(bufP, size, "?");
        return;
    }
    if( nP->aP )
    {
        exprText(nP->aP, a, sizeof(a));
    }
    if( nP->bP )
    {
        exprText(nP->bP, b, sizeof(b));
    }
    switch( (int)nP->kind )
    {
    case N_CONST:
        snprintf(bufP, size, "%lld", (long long)nP->bits);
        return;
    case N_IDENT:
        snprintf(bufP, size, "%s", nP->symP->nameP);
        return;
    case N_CAST:
    case N_CONV:
        snprintf(bufP, size, "%s", a);
        return;
    case N_NEG:
        snprintf(bufP, size, "-%s", a);
        return;
    case N_COMPL:
        snprintf(bufP, size, "~%s", a);
        return;
    case N_ADDR:
        snprintf(bufP, size, "&%s", a);
        return;
    case N_DEREF:
        snprintf(bufP, size, "*%s", a);
        return;
    case N_MEMBER:
        snprintf(bufP, size, "%s.%s", a, nP->memberP->nameP?nP->memberP->nameP:"?");
        return;
    case N_BAND:
        opP = "&";
        break;
    case N_BXOR:
        opP = "^";
        break;
    case N_BOR:
        opP = "|";
        break;
    default:
        opP = ( ((nP->kind >= N_MUL) && (nP->kind <= N_SHR))?opsPP[nP->kind - N_MUL]:"?" );
        break;
    }
    snprintf(bufP, size, "(%s%s%s)", a, opP, b);
}

// Returns nonzero when location l is one of the function's temporaries.
static int
ownTemp(const DfFunc *dP, int l)
{
    return ( (l >= DFL_WORDS) && (dP->locsP[l].cls == DFC_OWN) && (dP->locsP[l].part == 't') );
}

// Finds the run's sites and what they cost, and sets ok when it may take
// part.
static void
cseRunOk(Cse *cP, Run *rP)
{
const DfFunc *dP;
const DfSite *sP;
const Block *blockP;
const Insn *iP;
DfWord *writtenP;
int sites;
int s;
int l;
int w;

    // A run that takes part has at least two instructions, all in one
    // block, none a call, IOT, jump, skip, __asm line or data word, none
    // KEEP or passed over by a skip, none with a time unknown, and writes
    // nothing but AC, IO, the overflow flag and the function's temporaries.
    // It may read AC or IO before writing it, since the propagation deletes
    // a load of what the register already holds, so lac i may be gone from
    // i * i.
    // The run still computes the expression's value, which rests on the
    // expression's variables (leafReads), not on the registers.
    dP = cP->dP;
    rP->first = -1;
    rP->last = -1;
    rP->ok = ( exprOk(rP->genP->nodeP) && !rP->genP->changed );
    rP->readsP = calloc((size_t)dP->words, sizeof(DfWord));
    rP->writesP = calloc((size_t)dP->words, sizeof(DfWord));
    writtenP = calloc((size_t)dP->words, sizeof(DfWord));
    if( !rP->readsP || !rP->writesP || !writtenP )
    {
        diagFatal("out of memory");
    }
    sites = 0;
    blockP = NULL;
    for( iP = rP->genP->beforeP->nextP; iP; iP = iP->nextP )
    {
        if( !iP->deleted && !iP->commentP && !iP->opP )
        {
            // A label inside means the run is not one block.
            rP->ok = 0;
        }
        s = ( iP->deleted?-1:siteOf(cP, iP) );
        if( s >= 0 )
        {
            sP = &dP->sitesP[s];
            if( rP->first < 0 )
            {
                rP->first = s;
                blockP = sP->blockP;
            }
            rP->last = s;
            sites++;
            if( (sP->blockP != blockP) || iP->raw || !iP->infoP || iP->isSkip || iP->afterSkip || (iP->flags & (INSN_KEEP | INSN_TAIL)) || (iP->infoP->flags & (OPF_SKIP | OPF_JUMP | OPF_CALL | OPF_IOT)) || ((iP->infoP->reads | iP->infoP->writes) & LOC_ALL) || (iP->infoP->words != 1) || (emitTime(iP) < 0) || (iP->operandP && (iP->operandP->kind == OPND_OPAQUE)) )
            {
                rP->ok = 0;
            }
            else
            {
                rP->words += iP->infoP->words;
                rP->time += emitTime(iP);
            }
            for( w = 0; w < dP->words; w++ )
            {
                rP->readsP[w] |= ( sP->readsP[w] & ~writtenP[w] );
                writtenP[w] |= sP->mustP[w];
                rP->writesP[w] |= sP->mayP[w];
            }
        }
        else if( !iP->deleted && iP->opP && !iP->commentP )
        {
            // A data word or a site the map lacks is not a run's.
            rP->ok = 0;
        }
        if( iP == rP->genP->lastP )
        {
            break;
        }
    }
    free(writtenP);
    if( sites < 2 )
    {
        rP->ok = 0;
    }
    for( l = 0; l < dP->locCount; l++ )
    {
        // What a write of the registers or a temporary would end is not
        // the expression's value, so they are no part of what it reads.
        // A run that reads one first is no code for loops.c to copy
        // elsewhere.
        if( (l == DFL_AC) || (l == DFL_IO) || (l == DFL_OV) || ownTemp(dP, l) )
        {
            if( (l != DFL_OV) && ((rP->readsP[l / DF_WORD_BITS] >> (l % DF_WORD_BITS)) & 1) )
            {
                rP->readsOwn = 1;
            }
            rP->readsP[l / DF_WORD_BITS] &= ~( (DfWord)1 << (l % DF_WORD_BITS) );
        }
        if( (rP->writesP[l / DF_WORD_BITS] >> (l % DF_WORD_BITS)) & 1 )
        {
            if( (l != DFL_AC) && (l != DFL_IO) && (l != DFL_OV) && !ownTemp(dP, l) )
            {
                rP->ok = 0;
            }
        }
    }
}

// Adds to setP the words of every variable run gP's expression nP names.
// A run whose load of one the propagation made a constant does not read it,
// but its value still rests on it.
static void
leafReads(const DfFunc *dP, const GenRun *gP, const Node *nP, DfWord *setP)
{
const char *nameP;
int found;
int l;

    if( !nP )
    {
        return;
    }
    if( (nP->kind == N_IDENT) && (nP->symP->kind == SYM_VAR) )
    {
        nameP = runName(gP, nP->symP);
        found = 0;
        for( l = DFL_WORDS; nameP && (l < dP->locCount); l++ )
        {
            if( dP->locsP[l].baseP && (strcmp(dP->locsP[l].baseP, nameP) == 0) )
            {
                setP[l / DF_WORD_BITS] |= ( (DfWord)1 << (l % DF_WORD_BITS) );
                found = 1;
            }
        }
        if( !found )
        {
            // A variable no operand names may still change through a
            // pointer or a call, which write "other".
            setP[DFL_OTHER / DF_WORD_BITS] |= ( (DfWord)1 << (DFL_OTHER % DF_WORD_BITS) );
        }
        return;
    }
    leafReads(dP, gP, nP->aP, setP);
    leafReads(dP, gP, nP->bP, setP);
}

// Adds to setP the words of every scalar variable run gP's expression nP
// reads for its value, not for its address, addressed being set when nP is
// &'s operand.
// Returns the number of such variables no word of the function names, whose
// value the run can only have taken from a register.
static int
valueLeaves(const DfFunc *dP, const GenRun *gP, const Node *nP, int addressed, DfWord *setP)
{
const char *nameP;
int found;
int l;

    if( !nP )
    {
        return 0;
    }
    if( nP->kind == N_IDENT )
    {
        if( addressed || (nP->symP->kind != SYM_VAR) || !nP->symP->typeP || !typeIsScalar(nP->symP->typeP) )
        {
            return 0;
        }
        nameP = runName(gP, nP->symP);
        found = 0;
        for( l = DFL_WORDS; nameP && (l < dP->locCount); l++ )
        {
            if( dP->locsP[l].baseP && (strcmp(dP->locsP[l].baseP, nameP) == 0) )
            {
                setP[l / DF_WORD_BITS] |= ( (DfWord)1 << (l % DF_WORD_BITS) );
                found = 1;
            }
        }
        return ( found?0:1 );
    }
    return ( valueLeaves(dP, gP, nP->aP, (nP->kind == N_ADDR), setP) + valueLeaves(dP, gP, nP->bP, 0, setP) );
}

// Returns nonzero when run rP reads a word (cseRunOk's readsP) whose value,
// in state stP, is value v.
static int
readsValue(const DfFunc *dP, const DfState *stP, const Run *rP, int v)
{
int l;

    for( l = DFL_WORDS; l < dP->locCount; l++ )
    {
        if( ((rP->readsP[l / DF_WORD_BITS] >> (l % DF_WORD_BITS)) & 1) && (dfFactsLoc(stP, l) == v) )
        {
            return 1;
        }
    }
    return 0;
}

// Returns nonzero when run rP may take part in the common subexpressions,
// its value ended by a write of what it reads.
static int
runLoadsHold(Cse *cP, Run *rP)
{
DfFunc *dP;
DfState *stP;
const Block *bP;
const Insn *iP;
DfWord *leftP;
int hold;
int loose;
int reg;
int loc;
int ac;
int io;
int v;
int s;
int w;
int l;

    // Each scalar variable its expression reads for its value must meet one
    // of three conditions:
    // - A site of the run loads it.
    // - A load deleted in the run stands for it and still holds where it
    //   stood, meaning by the value facts AC, or IO for an lio, has the
    //   word's value there.
    // - AC, IO or a word the run reads holds it where the run starts.
    //   The class reads both words, so a write of either ends it.
    // gen.c writes no load of a value AC already holds, the propagation
    // deletes one, makes it a constant or loads a copy, and the IO parking
    // moves a word into IO.
    // The dead code may then delete the word's stores, no load of it being
    // left, and the write that changed the expression's value is gone from
    // the code the available expressions read.
    // `r = a * 7; a = r + 1; return a * 7 + r;` would then reuse r for the
    // second a * 7.
    // A variable that is none of these, or that the function's code does
    // not name at all, is no part of a run that reads a register first.
    // In a run that does not, a constant or another word in the code stands
    // for it, and the run is exact, so only runs of the same code may be its
    // class.
    rP->exact = 0;
    if( gOptCseStaleLoads || (rP->first < 0) )
    {
        return 1;
    }
    dP = cP->dP;
    leftP = calloc((size_t)dP->words + 1, sizeof(DfWord));
    if( !leftP )
    {
        diagFatal("out of memory");
    }
    loose = ( valueLeaves(dP, rP->genP, rP->genP->nodeP, 0, leftP) != 0 );
    bP = dP->sitesP[rP->first].blockP;
    if( !(stP = dfFactsEnter(dP, bP)) )
    {
        free(leftP);
        return 0;
    }
    for( s = dP->blockSiteP[bP->id]; s < rP->first; s++ )
    {
        dfFactsStep(dP, stP, s);
    }
    hold = 1;
    ac = dfFactsLoc(stP, DFL_AC);
    io = dfFactsLoc(stP, DFL_IO);
    for( iP = rP->genP->beforeP->nextP; iP && hold; iP = iP->nextP )
    {
        if( !iP->deleted )
        {
            s = ( iP->opP?siteOf(cP, iP):-1 );
            if( s >= 0 )
            {
                for( w = 0; w < dP->words; w++ )
                {
                    leftP[w] &= ~dP->sitesP[s].readsP[w];
                }
                dfFactsStep(dP, stP, s);
            }
        }
        else if( iP->opP && !iP->raw && iP->operandP && !iP->operandP->indirect && ((strcmp(iP->opP, "lac") == 0) || (strcmp(iP->opP, "lio") == 0)) )
        {
            loc = dfLocOf(dP, iP->operandP);
            if( loc >= 0 )
            {
                reg = ( (iP->opP[1] == 'a')?DFL_AC:DFL_IO );
                v = dfFactsLoc(stP, loc);
                hold = ( (v != 0) && (v == dfFactsLoc(stP, reg)) );
                leftP[loc / DF_WORD_BITS] &= ~( (DfWord)1 << (loc % DF_WORD_BITS) );
            }
        }
        if( iP == rP->genP->lastP )
        {
            break;
        }
    }
    for( l = DFL_WORDS; hold && !loose && (l < dP->locCount); l++ )
    {
        if( (leftP[l / DF_WORD_BITS] >> (l % DF_WORD_BITS)) & 1 )
        {
            // With no load of the word in the run, its value came in a
            // register, ac or io as the run began, or in the code.
            // It may also have come in another word the run reads, a copy
            // the propagation loads instead.
            // The run writes no word (cseRunOk), so each word's value is
            // still what it was there.
            v = dfFactsLoc(stP, l);
            loose = !( (v != 0) && ((v == ac) || (v == io) || readsValue(dP, stP, rP, v)) );
        }
    }
    dfFactsLeave(stP);
    free(leftP);
    if( hold && loose )
    {
        hold = !rP->readsOwn;
        rP->exact = hold;
    }
    return hold;
}

// Returns nonzero when runs aP and bP are the same code, their live
// instructions alike, operation and operand, one for one.
// An exact run, whose code holds a constant or another word for a variable
// of its tree, needs this.
static int
runSameCode(const Run *aP, const Run *bP)
{
const Insn *iP;
const Insn *jP;

    iP = aP->genP->beforeP->nextP;
    jP = bP->genP->beforeP->nextP;
    for( ;; )
    {
        while( iP && (iP->deleted || !iP->opP || iP->commentP) && (iP != aP->genP->lastP) )
        {
            iP = iP->nextP;
        }
        while( jP && (jP->deleted || !jP->opP || jP->commentP) && (jP != bP->genP->lastP) )
        {
            jP = jP->nextP;
        }
        if( !iP || !jP )
        {
            return 0;
        }
        if( (iP->deleted || !iP->opP || iP->commentP) != (jP->deleted || !jP->opP || jP->commentP) )
        {
            // One run's last is a live instruction, the other's not.
            return 0;
        }
        if( iP->opP && jP->opP && !iP->deleted && !jP->deleted )
        {
            if( (strcmp(iP->opP, jP->opP) != 0) || ((iP->argP == NULL) != (jP->argP == NULL)) || (iP->argP && (strcmp(iP->argP, jP->argP) != 0)) )
            {
                return 0;
            }
        }
        if( (iP == aP->genP->lastP) || (jP == bP->genP->lastP) )
        {
            return ( (iP == aP->genP->lastP) && (jP == bP->genP->lastP) );
        }
        iP = iP->nextP;
        jP = jP->nextP;
    }
}

// Compares two runs by their first sites for qsort.
static int
byFirstSite(const void *aP, const void *bP)
{
    return ( ((const Run *)aP)->first - ((const Run *)bP)->first );
}

// Builds the function's runs, in the code's order, and their classes.
// The runs that may take part are grouped by sameExpr, a class only when it
// has two runs or more.
// Then builds the available expressions over the classes, which the
// function keeps (dP->availP).
static void
cseBuild(Cse *cP, DfFunc *dP)
{
const GenRun *gP;
DfAvail *aP;
Run *rP;
int *repP;
int *sizeP;
int *mapP;
char text[200];
int classes;
int i;
int c;
int w;

    memset(cP, 0, sizeof(Cse));
    cP->dP = dP;
    siteMapBuild(cP);
    if( !dP->factsP )
    {
        // runLoadsHold's value facts.
        dfFacts(dP);
    }
    for( gP = genRuns(); gP; gP = gP->nextP )
    {
        cP->count++;
    }
    cP->runsP = calloc((size_t)cP->count + 1, sizeof(Run));
    if( !cP->runsP )
    {
        diagFatal("out of memory");
    }
    i = 0;
    for( gP = genRuns(); gP; gP = gP->nextP )
    {
        cP->runsP[i].genP = gP;
        cseRunOk(cP, &cP->runsP[i]);
        if( cP->runsP[i].ok && !runLoadsHold(cP, &cP->runsP[i]) )
        {
            cP->runsP[i].ok = 0;
        }
        i++;
    }
    qsort(cP->runsP, (size_t)cP->count, sizeof(Run), byFirstSite);
    repP = calloc((size_t)cP->count + 1, sizeof(int));
    sizeP = calloc((size_t)cP->count + 1, sizeof(int));
    mapP = calloc((size_t)cP->count + 1, sizeof(int));
    if( !repP || !sizeP || !mapP )
    {
        diagFatal("out of memory");
    }
    classes = 0;
    for( i = 0; i < cP->count; i++ )
    {
        rP = &cP->runsP[i];
        rP->cls = -1;
        if( !rP->ok )
        {
            continue;
        }
        for( c = 0; c < classes; c++ )
        {
            if( sameExpr(cP->runsP[repP[c]].genP, cP->runsP[repP[c]].genP->nodeP, rP->genP, rP->genP->nodeP) && ((!cP->runsP[repP[c]].exact && !rP->exact) || runSameCode(&cP->runsP[repP[c]], rP)) )
            {
                break;
            }
        }
        if( c == classes )
        {
            repP[classes++] = i;
        }
        rP->cls = c;
        sizeP[c]++;
    }
    // Only a class of two runs or more is one.
    cP->classes = 0;
    for( c = 0; c < classes; c++ )
    {
        mapP[c] = ( (sizeP[c] >= 2)?cP->classes++:-1 );
    }
    aP = dfAvailNew(dP, cP->classes);
    for( c = 0; c < classes; c++ )
    {
        if( mapP[c] >= 0 )
        {
            exprText(cP->runsP[repP[c]].genP->nodeP, text, sizeof(text));
            aP->namesPP[mapP[c]] = treeStrdup(text);
            leafReads(dP, cP->runsP[repP[c]].genP, cP->runsP[repP[c]].genP->nodeP, aP->readsPP[mapP[c]]);
        }
    }
    for( i = 0; i < cP->count; i++ )
    {
        rP = &cP->runsP[i];
        if( rP->cls < 0 )
        {
            continue;
        }
        rP->cls = mapP[rP->cls];
        if( rP->cls < 0 )
        {
            continue;
        }
        for( w = 0; w < dP->words; w++ )
        {
            aP->readsPP[rP->cls][w] |= rP->readsP[w];
        }
        aP->gensPP[rP->last][rP->cls / DF_WORD_BITS] |= ( (DfWord)1 << (rP->cls % DF_WORD_BITS) );
    }
    free(repP);
    free(sizeP);
    free(mapP);
    dfAvailable(dP, aP);
}

// Frees the runs' sets and the site map.
static void
cseFree(Cse *cP)
{
int i;

    for( i = 0; i < cP->count; i++ )
    {
        free(cP->runsP[i].readsP);
        free(cP->runsP[i].writesP);
    }
    free(cP->runsP);
    free(cP->keysPP);
    free(cP->keySiteP);
}

// Returns the function's runs in the code's order, each judged as cseRunOk
// judges it, for the loop passes.
// optRunsFree frees them.
OptRun *
optRuns(DfFunc *dP, int *countP)
{
const GenRun *gP;
Cse cse;
int i;

    memset(&cse, 0, sizeof(Cse));
    cse.dP = dP;
    siteMapBuild(&cse);
    for( gP = genRuns(); gP; gP = gP->nextP )
    {
        cse.count++;
    }
    cse.runsP = calloc((size_t)cse.count + 1, sizeof(Run));
    if( !cse.runsP )
    {
        diagFatal("out of memory");
    }
    i = 0;
    for( gP = genRuns(); gP; gP = gP->nextP )
    {
        cse.runsP[i].genP = gP;
        cseRunOk(&cse, &cse.runsP[i]);
        cse.runsP[i].cls = -1;
        i++;
    }
    qsort(cse.runsP, (size_t)cse.count, sizeof(Run), byFirstSite);
    free(cse.keysPP);
    free(cse.keySiteP);
    *countP = cse.count;
    return cse.runsP;
}

// Frees the runs optRuns returned.
void
optRunsFree(OptRun *runsP, int count)
{
int i;

    for( i = 0; i < count; i++ )
    {
        free(runsP[i].readsP);
        free(runsP[i].writesP);
    }
    free(runsP);
}

// Returns nonzero when two runs' expressions are one, as the common
// subexpressions class them.
// Both must be of the kinds exprOk accepts, neither changed since gen.c
// wrote it, and sameExpr must hold.
// A fold across a run's edge, runsSplit, leaves its expression not the one
// it computes.
int
optSameRun(const struct GenRun *aP, const struct GenRun *bP)
{
    return ( exprOk(aP->nodeP) && exprOk(bP->nodeP) && !aP->changed && !bP->changed && sameExpr(aP, aP->nodeP, bP, bP->nodeP) );
}

// Builds the available expressions of gen.c's code, for -dump-ir's avail
// lines.
void
optAvailForDump(DfFunc *dP)
{
Cse cse;

    cseBuild(&cse, dP);
    cseFree(&cse);
}

// Returns nonzero when class cls is available just before site, what holds
// into its block run through the sites before it.
static int
availAt(const Cse *cP, int site, int cls)
{
const DfFunc *dP;
const DfAvail *aP;
DfWord *setP;
int block;
int s;
int has;

    dP = cP->dP;
    aP = dP->availP;
    block = dP->sitesP[site].blockP->id;
    setP = malloc((size_t)aP->words * sizeof(DfWord));
    if( !setP )
    {
        diagFatal("out of memory");
    }
    memcpy(setP, aP->resultP->inPP[block], (size_t)aP->words * sizeof(DfWord));
    for( s = dP->blockSiteP[block]; s < site; s++ )
    {
        dfAvailStep(dP, aP, s, setP);
    }
    has = (int)( (setP[cls / DF_WORD_BITS] >> (cls % DF_WORD_BITS)) & 1 );
    free(setP);
    return has;
}

// The runs of one class that reach where it is reused, a forward problem
// with union over the runs.
// A site that may write what the class reads ends every one.
// The end of a run of the class that computes it, not one to be reused,
// begins it alone, since the later run stores the value afresh.
typedef struct ReachRuns
{
    Cse *cseP;
    int cls;
    const int *endRunP;         // by site, the computing run ending there,
                                // or -1
} ReachRuns;

// Steps the set of reaching runs over one site.
static void
reachRunsStep(const ReachRuns *xP, int site, DfWord *setP, int words)
{
int r;

    if( dfAvailKills(xP->cseP->dP, xP->cseP->dP->availP, site, xP->cls) )
    {
        memset(setP, 0, (size_t)words * sizeof(DfWord));
    }
    r = xP->endRunP[site];
    if( r >= 0 )
    {
        memset(setP, 0, (size_t)words * sizeof(DfWord));
        setP[r / DF_WORD_BITS] |= ( (DfWord)1 << (r % DF_WORD_BITS) );
    }
}

// Gives the reaching runs at block bP's end from those at its start.
static void
reachRunsTransfer(void *ctxP, const Block *bP, const DfWord *inP, DfWord *outP)
{
const ReachRuns *xP;
int words;
int s;

    xP = ctxP;
    words = ( (xP->cseP->count + DF_WORD_BITS - 1) / DF_WORD_BITS );
    if( words == 0 )
    {
        words = 1;
    }
    memcpy(outP, inP, (size_t)words * sizeof(DfWord));
    for( s = xP->cseP->dP->blockSiteP[bP->id]; s < xP->cseP->dP->blockSiteP[bP->id + 1]; s++ )
    {
        reachRunsStep(xP, s, outP, words);
    }
}

// Returns nonzero when every path from the end of run e1 passes the start
// of run e2, e2 being later in the same block, or e2's block among the
// strict postdominators of e1's.
static int
postdominates(const Cse *cP, const DfResult *pdomP, const Run *e2P, const Run *e1P)
{
int b1;
int b2;

    b1 = cP->dP->sitesP[e1P->last].blockP->id;
    b2 = cP->dP->sitesP[e2P->first].blockP->id;
    if( (b1 == b2) && (e1P->last < e2P->first) )
    {
        return 1;
    }
    return (int)( (pdomP->outPP[b1][b2 / DF_WORD_BITS] >> (b2 % DF_WORD_BITS)) & 1 );
}

// The temporary every computing run that reaches a reuse stores its value
// in, and that still holds it there.
// It is a forward problem over one bit, set by the store to t after a run
// of the class, cleared by any other site that may write t, joined by
// intersection.
typedef struct HeldTemp
{
    const DfFunc *dP;
    int t;                      // t's location
    const char *storeP;         // by site, a store to t after a run of
                                // the class
} HeldTemp;

// Steps the held bit over one site.
static void
heldStep(const HeldTemp *hP, int site, DfWord *setP)
{
    if( hP->storeP[site] )
    {
        setP[0] = 1;
    }
    else if( setHas(hP->dP->sitesP[site].mayP, hP->t) )
    {
        setP[0] = 0;
    }
}

// Gives the held bit at block bP's end from the bit at its start.
static void
heldTransfer(void *ctxP, const Block *bP, const DfWord *inP, DfWord *outP)
{
const HeldTemp *hP;
int s;

    hP = ctxP;
    outP[0] = inP[0];
    for( s = hP->dP->blockSiteP[bP->id]; s < hP->dP->blockSiteP[bP->id + 1]; s++ )
    {
        heldStep(hP, s, outP);
    }
}

// Returns the site of the store to one of the function's temporaries that
// follows run rP in its block, the next instruction left, or -1 when there
// is none.
static int
runStore(const DfFunc *dP, const Run *rP)
{
const Insn *iP;
int end;
int s;

    end = dP->blockSiteP[dP->sitesP[rP->last].blockP->id + 1];
    for( s = rP->last + 1; s < end; s++ )
    {
        iP = dP->sitesP[s].insnP;
        if( iP->deleted )
        {
            continue;
        }
        if( !iP->raw && iP->infoP && (strcmp(iP->infoP->nameP, "dac") == 0) && iP->operandP && !iP->operandP->indirect && !(iP->flags & INSN_KEEP) && ownTemp(dP, dP->sitesP[s].memLoc) )
        {
            return s;
        }
        return -1;
    }
    return -1;
}

// Returns nonzero when a loop holding run rP may write a word it reads, so
// that its value changes from turn to turn.
static int
runVaries(DfFunc *dP, const Run *rP)
{
const DfLoop *lP;
const DfSite *sP;
int l;
int i;
int s;
int w;

    dfLoopsTake(dP);
    if( !dP->loopsP )
    {
        return 0;
    }
    for( l = dP->loopsP->innermostP[dP->sitesP[rP->first].blockP->id]; l >= 0; l = lP->parent )
    {
        lP = &dP->loopsP->loopsP[l];
        for( i = 0; i < lP->blockCount; i++ )
        {
            for( s = dP->blockSiteP[lP->blocksP[i]]; s < dP->blockSiteP[lP->blocksP[i] + 1]; s++ )
            {
                sP = &dP->sitesP[s];
                for( w = 0; w < dP->words; w++ )
                {
                    if( sP->mayP[w] & rP->readsP[w] )
                    {
                        return 1;
                    }
                }
            }
        }
    }
    return 0;
}

// Returns the temporary the class's computing runs e1sP store their value
// in, when one temporary holds it at every reuse (roleP 2), or NULL
// otherwise.
// The reuses then read it with no store added and no temporary of the
// pass's.
static const char *
heldTemp(Cse *cP, const DfWord *e1sP, const char *roleP)
{
const DfFunc *dP;
HeldTemp h;
DfProblem problem;
DfResult *resP;
DfWord none;
DfWord set;
const Run *rP;
char *storeP;
int block;
int held;
int t;
int e;
int d;
int s;

    // A value that changes from turn to turn of a loop around a run of the
    // class (runVaries) belongs to the induction variables of loops.c.
    // They step the pass's temporary, one no other code writes, and not one
    // gen.c's code shares.
    dP = cP->dP;
    for( e = 0; e < cP->count; e++ )
    {
        if( roleP[e] && runVaries(cP->dP, &cP->runsP[e]) )
        {
            return NULL;
        }
    }
    storeP = calloc((size_t)dP->siteCount + 1, 1);
    if( !storeP )
    {
        diagFatal("out of memory");
    }
    t = -1;
    for( e = 0; e < cP->count; e++ )
    {
        if( !((e1sP[e / DF_WORD_BITS] >> (e % DF_WORD_BITS)) & 1) )
        {
            continue;
        }
        d = runStore(dP, &cP->runsP[e]);
        if( (d < 0) || ((t >= 0) && (dP->sitesP[d].memLoc != t)) )
        {
            free(storeP);
            return NULL;
        }
        t = dP->sitesP[d].memLoc;
    }
    if( t < 0 )
    {
        free(storeP);
        return NULL;
    }
    // Every run of the class stores its value afresh, and a reuse stores the
    // value t already holds, so each store to t after one keeps the bit.
    for( e = 0; e < cP->count; e++ )
    {
        if( roleP[e] && ((d = runStore(dP, &cP->runsP[e])) >= 0) && (dP->sitesP[d].memLoc == t) )
        {
            storeP[d] = 1;
        }
    }
    held = 1;
    if( !gOptAddrHeldStale )
    {
        h.dP = dP;
        h.t = t;
        h.storeP = storeP;
        none = 0;
        problem.forward = 1;
        problem.meet = DF_INTERSECT;
        problem.bits = 1;
        problem.boundaryP = &none;
        problem.transferP = heldTransfer;
        problem.ctxP = &h;
        resP = dfSolve(dP->flowP, &problem);
        for( e = 0; held && (e < cP->count); e++ )
        {
            rP = &cP->runsP[e];
            if( roleP[e] != 2 )
            {
                continue;
            }
            block = dP->sitesP[rP->first].blockP->id;
            set = resP->inPP[block][0];
            for( s = dP->blockSiteP[block]; s < rP->first; s++ )
            {
                heldStep(&h, s, &set);
            }
            held = (int)( set & 1 );
        }
        dfResultFree(resP, dP->flowP->count);
    }
    free(storeP);
    return ( held?dP->locsP[t].nameP:NULL );
}

// Tries one class.
// Its runs where it is available are the reuses (E2), each to become lac t.
// The computing runs that reach a reuse (E1) each store t after them.
// Returns nonzero when taken.
static int
cseClass(Cse *cP, int cls, const DfResult *pdomP)
{
const DfFunc *dP;
ReachRuns x;
DfProblem problem;
DfResult *reachP;
DfWord *noneP;
DfWord *setP;
DfWord *liveP;
DfWord *e1sP;
char *roleP;
int *endRunP;
Run *rP;
const char *tP;
const char *heldP;
int words;
int reuses;
int stores;
int saved;
int allPdom;
int minTime;
int take;
int block;
int r;
int e;
int s;
int w;
int l;

    // A run is a reuse only when what it leaves in IO and its temporaries is
    // dead after it.
    // The class is taken at every level when every reuse postdominates each
    // E1 that reaches it, takes 20 microseconds or more, and the words saved
    // are no fewer than the stores and t's word.
    // Under -O it is also taken when every reuse takes more than 20, so the
    // path through both is faster.
    // Under -Os it is also taken when fewer words result.
    dP = cP->dP;
    roleP = calloc((size_t)cP->count + 1, 1);
    endRunP = malloc(((size_t)dP->siteCount + 1) * sizeof(int));
    liveP = malloc((size_t)dP->words * sizeof(DfWord));
    if( !roleP || !endRunP || !liveP )
    {
        diagFatal("out of memory");
    }
    for( s = 0; s < dP->siteCount; s++ )
    {
        endRunP[s] = -1;
    }
    // The reuses are available at their start, and leave nothing live but
    // AC.
    reuses = 0;
    for( r = 0; r < cP->count; r++ )
    {
        rP = &cP->runsP[r];
        if( rP->cls != cls )
        {
            continue;
        }
        roleP[r] = 1;
        if( availAt(cP, rP->first, cls) )
        {
            dfLiveAfter(dP, rP->last, liveP);
            roleP[r] = 2;
            for( l = 0; l < dP->locCount; l++ )
            {
                if( (l != DFL_AC) && (l != DFL_OV) && ((rP->writesP[l / DF_WORD_BITS] & liveP[l / DF_WORD_BITS]) >> (l % DF_WORD_BITS) & 1) )
                {
                    // A run whose IO or temporary is read later stays,
                    // computing its value itself.
                    // It is one of the runs that store t, since a reuse
                    // after it may have no other on its path.
                    roleP[r] = 1;
                }
            }
            if( roleP[r] == 2 )
            {
                reuses++;
            }
        }
        if( roleP[r] == 1 )
        {
            endRunP[rP->last] = r;
        }
    }
    take = 0;
    if( reuses > 0 )
    {
        // The computing runs that reach each reuse.
        words = ( (cP->count + DF_WORD_BITS - 1) / DF_WORD_BITS );
        noneP = calloc((size_t)words, sizeof(DfWord));
        setP = malloc((size_t)words * sizeof(DfWord));
        e1sP = calloc((size_t)words, sizeof(DfWord));
        if( !noneP || !setP || !e1sP )
        {
            diagFatal("out of memory");
        }
        x.cseP = cP;
        x.cls = cls;
        x.endRunP = endRunP;
        problem.forward = 1;
        problem.meet = DF_UNION;
        problem.bits = cP->count;
        problem.boundaryP = noneP;
        problem.transferP = reachRunsTransfer;
        problem.ctxP = &x;
        reachP = dfSolve(dP->flowP, &problem);
        allPdom = 1;
        minTime = -1;
        saved = 0;
        for( r = 0; r < cP->count; r++ )
        {
            rP = &cP->runsP[r];
            if( roleP[r] != 2 )
            {
                continue;
            }
            block = dP->sitesP[rP->first].blockP->id;
            memcpy(setP, reachP->inPP[block], (size_t)words * sizeof(DfWord));
            for( s = dP->blockSiteP[block]; s < rP->first; s++ )
            {
                reachRunsStep(&x, s, setP, words);
            }
            for( e = 0; e < cP->count; e++ )
            {
                if( (setP[e / DF_WORD_BITS] >> (e % DF_WORD_BITS)) & 1 )
                {
                    if( !pdomP || !postdominates(cP, pdomP, rP, &cP->runsP[e]) )
                    {
                        allPdom = 0;
                    }
                }
            }
            for( w = 0; w < words; w++ )
            {
                e1sP[w] |= setP[w];
            }
            saved += ( rP->words - 1 );
            if( (minTime < 0) || (rP->time < minTime) )
            {
                minTime = rP->time;
            }
        }
        stores = 0;
        for( e = 0; e < cP->count; e++ )
        {
            if( (e1sP[e / DF_WORD_BITS] >> (e % DF_WORD_BITS)) & 1 )
            {
                stores++;
            }
        }
        // t's word is one more.
        // Where the computing runs' temporary holds the value at every
        // reuse, no store and no word are added, so a faster reuse is taken
        // on any path.
        heldP = ( ((stores > 0) && gOptAddrHeld)?heldTemp(cP, e1sP, roleP):NULL );
        if( heldP )
        {
            take = ( (minTime > 10) && (saved >= 1) );
        }
        else if( stores > 0 )
        {
            take = ( allPdom && (minTime >= 20) && (saved >= (stores + 1)) );
            if( (gGenOpt == OPT_SPEED) && (minTime > 20) )
            {
                take = 1;
            }
            if( (gGenOpt == OPT_SPACE) && (saved > (stores + 1)) )
            {
                take = 1;
            }
        }
        if( take && heldP )
        {
            tP = heldP;
            gFnCounts[OPT_CSE_HELD]++;
        }
        else if( take )
        {
            tP = genNewTemp();
            optNoteTemp(tP);
            for( e = 0; e < cP->count; e++ )
            {
                if( (e1sP[e / DF_WORD_BITS] >> (e % DF_WORD_BITS)) & 1 )
                {
                    emitInsertAfter(cP->runsP[e].genP->lastP, "dac", tP);
                    gFnCounts[OPT_CSE_STORED]++;
                }
            }
        }
        if( take )
        {
            for( r = 0; r < cP->count; r++ )
            {
                rP = &cP->runsP[r];
                if( roleP[r] != 2 )
                {
                    continue;
                }
                emitSetInsn(dP->sitesP[rP->first].insnP, "lac", tP);
                for( s = rP->first + 1; s <= rP->last; s++ )
                {
                    dP->sitesP[s].insnP->deleted = 1;
                }
                gFnCounts[OPT_CSE_REUSED]++;
            }
        }
        dfResultFree(reachP, dP->flowP->count);
        free(noneP);
        free(setP);
        free(e1sP);
    }
    free(roleP);
    free(endRunP);
    free(liveP);
    return take;
}

// Runs one round of the common subexpressions, taking the first class, in
// the code's order, that its rules take.
// It takes one class a round, since a class's reuses may hold another's
// runs.
// The next round finds the rest afresh.
static int
cseRound(DfFunc *dP)
{
Cse cse;
DfResult *pdomP;
int changed;
int c;

    cseBuild(&cse, dP);
    changed = 0;
    pdomP = NULL;
    if( cse.classes > 0 )
    {
        // A reuse leaves IO as it was, not as the run left it.
        // No caller reads IO after a function whose result is in AC alone,
        // but a region's exits (dataflow.c's gDfRegionP) go on into its
        // function, which may read it, so the region says (cseIoDead).
        if( gDfRegionP?gDfRegionP->cseIoDead:genResultInAc() )
        {
            dP->exitLiveP[DFL_IO / DF_WORD_BITS] &= ~( (DfWord)1 << (DFL_IO % DF_WORD_BITS) );
        }
        dfLiveness(dP);
        pdomP = dfPostdominators(dP->flowP);
        for( c = 0; (c < cse.classes) && !changed; c++ )
        {
            changed = cseClass(&cse, c, pdomP);
        }
        dfResultFree(pdomP, dP->flowP->count);
    }
    cseFree(&cse);
    return changed;
}

// A byte address split once.

// A byte address split into its word and its half, as -O's inline byte
// access writes it (gen.c's inlineLoadByte).
// The split is lac A, add B or none, cli, rcr 1s, dac T, one after another
// in a block, each plain, A and B direct words or literals, T one of the
// function's temporaries.
// After it T holds the word address and IO's sign the half.
typedef struct ByteSplit
{
    int first;                  // the lac's site
    int add;                    // the add's site, -1 none
    int store;                  // the dac T's site
    int locA;                   // A's location, -1 for a literal
    int locB;                   // B's, -1 for a literal or none
    int t;                      // T's location
    int bare;                   // with no lac, first is the cli's site, A
                                // the word whose value AC held
                                // (byteSplitBare)
} ByteSplit;

// A forward problem over one bit, true while the split's T and IO still
// hold its word and half, and A and B its operands' values.
// It is set by the split's dac T, cleared by any site that may write T, A,
// B or IO, and joined by intersection.
// The control gOptByteReuseNoIo leaves IO's writes out.
typedef struct SplitHeld
{
    const DfFunc *dP;
    const ByteSplit *sP;
} SplitHeld;

// Returns nonzero when the site is an instruction of opcode opP the reuse
// may read or rewrite, plain as the small folds take it and its operand
// direct.
static int
splitPlain(const DfFunc *dP, int s, const char *opP)
{
const Insn *iP;

    iP = dP->sitesP[s].insnP;
    if( !smallPlain(iP) || (strcmp(iP->opP, opP) != 0) )
    {
        return 0;
    }
    return ( !iP->operandP || !iP->operandP->indirect );
}

// Fills *sP when a split starts at site s, before last.
// Returns nonzero when one does.
static int
byteSplitAt(const DfFunc *dP, int s, int last, ByteSplit *sP)
{
const Insn *iP;
int k;

    if( !splitPlain(dP, s, "lac") || !dP->sitesP[s].insnP->argP )
    {
        return 0;
    }
    sP->first = s;
    sP->add = -1;
    k = s + 1;
    if( (k < last) && splitPlain(dP, k, "add") && dP->sitesP[k].insnP->argP )
    {
        sP->add = k;
        k++;
    }
    if( ((k + 2) >= last) || !splitPlain(dP, k, "cli") || dP->sitesP[k].insnP->argP || !splitPlain(dP, k + 1, "rcr") )
    {
        return 0;
    }
    iP = dP->sitesP[k + 1].insnP;
    if( !iP->argP || (strcmp(iP->argP, "1s") != 0) || !splitPlain(dP, k + 2, "dac") || !ownTemp(dP, dP->sitesP[k + 2].memLoc) )
    {
        return 0;
    }
    sP->store = k + 2;
    sP->t = dP->sitesP[k + 2].memLoc;
    sP->locA = dP->sitesP[s].memLoc;
    sP->locB = ( (sP->add >= 0)?dP->sitesP[sP->add].memLoc:-1 );
    sP->bare = 0;
    return 1;
}

// Fills *sP when a split with no lac (cli, rcr 1s, dac T) starts at site s,
// before last, *stP holding the value facts before s.
// Returns nonzero when one does.
static int
byteSplitBare(const DfFunc *dP, const DfState *stP, int s, int last, ByteSplit *sP)
{
const Insn *iP;
int vn;
int l;

    // The propagation took the lac A where AC already held A's value, as in
    // a loop's test entered with the word just stored or stepped.
    // A is a word, not one of the function's temporaries, whose value the
    // facts give AC's.
    if( ((s + 2) >= last) || !splitPlain(dP, s, "cli") || dP->sitesP[s].insnP->argP || !splitPlain(dP, s + 1, "rcr") )
    {
        return 0;
    }
    iP = dP->sitesP[s + 1].insnP;
    if( !iP->argP || (strcmp(iP->argP, "1s") != 0) || !splitPlain(dP, s + 2, "dac") || !ownTemp(dP, dP->sitesP[s + 2].memLoc) )
    {
        return 0;
    }
    vn = dfFactsLoc(stP, DFL_AC);
    for( l = DFL_WORDS; (vn != 0) && (l < dP->locCount); l++ )
    {
        if( !ownTemp(dP, l) && !dP->locsP[l].noFact && (dfFactsLoc(stP, l) == vn) )
        {
            sP->first = s;
            sP->add = -1;
            sP->store = s + 2;
            sP->locA = l;
            sP->locB = -1;
            sP->t = dP->sitesP[s + 2].memLoc;
            sP->bare = 1;
            return 1;
        }
    }
    return 0;
}

// Returns nonzero when two splits work out the same byte address, by the
// same A and the same B, or neither having one.
// A split with no lac matches by A's location, with no B on either side.
static int
splitSame(const DfFunc *dP, const ByteSplit *aP, const ByteSplit *bP)
{
    if( aP->bare || bP->bare )
    {
        return ( (aP->add < 0) && (bP->add < 0) && (aP->locA >= 0) && (aP->locA == bP->locA) );
    }
    if( strcmp(dP->sitesP[aP->first].insnP->argP, dP->sitesP[bP->first].insnP->argP) != 0 )
    {
        return 0;
    }
    if( (aP->add < 0) || (bP->add < 0) )
    {
        return ( (aP->add < 0) && (bP->add < 0) );
    }
    return ( strcmp(dP->sitesP[aP->add].insnP->argP, dP->sitesP[bP->add].insnP->argP) == 0 );
}

// Steps the split's held bit over one site.
static void
splitStep(const SplitHeld *hP, int site, DfWord *setP)
{
const DfWord *mayP;
const ByteSplit *sP;

    sP = hP->sP;
    if( site == sP->store )
    {
        setP[0] = 1;
        return;
    }
    mayP = hP->dP->sitesP[site].mayP;
    if( setHas(mayP, sP->t) || ((sP->locA >= 0) && setHas(mayP, sP->locA)) || ((sP->locB >= 0) && setHas(mayP, sP->locB))
        || (!gOptByteReuseNoIo && setHas(mayP, DFL_IO)) )
    {
        setP[0] = 0;
    }
}

// Gives the split's held bit at block bP's end from the bit at its start.
static void
splitTransfer(void *ctxP, const Block *bP, const DfWord *inP, DfWord *outP)
{
const SplitHeld *hP;
int s;

    hP = ctxP;
    outP[0] = inP[0];
    for( s = hP->dP->blockSiteP[bP->id]; s < hP->dP->blockSiteP[bP->id + 1]; s++ )
    {
        splitStep(hP, s, outP);
    }
}

// Marks changed each of gen.c's runs that holds the instruction, since its
// code computes another value once rewritten.
static void
runsHolding(const Insn *iP)
{
const GenRun *gP;

    for( gP = genRuns(); gP; gP = gP->nextP )
    {
        if( inRun(gP, iP) )
        {
            genRunChanged(gP);
        }
    }
}

// A forward problem over one bit, true while T1 and T2 hold one value, set
// by the rewritten split's dac T2, cleared by any site that may write
// either.
typedef struct CopyHeld
{
    const DfFunc *dP;
    int store;
    int t1;
    int t2;
} CopyHeld;

// Steps the copy's held bit over one site.
static void
copyStep(const CopyHeld *hP, int site, DfWord *setP)
{
const DfWord *mayP;

    if( site == hP->store )
    {
        setP[0] = 1;
        return;
    }
    mayP = hP->dP->sitesP[site].mayP;
    if( setHas(mayP, hP->t1) || setHas(mayP, hP->t2) )
    {
        setP[0] = 0;
    }
}

// Gives the copy's held bit at block bP's end from the bit at its start.
static void
copyTransfer(void *ctxP, const Block *bP, const DfWord *inP, DfWord *outP)
{
const CopyHeld *hP;
int s;

    hP = ctxP;
    outP[0] = inP[0];
    for( s = hP->dP->blockSiteP[bP->id]; s < hP->dP->blockSiteP[bP->id + 1]; s++ )
    {
        copyStep(hP, s, outP);
    }
}

// Returns nonzero when an indirection may go through word l, as gen.c's
// pointerWordOf decides.
// In a program of several banks only a word of the function's frame
// qualifies, since an indirect reaches the current bank alone and a static
// or run-time word may be placed in another.
// In the generation for bank 0 any word qualifies, each such rename noted
// (copyRename) so that generation is not kept for several banks.
static int
copyThrough(const DfFunc *dP, int l)
{
    return ( !gProgram.multiBank || (dP->locsP[l].cls == DFC_OWN) || gOptCopyRenameAnyBank );
}

// Makes each site that reads T2 without writing it, plainly or as the
// address of an indirection, read T1, after a split rewritten as
// `lac T1; dac T2` at store.
// This needs every path to the site to have passed the store with nothing
// since that may write T1 or T2.
// Returns the number of sites rewritten.
// Given markP, one char a site, it rewrites nothing.
// It sets the char of each site it would rewrite and returns their count.
static int
copyRename(DfFunc *dP, int store, int t1, int t2, char *markP)
{
CopyHeld h;
DfProblem problem;
DfResult *resP;
DfWord none;
DfWord set;
const Operand *oP;
Insn *iP;
char text[128];
int changed;
int b;
int s;

    // The skips the inline access writes end its blocks, so loops.c's
    // indirection through a copy, within a block, would leave the store
    // through T2 after them.
    h.dP = dP;
    h.store = store;
    h.t1 = t1;
    h.t2 = t2;
    none = 0;
    problem.forward = 1;
    problem.meet = DF_INTERSECT;
    problem.bits = 1;
    problem.boundaryP = &none;
    problem.transferP = copyTransfer;
    problem.ctxP = &h;
    resP = dfSolve(dP->flowP, &problem);
    changed = 0;
    for( b = 0; b < dP->flowP->count; b++ )
    {
        if( dP->flowP->blocksPP[b]->isAsm )
        {
            continue;
        }
        set = resP->inPP[b][0];
        for( s = dP->blockSiteP[b]; s < dP->blockSiteP[b + 1]; s++ )
        {
            iP = dP->sitesP[s].insnP;
            oP = iP->operandP;
            if( (set & 1) && (dP->sitesP[s].memLoc == t2) && !iP->deleted && !iP->raw && iP->infoP && !(iP->flags & (INSN_KEEP | INSN_TAIL)) && oP
                && (iP->infoP->role == ROLE_MEM) && !(iP->infoP->flags & OPF_INDIRECT) && (oP->indirect || ((iP->infoP->reads & LOC_MEM) && !(iP->infoP->writes & LOC_MEM)))
                && (!oP->indirect || copyThrough(dP, t1)) )
            {
                if( markP )
                {
                    markP[s] = 1;
                }
                else
                {
                    if( oP->indirect && (dP->locsP[t1].cls != DFC_OWN) && !gOptCopyRenameAnyBank )
                    {
                        genNoteStaticPtr();
                    }
                    snprintf(text, sizeof(text), ( oP->indirect?"i %s":"%s" ), dP->locsP[t1].nameP);
                    runsHolding(iP);
                    emitSetInsn(iP, iP->opP, treeStrdup(text));
                }
                changed++;
            }
            copyStep(&h, s, &set);
        }
    }
    dfResultFree(resP, dP->flowP->count);
    return changed;
}

// A backward problem over one bit, true while T is live, with the reads a
// rename would take, the marked ones, left out.
typedef struct CopyLive
{
    const DfFunc *dP;
    const char *markP;
    int t;
} CopyLive;

// Steps T's live bit back over one site.
static void
copyLiveStep(const CopyLive *lP, int site, DfWord *setP)
{
const DfSite *sP;

    sP = &lP->dP->sitesP[site];
    if( setHas(sP->mustP, lP->t) )
    {
        setP[0] = 0;
    }
    if( setHas(sP->readsP, lP->t) && !lP->markP[site] )
    {
        setP[0] = 1;
    }
}

// Gives T's live bit at block bP's start from the bit at its end.
static void
copyLiveTransfer(void *ctxP, const Block *bP, const DfWord *afterP, DfWord *beforeP)
{
const CopyLive *lP;
int s;

    lP = ctxP;
    beforeP[0] = afterP[0];
    for( s = lP->dP->blockSiteP[bP->id + 1] - 1; s >= lP->dP->blockSiteP[bP->id]; s-- )
    {
        copyLiveStep(lP, s, beforeP);
    }
}

// Returns nonzero when T is dead after the store once the marked sites no
// longer read it, so the dead code may take the copy's dac T.
// A read the rename does not reach, a call's or the function's end keeping
// T live, would leave the copy in place and W live the longer for nothing.
static int
copyStoreDies(const DfFunc *dP, int store, int t, const char *markP)
{
CopyLive l;
DfProblem problem;
DfResult *resP;
DfWord boundary;
DfWord set;
int block;
int s;

    l.dP = dP;
    l.markP = markP;
    l.t = t;
    boundary = setHas(dP->exitLiveP, t);
    problem.forward = 0;
    problem.meet = DF_UNION;
    problem.bits = 1;
    problem.boundaryP = &boundary;
    problem.transferP = copyLiveTransfer;
    problem.ctxP = &l;
    resP = dfSolve(dP->flowP, &problem);
    block = dP->sitesP[store].blockP->id;
    set = resP->outPP[block][0];
    for( s = dP->blockSiteP[block + 1] - 1; s > store; s-- )
    {
        copyLiveStep(&l, s, &set);
    }
    dfResultFree(resP, dP->flowP->count);
    return ( set == 0 );
}

// Returns nonzero when the site is a plain, direct opP of a word a fact may
// name.
static int
copyHalf(const DfFunc *dP, const DfSite *sP, const char *opP)
{
const Insn *iP;

    iP = sP->insnP;
    return ( !iP->deleted && !iP->raw && iP->opP && (strcmp(iP->opP, opP) == 0) && iP->operandP && !iP->operandP->indirect
             && !(iP->flags & (INSN_KEEP | INSN_TAIL)) && (sP->memLoc >= 0) && !dP->locsP[sP->memLoc].noFact );
}

// Makes the reads of a temporary T that a copy `lac W; dac T` fills read W
// where every path to them has passed the copy with neither written since
// (copyRename).
// The dead code then takes the dac T, and the lac W when AC is not read.
// Returns the number of copies whose reads it renamed.
// Notes:
// - A copy is renamed only when T is then dead after it (copyStoreDies).
//   Otherwise the dac T would stay, and W be kept live the longer.
// - The invariant pass leaves such a copy where it hoists the value an
//   inline byte store copied, as in `lac t6; dac t2; ... ior t2`.
// - The two must be neighbors in one block, so AC holds W at the dac on
//   every path.
// - A word a copy of this round renamed, or was renamed to, waits for the
//   next round, whose sites name what the code then reads.
static int
copyTemps(DfFunc *dP)
{
const DfSite *sP;
const DfSite *nP;
const DfLoc *wP;
const DfLoc *tP;
char *usedP;
char *markP;
int changed;
int s;

    usedP = calloc((size_t)dP->locCount + 1, 1);
    markP = malloc((size_t)dP->siteCount + 1);
    if( !usedP || !markP )
    {
        diagFatal("out of memory");
    }
    changed = 0;
    for( s = 0; (s + 1) < dP->siteCount; s++ )
    {
        sP = &dP->sitesP[s];
        nP = &dP->sitesP[s + 1];
        if( (sP->blockP != nP->blockP) || sP->blockP->isAsm || !copyHalf(dP, sP, "lac") || !copyHalf(dP, nP, "dac") || (sP->memLoc == nP->memLoc)
            || usedP[sP->memLoc] || usedP[nP->memLoc] )
        {
            continue;
        }
        wP = &dP->locsP[sP->memLoc];
        tP = &dP->locsP[nP->memLoc];
        if( (tP->cls != DFC_OWN) || (tP->part != 't') || tP->escaped
            || ((wP->cls != DFC_OWN) && (wP->cls != DFC_FRAME) && (wP->cls != DFC_STATIC) && (wP->cls != DFC_RUNTIME)) )
        {
            continue;
        }
        memset(markP, 0, (size_t)dP->siteCount + 1);
        if( (copyRename(dP, s + 1, sP->memLoc, nP->memLoc, markP) > 0) && copyStoreDies(dP, s + 1, nP->memLoc, markP) )
        {
            copyRename(dP, s + 1, sP->memLoc, nP->memLoc, NULL);
            usedP[sP->memLoc] = 1;
            usedP[nP->memLoc] = 1;
            changed++;
        }
    }
    free(usedP);
    free(markP);
    return changed;
}

// Rewrites a byte address split again as `lac T1; dac T2`, under -O.
// This needs every path to it to have passed a split of the same address
// with nothing since that may write its operands, its T or IO.
// Returns the number of splits rewritten.
static int
byteReuse(DfFunc *dP)
{
ByteSplit *splitsP;
SplitHeld h;
DfProblem problem;
DfResult *resP;
DfWord none;
DfWord set;
ByteSplit *aP;
ByteSplit *bP;
DfState *stP;
Insn *iP;
int count;
int changed;
int block;
int last;
int next;
int b;
int s;
int i;
int j;

    // The first split may be byteSplitAt's or byteSplitBare's, one whose lac
    // the propagation took.
    // The second loses its add, cli and rcr.
    // It leaves what the split left, AC and T2 holding the word address and
    // IO's sign the half, unwritten since the first.
    // The flag stays as it was, since an address's add never overflows.
    // T2's reads are then made T1's (copyRename), and the dead code takes
    // the copy.
    splitsP = malloc(((size_t)dP->siteCount + 1) * sizeof(ByteSplit));
    if( !splitsP )
    {
        diagFatal("out of memory");
    }
    count = 0;
    dfFacts(dP);
    for( b = 0; b < dP->flowP->count; b++ )
    {
        if( dP->flowP->blocksPP[b]->isAsm )
        {
            continue;
        }
        stP = dfFactsEnter(dP, dP->flowP->blocksPP[b]);
        last = dP->blockSiteP[b + 1];
        next = dP->blockSiteP[b];
        for( s = dP->blockSiteP[b]; s < last; s++ )
        {
            if( (s >= next) && (byteSplitAt(dP, s, last, &splitsP[count]) || (stP && byteSplitBare(dP, stP, s, last, &splitsP[count]))) )
            {
                next = splitsP[count].store + 1;
                count++;
            }
            if( stP )
            {
                dfFactsStep(dP, stP, s);
            }
        }
        if( stP )
        {
            dfFactsLeave(stP);
        }
    }
    changed = 0;
    for( i = 0; i < count; i++ )
    {
        aP = &splitsP[i];
        if( aP->first < 0 )
        {
            continue;
        }
        h.dP = dP;
        h.sP = aP;
        none = 0;
        problem.forward = 1;
        problem.meet = DF_INTERSECT;
        problem.bits = 1;
        problem.boundaryP = &none;
        problem.transferP = splitTransfer;
        problem.ctxP = &h;
        resP = NULL;
        for( j = 0; j < count; j++ )
        {
            bP = &splitsP[j];
            if( (j == i) || (bP->first < 0) || !splitSame(dP, aP, bP) )
            {
                continue;
            }
            if( !resP )
            {
                resP = dfSolve(dP->flowP, &problem);
            }
            block = dP->sitesP[bP->first].blockP->id;
            set = resP->inPP[block][0];
            for( s = dP->blockSiteP[block]; s < bP->first; s++ )
            {
                splitStep(&h, s, &set);
            }
            if( !(set & 1) )
            {
                continue;
            }
            iP = dP->sitesP[bP->first].insnP;
            runsHolding(iP);
            emitSetInsn(iP, "lac", dP->sitesP[aP->store].insnP->argP);
            if( bP->add >= 0 )
            {
                runsHolding(dP->sitesP[bP->add].insnP);
                dP->sitesP[bP->add].insnP->deleted = 1;
            }
            // In a split with no lac, the cli has become the lac T1.
            if( !bP->bare )
            {
                dP->sitesP[bP->store - 2].insnP->deleted = 1;
            }
            dP->sitesP[bP->store - 1].insnP->deleted = 1;
            if( bP->t != aP->t )
            {
                copyRename(dP, bP->store, aP->t, bP->t, NULL);
            }
            // Its sites form no split after the rewrite.
            // The rest wait for a round over the rewritten list.
            bP->first = -1;
            changed++;
        }
        if( resP )
        {
            dfResultFree(resP, dP->flowP->count);
        }
        if( changed > 0 )
        {
            break;
        }
    }
    free(splitsP);
    return changed;
}

// A byte loaded again.

// One load of a char through its byte address, leaving the char in AC, in
// one of three forms:
// - `lac A; jda __ldb`, the default's and -Os's.
// - jda __ldb alone, a bare load, the propagation having taken the lac A
//   where AC already held A's value.
// - The inline load's value part, `lac i T; spi i; rar 9s; and [0777]`,
//   after its split (gen.c's inlineLoadByte).
//   byteReuse may make T an earlier split's.
// Its key is where its address is.
// That is A's location, or for a literal address (lac [c]) the literal's
// text, or inline T's location with IO's sign the half.
// A bare load has one entry for each word the value facts give AC's value
// at its jda.
typedef struct ByteLoad
{
    int first;                  // its first site
    int last;                   // its last, the jda or the and
    int isInline;
    int loc;                    // its key's location, -1 a literal
    const char *litP;           // the literal's text, NULL none
    int cls;                    // its class, the loads of one key
} ByteLoad;

// A forward problem over the locations, those that hold the char one of a
// class's loads left, the address and the char unchanged since.
// Each load's last site adds AC.
// A site that may write the key's location, or IO for an inline load, or a
// word a pointer may reach empties it.
// dac W adds W and lac W adds AC where the other is held, and any other
// write drops the location written.
// It is joined by intersection.
// __ldb itself writes only AC and IO (bytes.am1), its words being no
// location any code names.
typedef struct ReloadHeld
{
    const DfFunc *dP;
    const ByteLoad *loadP;      // the class's first load, for its key
    const char *genP;           // by site, a load of the class ends here
    const char *kindP;          // by site, as the pass found it, an RK_
    DfWord *aliasP;             // the words a pointer may reach
} ReloadHeld;

// A site's kind to the problem, taken before any rewrite, so each class
// is solved over the list as the pass found it.
enum
{
    RK_OTHER,
    RK_LDB,                     // jda __ldb
    RK_DAC,                     // dac W, W a word no rule excludes
    RK_LAC                      // lac W, the same
};

// Returns nonzero when the site is a direct call of __ldb.
static int
ldbCall(const DfFunc *dP, int s)
{
const Insn *iP;
const Operand *oP;

    iP = dP->sitesP[s].insnP;
    oP = iP->operandP;
    return ( !iP->raw && iP->infoP && (strcmp(iP->opP, "jda") == 0) && oP && !oP->indirect && (oP->kind == OPND_ROUTINE) && oP->baseP && (strcmp(oP->baseP, "__ldb") == 0) );
}

// Returns nonzero when every instruction of a load from first to last is
// one the pass may read and rewrite, and the first not one a skip passes
// over.
// None may be KEEP, as a volatile read is, a tail, parked, or an __asm line.
static int
loadPlain(const DfFunc *dP, int first, int last)
{
const Insn *iP;
int s;

    for( s = first; s <= last; s++ )
    {
        iP = dP->sitesP[s].insnP;
        if( iP->deleted || iP->raw || !iP->infoP || (iP->flags & (INSN_KEEP | INSN_TAIL | INSN_PARK)) )
        {
            return 0;
        }
    }
    return !dP->sitesP[first].insnP->afterSkip;
}

// Returns nonzero when the site's instruction is opP with the operand text
// argP, NULL for none.
static int
siteIs(const DfFunc *dP, int s, const char *opP, const char *argP)
{
const Insn *iP;

    iP = dP->sitesP[s].insnP;
    if( iP->raw || !iP->opP || (strcmp(iP->opP, opP) != 0) )
    {
        return 0;
    }
    if( !argP )
    {
        return ( iP->argP == NULL );
    }
    return ( iP->argP && (strcmp(iP->argP, argP) == 0) );
}

// Adds a load to the list, growing it.
static void
loadAdd(ByteLoad **listPP, int *countP, int *capP, const ByteLoad *lP)
{
    if( *countP >= *capP )
    {
        *capP = ( (*capP > 0)?(*capP * 2):64 );
        *listPP = realloc(*listPP, (size_t)*capP * sizeof(ByteLoad));
        if( !*listPP )
        {
            diagFatal("out of memory");
        }
    }
    (*listPP)[(*countP)++] = *lP;
}

// Adds the loads that start at site s of a block whose sites end before
// end, stP holding the value facts before s, or NULL when they are not
// known.
// Returns the site after the load, or s + 1 when none starts there.
static int
loadsAt(const DfFunc *dP, const DfState *stP, int s, int end, ByteLoad **listPP, int *countP, int *capP)
{
const Insn *iP;
const Operand *oP;
ByteLoad load;
int vn;
int l;

    load.isInline = 0;
    load.loc = -1;
    load.litP = NULL;
    load.cls = -1;
    iP = dP->sitesP[s].insnP;
    oP = iP->operandP;
    // An inline load is `lac i T; spi i; rar 9s; and [0777]`, T one of the
    // function's temporaries, the rar a block entered from the skip alone,
    // and the and one entered from the skip and the rar alone.
    if( ((s + 1) < end) && ((s + 3) < dP->siteCount) && !iP->raw && iP->opP && (strcmp(iP->opP, "lac") == 0) && oP && oP->indirect && ownTemp(dP, dP->sitesP[s].memLoc)
        && siteIs(dP, s + 1, "spi i", NULL) && siteIs(dP, s + 2, "rar", "9s") && siteIs(dP, s + 3, "and", "[0000777]") && loadPlain(dP, s, s + 3)
        && (dP->sitesP[s + 2].blockP->predCount == 1) && (dP->sitesP[s + 3].blockP->predCount == 2)
        && (dP->sitesP[s + 2].blockP->firstP == dP->sitesP[s + 2].insnP) && (dP->sitesP[s + 3].blockP->firstP == dP->sitesP[s + 3].insnP) )
    {
        load.first = s;
        load.last = s + 3;
        load.isInline = 1;
        load.loc = dP->sitesP[s].memLoc;
        loadAdd(listPP, countP, capP, &load);
        return s + 4;
    }
    // `lac A; jda __ldb`, A a word no rule excludes or a literal.
    if( ((s + 1) < end) && ldbCall(dP, s + 1) && iP->argP && !iP->raw && (strcmp(iP->opP, "lac") == 0) && oP && !oP->indirect && loadPlain(dP, s, s + 1) )
    {
        load.first = s;
        load.last = s + 1;
        l = dP->sitesP[s].memLoc;
        if( (l >= DFL_WORDS) && !dP->locsP[l].noFact )
        {
            load.loc = l;
            loadAdd(listPP, countP, capP, &load);
        }
        else if( (l < 0) && (oP->kind == OPND_ADDR) )
        {
            load.litP = iP->argP;
            loadAdd(listPP, countP, capP, &load);
        }
        return s + 2;
    }
    // A jda __ldb alone has an entry for each word holding AC's value.
    if( ldbCall(dP, s) && stP && loadPlain(dP, s, s) )
    {
        load.first = s;
        load.last = s;
        vn = dfFactsLoc(stP, DFL_AC);
        for( l = DFL_WORDS; (vn != 0) && (l < dP->locCount); l++ )
        {
            if( !ownTemp(dP, l) && !dP->locsP[l].noFact && (dfFactsLoc(stP, l) == vn) )
            {
                load.loc = l;
                loadAdd(listPP, countP, capP, &load);
            }
        }
        return s + 1;
    }
    return s + 1;
}

// Returns nonzero when two loads read through the same key.
static int
loadSame(const ByteLoad *aP, const ByteLoad *bP)
{
    if( aP->isInline != bP->isInline )
    {
        return 0;
    }
    if( aP->litP || bP->litP )
    {
        return ( aP->litP && bP->litP && (strcmp(aP->litP, bP->litP) == 0) );
    }
    return ( aP->loc == bP->loc );
}

// Returns nonzero when a site other than a jda __ldb may change the class's
// char.
// It may do so by writing the key's location, IO for an inline key, which
// holds the half, or a word a pointer may reach.
static int
reloadKills(const ReloadHeld *hP, int site)
{
const DfSite *sP;
int kill;
int w;

    sP = &hP->dP->sitesP[site];
    kill = ( (hP->loadP->loc >= 0) && setHas(sP->mayP, hP->loadP->loc) );
    if( hP->loadP->isInline && setHas(sP->mayP, DFL_IO) )
    {
        kill = 1;
    }
    for( w = 0; (w < hP->dP->words) && !kill && !gOptByteReloadStale; w++ )
    {
        kill = ( (sP->mayP[w] & hP->aliasP[w]) != 0 );
    }
    return kill;
}

// Steps the set of locations holding the class's char over one site.
static void
reloadStep(const ReloadHeld *hP, int site, DfWord *setP)
{
const DfFunc *dP;
const DfSite *sP;
int words;
int acHeld;
int wHeld;
int w;
int l;

    dP = hP->dP;
    sP = &dP->sitesP[site];
    words = dP->words;
    acHeld = setHas(setP, DFL_AC);
    l = sP->memLoc;
    wHeld = ( (l >= 0) && setHas(setP, l) );
    if( hP->kindP[site] == RK_LDB )
    {
        setDrop(setP, DFL_AC);
        setDrop(setP, DFL_IO);
    }
    else
    {
        if( reloadKills(hP, site) )
        {
            for( w = 0; w < words; w++ )
            {
                setP[w] = 0;
            }
        }
        else
        {
            for( w = 0; w < words; w++ )
            {
                setP[w] &= ~sP->mayP[w];
            }
            // A copy carries the char between AC and a word.
            if( (hP->kindP[site] == RK_DAC) && acHeld )
            {
                setP[l / DF_WORD_BITS] |= ( (DfWord)1 << (l % DF_WORD_BITS) );
            }
            if( (hP->kindP[site] == RK_LAC) && wHeld )
            {
                setP[DFL_AC / DF_WORD_BITS] |= ( (DfWord)1 << (DFL_AC % DF_WORD_BITS) );
            }
        }
    }
    if( hP->genP[site] )
    {
        setP[DFL_AC / DF_WORD_BITS] |= ( (DfWord)1 << (DFL_AC % DF_WORD_BITS) );
    }
}

// Gives the locations holding the char at block bP's end from those at its
// start.
static void
reloadTransfer(void *ctxP, const Block *bP, const DfWord *inP, DfWord *outP)
{
const ReloadHeld *hP;
int s;

    hP = ctxP;
    memcpy(outP, inP, (size_t)hP->dP->words * sizeof(DfWord));
    for( s = hP->dP->blockSiteP[bP->id]; s < hP->dP->blockSiteP[bP->id + 1]; s++ )
    {
        reloadStep(hP, s, outP);
    }
}

// Steps the valid bit over one site.
// Notes:
// - Under -O this is a forward problem over one bit, true while the class's
//   char is what the key's address holds.
//   A load of the class has been passed with nothing since that may change
//   it, though AC and every word may have been overwritten.
// - Each load's end sets the bit, and a site reloadKills takes clears it.
//   A jda __ldb clears an inline key's bit, since the call writes IO.
static void
validStep(const ReloadHeld *hP, int site, DfWord *setP)
{
    if( (hP->kindP[site] == RK_LDB)?hP->loadP->isInline:reloadKills(hP, site) )
    {
        setP[0] = 0;
    }
    if( hP->genP[site] )
    {
        setP[0] = 1;
    }
}

// Gives the valid bit at block bP's end from the bit at its start.
static void
validTransfer(void *ctxP, const Block *bP, const DfWord *inP, DfWord *outP)
{
const ReloadHeld *hP;
int s;

    hP = ctxP;
    outP[0] = inP[0];
    for( s = hP->dP->blockSiteP[bP->id]; s < hP->dP->blockSiteP[bP->id + 1]; s++ )
    {
        validStep(hP, s, outP);
    }
}

// The temporary's stores, a backward problem over one bit, true where a
// path from here reaches a load made lac t before any load that stores t.
// It is joined by union.
// A site's role is RT_STORE for the last site of a load left as it is,
// which may store t, and RT_READ for the first of one made lac t.
enum
{
    RT_NONE,
    RT_STORE,
    RT_READ
};

typedef struct ReloadNeed
{
    const DfFunc *dP;
    const char *roleP;
} ReloadNeed;

// Steps the need bit back over one site.
static void
needStep(const ReloadNeed *nP, int site, DfWord *setP)
{
    if( nP->roleP[site] == RT_STORE )
    {
        setP[0] = 0;
    }
    else if( nP->roleP[site] == RT_READ )
    {
        setP[0] = 1;
    }
}

// Gives the need bit at block bP's start from the bit at its end.
static void
needTransfer(void *ctxP, const Block *bP, const DfWord *inP, DfWord *outP)
{
const ReloadNeed *nP;
int s;

    nP = ctxP;
    outP[0] = inP[0];
    for( s = nP->dP->blockSiteP[bP->id + 1] - 1; s >= nP->dP->blockSiteP[bP->id]; s-- )
    {
        needStep(nP, s, outP);
    }
}

// Returns nonzero when every instruction of the load is as the pass found
// it, no rewrite of this class or another having touched it.
static int
loadIntact(const DfFunc *dP, const ByteLoad *lP)
{
int s;

    for( s = lP->first; s <= lP->last; s++ )
    {
        if( dP->sitesP[s].insnP->deleted )
        {
            return 0;
        }
    }
    return ( lP->isInline || ldbCall(dP, lP->last) );
}

// Makes lac t of a fresh temporary t, under -O, each of the class's loads
// that reloadRewrite left where no word holds the char but the address
// still does on every path (validP).
// Returns the number of loads made lac t.
static int
reloadTemp(DfFunc *dP, ReloadHeld *hP, const ByteLoad *loadsP, int count, int c, const char *doneP)
{
DfProblem problem;
DfResult *resP;
ReloadNeed need;
DfWord none;
DfWord set;
const ByteLoad *lP;
const char *tP;
char *roleP;
char *storeP;
int reads;
int block;
int first;
int i;
int s;

    // dac t is written after each load left as it is whose char may reach
    // one made lac t with no other such load between.
    // That is all of the class's loads left, or under
    // -fcontrol-byte-reload-temp-first only the first of them.
    // Every path to a lac t passes a load left as it is since the char was
    // last changed, because the first load of the class on that path can be
    // no other, as no word held the char and the address's was not known
    // before it.
    problem.forward = 1;
    problem.meet = DF_INTERSECT;
    problem.bits = 1;
    none = 0;
    problem.boundaryP = &none;
    problem.transferP = validTransfer;
    problem.ctxP = hP;
    resP = dfSolve(dP->flowP, &problem);
    roleP = calloc((size_t)dP->siteCount + 1, 1);
    storeP = calloc((size_t)dP->siteCount + 1, 1);
    if( !roleP || !storeP )
    {
        diagFatal("out of memory");
    }
    reads = 0;
    first = -1;
    for( i = 0; i < count; i++ )
    {
        lP = &loadsP[i];
        if( (lP->cls != c) || doneP[i] )
        {
            continue;
        }
        block = dP->sitesP[lP->first].blockP->id;
        set = resP->inPP[block][0];
        for( s = dP->blockSiteP[block]; s < lP->first; s++ )
        {
            validStep(hP, s, &set);
        }
        if( set && loadIntact(dP, lP) )
        {
            roleP[lP->first] = RT_READ;
            reads++;
        }
        else
        {
            // A load another class rewrote still leaves the char in AC.
            roleP[lP->last] = RT_STORE;
            if( (first < 0) || (lP->last < first) )
            {
                first = lP->last;
            }
        }
    }
    dfResultFree(resP, dP->flowP->count);
    if( reads > 0 )
    {
        need.dP = dP;
        need.roleP = roleP;
        problem.forward = 0;
        problem.meet = DF_UNION;
        problem.transferP = needTransfer;
        problem.ctxP = &need;
        resP = dfSolve(dP->flowP, &problem);
        for( block = 0; block < dP->flowP->count; block++ )
        {
            set = resP->outPP[block][0];
            for( s = dP->blockSiteP[block + 1] - 1; s >= dP->blockSiteP[block]; s-- )
            {
                if( (roleP[s] == RT_STORE) && (set || gOptByteReloadTempFirst) )
                {
                    storeP[s] = ( !gOptByteReloadTempFirst || (s == first) );
                }
                needStep(&need, s, &set);
            }
        }
        dfResultFree(resP, dP->flowP->count);
        tP = genNewTemp();
        optNoteTemp(tP);
        for( s = 0; s < dP->siteCount; s++ )
        {
            if( storeP[s] )
            {
                runsHolding(dP->sitesP[s].insnP);
                emitInsertAfter(dP->sitesP[s].insnP, "dac", tP);
            }
        }
        for( i = 0; i < count; i++ )
        {
            lP = &loadsP[i];
            if( (lP->cls != c) || (roleP[lP->first] != RT_READ) || doneP[i] )
            {
                continue;
            }
            for( s = lP->first; s <= lP->last; s++ )
            {
                runsHolding(dP->sitesP[s].insnP);
                if( s == lP->first )
                {
                    emitSetInsn(dP->sitesP[s].insnP, "lac", tP);
                }
                else
                {
                    dP->sitesP[s].insnP->deleted = 1;
                }
            }
        }
    }
    free(storeP);
    free(roleP);
    return reads;
}

// Rewrites one load where setP, the locations before its first site, holds
// its char.
// It deletes the load where AC holds the char, else makes its first site
// lac W of a word W that does and deletes the rest.
// Returns nonzero when rewritten.
static int
reloadRewrite(DfFunc *dP, const ByteLoad *lP, const DfWord *setP)
{
Insn *iP;
int held;
int s;
int l;

    // A load another class's key has already rewritten, as a bare one's
    // may, is left as it is.
    for( s = lP->first; s <= lP->last; s++ )
    {
        if( dP->sitesP[s].insnP->deleted )
        {
            return 0;
        }
    }
    if( !lP->isInline && !ldbCall(dP, lP->last) )
    {
        return 0;
    }
    held = -1;
    if( setHas(setP, DFL_AC) )
    {
        held = DFL_AC;
    }
    for( l = DFL_WORDS; (held < 0) && (l < dP->locCount); l++ )
    {
        if( setHas(setP, l) )
        {
            held = l;
        }
    }
    if( held < 0 )
    {
        return 0;
    }
    for( s = lP->first; s <= lP->last; s++ )
    {
        iP = dP->sitesP[s].insnP;
        runsHolding(iP);
        if( (s == lP->first) && (held != DFL_AC) )
        {
            emitSetInsn(iP, "lac", dP->locsP[held].nameP);
        }
        else
        {
            iP->deleted = 1;
        }
    }
    return 1;
}

// Returns nonzero when the list holds two instructions or more that may be
// a byte load's, jda __ldb or the inline load's spi i.
// The pass's graph and sets are built only then, which for most of a
// program's functions they are not.
static int
reloadCandidates(const Insn *codeP)
{
const Insn *iP;
int n;

    n = 0;
    for( iP = codeP; iP && (n < 2); iP = iP->nextP )
    {
        if( iP->deleted || iP->raw || !iP->opP )
        {
            continue;
        }
        if( ((strcmp(iP->opP, "jda") == 0) && iP->argP && (strcmp(iP->argP, "__ldb") == 0)) || (strcmp(iP->opP, "spi i") == 0) )
        {
            n++;
        }
    }
    return ( n >= 2 );
}

// Rewrites a char loaded again through an unchanged address where every
// path to it has passed a load of it.
// Nothing since may write the address, IO for an inline load, or a word a
// pointer may reach.
// Returns the number of loads rewritten.
static int
byteReload(DfFunc *dP)
{
ByteLoad *loadsP;
ReloadHeld h;
DfProblem problem;
DfResult *resP;
DfWord *noneP;
DfWord *setP;
DfState *stP;
const DfLoc *locP;
const Insn *iP;
char *genP;
char *kindP;
char *doneP;
int count;
int cap;
int temps;
int classes;
int members;
int changed;
int block;
int last;
int b;
int c;
int s;
int i;
int j;
int l;

    // The load is deleted where AC still holds the char, as with a test's
    // skip between in a || chain.
    // Otherwise it is made lac W of a word holding it, as after c = *p.
    // That saves 2 words and about 115 us a call at the default and -Os, and
    // 4 words and 30 us inline.
    // The common subexpressions take no load with a call or a skip in it,
    // which each form has.
    // Loads are classed by key, and every class is taken in one pass, since
    // a rewrite leaves AC and every word as the load left them, so what
    // another class's problem holds still holds, and no fact a bare load's
    // key rests on changes.
    // Under -O a load no word holds the char for, whose address still holds
    // it, is made lac t of a temporary (reloadTemp).
    loadsP = NULL;
    count = 0;
    cap = 0;
    // The value facts are built only for a jda __ldb with no lac before it
    // in its block, the one form that needs them.
    for( b = 0; (b < dP->flowP->count) && !dP->factsP; b++ )
    {
        for( s = dP->blockSiteP[b]; s < dP->blockSiteP[b + 1]; s++ )
        {
            if( ldbCall(dP, s) && ((s == dP->blockSiteP[b]) || !siteIs(dP, s - 1, "lac", dP->sitesP[s - 1].insnP->argP)) )
            {
                dfFacts(dP);
                break;
            }
        }
    }
    for( b = 0; b < dP->flowP->count; b++ )
    {
        if( dP->flowP->blocksPP[b]->isAsm )
        {
            continue;
        }
        stP = ( dP->factsP?dfFactsEnter(dP, dP->flowP->blocksPP[b]):NULL );
        last = dP->blockSiteP[b + 1];
        s = dP->blockSiteP[b];
        while( s < last )
        {
            // An inline load spans the blocks its skip makes.
            j = loadsAt(dP, stP, s, last, &loadsP, &count, &cap);
            for( ; s < j; s++ )
            {
                if( stP && (s < last) )
                {
                    dfFactsStep(dP, stP, s);
                }
            }
        }
        if( stP )
        {
            dfFactsLeave(stP);
        }
    }
    classes = 0;
    for( i = 0; i < count; i++ )
    {
        for( j = 0; (j < i) && (loadsP[i].cls < 0); j++ )
        {
            if( loadSame(&loadsP[j], &loadsP[i]) )
            {
                loadsP[i].cls = loadsP[j].cls;
            }
        }
        if( loadsP[i].cls < 0 )
        {
            loadsP[i].cls = classes++;
        }
    }
    changed = 0;
    genP = calloc((size_t)dP->siteCount + 1, 1);
    noneP = calloc((size_t)dP->words, sizeof(DfWord));
    setP = calloc((size_t)dP->words, sizeof(DfWord));
    h.aliasP = calloc((size_t)dP->words, sizeof(DfWord));
    if( !genP || !noneP || !setP || !h.aliasP )
    {
        diagFatal("out of memory");
    }
    // The words a pointer may reach, as dataflow.c's buildSites takes them.
    h.aliasP[DFL_OTHER / DF_WORD_BITS] |= ( (DfWord)1 << (DFL_OTHER % DF_WORD_BITS) );
    for( l = DFL_WORDS; l < dP->locCount; l++ )
    {
        locP = &dP->locsP[l];
        if( (locP->cls == DFC_STATIC) || (locP->cls == DFC_ABS) || (locP->cls == DFC_FRAME) || ((locP->cls == DFC_OWN) && locP->escaped) )
        {
            h.aliasP[l / DF_WORD_BITS] |= ( (DfWord)1 << (l % DF_WORD_BITS) );
        }
    }
    kindP = calloc((size_t)dP->siteCount + 1, 1);
    doneP = calloc((size_t)count + 1, 1);
    if( !kindP || !doneP )
    {
        diagFatal("out of memory");
    }
    for( s = 0; s < dP->siteCount; s++ )
    {
        iP = dP->sitesP[s].insnP;
        l = dP->sitesP[s].memLoc;
        if( ldbCall(dP, s) )
        {
            kindP[s] = RK_LDB;
        }
        else if( !iP->raw && iP->opP && iP->operandP && !iP->operandP->indirect && (l >= DFL_WORDS) && !dP->locsP[l].noFact )
        {
            if( strcmp(iP->opP, "dac") == 0 )
            {
                kindP[s] = RK_DAC;
            }
            else if( strcmp(iP->opP, "lac") == 0 )
            {
                kindP[s] = RK_LAC;
            }
        }
    }
    h.dP = dP;
    h.genP = genP;
    h.kindP = kindP;
    for( c = 0; c < classes; c++ )
    {
        members = 0;
        memset(genP, 0, (size_t)dP->siteCount + 1);
        for( i = 0; i < count; i++ )
        {
            if( loadsP[i].cls == c )
            {
                if( members == 0 )
                {
                    h.loadP = &loadsP[i];
                }
                genP[loadsP[i].last] = 1;
                members++;
            }
        }
        if( members < 2 )
        {
            continue;
        }
        problem.forward = 1;
        problem.meet = DF_INTERSECT;
        problem.bits = dP->locCount;
        problem.boundaryP = noneP;
        problem.transferP = reloadTransfer;
        problem.ctxP = &h;
        resP = dfSolve(dP->flowP, &problem);
        for( i = 0; i < count; i++ )
        {
            if( loadsP[i].cls != c )
            {
                continue;
            }
            block = dP->sitesP[loadsP[i].first].blockP->id;
            memcpy(setP, resP->inPP[block], (size_t)dP->words * sizeof(DfWord));
            for( s = dP->blockSiteP[block]; s < loadsP[i].first; s++ )
            {
                reloadStep(&h, s, setP);
            }
            doneP[i] = (char)reloadRewrite(dP, &loadsP[i], setP);
            changed += doneP[i];
        }
        dfResultFree(resP, dP->flowP->count);
        if( (gGenOpt == OPT_SPEED) && gOptByteReloadTemp )
        {
            temps = reloadTemp(dP, &h, loadsP, count, c, doneP);
            gFnCounts[OPT_BYTE_RELOAD_TEMP] += temps;
            changed += temps;
        }
    }
    free(doneP);
    free(kindP);
    free(h.aliasP);
    free(setP);
    free(noneP);
    free(genP);
    free(loadsP);
    return changed;
}

// Returns nonzero for an add [0] that no rule keeps and no skip may pass
// over.
static int
addZeroFree(const Insn *iP)
{
const Operand *oP;

    if( iP->deleted || iP->raw || !iP->opP || !iP->infoP || iP->afterSkip || (iP->flags & (INSN_KEEP | INSN_TAIL)) )
    {
        return 0;
    }
    oP = iP->operandP;
    return ( (strcmp(iP->infoP->nameP, "add") == 0) && oP && !oP->indirect && (oP->kind == OPND_CONST) && ((oP->bits & WORD_MASK) == 0) );
}

// Deletes each add [0] whose next instruction is an add or a mul.
// Returns the number deleted.
// Notes:
// - An add [0] only makes a -0 in AC +0.
//   add Y and mul Y give the same AC, IO and overflow flag from -0 as from
//   +0 for every Y, and add [0] itself never sets the flag.
//   The F15D handbook says so, and a probe of each kind of operand confirms
//   it.
// - The next instruction is the one the add [0] falls into, labels passed
//   over, since a jump to one of them does not pass the add [0].
// - An add [0] a skip may pass over stays, since without it the skip would
//   pass the next instruction instead.
// - This runs once the rounds are done, so that the range facts first
//   delete what they can show is never -0.
//   No later round then sees a run whose value was computed with the add [0]
//   computed without it.
static int
add0Next(Insn *codeP)
{
Insn *iP;
Insn *nP;
const char *opP;
int deleted;

    markSkipped(codeP);
    deleted = 0;
    for( iP = codeP; iP; iP = iP->nextP )
    {
        if( !addZeroFree(iP) )
        {
            continue;
        }
        for( nP = iP->nextP; nP && (nP->deleted || nP->commentP || (!nP->opP && nP->labelP)); nP = nP->nextP )
        {
        }
        if( !nP || nP->raw || !nP->opP || !nP->infoP )
        {
            continue;
        }
        opP = nP->infoP->nameP;
        if( (strcmp(opP, "add") == 0) || (strcmp(opP, "mul") == 0) )
        {
            iP->deleted = 1;
            deleted++;
        }
    }
    return deleted;
}

// The access through a pointer's old value, *p++.

// Returns nonzero for a word of the function's frame that no pointer,
// device, break or KEEP may reach.
// A floating routine's data word may still name it, a use the frame liveness
// models.
static int
stepWord(const DfFunc *dP, int l)
{
const DfLoc *lP;

    if( l < DFL_WORDS )
    {
        return 0;
    }
    lP = &dP->locsP[l];
    return ( (lP->cls == DFC_OWN) && !lP->fescaped && !lP->noFact && !lP->keepNamed && !lP->isVolatile && !lP->shared );
}

// Puts the locations live after site into liveP, a frame word by the frame
// liveness and any other location by the liveness.
static void
liveAfter(const DfFunc *dP, int site, DfWord *liveP, DfWord *frameP)
{
int b;
int s;
int w;

    b = dP->sitesP[site].blockP->id;
    memcpy(liveP, dP->liveP->outPP[b], (size_t)dP->words * sizeof(DfWord));
    for( s = dP->blockSiteP[b + 1] - 1; s > site; s-- )
    {
        for( w = 0; w < dP->words; w++ )
        {
            liveP[w] = ( (liveP[w] & ~dP->sitesP[s].mustP[w]) | dP->sitesP[s].readsP[w] );
        }
    }
    fliveAfter(dP, site, frameP);
    for( w = 0; w < dP->words; w++ )
    {
        liveP[w] = ( (liveP[w] & ~dP->frameP[w]) | (frameP[w] & dP->frameP[w]) );
    }
}

// Returns nonzero when the step of p may be moved to after this site, one
// that surely goes on to the next and neither reads nor writes p.
static int
stepPasses(const DfSite *sP, int p)
{
const Insn *iP;

    iP = sP->insnP;
    if( iP->raw || !iP->infoP || iP->isSkip || (iP->flags & INSN_TAIL) || (strcmp(iP->opP, "hlt") == 0) )
    {
        return 0;
    }
    if( iP->infoP->flags & (OPF_SKIP | OPF_JUMP | OPF_CALL | OPF_IOT) )
    {
        return 0;
    }
    return ( gOptPostStepAny || (!setHas(sP->readsP, p) && !setHas(sP->mayP, p)) );
}

// Returns nonzero when the site reads t only as its operand's word, plainly
// or as the address of an indirection, so that its operand may name another
// word.
static int
stepReads(const Insn *codeP, const DfSite *sP, int t)
{
const Insn *iP;
const Operand *oP;

    iP = sP->insnP;
    oP = iP->operandP;
    if( iP->afterSkip || (iP->flags & (INSN_KEEP | INSN_PARK)) || (sP->memLoc != t) || !oP || (oP->kind == OPND_OPAQUE) )
    {
        return 0;
    }
    if( (iP->infoP->role != ROLE_MEM) || (iP->infoP->flags & OPF_INDIRECT) )
    {
        return 0;
    }
    if( !oP->indirect && (!(iP->infoP->reads & LOC_MEM) || (iP->infoP->writes & LOC_MEM)) )
    {
        return 0;
    }
    return !groupNames(codeP, iP);
}

// Makes the access at site s, idx p / sub [1] / dac t with t read after it,
// one through p itself with p's step after it.
// Returns the last site it used, or -1 when it changed nothing.
static int
postStepAt(DfFunc *dP, const Insn *codeP, int s, DfWord *liveP, DfWord *frameP)
{
const DfSite *pP;
const DfSite *uP;
const DfSite *tP;
unsigned long one;
const char *nameP;
char text[128];
Insn *iP;
int useLast;
int uses;
int last;
int drop;
int byIo;
int p;
int t;
int k;

    last = dP->blockSiteP[dP->sitesP[s].blockP->id + 1];
    if( s + 3 >= last )
    {
        return -1;
    }
    pP = &dP->sitesP[s];
    uP = &dP->sitesP[s + 1];
    tP = &dP->sitesP[s + 2];
    p = pP->memLoc;
    t = tP->memLoc;
    // t is often a word the floating code of the function uses too.
    // p may not be, since its step is moved, not only its reads renamed.
    if( !stepWord(dP, p) || dP->locsP[p].escaped || !stepWord(dP, t) || (p == t) || !plainOn(dP, pP, "idx", p) || !plainOn(dP, tP, "dac", t) || (tP->insnP->flags & INSN_PARK) )
    {
        return -1;
    }
    // Only a pointer's subtract has INSN_ADDR.
    // An int's may set the overflow flag, which its clear then reads.
    iP = uP->insnP;
    if( iP->deleted || iP->raw || !iP->infoP || (strcmp(iP->infoP->nameP, "sub") != 0) || !(iP->flags & INSN_ADDR) || (iP->flags & INSN_KEEP) || !poolBits(iP, &one) || (one != 1) )
    {
        return -1;
    }
    liveAfter(dP, s + 2, liveP, frameP);
    if( setHas(liveP, DFL_AC) || !setHas(liveP, t) || groupNames(codeP, pP->insnP) || groupNames(codeP, iP) || groupNames(codeP, tP->insnP) )
    {
        return -1;
    }
    // Every read of t, up to where t is dead, with p unchanged and unread.
    drop = !setHas(liveP, p);
    uses = 0;
    useLast = -1;
    for( k = s + 3; setHas(liveP, t); k++ )
    {
        if( (k >= last) || !stepPasses(&dP->sitesP[k], p) )
        {
            return -1;
        }
        if( setHas(dP->sitesP[k].readsP, t) )
        {
            if( !stepReads(codeP, &dP->sitesP[k], t) )
            {
                return -1;
            }
            uses++;
            useLast = k;
        }
        liveAfter(dP, k, liveP, frameP);
    }
    if( useLast < 0 )
    {
        return -1;
    }
    // The step goes to the first place past them where AC is dead, since idx
    // leaves the new p there.
    // It is never put inside an unsigned group, whose short form would
    // delete it.
    byIo = 0;
    k = useLast;
    if( !drop && !gOptPostStepAny )
    {
        while( setHas(liveP, DFL_AC) || groupNames(codeP, dP->sitesP[k].insnP) )
        {
            k++;
            if( (k >= last) || !stepPasses(&dP->sitesP[k], p) )
            {
                byIo = 1;
                break;
            }
            liveAfter(dP, k, liveP, frameP);
        }
    }
    if( byIo )
    {
        // AC is needed all the way, so the value waits in IO while p steps.
        k = useLast;
        iP = dP->sitesP[k].insnP;
        liveAfter(dP, k, liveP, frameP);
        if( (uses != 1) || setHas(liveP, DFL_IO) || (strcmp(iP->infoP->nameP, "lac") != 0) || !iP->operandP->indirect )
        {
            return -1;
        }
    }
    nameP = dP->locsP[p].nameP;
    for( s += 3; s <= useLast; s++ )
    {
        iP = dP->sitesP[s].insnP;
        if( setHas(dP->sitesP[s].readsP, t) )
        {
            snprintf(text, sizeof(text), ( iP->operandP->indirect?"i %s":"%s" ), nameP);
            runsHolding(iP);
            emitSetInsn(iP, ( byIo?"lio":iP->opP ), treeStrdup(text));
        }
    }
    pP->insnP->deleted = 1;
    uP->insnP->deleted = 1;
    tP->insnP->deleted = 1;
    if( !drop )
    {
        iP = dP->sitesP[k].insnP;
        runsHolding(iP);
        iP = emitInsertAfter(iP, "idx", nameP);
        iP->nodeP = pP->insnP->nodeP;
        if( byIo )
        {
            iP = emitInsertAfter(iP, "lai", NULL);
            iP->nodeP = pP->insnP->nodeP;
        }
    }
    return k;
}

// Rewrites each access through a pointer's old value, which the generator
// writes as idx p / sub [1] / dac t / lac i t, as lac i p with idx p after
// it.
// That is 2 words and 20 us fewer, or 1 and 15 us where AC is needed and the
// value waits in IO, lio i p / idx p / lai.
// Returns the number of accesses rewritten.
// Notes:
// - p and t are words of the function's frame that nothing else reaches, so
//   no store, call or break sees p's step made late, and an indirection may
//   go through p in any bank.
// - Where p is not read again its step is dropped.
// - It takes the IO liveness of the parking, since the liveness proper has
//   every call and return read IO.
// - A word the recursion stack saves around a call is not live for that
//   alone (gDfFliveStackThrough).
// - Accesses that overlap, as in *d++ = *s++, wait for the next round, whose
//   sites name what the code then reads.
static int
postSteps(DfFunc *dP, const Insn *codeP)
{
DfWord *liveP;
DfWord *frameP;
int changed;
int used;
int b;
int s;

    liveP = malloc((size_t)dP->words * sizeof(DfWord));
    frameP = malloc((size_t)dP->words * sizeof(DfWord));
    if( !liveP || !frameP )
    {
        diagFatal("out of memory");
    }
    parkIoLiveness(dP);
    gDfFliveStackThrough = 1;
    dfFrameLiveness(dP);
    gDfFliveStackThrough = 0;
    changed = 0;
    for( b = 0; b < dP->flowP->count; b++ )
    {
        if( dP->flowP->blocksPP[b]->isAsm )
        {
            continue;
        }
        for( s = dP->blockSiteP[b]; s < dP->blockSiteP[b + 1]; s++ )
        {
            used = postStepAt(dP, codeP, s, liveP, frameP);
            if( used >= 0 )
            {
                changed++;
                s = used;
            }
        }
    }
    free(frameP);
    free(liveP);
    return changed;
}

// What dap and dip ignore.

// The most instructions before a dap or a dip that are judged as one.
#define PART_CHAIN 12

// Puts in *resultP what the instruction makes of AC holding a, for a shift or
// rotate of AC and an and, ior or xor of a pool literal.
// Returns zero for any other.
static int
partStep(const Insn *iP, unsigned long a, unsigned long *resultP)
{
const Operand *oP;
unsigned long k;

    oP = iP->operandP;
    if( oP && !oP->indirect && (oP->kind == OPND_SHIFT) )
    {
        return optShift(iP->infoP->nameP, a, (int)oP->bits, resultP);
    }
    return ( poolBits(iP, &k) && optLogic(iP->infoP->nameP, a, k, resultP) );
}

// Returns the left turn of AC, 0 to 17 places, that leaves the same bits of
// the mask as sites first to last do, or -1 when none does.
static int
partTurn(const DfFunc *dP, int first, int last, unsigned long mask)
{
unsigned long imagesP[19];
unsigned long a;
int turn;
int i;
int s;

    // Each instruction makes each bit from at most one bit of AC and a
    // constant, by exclusive or, so together they are known by what they make
    // of 0 and of each bit alone.
    for( i = 0; i < 19; i++ )
    {
        imagesP[i] = ( (i < 18)?(1UL << i):0 );
        for( s = first; s <= last; s++ )
        {
            if( !partStep(dP->sitesP[s].insnP, imagesP[i], &imagesP[i]) )
            {
                return -1;
            }
        }
    }
    for( turn = 0; turn < 18; turn++ )
    {
        for( i = 0; i < 19; i++ )
        {
            optShift("ral", ( (i < 18)?(1UL << i):0 ), turn, &a);
            if( (a ^ imagesP[i]) & mask )
            {
                break;
            }
        }
        if( i == 19 )
        {
            return turn;
        }
    }
    return -1;
}

// Returns the instruction that stores the part of a word an and or an ior of
// a pool literal clears or sets, dap or dip, or NULL when iP is neither.
static const char *
partFillOp(const Insn *iP)
{
unsigned long k;
int sets;

    if( !iP->infoP || iP->raw || !poolBits(iP, &k) )
    {
        return NULL;
    }
    sets = ( strcmp(iP->infoP->nameP, "ior") == 0 );
    if( !sets && (strcmp(iP->infoP->nameP, "and") != 0) )
    {
        return NULL;
    }
    if( !sets )
    {
        k ^= WORD_MASK;
    }
    return ( (k == 07777UL)?"dap":((k == 0770000UL)?"dip":NULL) );
}

// Returns nonzero when the list holds a dap, a dip, or an and or ior that
// one may replace, so a function with none builds no graph for them.
static int
partStores(const Insn *codeP)
{
const Insn *iP;

    for( iP = codeP; iP; iP = iP->nextP )
    {
        if( iP->deleted || iP->raw || !iP->opP )
        {
            continue;
        }
        if( (strcmp(iP->opP, "dap") == 0) || (strcmp(iP->opP, "dip") == 0) || (gOptPartFill && partFillOp(iP)) )
        {
            return 1;
        }
    }
    return 0;
}

// Rewrites lac x; and [k]; dac x, the dac at site s and AC dead after it, as
// cla; dap x or cla; dip x, where k clears just that part, and an ior that
// sets it with law i 0 for the cla.
// That is a word and 15 us fewer.
// Returns nonzero when it did.
// Notes:
// - With no lac, AC having the word already, the and and the dac stay,
//   since nothing here says that the word holds what AC did.
static int
partFillAt(DfFunc *dP, const Insn *codeP, int s)
{
const char *opP;
const char *loadOpP;
Insn *loadP;
Insn *maskP;
Insn *storeP;
char text[16];

    if( (s - 2) < dP->blockSiteP[dP->sitesP[s].blockP->id] )
    {
        return 0;
    }
    loadP = dP->sitesP[s - 2].insnP;
    maskP = dP->sitesP[s - 1].insnP;
    storeP = dP->sitesP[s].insnP;
    if( !smallPlain(loadP) || !smallPlain(maskP) || !smallPlain(storeP) || (strcmp(loadP->infoP->nameP, "lac") != 0) ||
        !loadP->argP || !storeP->argP || (strcmp(loadP->argP, storeP->argP) != 0) )
    {
        return 0;
    }
    opP = partFillOp(maskP);
    if( !opP || groupNames(codeP, loadP) || groupNames(codeP, maskP) || groupNames(codeP, storeP) )
    {
        return 0;
    }
    runsHolding(loadP);
    runsHolding(maskP);
    runsHolding(storeP);
    irLoadForm(( (strcmp(maskP->infoP->nameP, "ior") == 0)?WORD_MASK:0 ), &loadOpP, text, sizeof(text));
    emitSetInsn(loadP, loadOpP, ( text[0]?treeStrdup(text):NULL ));
    maskP->deleted = 1;
    emitSetInsn(storeP, opP, storeP->argP);
    return 1;
}

// Returns the first site that surely leads to site s with no other way in
// between.
// A label whose jumps the range facts took away still starts a block, so the
// walk goes on into the block above where that is the only way in.
static int
straightFrom(const DfFunc *dP, int s)
{
const Block *bP;
const Block *pP;

    for( bP = dP->sitesP[s].blockP; !bP->isEntry && !bP->setjmpRet && (bP->predCount == 1); bP = pP )
    {
        pP = bP->predPP[0];
        if( (pP->id != (bP->id - 1)) || (pP->succCount != 1) || pP->isAsm )
        {
            break;
        }
    }
    return dP->blockSiteP[bP->id];
}

// Trims the instructions before the dap or dip at site s, AC dead after it.
// Returns nonzero when it changed any.
static int
partTrimAt(DfFunc *dP, const Insn *codeP, int s)
{
unsigned long mask;
unsigned long a;
char text[8];
Insn *iP;
int first;
int start;
int turn;
int k;

    mask = ( (strcmp(dP->sitesP[s].insnP->infoP->nameP, "dap") == 0)?07777UL:0770000UL );
    start = straightFrom(dP, s);
    for( first = s; (first > start) && ((s - first) < PART_CHAIN); first-- )
    {
        iP = dP->sitesP[first - 1].insnP;
        if( !smallPlain(iP) || !partStep(iP, 0, &a) || groupNames(codeP, iP) )
        {
            break;
        }
    }
    // The longest run that is one turn of AC or none, where that is shorter.
    for( ; first < s; first++ )
    {
        turn = partTurn(dP, first, s - 1, mask);
        if( (turn >= 0) && ((s - first) > ((turn != 0)?1:0)) )
        {
            break;
        }
    }
    if( first == s )
    {
        return 0;
    }
    for( k = first; k < s; k++ )
    {
        iP = dP->sitesP[k].insnP;
        runsHolding(iP);
        if( (k == first) && (turn != 0) )
        {
            snprintf(text, sizeof(text), "%ds", ( (turn <= 9)?turn:(18 - turn) ));
            emitSetInsn(iP, ( (turn <= 9)?"ral":"rar" ), treeStrdup(text));
        }
        else
        {
            iP->deleted = 1;
        }
    }
    return 1;
}

// Deletes the masks, turns and shifts of AC that a dap or a dip after them
// ignores, or makes them the one turn that leaves the part it stores, and
// makes a clear or a set of a part a dap or a dip.
// Returns the number of stores trimmed, and adds those made to *filledP.
// Notes:
// - AC must be dead after the store, since what was trimmed is then missing
//   from it.
// - An add is never passed over, since a bit above the part can carry around
//   into it.
// - It runs once the common subexpressions have taken what they will, since
//   a masked value used twice is better kept whole.
static int
partTrim(DfFunc *dP, const Insn *codeP, long *filledP)
{
const DfSite *sP;
DfWord *liveP;
const char *opP;
int changed;
int b;
int s;
int w;

    liveP = malloc((size_t)dP->words * sizeof(DfWord));
    if( !liveP )
    {
        diagFatal("out of memory");
    }
    changed = 0;
    for( b = 0; b < dP->flowP->count; b++ )
    {
        if( dP->flowP->blocksPP[b]->isAsm )
        {
            continue;
        }
        memcpy(liveP, dP->liveP->outPP[b], (size_t)dP->words * sizeof(DfWord));
        for( s = dP->blockSiteP[b + 1] - 1; s >= dP->blockSiteP[b]; s-- )
        {
            sP = &dP->sitesP[s];
            opP = ( (!sP->insnP->raw && sP->insnP->infoP)?sP->insnP->infoP->nameP:"" );
            if( strcmp(opP, "hlt") == 0 )
            {
                // A halt reads everything, as the dead code takes it.
                memset(liveP, 0xff, (size_t)dP->words * sizeof(DfWord));
            }
            if( gOptPartFill && (strcmp(opP, "dac") == 0) && !sP->insnP->deleted && (gOptPartFillLive || !setHas(liveP, DFL_AC)) )
            {
                *filledP += partFillAt(dP, codeP, s);
            }
            else if( gOptPartTrim && ((strcmp(opP, "dap") == 0) || (strcmp(opP, "dip") == 0)) && !sP->insnP->deleted && (gOptPartTrimLive || !setHas(liveP, DFL_AC)) )
            {
                changed += partTrimAt(dP, codeP, s);
            }
            for( w = 0; w < dP->words; w++ )
            {
                liveP[w] = ( (liveP[w] & ~sP->mustP[w]) | sP->readsP[w] );
            }
        }
    }
    free(liveP);
    return changed;
}

// Runs the passes that only delete, when the rounds end at their cap, until
// none changes anything.
// They are the unreached blocks, the dead code, and a skip with its jmp to
// the next word, which the cap would leave with the load that fed it.
// None can undo another's deletion, so these rounds end.
static void
tidyAfterCap(const char *nameP, int fn, Insn *codeP, int clears)
{
const Flow *flowP;
DfFunc *dP;
int changed;

    do
    {
        flowP = irBuildFlow(nameP, fn, codeP);
        changed = 0;
        if( gOptPropagate )
        {
            changed = deleteUnreached(flowP);
            gFnCounts[OPT_BLOCK_UNREACHED] += changed;
        }
        if( changed == 0 )
        {
            markSkipped(codeP);
            if( gOptDeadCode )
            {
                dP = dfBuild(flowP);
                if( gOptDeadIgnoreEscape )
                {
                    ignoreEscapes(dP);
                }
                dfLiveness(dP);
                changed = deleteDead(dP, clears);
                gFnCounts[OPT_DEAD_DELETED] += changed;
                dfFree(dP);
            }
            if( changed == 0 )
            {
                changed = skipJumpNext(codeP);
            }
        }
    } while( changed > 0 );
}

// Runs the rounds over one function's list until a round changes nothing,
// each pass in a round taken only when the ones before it changed nothing.
static void
rounds(const char *nameP, int fn, Insn *codeP, int clears)
{
const Flow *flowP;
DfFunc *dP;
long filled;
int deleted;
int changed;
int round;

    // The passes of a round, in order:
    // - The unreached blocks, deleted first.
    // - The propagation over a graph and facts built anew.
    // - The dead code over the liveness.
    // - A skip and its jmp to the next word (skipJumpNext).
    // - The small folds (smallFolds).
    // - The add's operands swapped over the frame liveness (addSwap).
    // - An indirection through a copy made through the word copied.
    // - The common subexpressions.
    // - The range facts' rewrites.
    // - A byte address split again reused, under -O.
    // - A char loaded again.
    // - Last, when clears is set, a jmp sent past a test the range facts
    //   decide (loopsThread), a zero stored by dzm (zeroDzm), under -O a
    //   copy's reads renamed (copyTemps), and an access through *p++ made
    //   before p's step (postSteps), and what a dap or dip ignores before it
    //   trimmed (partTrim).
    // Rounds that reach the cap end with tidyAfterCap.
    // The dead code takes a flag clear, and the range facts a cla, only when
    // clears is set (deadCandidate, loopsRanges).
    if( (gGenOpt != OPT_O0) && (gOptPropagate || gOptDeadCode || gOptConstPair || gOptAndPair || gOptByteReuse || gOptByteReload || gOptJmpNext || gOptCmaCancel || gGenRoundOnce || gOptSymOffset || gOptAddSwap || gOptCse || gLoopsRange || gLoopsInduction || gOptDzm || gOptCopyRename || gOptPostStep || gOptPartTrim || gOptPartFill) )
    {
        for( round = 0; round < gOptRounds; round++ )
        {
            flowP = irBuildFlow(nameP, fn, codeP);
            if( gOptPropagate )
            {
                deleted = deleteUnreached(flowP);
                if( deleted > 0 )
                {
                    gFnCounts[OPT_BLOCK_UNREACHED] += deleted;
                    continue;
                }
            }
            markSkipped(codeP);
            changed = 0;
            if( gOptPropagate )
            {
                dP = dfBuild(flowP);
                dfFacts(dP);
                changed = propagate(dP);
                dfFree(dP);
            }
            if( (changed == 0) && gOptDeadCode )
            {
                dP = dfBuild(flowP);
                if( gOptDeadIgnoreEscape )
                {
                    ignoreEscapes(dP);
                }
                dfLiveness(dP);
                changed = deleteDead(dP, clears);
                gFnCounts[OPT_DEAD_DELETED] += changed;
                dfFree(dP);
            }
            if( (changed == 0) && gOptJmpNext )
            {
                changed = skipJumpNext(codeP);
            }
            if( (changed == 0) && (gOptConstPair || gOptAndPair || gOptCmaCancel || gGenRoundOnce || gGenFloatReload) )
            {
                dP = dfBuild(flowP);
                changed = smallFolds(dP, codeP, 0);
                dfFree(dP);
            }
            if( (changed == 0) && gOptAddSwap )
            {
                dP = dfBuild(flowP);
                gDfFliveStackThrough = 1;
                dfFrameLiveness(dP);
                gDfFliveStackThrough = 0;
                changed = addSwap(dP, codeP);
                gFnCounts[OPT_ADD_SWAPPED] += changed;
                dfFree(dP);
            }
            if( (changed == 0) && gLoopsInduction )
            {
                dP = dfBuild(flowP);
                changed = loopsIndirectCopy(dP, gFnCounts);
                dfFree(dP);
            }
            if( (changed == 0) && gOptCse )
            {
                dP = dfBuild(flowP);
                changed = cseRound(dP);
                dfFree(dP);
            }
            if( (changed == 0) && gOptSymOffset )
            {
                dP = dfBuild(flowP);
                changed = smallFolds(dP, codeP, 1);
                dfFree(dP);
            }
            if( (changed == 0) && gLoopsRange )
            {
                dP = dfBuild(flowP);
                changed = loopsRanges(dP, gFnCounts, clears);
                // Where the range facts' rewrites changed nothing, their
                // facts still hold for the threading.
                if( (changed == 0) && clears && gLoopsThread )
                {
                    changed = loopsThread(dP, gFnCounts);
                }
                dfFree(dP);
            }
            if( (changed == 0) && (gGenOpt == OPT_SPEED) && gOptByteReuse )
            {
                dP = dfBuild(flowP);
                changed = byteReuse(dP);
                gFnCounts[OPT_BYTE_REUSE] += changed;
                dfFree(dP);
            }
            if( (changed == 0) && gOptByteReload && reloadCandidates(codeP) )
            {
                dP = dfBuild(flowP);
                changed = byteReload(dP);
                gFnCounts[OPT_BYTE_RELOAD] += changed;
                dfFree(dP);
            }
            if( (changed == 0) && clears && gOptDzm )
            {
                dP = dfBuild(flowP);
                dfLiveness(dP);
                changed = zeroDzm(dP, codeP);
                gFnCounts[OPT_ZERO_DZM] += changed;
                dfFree(dP);
            }
            // Last, and in the last rounds only, after the loop passes and
            // the IO parking, which a copy renamed earlier would deny their
            // use of it.
            // It also runs after the dzm, so a large function's rounds that
            // reach the cap do not lose that rule to this one.
            // It runs under -O alone.
            // A word kept live the longer may change how the frames' words
            // are shared, and at the default that can cost a word.
            if( (changed == 0) && clears && gOptCopyRename && (gGenOpt == OPT_SPEED) )
            {
                dP = dfBuild(flowP);
                changed = copyTemps(dP);
                gFnCounts[OPT_COPY_RENAMED] += changed;
                dfFree(dP);
            }
            // Also in the last rounds only, since the induction variables
            // take a pointer's idx where it stands as the loop's step.
            if( (changed == 0) && clears && gOptPostStep )
            {
                dP = dfBuild(flowP);
                changed = postSteps(dP, codeP);
                gFnCounts[OPT_POST_STEP] += changed;
                dfFree(dP);
            }
            if( (changed == 0) && clears && (gOptPartTrim || gOptPartFill) && partStores(codeP) )
            {
                dP = dfBuild(flowP);
                dfLiveness(dP);
                filled = 0;
                changed = partTrim(dP, codeP, &filled);
                gFnCounts[OPT_PART_TRIMMED] += changed;
                gFnCounts[OPT_PART_FILLED] += filled;
                changed += (int)filled;
                dfFree(dP);
            }
            if( changed == 0 )
            {
                break;
            }
        }
        if( (round == gOptRounds) && gOptJmpNext )
        {
            tidyAfterCap(nameP, fn, codeP, clears);
        }
    }
}

// Runs the rounds, the flag clears left to the range facts.
void
optRounds(const char *nameP, int fn, Insn *codeP)
{
    rounds(nameP, fn, codeP, 0);
}

// Runs the passes on one function's list above -O0, then gives back the
// temporaries no code names at the end.
void
optFunction(const char *nameP, int fn, Insn *codeP)
{
int unroll;
int changes;
int made;

    memset(gFnCounts, 0, sizeof(gFnCounts));
    gCseTemps = 0;
    loopsBegin();
    optRounds(nameP, fn, codeP);
    // While a loop pass keeps a change, the loop passes run again.
    // Each change is followed by rounds that tidy it (loops.c).
    // The induction variables run first, the invariant code when they have
    // nothing left, and under -O unrolling when neither has.
    unroll = ( gLoopsUnroll && (gGenOpt == OPT_SPEED) );
    if( (gGenOpt != OPT_O0) && (gLoopsInduction || gLoopsInvariant || unroll) )
    {
        for( changes = 0; changes < OPT_LOOP_CHANGES; changes++ )
        {
            if( gLoopsInduction && loopsInduction(nameP, fn, codeP, gFnCounts) )
            {
                continue;
            }
            if( gLoopsInvariant && loopsInvariant(nameP, fn, codeP, gFnCounts) )
            {
                continue;
            }
            if( unroll && loopsUnroll(nameP, fn, codeP, gFnCounts) )
            {
                continue;
            }
            break;
        }
    }
    // The IO parking runs last, after every pass that moves code, such as an
    // invariant hoisted or a loop unrolled.
    // No later move then carries a parked value across a write of IO.
    // The rounds then tidy what it leaves.
    if( (gGenOpt != OPT_O0) && gOptIoPark )
    {
        changes = ioPark(nameP, fn, codeP);
        if( changes > 0 )
        {
            gFnCounts[OPT_IO_PARKED] += changes;
            optRounds(nameP, fn, codeP);
        }
    }
    // The last rounds' dead code takes a flag clear no reader needs, and
    // they store a zero by dzm.
    if( gGenOpt != OPT_O0 )
    {
        rounds(nameP, fn, codeP, 1);
    }
    if( (gGenOpt != OPT_O0) && gOptAdd0Next )
    {
        gFnCounts[OPT_ADD0_NEXT] += add0Next(codeP);
    }
    // After every rule that knows __fld and __fst by name.
    if( (gGenOpt == OPT_SPEED) && gGenFloatInline && gFloatAllowed )
    {
        made = floatInline(codeP);
        gFloatMade |= (made > 0);
        gFnCounts[OPT_FLOAT_INLINE] += made;
    }
    cseDropTemps(codeP);
    countsRecord(nameP);
}

// A trial's snapshot.

struct OptSnap
{
    int count;
    Insn **insnsPP;             // every entry of the list, in order
    Insn *savedP;               // and what each held
    char *changedP;             // each run's changed mark, in genRuns' order
    long counts[OPT_RULE_COUNT];
    int cseTemps;
    int temps;
};

// Returns a snapshot of the list's entries, the counts and the temporaries.
OptSnap *
optSnapTake(Insn *codeP)
{
const GenRun *gP;
OptSnap *sP;
Insn *iP;
int n;

    sP = calloc(1, sizeof(OptSnap));
    if( !sP )
    {
        diagFatal("out of memory");
    }
    for( n = 0, iP = codeP; iP; iP = iP->nextP )
    {
        n++;
    }
    sP->count = n;
    sP->insnsPP = malloc((size_t)(n + 1) * sizeof(Insn *));
    sP->savedP = malloc((size_t)(n + 1) * sizeof(Insn));
    if( !sP->insnsPP || !sP->savedP )
    {
        diagFatal("out of memory");
    }
    for( n = 0, iP = codeP; iP; iP = iP->nextP, n++ )
    {
        sP->insnsPP[n] = iP;
        sP->savedP[n] = *iP;
    }
    for( n = 0, gP = genRuns(); gP; gP = gP->nextP )
    {
        n++;
    }
    sP->changedP = malloc((size_t)(n + 1));
    if( !sP->changedP )
    {
        diagFatal("out of memory");
    }
    for( n = 0, gP = genRuns(); gP; gP = gP->nextP, n++ )
    {
        sP->changedP[n] = (char)gP->changed;
    }
    memcpy(sP->counts, gFnCounts, sizeof(gFnCounts));
    sP->cseTemps = gCseTemps;
    sP->temps = genTempCount();
    return sP;
}

// Puts the list back as the snapshot found it, each entry's contents, its
// link included, so every entry a rewrite added falls out of the list, and
// the runs' changed marks.
void
optSnapRestore(OptSnap *sP)
{
int n;

    for( n = 0; n < sP->count; n++ )
    {
        *sP->insnsPP[n] = sP->savedP[n];
    }
    genRunsRestore(sP->changedP);
    memcpy(gFnCounts, sP->counts, sizeof(gFnCounts));
    gCseTemps = sP->cseTemps;
    genTempReset(sP->temps);
}

// Frees the snapshot sP.
void
optSnapFree(OptSnap *sP)
{
    free(sP->insnsPP);
    free(sP->savedP);
    free(sP->changedP);
    free(sP);
}
