// loops.c - c1's loop passes on the intermediate form, run in optFunction's
// rounds above -O0, once the other passes have nothing left to do.
//
// The range facts' rewrites are each no worse in time or in words, so every
// level above -O0 takes them.
// The shifts are the exception, and they are ranked per level.
// The rewrites are:
// - An add [0] whose AC cannot be -0 is deleted.
//   This happens after a signed product that fits a word or cannot be
//   negative, and anywhere else the facts show no -0 to make +0.
// - A multiply by a constant becomes shifts and at most one add, subtract
//   or cma.
//   This needs the product, and every step towards it, to fit, and the
//   operand not to be -0, which mul would make +0 and sal keep.
// - A skip the intervals decide is deleted, or deleted with what it skips.
//   A comparison's szo, when the subtract cannot overflow, takes its cma
//   with it, and an unsigned add's szo takes its and.
//   An unsigned subtract's sma leaves its adds unreached.
// - An 18-bit unsigned's wide sequence, a group gen.c records (emit.h),
//   becomes a short form where the operands are below 2^17.
//   Its flag clear goes where the flag is clear already.
// A KEEP instruction, an __asm line and an instruction a skip may pass
// over are never touched.
//
// The induction variables are taken one loop's counter at a time, the
// innermost loop first.
// Each run computing an address or a product from the counter becomes a
// word stepped next to it.
// The end test becomes sas on such a word or an isp count.
// For a counter stepped by an invariant word, the end test compares the
// stepped address against the address of the counter's end, where the facts
// show neither wraps.
// The counter's step goes, and its last value is stored where the loop ends
// if it is read there.
// Each rewrite is tried, applied, tidied by the rounds, measured over the
// function, and kept only when the level's rule takes it.
// Otherwise the list is put back as it was.
// A loop that holds an __asm statement gets the isp count alone, where no
// __asm statement of the loop names the counter.
//
// The invariant code runs once the induction variables have nothing left.
// A run of gen.c's that reads nothing the loop may write, and no register
// or temporary it did not write itself, is computed once into a temporary.
// It goes in the preheader of the outermost loop it may leave, and each run
// of its expression there is made a load of the temporary.
// The rewrite is tried and kept as the induction variables' rewrites are.
// A run hoisted holds no call, and its skips and jumps, such as a
// conversion's sma / jmp, stay within it.
// Nothing hoisted can then fault on a turn the loop never makes.
// A division, whose run ends in its jsp __fdiv, stays in the loop.
//
// Unrolling runs under -O alone, once neither pass above has anything left.
// An innermost loop whose turns are known, at least 2, its body at most 16
// words with no call, has its body copied after itself, by 4 or 2, so its
// end test runs once a group of turns.
// The leftover turns run first, the loop entered at the copy that leaves
// just them.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "diag.h"
#include "emit.h"
#include "gen.h"
#include "loops.h"
#include "opt.h"
#include "tree.h"
#include "types.h"

int gLoopsRange = 1;
int gLoopsShiftNegZero = 0;
int gLoopsUnsWide = 0;
int gLoopsInduction = 1;
int gLoopsIspNoGuard = 0;
int gLoopsIvNoLast = 0;
int gLoopsIvWhole = 0;
int gLoopsIvAcAfterStep = 0;
int gLoopsVarBound = 1;
int gLoopsVarNoGuard = 0;
int gLoopsVarBoundWritten = 0;
int gLoopsWordStep = 1;
int gLoopsWordOffByOne = 0;
int gLoopsClaZero = 1;
int gLoopsClaZeroMz = 0;
int gLoopsSarZero = 1;
int gLoopsUnsAnchorAny = 0;
int gLoopsUnsLiveAny = 0;
int gLoopsUnsScratchAny = 0;
int gLoopsUnsIoAny = 0;
int gLoopsMulTwoStep = 1;
int gLoopsEnter = 1;
int gLoopsAsm = 1;
int gLoopsTrade = 1;
int gLoopsThread = 1;
int gLoopsThreadLiveReg = 0;
int gLoopsThreadFirstOnly = 0;

#define WORD_MASK 0777777UL
// An instruction's weight for bank 0's room (loopsWeigh) is this to the
// power of its innermost loop's depth, the depth taken as at most
// WEIGH_DEPTH.
#define WEIGH_BASE 8
#define WEIGH_DEPTH 4

// Returns the next entry that is not deleted or a comment, or NULL for none.
static Insn *
nextEntry(Insn *iP)
{
    for( iP = iP->nextP; iP && (iP->deleted || iP->commentP); iP = iP->nextP )
    {
    }
    return iP;
}

// Returns nonzero for an instruction no rewrite may touch.
static int
untouchable(const Insn *iP)
{
    return ( iP->deleted || iP->raw || !iP->infoP || (iP->flags & (INSN_KEEP | INSN_TAIL)) );
}

// Returns nonzero for "op ARG" with a shift count of count.
static int
isShift(const Insn *iP, const char *opP, int count)
{
    return ( !untouchable(iP) && (strcmp(iP->infoP->nameP, opP) == 0) && iP->operandP && (iP->operandP->kind == OPND_SHIFT) && ((int)iP->operandP->bits == count) );
}

// Returns nonzero for add [0].
static int
isAddZero(const Insn *iP)
{
const Operand *oP;

    oP = iP->operandP;
    return ( !untouchable(iP) && (strcmp(iP->infoP->nameP, "add") == 0) && oP && !oP->indirect && (oP->kind == OPND_CONST) && ((oP->bits & WORD_MASK) == 0) );
}

// A skip the ranges decide.

// Returns nonzero when the state before it decides the skip at site, and
// then sets *skipsP to whether it skips.
static int
skipDecided(DfFunc *dP, const DfRangeState *stP, int site, int *skipsP)
{
const char *opP;
const DfRange *rP;
DfRange m;
int cond;

    opP = dP->sitesP[site].insnP->infoP->nameP;
    if( strncmp(opP, "szo", 3) == 0 )
    {
        rP = &stP->rP[DFL_OV];
        if( rP->lo != rP->hi )
        {
            return 0;
        }
        cond = ( rP->lo == 0 );
    }
    else if( strncmp(opP, "sza sma", 7) == 0 )
    {
        // AC 0 or below, -0 with it.
        rP = &stP->rP[DFL_AC];
        if( rP->hi <= 0 )
        {
            cond = 1;
        }
        else if( (rP->lo > 0) && !rP->mz )
        {
            cond = 0;
        }
        else
        {
            return 0;
        }
    }
    else if( (strncmp(opP, "spa", 3) == 0) || (strncmp(opP, "sma", 3) == 0) || (strncmp(opP, "spi", 3) == 0) )
    {
        rP = &stP->rP[( (opP[2] == 'i')?DFL_IO:DFL_AC )];
        if( (rP->lo >= 0) && !rP->mz )
        {
            cond = 1;
        }
        else if( rP->hi < 0 )
        {
            cond = 0;
        }
        else
        {
            return 0;
        }
        // cond is the sign's being clear.
        // sma's is its being set.
        if( opP[1] == 'm' )
        {
            cond = !cond;
        }
    }
    else if( strncmp(opP, "sza", 3) == 0 )
    {
        rP = &stP->rP[DFL_AC];
        if( rP->nz )
        {
            // Its bits are not +0, the one word sza skips on.
            cond = 0;
        }
        else if( (rP->lo == 0) && (rP->hi == 0) && !rP->mz )
        {
            cond = 1;
        }
        else if( (rP->lo > 0) || (rP->hi < 0) )
        {
            cond = 0;
        }
        else
        {
            return 0;
        }
    }
    else if( (strcmp(opP, "sas") == 0) || (strcmp(opP, "sad") == 0) )
    {
        // Values apart have different bits.
        // The same one value, other than a 0 that may be -0, has the same
        // bits.
        rP = &stP->rP[DFL_AC];
        dfRangeOperand(dP, stP, site, &m);
        if( (rP->hi < m.lo) || (m.hi < rP->lo) )
        {
            cond = 0;
        }
        else if( (rP->lo == rP->hi) && (m.lo == m.hi) && (rP->lo == m.lo) && ((rP->lo != 0) || (!rP->mz && !m.mz)) )
        {
            cond = 1;
        }
        else
        {
            return 0;
        }
        // cond is the bits' being the same.
        // sad skips when they differ.
        if( opP[2] == 'd' )
        {
            cond = !cond;
        }
        *skipsP = cond;
        return 1;
    }
    else
    {
        return 0;
    }
    *skipsP = ( (strstr(opP, " i") != NULL)?!cond:cond );
    return 1;
}

// Returns nonzero when the instruction a skip at iP would pass over may be
// deleted with it.
// It must be one word, with no label before it, no data words after it,
// such as a call's, and no KEEP.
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

// Returns the rule a decided skip counts under.
// The rules are a comparison's szo before its cma, an unsigned add's szo
// before its and, an unsigned subtract's sma before its jmp and
// add [0377777], or any other.
static OptRule
skipRule(Insn *iP)
{
Insn *jP;
Insn *kP;
const char *opP;

    opP = iP->infoP->nameP;
    jP = nextEntry(iP);
    if( !jP || !jP->opP || !jP->infoP )
    {
        return OPT_RANGE_SKIP;
    }
    if( strcmp(opP, "szo") == 0 )
    {
        if( strcmp(jP->infoP->nameP, "cma") == 0 )
        {
            return OPT_RANGE_COMPARE;
        }
        if( (strcmp(jP->infoP->nameP, "and") == 0) && jP->operandP && (jP->operandP->kind == OPND_CONST) && ((jP->operandP->bits & WORD_MASK) == 0377777UL) )
        {
            return OPT_RANGE_UNSIGNED_WRAP;
        }
    }
    if( (strcmp(opP, "sma") == 0) && (strcmp(jP->infoP->nameP, "jmp") == 0) )
    {
        kP = nextEntry(jP);
        if( kP && kP->opP && kP->infoP && (strcmp(kP->infoP->nameP, "add") == 0) && kP->operandP && (kP->operandP->kind == OPND_CONST) && ((kP->operandP->bits & WORD_MASK) == 0377777UL) )
        {
            return OPT_RANGE_UNSIGNED_WRAP;
        }
    }
    return OPT_RANGE_SKIP;
}

// A multiply by a constant as shifts.

#define SEQ_MAX 6

// A candidate sequence, its mnemonics and operands, its time and words.
typedef struct Seq
{
    int count;
    const char *opsPP[SEQ_MAX];
    const char *argsPP[SEQ_MAX];
    int time;
    int words;
    int twoStep;                // shifted on both sides of x
} Seq;

// Appends an instruction to the sequence and counts its time and word.
static void
seqAdd(Seq *qP, const char *opP, const char *argP)
{
const OpInfo *infoP;

    qP->opsPP[qP->count] = opP;
    qP->argsPP[qP->count] = argP;
    qP->count++;
    infoP = irOpInfo(opP);
    qP->time += ( (infoP && (infoP->time > 0))?infoP->time:10 );
    qP->words++;
}

// Appends sal by n places, in steps of at most 9 as gen.c shifts.
static void
seqShift(Seq *qP, int n)
{
char text[8];
int step;

    while( n > 0 )
    {
        step = ( (n > 9)?9:n );
        snprintf(text, sizeof(text), "%ds", step);
        seqAdd(qP, "sal", treeStrdup(text));
        n -= step;
    }
}

// Returns nonzero when b is better than a at the level, a NULL a being
// none at all.
// Both are no worse than the code they replace.
static int
seqBetter(const Seq *aP, const Seq *bP)
{
    if( !aP )
    {
        return 1;
    }
    if( gGenOpt == OPT_SPACE )
    {
        return ( (bP->words < aP->words) || ((bP->words == aP->words) && (bP->time < aP->time)) );
    }
    return ( (bP->time < aP->time) || ((bP->time == aP->time) && (bP->words < aP->words)) );
}

// Returns nonzero when the candidate may replace code of the time and words
// given.
// At the default it must be no worse in either, under -O faster, and under
// -Os smaller.
static int
seqTaken(const Seq *qP, int time, int words)
{
    if( (qP->time <= time) && (qP->words <= words) && ((qP->time < time) || (qP->words < words)) )
    {
        return 1;
    }
    if( gGenOpt == OPT_SPEED )
    {
        return ( qP->time < time );
    }
    if( gGenOpt == OPT_SPACE )
    {
        return ( qP->words < words );
    }
    return 0;
}

// Returns nonzero when k is 2^m (p + 1) with n at least 1, or 2^m (p - 1)
// with n at least 2, p being 2^n and m at least 1.
// Sets *mP to m and *signP to the sign of p's partner.
// Notes:
// - A k that one step's forms take, p, p + 1 or p - 1, returns 0.
static int
twoStepOf(long k, long long p, int n, int *mP, int *signP)
{
long long j;
int m;

    if( k <= 0 )
    {
        return 0;
    }
    j = k;
    for( m = 0; (j % 2) == 0; m++ )
    {
        j /= 2;
    }
    if( m == 0 )
    {
        return 0;
    }
    if( (j == p + 1) && (n >= 1) )
    {
        *signP = 1;
    }
    else if( (j == p - 1) && (n >= 2) )
    {
        *signP = -1;
    }
    else
    {
        return 0;
    }
    *mP = m;
    return 1;
}

// Puts into *bestP the best sequence computing x * k from x in AC, x's word
// named xP, or NULL when AC's value is no word's, and x within ac.
// Returns nonzero when one is taken against the code's time and words.
static int
bestShifts(long k, const char *xP, const DfRange *acP, int time, int words, Seq *bestP)
{
const Seq *chosenP;
Seq q;
long long p;
long long lo;
long long hi;
int nonZero;
int sign;
int n;
int m;

    chosenP = NULL;
    nonZero = ( (acP->lo > 0) || (acP->hi < 0) );
    // Each form's steps must fit the word as the product does.
    for( n = 0; n <= 17; n++ )
    {
        p = ( 1LL << n );
        lo = (long long)acP->lo * p;
        hi = (long long)acP->hi * p;
        if( (lo < -DF_RANGE_MAX) || (hi > DF_RANGE_MAX) )
        {
            // 2^n x does not fit, nor do the larger n's.
            break;
        }
        memset(&q, 0, sizeof(q));
        if( (k == p) && (n >= 1) )
        {
            seqShift(&q, n);
        }
        else if( (k == p + 1) && (n >= 1) && xP )
        {
            seqShift(&q, n);
            seqAdd(&q, "add", xP);
        }
        else if( (k == p - 1) && (n >= 2) && xP )
        {
            seqShift(&q, n);
            seqAdd(&q, "sub", xP);
        }
        else if( k == -p )
        {
            // The cma of +0 is -0, made +0 unless x cannot be 0.
            seqShift(&q, n);
            seqAdd(&q, "cma", NULL);
            if( !nonZero )
            {
                seqAdd(&q, "add", "[0]");
            }
        }
        else if( (k == -(p - 1)) && (n >= 1) && xP )
        {
            // x - 2^n x, where a -0 from the cma of +0 plus +0 is +0.
            seqShift(&q, n);
            seqAdd(&q, "cma", NULL);
            seqAdd(&q, "add", xP);
        }
        else if( gLoopsMulTwoStep && xP && twoStepOf(k, p, n, &m, &sign) )
        {
            // (2^n x + x) 2^m or (2^n x - x) 2^m, each step's value no
            // larger than the product, which fits.
            seqShift(&q, n);
            seqAdd(&q, ( (sign > 0)?"add":"sub" ), xP);
            seqShift(&q, m);
            q.twoStep = 1;
        }
        else
        {
            continue;
        }
        if( seqTaken(&q, time, words) && seqBetter(chosenP, &q) )
        {
            *bestP = q;
            chosenP = bestP;
        }
    }
    return ( chosenP != NULL );
}

// Makes mul [k] at site, with its scl 9s, scl 8s and any add [0], shifts
// when the state before it allows.
// Returns the sites the group holds, which the caller steps, or 0 for none.
static int
mulShifted(DfFunc *dP, DfRangeState *stP, int site, long *countsP)
{
Insn *groupPP[4];
Insn *iP;
Insn *lastP;
const DfLoc *xlP;
const DfRange *acP;
const char *xP;
Seq best;
long long lo;
long long hi;
long k;
int mz;
int count;
int words;
int time;
int end;
int i;

    iP = dP->sitesP[site].insnP;
    if( untouchable(iP) || (strcmp(iP->infoP->nameP, "mul") != 0) || !iP->operandP || iP->operandP->indirect || (iP->operandP->kind != OPND_CONST) )
    {
        return 0;
    }
    end = dP->blockSiteP[dP->sitesP[site].blockP->id + 1];
    if( (site + 2 >= end) || !isShift(dP->sitesP[site + 1].insnP, "scl", 9) || !isShift(dP->sitesP[site + 2].insnP, "scl", 8) )
    {
        return 0;
    }
    groupPP[0] = iP;
    groupPP[1] = dP->sitesP[site + 1].insnP;
    groupPP[2] = dP->sitesP[site + 2].insnP;
    count = 3;
    if( (site + 3 < end) && isAddZero(dP->sitesP[site + 3].insnP) )
    {
        groupPP[3] = dP->sitesP[site + 3].insnP;
        count = 4;
    }
    else
    {
        // A signed product's add [0] was deleted, or this is an unsigned
        // product, whose and [0377777] needs the product's bits as mul
        // leaves them, so only a signed one is taken.
        if( (site + 3 < end) && !untouchable(dP->sitesP[site + 3].insnP) && (strcmp(dP->sitesP[site + 3].insnP->infoP->nameP, "and") == 0) )
        {
            return 0;
        }
    }
    acP = &stP->rP[DFL_AC];
    if( acP->mz && !gLoopsShiftNegZero )
    {
        // mul makes a -0 operand's product +0.
        // sal would keep the -0.
        return 0;
    }
    k = dfRangeValue(iP->operandP->bits, &mz);
    if( mz || (k == 0) || (k == 1) )
    {
        return 0;
    }
    lo = (long long)acP->lo * k;
    hi = (long long)acP->hi * k;
    if( (lo < -DF_RANGE_MAX) || (lo > DF_RANGE_MAX) || (hi < -DF_RANGE_MAX) || (hi > DF_RANGE_MAX) )
    {
        return 0;
    }
    // x's word, when AC holds its value and its bits are not -0.
    xP = NULL;
    if( (stP->rel == DFR_COPY) && (stP->relA >= DFL_WORDS) )
    {
        xlP = &dP->locsP[stP->relA];
        if( ((xlP->cls == DFC_OWN) || (xlP->cls == DFC_STATIC)) && (xlP->offset == 0) && !xlP->noFact && !stP->rP[stP->relA].mz )
        {
            xP = xlP->nameP;
        }
    }
    time = 0;
    words = 0;
    for( i = 0; i < count; i++ )
    {
        time += emitTime(groupPP[i]);
        words += groupPP[i]->infoP->words;
    }
    if( !bestShifts(k, xP, acP, time, words, &best) )
    {
        return 0;
    }
    // Into the group's words, one at a time, the rest deleted or added
    // after the last, each with the multiply's tree node.
    lastP = groupPP[count - 1];
    for( i = 0; i < best.count; i++ )
    {
        if( i < count )
        {
            emitSetInsn(groupPP[i], best.opsPP[i], best.argsPP[i]);
            groupPP[i]->isSkip = 0;
        }
        else
        {
            lastP = emitInsertAfter(lastP, best.opsPP[i], best.argsPP[i]);
            lastP->nodeP = iP->nodeP;
        }
    }
    for( i = best.count; i < count; i++ )
    {
        groupPP[i]->deleted = 1;
    }
    countsP[OPT_RANGE_MUL_SHIFTED]++;
    if( best.twoStep )
    {
        countsP[OPT_RANGE_MUL_TWO_STEP]++;
    }
    return count;
}

// The 18-bit unsigned's short forms.

// A pool literal's text for a constant.
static const char *constText(long value);
// The entry before iP in the list.
static Insn *prevEntry(Insn *codeP, Insn *iP);
// Whether bit is in the set.
static int setHas(const DfWord *setP, int bit);

// What a group leaves that the code after it still reads.
typedef struct UnsLeft
{
    const char *aP;             // the word its first dac stores A in, or
                                // NULL when that is not read
    int io;                     // IO is read
} UnsLeft;

// Returns nonzero when the interval holds only values below 2^17, never -0,
// an unsigned whose top bit is clear.
// The control takes any.
static int
unsSmallRange(const DfRange *rP)
{
    return ( gLoopsUnsWide || ((rP->lo >= 0) && !rP->mz) );
}

// Returns the site of the instruction iP, at site from or after, or -1 when
// it is no site.
static int
siteOfInsn(const DfFunc *dP, const Insn *iP, int from)
{
int s;

    for( s = from; s < dP->siteCount; s++ )
    {
        if( dP->sitesP[s].insnP == iP )
        {
            return s;
        }
    }
    return -1;
}

// Returns the text a short form names a word by, from the group's
// instruction that names it as it stands.
// That is a direct memory operand as written, or NULL for anything else.
static const char *
unsOperandText(const Insn *iP)
{
const Operand *oP;

    oP = iP->operandP;
    if( iP->deleted || untouchable(iP) || !oP || oP->indirect || (oP->kind == OPND_IMM) )
    {
        return NULL;
    }
    // Every group's B instruction is an operation on AC and B, an add, sub,
    // xor, and, mul or div, as unsEnd in gen.c writes it.
    // A law there is the propagation's fold of that operation, A op B, not
    // B, and is refused, since taken for B it would make 5 + 1 into 5 + 6.
    if( (iP->infoP->role == ROLE_MEM) && (oP->kind != OPND_NONE) )
    {
        return iP->argP;
    }
    return NULL;
}

// Returns nonzero when A, in AC before anchorP, is still read there.
// It is read when the first of the group's instructions from anchorP on that
// reads or writes AC reads it.
// Notes:
// - One that only writes AC, a cla the propagation made of the group's and
//   when A's sign was known, means A's load was dead before the group and
//   may be gone, so AC there holds whatever came before.
// - A lio of an int's / or % touches IO alone, and the shift after it reads
//   A.
static int
unsReadsAc(const UnsGroup *gP, const Insn *anchorP)
{
const Insn *iP;

    for( iP = anchorP; iP; iP = iP->nextP )
    {
        if( iP->opP && !iP->commentP && !iP->deleted )
        {
            if( !iP->infoP )
            {
                return 0;
            }
            if( iP->infoP->reads & LOC_AC )
            {
                return 1;
            }
            if( iP->infoP->writes & LOC_AC )
            {
                return 0;
            }
        }
        if( iP == gP->lastP )
        {
            break;
        }
    }
    return 0;
}

// Returns the group's first instruction still in the list, where A is in
// AC, or NULL for none.
static Insn *
unsAnchor(const UnsGroup *gP)
{
Insn *iP;

    for( iP = gP->firstP; iP; iP = iP->nextP )
    {
        if( iP->opP && !iP->commentP )
        {
            if( !iP->deleted )
            {
                // A / by a constant naming A by its lio, aInsnP, takes A
                // from there, not from AC.
                // The control, gLoopsUnsAnchorAny, takes any anchor.
                if( gLoopsUnsAnchorAny || ((gP->kind == UNS_DIVCONST) && gP->aInsnP) || unsReadsAc(gP, iP) )
                {
                    return iP;
                }
                return NULL;
            }
            // One before it that a rule deleted must have left AC as it
            // was, such as its first dac t when the propagation found t's
            // value elsewhere.
            if( !iP->infoP || (iP->infoP->writes & LOC_AC) )
            {
                return NULL;
            }
        }
        if( iP == gP->lastP )
        {
            break;
        }
    }
    return NULL;
}

// Returns nonzero when the entire group may be replaced.
// Every entry from its first to its last must still be in the list, its
// anchor one no skip may pass over, and none KEEP, raw or a tail call.
static int
unsIntact(const UnsGroup *gP, const Insn *anchorP)
{
const Insn *iP;

    if( anchorP->afterSkip )
    {
        return 0;
    }
    // Other rules may have deleted or changed some of its instructions.
    // Each keeps what the group computes from A and B.
    for( iP = gP->firstP; iP; iP = iP->nextP )
    {
        if( !iP->deleted && (iP->raw || (iP->flags & (INSN_KEEP | INSN_TAIL))) )
        {
            return 0;
        }
        if( iP == gP->lastP )
        {
            return 1;
        }
    }
    return 0;
}

// Puts an instruction after afterP, with the group's tree node, and returns
// it.
static Insn *
unsPut(Insn *afterP, const char *opP, const char *argP, int isSkip, Node *nodeP)
{
Insn *iP;

    iP = emitInsertAfter(afterP, opP, argP);
    iP->isSkip = isSkip;
    iP->nodeP = nodeP;
    return iP;
}

// Puts the subtract of two values below 2^17, modulo 2^18, after afterP, as
// unsSubSmall in gen.c does.
// A negative difference -k is made ~(k - 1).
// Returns the last entry put.
static Insn *
unsPutSubSmall(Insn *afterP, const char *bP, Node *nodeP)
{
const char *doneP;

    doneP = genNewLabel();
    afterP = unsPut(afterP, gGenSwapSub?"add":"sub", bP, 0, nodeP);
    afterP = unsPut(afterP, "sma", NULL, 1, nodeP);
    afterP = unsPut(afterP, "jmp", doneP, 0, nodeP);
    afterP = unsPut(afterP, "cma", NULL, 0, nodeP);
    afterP = unsPut(afterP, "sub", "[01]", 0, nodeP);
    afterP = unsPut(afterP, "cma", NULL, 0, nodeP);
    emitLabelAfter(afterP, doneP);
    return afterP->nextP;
}

// Puts the B-small form of + or - after afterP, B below 2^17 and A not, as
// genUnsAddSub in gen.c does.
// A's top bit is kept in u, its low bits added or subtracted, and the bit
// put back.
// Returns the last entry put.
static Insn *
unsPutBSmall(Insn *afterP, const UnsGroup *gP, const char *bP, Node *nodeP)
{
UnsGroup *newP;
Insn *firstP;

    // Recorded as a separate group, so later facts showing A small make it
    // the both-small form.
    newP = treeAlloc(sizeof(UnsGroup));
    *newP = *gP;
    newP->bSmall = 1;
    firstP = unsPut(afterP, "dac", gP->tP, 0, nodeP);
    afterP = unsPut(firstP, "and", "[0400000]", 0, nodeP);
    afterP = unsPut(afterP, "dac", gP->uP, 0, nodeP);
    afterP = unsPut(afterP, "xor", gP->tP, 0, nodeP);
    if( gP->kind == UNS_SUB )
    {
        afterP = unsPutSubSmall(afterP, bP, nodeP);
        newP->bInsnP = firstP->nextP->nextP->nextP->nextP;
        afterP = unsPut(afterP, "xor", gP->uP, 0, nodeP);
    }
    else
    {
        afterP = unsPut(afterP, "add", bP, 0, nodeP);
        newP->bInsnP = afterP;
        afterP = unsPut(afterP, "xor", gP->uP, 0, nodeP);
        afterP = unsPut(afterP, "szo i spa sma", NULL, 0, nodeP);
    }
    newP->firstP = firstP;
    newP->lastP = afterP;
    firstP->unsP = newP;
    return afterP;
}

// Returns nonzero when an instruction of the group still in the list writes
// the word named textP, so B's word holds another value after it.
// Copy propagation may have named B by a temporary of the group's.
static int
unsWrites(const UnsGroup *gP, const char *textP)
{
const Insn *iP;

    for( iP = gP->firstP; iP; iP = iP->nextP )
    {
        if( iP->opP && !iP->deleted && iP->infoP && iP->argP && (iP->infoP->writes & LOC_MEM) && (strcmp(iP->argP, textP) == 0) )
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

// Gives IO's liveness before a site from the one after it.
static int
unsIoStep(const DfSite *sP, int live)
{
const Operand *oP;

    if( setHas(sP->mustP, DFL_IO) && !setHas(sP->readsP, DFL_IO) )
    {
        return 0;
    }
    if( !optCallReadsNoIo(sP->insnP) )
    {
        return ( live || setHas(sP->readsP, DFL_IO) );
    }
    // No code after a C function's call reads what IO held before it, unless
    // the function leaves IO alone.
    oP = sP->insnP->operandP;
    return ( live && !((oP->kind == OPND_ENTRY) && setHas(sP->mayP, DFL_IO)) );
}

// Gives IO's liveness at block bP's start from the one at its end.
static void
unsIoTransfer(void *ctxP, const Block *bP, const DfWord *afterP, DfWord *beforeP)
{
const DfFunc *dP;
int live;
int s;

    dP = ctxP;
    live = (int)( afterP[0] & 1 );
    for( s = dP->blockSiteP[bP->id + 1] - 1; s >= dP->blockSiteP[bP->id]; s-- )
    {
        live = unsIoStep(&dP->sitesP[s], live);
    }
    beforeP[0] = (DfWord)live;
}

// Takes the frame liveness, for the groups' temporaries, and returns IO's,
// one bit.
// The liveness proper serves neither.
// It has every call and every return read IO, and a temporary's slot that a
// floating routine is handed anywhere in the function live at every call.
static DfResult *
unsLiveTake(DfFunc *dP)
{
DfProblem problem;
DfWord atExit;

    // A word the recursion stack's push saves is not live for that alone.
    gDfFliveStackThrough = 1;
    dfFrameLiveness(dP);
    gDfFliveStackThrough = 0;
    // As the common subexpressions take it, no caller reads IO after a
    // function whose result is in AC alone, and a region says so of its
    // exits.
    atExit = (DfWord)( setHas(dP->exitLiveP, DFL_IO) && !(gDfRegionP?gDfRegionP->cseIoDead:genResultInAc()) );
    problem.forward = 0;
    problem.meet = DF_UNION;
    problem.bits = 1;
    problem.boundaryP = &atExit;
    problem.transferP = unsIoTransfer;
    problem.ctxP = dP;
    return dfSolve(dP->flowP, &problem);
}

// Returns nonzero when the frame word l is live before site.
static int
unsWordLive(const DfFunc *dP, int site, int l)
{
const DfSite *sP;
int block;
int live;
int s;

    block = dP->sitesP[site].blockP->id;
    live = setHas(dP->fliveP->outPP[block], l);
    for( s = dP->blockSiteP[block + 1] - 1; s >= site; s-- )
    {
        sP = &dP->sitesP[s];
        live = ( setHas(sP->freadsP, l) || (live && !setHas(sP->fmustP, l)) );
    }
    return live;
}

// Returns nonzero when IO is live before site.
static int
unsIoLive(const DfFunc *dP, const DfResult *ioP, int site)
{
int block;
int live;
int s;

    block = dP->sitesP[site].blockP->id;
    live = (int)( ioP->outPP[block][0] & 1 );
    for( s = dP->blockSiteP[block + 1] - 1; s >= site; s-- )
    {
        live = unsIoStep(&dP->sitesP[s], live);
    }
    return live;
}

// Returns the site the group anchored at site falls into, or -1 for none.
// The liveness after the group's own last site will not do for what is live
// after the group, since that may be the jsp __fdiv of a div, which the div
// skips.
static int
unsNextSite(const DfFunc *dP, int site, const UnsGroup *gP)
{
const Insn *iP;
int next;

    next = site;
    for( iP = dP->sitesP[site].insnP; iP; iP = iP->nextP )
    {
        if( (next < dP->siteCount) && (dP->sitesP[next].insnP == iP) )
        {
            next++;
        }
        if( iP == gP->lastP )
        {
            return ( (next < dP->siteCount)?next:-1 );
        }
    }
    return -1;
}

// Finds what the group anchored at site leaves that the code after it
// reads, other than its result in AC.
// Returns nonzero when that is nothing, or only what *leftP names.
// Any other word the group writes and the code after it reads makes it 0,
// and the group stays.
// *ioPP is IO's liveness, taken when first needed and NULL until then.
static int
unsLeaves(DfFunc *dP, int site, const UnsGroup *gP, DfResult **ioPP, UnsLeft *leftP)
{
const DfSite *sP;
const Insn *iP;
int writesIo;
int aLoc;
int next;
int s;
int l;

    leftP->aP = NULL;
    leftP->io = 0;
    if( gLoopsUnsLiveAny )
    {
        return 1;
    }
    next = unsNextSite(dP, site, gP);
    if( next < 0 )
    {
        return 0;
    }
    if( !*ioPP )
    {
        *ioPP = unsLiveTake(dP);
    }
    writesIo = 0;
    aLoc = -1;
    for( s = site; s < next; s++ )
    {
        sP = &dP->sitesP[s];
        iP = sP->insnP;
        if( iP->infoP->writes & LOC_IO )
        {
            writesIo = 1;
        }
        // A call here is a div's jsp __fdiv, which writes none of the
        // group's words.
        if( !(iP->infoP->writes & LOC_MEM) || (iP->infoP->flags & OPF_CALL) )
        {
            continue;
        }
        l = sP->memLoc;
        if( (l < 0) || iP->operandP->indirect || (dP->locsP[l].cls != DFC_OWN) || !setHas(dP->frameP, l) )
        {
            return 0;
        }
        if( !unsWordLive(dP, next, l) )
        {
            continue;
        }
        // A's word, stored where A is in AC, may be stored again, unless
        // the group puts another value in it later.
        if( (s != site) || (strcmp(iP->infoP->nameP, "dac") != 0) )
        {
            return 0;
        }
        aLoc = l;
        leftP->aP = iP->argP;
    }
    for( s = site + 1; (aLoc >= 0) && (s < next); s++ )
    {
        if( (dP->sitesP[s].insnP->infoP->writes & LOC_MEM) && (dP->sitesP[s].memLoc == aLoc) )
        {
            return 0;
        }
    }
    leftP->io = ( writesIo && unsIoLive(dP, *ioPP, next) );
    return 1;
}

// Returns nonzero when the B-small form (unsPutBSmall) of the group anchored
// at site would lose a value still needed, in the words t and u it writes.
// aP is the word the form's caller stores A in first, or NULL.
// unsLeaves has taken the frame liveness.
static int
unsScratchUsed(const DfFunc *dP, int site, const UnsGroup *gP, const char *bP, const char *aP)
{
const char *nameP;
int next;
int l;

    if( gLoopsUnsLiveAny || gLoopsUnsScratchAny )
    {
        return 0;
    }
    // unsLeaves looks at what the group writes as it stands.
    // Where a rule has deleted the group's own store to t or u, the word may
    // still hold an earlier value, B's or one the code after the group
    // reads, such as an address the common subexpressions kept there
    // (opt.c's heldTemp).
    if( (strcmp(bP, gP->tP) == 0) || (strcmp(bP, gP->uP) == 0) )
    {
        return 1;
    }
    next = unsNextSite(dP, site, gP);
    if( next < 0 )
    {
        return 1;
    }
    for( l = DFL_WORDS; l < dP->locCount; l++ )
    {
        nameP = dP->locsP[l].baseP;
        if( !nameP || ((strcmp(nameP, gP->tP) != 0) && (strcmp(nameP, gP->uP) != 0)) )
        {
            continue;
        }
        // The form stores A in t, so t read later for A is served.
        if( aP && (strcmp(nameP, gP->tP) == 0) && (strcmp(aP, nameP) == 0) )
        {
            continue;
        }
        if( unsWordLive(dP, next, l) )
        {
            return 1;
        }
    }
    return 0;
}

// Deletes the group's instructions still in the list, its labels left
// unreferenced.
static void
unsDelete(const UnsGroup *gP)
{
Insn *iP;

    for( iP = gP->firstP; iP; iP = iP->nextP )
    {
        if( iP->opP && !iP->commentP )
        {
            iP->deleted = 1;
        }
        if( iP == gP->lastP )
        {
            break;
        }
    }
}

// Puts sar's places as shiftBy in gen.c writes them, a word each nine.
static Insn *
unsPutSar(Insn *afterP, int count, Node *nodeP)
{
char text[8];
int step;

    while( count > 0 )
    {
        step = ( (count > 9)?9:count );
        snprintf(text, sizeof(text), "%ds", step);
        afterP = unsPut(afterP, "sar", treeStrdup(text), 0, nodeP);
        count -= step;
    }
    return afterP;
}

// Makes the / by a constant at site, a UNS_DIVCONST group anchored there, a
// multiply, as genDivConstForm in gen.c does.
// This needs the state before it to give the dividend a range that a form
// serves at the level's cost.
// Returns nonzero when it did.
static int
divConstShort(DfFunc *dP, const DfRangeState *stP, int site, const UnsGroup *gP, DfResult **ioPP, long *countsP)
{
DivConstForm f;
UnsLeft left;
const Insn *iP;
Insn *atP;
const char *aP;
DfRange a;
Node *nodeP;
char text[16];
int skipped;
int words;
int time;
int s;

    if( gP->shared )
    {
        // A later % reads its div's remainder (gen.c's divShared).
        return 0;
    }
    nodeP = dP->sitesP[site].insnP->nodeP;
    a = stP->rP[DFL_AC];
    aP = NULL;
    if( gP->aInsnP )
    {
        if( !(aP = unsOperandText(gP->aInsnP)) || unsWrites(gP, aP) || ((s = siteOfInsn(dP, gP->aInsnP, site)) < 0) )
        {
            return 0;
        }
        dfRangeOperand(dP, stP, s, &a);
    }
    // An unsigned dividend must be below 2^17.
    // One not in AC, named by aInsnP, is loaded first.
    if( gP->isUnsigned && !unsSmallRange(&a) )
    {
        return 0;
    }
    // Measured against the group's code as it stands, the instruction after
    // its div never run.
    words = 0;
    time = 0;
    skipped = 0;
    for( iP = gP->firstP; iP; iP = iP->nextP )
    {
        if( iP->opP && !iP->commentP && !iP->deleted )
        {
            if( !iP->infoP || (emitTime(iP) < 0) )
            {
                return 0;
            }
            words += iP->infoP->words + ( (iP->operandP && (iP->operandP->kind == OPND_CONST))?1:0 );
            time += ( skipped?0:emitTime(iP) );
            skipped = ( strcmp(iP->infoP->nameP, "div") == 0 );
        }
        if( iP == gP->lastP )
        {
            break;
        }
    }
    if( aP )
    {
        // The form's load.
        words--;
        time -= 10;
    }
    if( !genDivConstForm(gP->divisor, a.lo, a.hi, words, time, &f) || !(atP = prevEntry(dP->flowP->codeP, gP->firstP)) )
    {
        return 0;
    }
    // The multiply leaves no remainder in IO.
    if( !unsLeaves(dP, site, gP, ioPP, &left) || left.io )
    {
        return 0;
    }
    if( left.aP )
    {
        // A's word is stored before the form, which must still cost no more
        // than the group with that store.
        if( !genDivConstForm(gP->divisor, a.lo, a.hi, words - 1, time - 10, &f) )
        {
            return 0;
        }
        atP = unsPut(atP, "dac", left.aP, 0, nodeP);
    }
    if( aP )
    {
        atP = unsPut(atP, "lac", aP, 0, nodeP);
    }
    atP = unsPutSar(atP, f.pre, nodeP);
    if( f.down )
    {
        atP = unsPut(atP, "add", "[01]", 0, nodeP);
    }
    snprintf(text, sizeof(text), "[%07lo]", (unsigned long)f.m);
    atP = unsPut(atP, "mul", treeStrdup(text), 0, nodeP);
    atP = unsPutSar(atP, f.s, nodeP);
    if( f.addZero )
    {
        unsPut(atP, "add", "[0]", 0, nodeP);
    }
    unsDelete(gP);
    countsP[OPT_RANGE_DIV_CONST]++;
    return 1;
}

// Returns nonzero when a group other than a / by a constant has a short form
// for A and B in the ranges given, bSmall when B is below 2^17.
static int
unsServes(const UnsGroup *gP, const DfRange *aP, const DfRange *bP, int bSmall)
{
    switch( gP->kind )
    {
    case UNS_ADD:
    case UNS_SUB:
        return ( bSmall && (!gP->bSmall || unsSmallRange(aP)) );
    case UNS_INC:
        // 0777777 is the one value that wraps.
        return ( gLoopsUnsWide || !aP->mz );
    case UNS_DEC:
        // 0 is the one value that wraps.
        return ( gLoopsUnsWide || (aP->lo >= 1) || aP->nz || (aP->hi < 0) );
    case UNS_MUL:
        return ( unsSmallRange(aP) && bSmall );
    case UNS_MODPOW2:
        // An int's % by 2^k, where a dividend 0 or more keeps its low k
        // bits.
        // A -0 would keep them all, where div gives +0, and a negative
        // dividend's remainder is negative.
        return ( (aP->lo >= 0) && !aP->mz );
    default:
        // A quotient below 2^17 needs a small dividend, or a divisor from 2.
        return ( bSmall && (unsSmallRange(aP) || gLoopsUnsWide || (bP->lo >= 2)) );
    }
}

// Makes the unsigned group whose anchor (unsAnchor) is at site a short form
// where the state before it shows its operands below 2^17.
// Makes an int's % by 2^k an and where the state shows the dividend 0 or
// more.
// Returns nonzero when it did.
static int
unsShort(DfFunc *dP, const DfRangeState *stP, int site, DfResult **ioPP, long *countsP)
{
const UnsGroup *gP;
UnsLeft left;
Insn *anchorP;
Insn *atP;
Node *nodeP;
const char *bP;
DfRange a;
DfRange b;
OptRule rule;
int bSmall;
int s;

    rule = OPT_RANGE_UNSIGNED_SHORT;
    anchorP = dP->sitesP[site].insnP;
    gP = anchorP->unsP;
    if( !gP || (gP->kind == UNS_LESS) || (unsAnchor(gP) != anchorP) || !unsIntact(gP, anchorP) )
    {
        return 0;
    }
    // The form is put before the group's first entry and the group's
    // instructions are deleted, its labels left unreferenced, so the state
    // stepped over the group's code still holds after the form.
    a = stP->rP[DFL_AC];
    b = a;
    bP = NULL;
    if( gP->bInsnP )
    {
        // B's word, which the group does not write before naming it.
        if( !(bP = unsOperandText(gP->bInsnP)) || unsWrites(gP, bP) || ((s = siteOfInsn(dP, gP->bInsnP, site)) < 0) )
        {
            return 0;
        }
        dfRangeOperand(dP, stP, s, &b);
    }
    else if( (gP->kind != UNS_INC) && (gP->kind != UNS_DEC) && (gP->kind != UNS_MODPOW2) && (gP->kind != UNS_DIVCONST) )
    {
        return 0;
    }
    if( gP->kind == UNS_DIVCONST )
    {
        return divConstShort(dP, stP, site, gP, ioPP, countsP);
    }
    bSmall = ( gP->bSmall || unsSmallRange(&b) );
    atP = prevEntry(dP->flowP->codeP, gP->firstP);
    if( !atP || !unsServes(gP, &a, &b, bSmall) || !unsLeaves(dP, site, gP, ioPP, &left) )
    {
        return 0;
    }
    // The short / leaves the remainder in IO as the group does, and the
    // int's % is given a lia.
    // The others leave there nothing the group left, such as A where the IO
    // parking made the group's first dac a lia (opt.c's ioPark).
    if( left.io && (gP->kind != UNS_DIV) && (gP->kind != UNS_MODPOW2) && !gLoopsUnsIoAny )
    {
        return 0;
    }
    if( ((gP->kind == UNS_ADD) || (gP->kind == UNS_SUB)) && !unsSmallRange(&a) && unsScratchUsed(dP, site, gP, bP, left.aP) )
    {
        return 0;
    }
    nodeP = anchorP->nodeP;
    if( left.aP )
    {
        // A's word is read after the group, as where a later use of A's
        // expression takes it from there (opt.c's heldTemp).
        atP = unsPut(atP, "dac", left.aP, 0, nodeP);
    }
    switch( gP->kind )
    {
    case UNS_ADD:
    case UNS_SUB:
        if( !unsSmallRange(&a) )
        {
            unsPutBSmall(atP, gP, bP, nodeP);
        }
        else if( gP->kind == UNS_ADD )
        {
            atP = unsPut(atP, "add", bP, 0, nodeP);
            unsPut(atP, "szo i spa sma", NULL, 0, nodeP);
        }
        else if( (a.lo >= b.hi) && !b.mz && !gLoopsUnsWide )
        {
            // No borrow, so the difference is A - B itself, and no subtract
            // of two values 0 or more overflows.
            unsPut(atP, gGenSwapSub?"add":"sub", bP, 0, nodeP);
        }
        else
        {
            unsPutSubSmall(atP, bP, nodeP);
        }
        break;
    case UNS_INC:
        if( gLoopsUnsWide || ((a.lo >= 0) && !a.mz && (a.hi < DF_RANGE_MAX)) )
        {
            // At most 0377777, so no overflow.
            unsPut(atP, "add", "[01]", 0, nodeP);
        }
        else if( (a.lo >= 0) && !a.mz )
        {
            atP = unsPut(atP, "add", "[01]", 0, nodeP);
            unsPut(atP, "szo i spa sma", NULL, 0, nodeP);
        }
        else
        {
            // Not 0777777, so ~(~A - 1).
            atP = unsPut(atP, "cma", NULL, 0, nodeP);
            atP = unsPut(atP, "sub", "[01]", 0, nodeP);
            atP = unsPut(atP, "szo i spa sma", NULL, 0, nodeP);
            unsPut(atP, "cma", NULL, 0, nodeP);
        }
        break;
    case UNS_DEC:
        if( gLoopsUnsWide || (a.lo >= 1) )
        {
            // 1 to 0377777, so no overflow.
            unsPut(atP, "sub", "[01]", 0, nodeP);
        }
        else
        {
            // Not 0.
            // 0400000 overflows.
            atP = unsPut(atP, "sub", "[01]", 0, nodeP);
            unsPut(atP, "szo i spa sma", NULL, 0, nodeP);
        }
        break;
    case UNS_MUL:
        atP = unsPut(atP, "mul", bP, 0, nodeP);
        atP = unsPut(atP, "rcl", "9s", 0, nodeP);
        unsPut(atP, "rcl", "8s", 0, nodeP);
        break;
    case UNS_MODPOW2:
        atP = unsPut(atP, "and", gP->maskP, 0, nodeP);
        if( left.io )
        {
            // div left the remainder in IO also, and a later load of a word
            // it was stored in may take it from there (the propagation's
            // lai).
            unsPut(atP, "lia", NULL, 0, nodeP);
        }
        rule = OPT_RANGE_MOD_POW2;
        break;
    default:
        // A divisor of 0 takes div's no-skip return into __fdiv, as the
        // group's code does, and the remainder is in IO as the group leaves
        // it.
        atP = unsPut(atP, "lia", NULL, 0, nodeP);
        atP = unsPut(atP, "cla", NULL, 0, nodeP);
        atP = unsPut(atP, "scl", "1s", 0, nodeP);
        atP = unsPut(atP, "div", bP, 1, nodeP);
        unsPut(atP, "jsp", "__fdiv", 0, nodeP);
        break;
    }
    unsDelete(gP);
    countsP[rule]++;
    return 1;
}

// Returns nonzero when the compare's six parts still stand as gen.c wrote
// them, none after a skip but the cma, which goes with its szo.
static int
unsLessStands(const UnsGroup *gP)
{
static const char *const namesPP[6] = { "xor", "dac", "xor", "sub", "szo", "cma" };
int i;

    for( i = 0; i < 6; i++ )
    {
        if( !gP->partsPP[i] || untouchable(gP->partsPP[i]) || (strcmp(gP->partsPP[i]->infoP->nameP, namesPP[i]) != 0) || ((i > 0) && (i < 5) && gP->partsPP[i]->afterSkip) )
        {
            return 0;
        }
    }
    return ( (strcmp(gP->partsPP[0]->argP, "[0400000]") == 0) && (strcmp(gP->partsPP[2]->argP, "[0400000]") == 0) && (strcmp(gP->partsPP[1]->argP, gP->partsPP[3]->argP) == 0) );
}

// Makes the unsigned x < y at site, a xor of the compare (UNS_LESS), a plain
// subtract where x and y are both below 2^17 and the flag is clear.
// Returns nonzero when it did.
static int
unsLess(const DfRangeState *stP, const Insn *iP, const UnsGroup **lessPP, long *countsP)
{
const UnsGroup *gP;
int i;

    gP = iP->unsP;
    if( (gP->kind != UNS_LESS) || !unsLessStands(gP) )
    {
        *lessPP = NULL;
        return 0;
    }
    // At the first xor, y in AC, *lessPP is set to the group when y is below
    // 2^17 and the overflow flag clear, else cleared.
    // At the second, x in AC, the xors, szo and cma are deleted when x is
    // below 2^17 also.
    // That leaves y's load, dac t, x's load, sub t, with no overflow, the
    // flag left clear as szo left it, and AC's value the same.
    if( iP == gP->partsPP[0] )
    {
        *lessPP = ( (unsSmallRange(&stP->rP[DFL_AC]) && (stP->rP[DFL_OV].hi == 0))?gP:NULL );
        return 0;
    }
    if( (iP != gP->partsPP[2]) || (*lessPP != gP) || !unsSmallRange(&stP->rP[DFL_AC]) )
    {
        *lessPP = NULL;
        return 0;
    }
    *lessPP = NULL;
    for( i = 0; i < 6; i++ )
    {
        if( (i != 1) && (i != 3) )
        {
            gP->partsPP[i]->deleted = 1;
        }
    }
    countsP[OPT_RANGE_UNSIGNED_SHORT]++;
    return 1;
}

// Records a group whose first instruction a rule deleted on its anchor
// (unsAnchor) also, where the walk finds it.
// Runs before the walk.
static void
unsAnchors(Insn *codeP)
{
Insn *iP;
Insn *anchorP;

    for( iP = codeP; iP; iP = iP->nextP )
    {
        if( iP->unsP && (iP->unsP->firstP == iP) && (iP->unsP->kind != UNS_LESS) && iP->deleted && (anchorP = unsAnchor(iP->unsP)) && !anchorP->unsP )
        {
            anchorP->unsP = iP->unsP;
        }
    }
}

// The pass.

// Returns nonzero when the range facts give AC +0, its interval 0 alone, not
// -0, as on the way a sza skips.
// The control, gLoopsClaZeroMz, takes a -0 for +0.
static int
acPlusZero(const DfRange *rP)
{
    return ( (rP->lo == 0) && (rP->hi == 0) && !rP->nz && (!rP->mz || gLoopsClaZeroMz) );
}

// Returns nonzero when iP is a sar whose AC, *rP before it, is 0 or more,
// not -0, and below 2^n for its count n, so it leaves +0.
// A sar keeps a -0 all ones, and takes a negative value to -1 or -0, never
// +0.
static int
sarZero(const Insn *iP, const DfRange *rP)
{
    return ( gLoopsSarZero && (strcmp(iP->infoP->nameP, "sar") == 0) && !iP->afterSkip && iP->operandP && (iP->operandP->kind == OPND_SHIFT) && (iP->operandP->bits < 18)
             && (rP->lo >= 0) && !rP->mz && (rP->hi < (1L << iP->operandP->bits)) );
}

// Runs one round of the range facts' rewrites over the function's reached
// blocks.
// Returns the number of instructions changed.
int
loopsRanges(DfFunc *dP, long *countsP, int clears)
{
const Flow *flowP;
const Block *bP;
DfRangeState *stP;
Insn *iP;
OptRule rule;
const UnsGroup *lessP;
DfResult *ioP;
int changed;
int skips;
int group;
int b;
int s;
int i;

    dfRanges(dP);
    if( !dP->rangesP )
    {
        return 0;
    }
    flowP = dP->flowP;
    changed = 0;
    ioP = NULL;
    unsAnchors(flowP->codeP);
    for( b = 0; b < flowP->count; b++ )
    {
        bP = flowP->blocksPP[b];
        if( bP->isAsm || !(stP = dfRangesEnter(dP, bP)) )
        {
            continue;
        }
        lessP = NULL;
        for( s = dP->blockSiteP[b]; s < dP->blockSiteP[b + 1]; s++ )
        {
            iP = dP->sitesP[s].insnP;
            if( untouchable(iP) )
            {
                dfRangesStep(dP, stP, s);
                continue;
            }
            if( iP->unsP && (iP->unsP->kind == UNS_LESS) )
            {
                if( unsLess(stP, iP, &lessP, countsP) )
                {
                    changed++;
                }
                dfRangesStep(dP, stP, s);
                continue;
            }
            if( iP->unsP && unsShort(dP, stP, s, &ioP, countsP) )
            {
                // The group's sites, deleted, are stepped as they were,
                // which the short form computes the same.
                dfRangesStep(dP, stP, s);
                changed++;
                continue;
            }
            if( (strcmp(iP->infoP->nameP, "szo i spa sma") == 0) && !iP->afterSkip && (stP->rP[DFL_OV].hi == 0) )
            {
                // The flag clear, where the flag is clear already.
                dfRangesStep(dP, stP, s);
                iP->deleted = 1;
                countsP[OPT_RANGE_UNSIGNED_WRAP]++;
                changed++;
                continue;
            }
            // A multiply's group, the state following the code as it was,
            // which the shifts compute the same.
            group = mulShifted(dP, stP, s, countsP);
            if( group > 0 )
            {
                for( i = 0; i < group; i++ )
                {
                    dfRangesStep(dP, stP, s + i);
                }
                s += group - 1;
                changed++;
                continue;
            }
            if( isAddZero(iP) && !iP->afterSkip && !stP->rP[DFL_AC].mz )
            {
                rule = ( stP->fromProduct?OPT_RANGE_MUL_NORMALIZE:OPT_RANGE_NORMALIZE );
                dfRangesStep(dP, stP, s);
                iP->deleted = 1;
                countsP[rule]++;
                changed++;
                continue;
            }
            if( sarZero(iP, &stP->rP[DFL_AC]) )
            {
                // A shift known to leave +0 is made cla, the same word and
                // no slower, which the rules after it take further.
                // An ior of the +0 it stores follows, and the load before it
                // is then dead.
                dfRangesStep(dP, stP, s);
                unsPut(iP, "cla", NULL, 0, iP->nodeP);
                iP->deleted = 1;
                countsP[OPT_RANGE_SAR_ZERO]++;
                changed++;
                continue;
            }
            // A cla where AC is +0 already goes only under clears, in the
            // last rounds, since the loop passes read a counter's start from
            // its cla.
            if( clears && gLoopsClaZero && (strcmp(iP->infoP->nameP, "cla") == 0) && !iP->argP && !iP->afterSkip && acPlusZero(&stP->rP[DFL_AC]) )
            {
                dfRangesStep(dP, stP, s);
                iP->deleted = 1;
                countsP[OPT_RANGE_CLA_ZERO]++;
                changed++;
                continue;
            }
            if( (iP->infoP->flags & OPF_SKIP) && iP->isSkip && !iP->afterSkip && skipDecided(dP, stP, s, &skips) )
            {
                if( !skips )
                {
                    rule = skipRule(iP);
                    dfRangesStep(dP, stP, s);
                    iP->deleted = 1;
                    countsP[rule]++;
                    changed++;
                    continue;
                }
                if( skippedDeletable(iP) )
                {
                    rule = skipRule(iP);
                    dfRangesStep(dP, stP, s);
                    iP->deleted = 1;
                    nextEntry(iP)->deleted = 1;
                    countsP[rule]++;
                    changed++;
                    continue;
                }
            }
            dfRangesStep(dP, stP, s);
        }
        dfRangesLeave(stP);
    }
    if( ioP )
    {
        dfResultFree(ioP, flowP->count);
    }
    return changed;
}

// The indirection through a copy.

// Returns nonzero when bit is in the set.
static int
setHas(const DfWord *setP, int bit)
{
    return (int)( (setP[bit / DF_WORD_BITS] >> (bit % DF_WORD_BITS)) & 1 );
}

// Returns nonzero for a word of the function's frame a fact may name.
static int
ownWord(const DfFunc *dP, int l)
{
    return ( (l >= DFL_WORDS) && (dP->locsP[l].cls == DFC_OWN) && !dP->locsP[l].noFact );
}

// Names a word q for a copy t of it, "i t" made "i q" and a read of t a read
// of q, further on in the block while the value facts give the two one
// value.
// Returns the number of instructions changed.
int
loopsIndirectCopy(DfFunc *dP, long *countsP)
{
const Flow *flowP;
const Operand *oP;
DfState *stP;
Insn *iP;
char text[128];
int changed;
int vn;
int t;
int q;
int b;
int s;
int l;
int *copyP;

    flowP = dP->flowP;
    changed = 0;
    dfFacts(dP);
    copyP = malloc((size_t)dP->locCount * sizeof(int));
    if( !copyP )
    {
        diagFatal("out of memory");
    }
    // t is stored from AC while AC holds q's value, both words of the
    // function's frame, so an indirection through either stays in its bank.
    // The dead code takes the store to t when nothing else reads it.
    for( b = 0; b < flowP->count; b++ )
    {
        if( flowP->blocksPP[b]->isAsm || !(stP = dfFactsEnter(dP, flowP->blocksPP[b])) )
        {
            continue;
        }
        for( l = 0; l < dP->locCount; l++ )
        {
            copyP[l] = -1;
        }
        for( s = dP->blockSiteP[b]; s < dP->blockSiteP[b + 1]; s++ )
        {
            iP = dP->sitesP[s].insnP;
            oP = iP->operandP;
            t = dP->sitesP[s].memLoc;
            if( !untouchable(iP) && oP && (iP->infoP->role == ROLE_MEM) && !(iP->infoP->flags & OPF_INDIRECT) && (oP->indirect || ((iP->infoP->reads & LOC_MEM) && !(iP->infoP->writes & LOC_MEM))) && ownWord(dP, t) && ((q = copyP[t]) >= 0) && (dfFactsLoc(stP, t) != 0) && (dfFactsLoc(stP, t) == dfFactsLoc(stP, q)) )
            {
                snprintf(text, sizeof(text), ( oP->indirect?"i %s":"%s" ), dP->locsP[q].nameP);
                emitSetInsn(iP, iP->opP, treeStrdup(text));
                countsP[OPT_LOOP_INDIRECT_COPY]++;
                changed++;
            }
            // A store to t from a copy of q.
            q = -1;
            if( !untouchable(iP) && (strcmp(iP->infoP->nameP, "dac") == 0) && oP && !oP->indirect && ownWord(dP, t) )
            {
                vn = dfFactsLoc(stP, DFL_AC);
                for( l = DFL_WORDS; (vn != 0) && (l < dP->locCount); l++ )
                {
                    if( (l != t) && ownWord(dP, l) && (copyP[l] < 0) && (dfFactsLoc(stP, l) == vn) )
                    {
                        q = l;
                        break;
                    }
                }
            }
            dfFactsStep(dP, stP, s);
            for( l = DFL_WORDS; l < dP->locCount; l++ )
            {
                if( setHas(dP->sitesP[s].mayP, l) )
                {
                    copyP[l] = -1;
                }
            }
            if( q >= 0 )
            {
                copyP[t] = q;
            }
        }
        dfFactsLeave(stP);
    }
    free(copyP);
    return changed;
}

// The induction variables.

#define IV_RUNS 16
#define IV_REJECTS 512
// What loopHolds finds in a loop.
#define HOLDS_ASM 1
#define HOLDS_IOT 2
#define IV_WEIGHT 2
#define IV_DEPTH_MAX 8
// At the default a rewrite costing at most IV_TRADE_WORDS words more is
// taken where it cuts the time by at least IV_TRADE_PERCENT percent, each
// loop of a known count weighted by its turns.
#define IV_TRADE_WORDS 2
#define IV_TRADE_PERCENT 10
#define IV_TRIPS 64
#define TRADE_WEIGHT_MAX 0x1000000000L
// A trial's region (IvRegion) holds at most IV_REGION_RUNS runs of blocks.
// Its sink's label is F<fn>L<IV_SINK_LABEL>, past any label a function takes.
#define IV_REGION_RUNS 16
#define IV_SINK_LABEL 999999999

// The end tests a rewrite may write.
enum
{
    END_KEEP,                   // the test as it is
    END_ISP,                    // an isp count
    END_SAS,                    // sas on a stepped word's last value
    END_GUARD,                  // an isp count of a variable bound's turns,
                                // a guard in the preheader for none
    END_PTR                     // a stepped address against the address of
                                // the counter's end, for a step by a word
};

// A run computing coef * w + r from the counter w, r invariant in the loop,
// with its sites, first to last, in one block every turn runs.
typedef struct IvRun
{
    int first;
    int last;
    long coef;
    int sym;                    // r is known, symCoef * symP + konst
    const char *symP;
    int symCoef;                // 0 a number, 1 a word address, 2 a byte's
    long konst;
    int same;                   // an earlier run of the same text, -1 none
    const char *qP;             // its stepped word, once applied
} IvRun;

// A loop's counter, and what a rewrite of it would change.
typedef struct Iv
{
    DfFunc *dP;
    const DfLoop *lP;
    int loop;                   // its index in the function's loops
    int w;                      // the counter's location
    const char *wP;             // and its name
    int stepFirst;              // its step's sites
    int stepLast;
    long c;                     // the step, a constant
    int stepLoc;                // or the word it steps by, -1 a constant
    const char *stepWordP;      // and that word's name
    int stepClear;              // its step ends in a flag clear
    long dLo;                   // the word's interval on the way in
    long dHi;
    int dMz;
    int startKnown;             // its value on the way in is known
    long w0;
    long w0Lo;                  // its interval on the way in
    long w0Hi;
    int w0Mz;
    Insn *preAfterP;            // the preheader's added code goes after this
    int acRestore;              // AC live at the preheader's end, the word
                                // it copies, -1 not live, -2 not known
    int ioLive;                 // IO live at the preheader's end
    int runCount;
    IvRun runs[IV_RUNS];
    int testOk;                 // the end test is the counter's, its turns
                                // known
    int testFirst;              // the test's sites, the first to its skip
    int testSkip;
    long trips;                 // the turns the loop makes
    long wLast;                 // the counter's value at the test's exit
    Insn *exitAfterP;           // the last value goes after this entry
    int exitBlock;              // the test's exit's block, -1 not found
    int lastNeeded;             // the counter is live at the test's exit
    int removable;              // the counter's step may go with the test
    int bound;                  // a variable bound's word, -1 a constant
    long guardK;                // the count is guardK - bound
    int guardPre;               // the bound's sign tested first, since
                                // guardK - bound may overflow
    int lastOne;                // the last value is bound + 1, not bound
    int boundMz;                // the bound may be -0
    const char *bodyLabelP;     // the body's top, the test's jmp's target
    Insn *preJmpP;              // the preheader's jmp to the head, or NULL
    int keepStep;               // a guarded count leaves the step in place
    int ptrOk;                  // a step by a word, the test being the
                                // counter's below its end N, which may be
                                // made a stepped address's
    int ptrBound;               // N's word, -1 none
    long ptrNk;                 // N is that word plus ptrNk
    int asmLoop;                // the loop holds an __asm statement, so an
                                // isp count is its one rewrite
} Iv;

// The counters a trial did not take, by the head's label and the counter,
// so the pass does not try them again in the same function.
static char *gRejectsPP[IV_REJECTS];
static int gRejects = 0;

// The loops whose end test the induction variables made sas or isp, by the
// test's skip, with the turns each makes.
// Their counter is gone, so only the rewrite knows the turns, which
// unrolling needs.
typedef struct Counted
{
    Insn *skipP;
    long trips;
} Counted;
static Counted gCounted[IV_REJECTS];
static int gCountedN = 0;

// Resets the state for the next function, with no counter rejected and no
// loop counted.
void
loopsBegin(void)
{
int i;

    for( i = 0; i < gRejects; i++ )
    {
        free(gRejectsPP[i]);
    }
    gRejects = 0;
    gCountedN = 0;
}

// Returns nonzero when the key was rejected.
// With add, it records the key as rejected.
static int
rejected(const char *keyP, int add)
{
int i;

    for( i = 0; i < gRejects; i++ )
    {
        if( strcmp(gRejectsPP[i], keyP) == 0 )
        {
            return 1;
        }
    }
    if( add && (gRejects < IV_REJECTS) )
    {
        gRejectsPP[gRejects] = malloc(strlen(keyP) + 1);
        if( !gRejectsPP[gRejects] )
        {
            diagFatal("out of memory");
        }
        strcpy(gRejectsPP[gRejects], keyP);
        gRejects++;
    }
    return 0;
}

// Returns the entry before iP in the list, deleted or not, or NULL for the
// first.
static Insn *
prevEntry(Insn *codeP, Insn *iP)
{
Insn *pP;

    for( pP = codeP; pP && (pP->nextP != iP); pP = pP->nextP )
    {
    }
    return pP;
}

// Returns the block's first label, or NULL.
static const char *
blockLabel(const Block *bP)
{
Insn *iP;

    for( iP = bP->firstP; iP; iP = iP->nextP )
    {
        if( iP->labelP )
        {
            return iP->labelP;
        }
        if( iP->opP && !iP->deleted )
        {
            break;
        }
        if( iP == bP->lastP )
        {
            break;
        }
    }
    return NULL;
}

// Returns nonzero when block b is one of the loop's.
static int
inLoop(const DfLoop *lP, int b)
{
    return setHas(lP->inP, b);
}

// Puts the value of a constant operand, a pool literal or an immediate
// number, into *vP.
// Returns zero when the operand is no constant, or a -0.
static int
constOperand(const Insn *iP, long *vP)
{
const Operand *oP;
int mz;

    oP = iP->operandP;
    if( !oP || oP->indirect || ((oP->kind != OPND_CONST) && (oP->kind != OPND_IMM)) )
    {
        return 0;
    }
    *vP = dfRangeValue(oP->bits, &mz);
    return !mz;
}

// Returns nonzero when the instruction names the word l directly.
static int
namesWord(const DfFunc *dP, int site, int l)
{
const Operand *oP;

    oP = dP->sitesP[site].insnP->operandP;
    return ( oP && !oP->indirect && (dP->sitesP[site].memLoc == l) );
}

// Returns nonzero when no site of the loop may write the word l.
static int
loopInvariant(const DfFunc *dP, const DfLoop *lP, int l)
{
int i;
int s;

    if( (l < DFL_WORDS) || dP->locsP[l].noFact )
    {
        return 0;
    }
    for( i = 0; i < lP->blockCount; i++ )
    {
        for( s = dP->blockSiteP[lP->blocksP[i]]; s < dP->blockSiteP[lP->blocksP[i] + 1]; s++ )
        {
            if( setHas(dP->sitesP[s].mayP, l) )
            {
                return 0;
            }
        }
    }
    return 1;
}

// Returns what the loop holds that keeps the loop rewrites off it, HOLDS_IOT
// for an IOT, else HOLDS_ASM for an __asm statement, or zero for neither.
static int
loopHolds(const DfFunc *dP, const DfLoop *lP)
{
const Insn *iP;
int holds;
int i;
int s;

    holds = 0;
    for( i = 0; i < lP->blockCount; i++ )
    {
        if( dP->flowP->blocksPP[lP->blocksP[i]]->isAsm )
        {
            holds = HOLDS_ASM;
            continue;
        }
        for( s = dP->blockSiteP[lP->blocksP[i]]; s < dP->blockSiteP[lP->blocksP[i] + 1]; s++ )
        {
            iP = dP->sitesP[s].insnP;
            if( iP->raw || !iP->infoP || (iP->infoP->flags & OPF_IOT) )
            {
                return HOLDS_IOT;
            }
        }
    }
    return holds;
}

// Returns nonzero when the loop holds an __asm statement or an IOT.
// No loop rewrite touches such a loop but an isp count, which may go in one
// with an __asm statement (inductionPass).
static int
loopUntouchable(const DfFunc *dP, const DfLoop *lP)
{
    return ( loopHolds(dP, lP) != 0 );
}

// Returns nonzero when block b runs on every turn of the loop, dominating
// every block whose edge goes back to the head.
static int
everyTurn(const DfFunc *dP, const DfLoop *lP, int b)
{
const Block *hP;
int i;

    hP = dP->flowP->blocksPP[lP->head];
    for( i = 0; i < hP->predCount; i++ )
    {
        if( inLoop(lP, hP->predPP[i]->id) && !dfDominates(dP->domP, b, hP->predPP[i]->id) )
        {
            return 0;
        }
    }
    return 1;
}

// Returns the range state after the last site of block b, or NULL when the
// block is unreached.
static DfRangeState *
rangesAtEnd(DfFunc *dP, int b)
{
DfRangeState *stP;
int s;

    stP = dfRangesEnter(dP, dP->flowP->blocksPP[b]);
    if( !stP )
    {
        return NULL;
    }
    for( s = dP->blockSiteP[b]; s < dP->blockSiteP[b + 1]; s++ )
    {
        dfRangesStep(dP, stP, s);
    }
    return stP;
}

// Returns the entry that added code in the loop's preheader goes after, or
// NULL when the loop has no preheader that may take code.
// The place is before the preheader's jmp to the head, or at its end when it
// falls into the head.
static Insn *
preheaderPlace(const DfFunc *dP, const DfLoop *lP, Insn *codeP)
{
const Block *pP;
Insn *lastP;
int last;

    if( lP->pre < 0 )
    {
        return NULL;
    }
    pP = dP->flowP->blocksPP[lP->pre];
    if( pP->isAsm )
    {
        return NULL;
    }
    last = dP->blockSiteP[lP->pre + 1] - 1;
    if( last < dP->blockSiteP[lP->pre] )
    {
        return pP->lastP;
    }
    lastP = dP->sitesP[last].insnP;
    if( lastP->afterSkip || (lastP->flags & (INSN_KEEP | INSN_TAIL)) || lastP->raw || !lastP->infoP )
    {
        return NULL;
    }
    if( strcmp(lastP->infoP->nameP, "jmp") == 0 )
    {
        if( !lastP->operandP || (lastP->operandP->kind != OPND_LABEL) )
        {
            return NULL;
        }
        return prevEntry(codeP, lastP);
    }
    if( lastP->infoP->flags & (OPF_JUMP | OPF_SKIP) )
    {
        return NULL;
    }
    return pP->lastP;
}

// Returns what AC must be given back after added code at block b's end, stP
// the range state there.
// Returns -1 for nothing when AC is dead, the word AC copies, which is
// reloaded, or -2 for a value no load gives back.
static int
acRestoreAt(const DfFunc *dP, const DfRangeState *stP, int b)
{
    if( !setHas(dP->liveP->outPP[b], DFL_AC) )
    {
        return -1;
    }
    return ( ((stP->rel == DFR_COPY) && (stP->relA >= DFL_WORDS) && !dP->locsP[stP->relA].noFact)?stP->relA:-2 );
}

// Returns nonzero when v lies within the range facts' bounds.
static int
fits(long long v)
{
    return ( (v >= -DF_RANGE_MAX) && (v <= DF_RANGE_MAX) );
}

// Returns nonzero when the counter w has a step, the loop's only write of
// w, on every turn and in no inner loop.
// The step is idx w, lac w / add K / dac w or the same with sub K, K a
// constant, or lac w / add d / dac w, d a word the loop never writes.
static int
ivStep(Iv *vP)
{
DfFunc *dP;
const DfLoop *lP;
const Insn *iP;
int writer;
int add;
int clear;
int l;
int i;
int s;
int b;
long k;

    dP = vP->dP;
    lP = vP->lP;
    writer = -1;
    for( i = 0; i < lP->blockCount; i++ )
    {
        for( s = dP->blockSiteP[lP->blocksP[i]]; s < dP->blockSiteP[lP->blocksP[i] + 1]; s++ )
        {
            if( setHas(dP->sitesP[s].mayP, vP->w) )
            {
                if( writer >= 0 )
                {
                    return 0;
                }
                writer = s;
            }
        }
    }
    if( writer < 0 )
    {
        return 0;
    }
    iP = dP->sitesP[writer].insnP;
    b = dP->sitesP[writer].blockP->id;
    if( untouchable(iP) || !namesWord(dP, writer, vP->w) )
    {
        return 0;
    }
    if( strcmp(iP->infoP->nameP, "idx") == 0 )
    {
        vP->c = 1;
        vP->stepFirst = writer;
        vP->stepLast = writer;
    }
    else if( strcmp(iP->infoP->nameP, "dac") == 0 )
    {
        add = writer - 1;
        // The add may carry the flag clear gen.c writes after a signed add
        // before its store.
        clear = 0;
        if( (add >= dP->blockSiteP[b]) && !untouchable(dP->sitesP[add].insnP) && (strcmp(dP->sitesP[add].insnP->infoP->nameP, "szo i spa sma") == 0) )
        {
            clear = 1;
            add--;
        }
        if( (add - 1) < dP->blockSiteP[b] )
        {
            return 0;
        }
        if( untouchable(dP->sitesP[add].insnP) || untouchable(dP->sitesP[add - 1].insnP) )
        {
            return 0;
        }
        if( (strcmp(dP->sitesP[add - 1].insnP->infoP->nameP, "lac") != 0) || !namesWord(dP, add - 1, vP->w) )
        {
            return 0;
        }
        iP = dP->sitesP[add].insnP;
        l = dP->sitesP[add].memLoc;
        if( constOperand(iP, &k) )
        {
            // A constant step is taken in its plain form only, with no flag
            // clear.
            // In a loop with an __asm statement the facts cannot drop the
            // clear, since the statement may write any word to them.
            // The isp count deletes the step with its clear, and the turns
            // it needs known show that the step never overflows.
            if( (clear && !vP->asmLoop) || (k == 0) )
            {
                return 0;
            }
            if( strcmp(iP->infoP->nameP, "add") == 0 )
            {
                vP->c = k;
            }
            else if( strcmp(iP->infoP->nameP, "sub") == 0 )
            {
                vP->c = -k;
            }
            else
            {
                return 0;
            }
        }
        else if( gLoopsWordStep && (strcmp(iP->infoP->nameP, "add") == 0) && namesWord(dP, add, l) && (l != vP->w) && loopInvariant(dP, lP, l) )
        {
            vP->c = 0;
            vP->stepLoc = l;
            vP->stepWordP = dP->locsP[l].nameP;
            vP->stepClear = clear;
        }
        else
        {
            return 0;
        }
        vP->stepFirst = add - 1;
        vP->stepLast = writer;
    }
    else
    {
        return 0;
    }
    for( s = vP->stepFirst; s <= vP->stepLast; s++ )
    {
        if( dP->sitesP[s].insnP->afterSkip )
        {
            return 0;
        }
    }
    return ( (dP->loopsP->innermostP[b] == vP->loop) && everyTurn(dP, lP, b) );
}

// Returns nonzero when site s is the counter's step or its end test.
static int
ivOwnSite(const Iv *vP, int s)
{
    return ( ((s >= vP->stepFirst) && (s <= vP->stepLast)) || (vP->testOk && (s >= vP->testFirst) && (s <= vP->testSkip)) );
}

// A run being read, coef * w + r so far, from its first site.
typedef struct Lin
{
    int on;
    int first;
    long coef;
    int sym;
    const char *symP;
    int symCoef;
    long konst;
    int mayOverflow;            // a step may overflow, by the range facts
    int writesIo;               // it holds a mul and its scl
} Lin;

// Starts a run at site s when it loads a value the run may build on.
static void
linStart(const Iv *vP, Lin *nP, int s)
{
DfFunc *dP;
const Insn *iP;
const Operand *oP;
const char *opP;
long v;

    dP = vP->dP;
    iP = dP->sitesP[s].insnP;
    oP = iP->operandP;
    opP = iP->infoP->nameP;
    memset(nP, 0, sizeof(Lin));
    nP->first = s;
    nP->sym = 1;
    if( strcmp(opP, "cla") == 0 )
    {
        nP->on = 1;
    }
    else if( (strcmp(opP, "lac") != 0) && (strcmp(opP, "law") != 0) )
    {
        return;
    }
    else if( !oP || oP->indirect )
    {
        return;
    }
    else if( namesWord(dP, s, vP->w) )
    {
        nP->coef = 1;
        nP->on = 1;
    }
    else if( constOperand(iP, &v) )
    {
        nP->konst = v;
        nP->on = 1;
    }
    else if( (oP->kind == OPND_ADDR) && oP->baseP )
    {
        nP->symP = oP->baseP;
        nP->symCoef = ( oP->byte?2:1 );
        nP->konst = oP->offset;
        nP->on = 1;
    }
    else if( (strcmp(opP, "lac") == 0) && (dP->sitesP[s].memLoc >= 0) && loopInvariant(dP, vP->lP, dP->sitesP[s].memLoc) )
    {
        nP->sym = 0;
        nP->on = 1;
    }
}

// Takes site s into the run when it goes on computing a linear value of the
// counter, stP the state before it.
// Returns the sites taken, 0 for none, 3 for a product's mul and its two scl.
static int
linStep(const Iv *vP, Lin *nP, const DfRangeState *stP, int s, int end)
{
DfFunc *dP;
const Insn *iP;
const Operand *oP;
const char *opP;
const DfRange *acP;
DfRange m;
long long lo;
long long hi;
long v;
int sign;
int n;

    dP = vP->dP;
    iP = dP->sitesP[s].insnP;
    oP = iP->operandP;
    opP = iP->infoP->nameP;
    acP = &stP->rP[DFL_AC];
    if( (strcmp(opP, "add") == 0) || (strcmp(opP, "sub") == 0) )
    {
        if( !oP || oP->indirect )
        {
            return 0;
        }
        sign = ( (opP[0] == 'a')?1:-1 );
        if( namesWord(dP, s, vP->w) )
        {
            nP->coef += sign;
        }
        else if( constOperand(iP, &v) )
        {
            nP->konst += sign * v;
        }
        else if( (oP->kind == OPND_ADDR) && oP->baseP && (oP->role == ROLE_MEM) )
        {
            if( (sign > 0) && (nP->symCoef == 0) )
            {
                nP->symP = oP->baseP;
                nP->symCoef = ( oP->byte?2:1 );
                nP->konst += oP->offset;
            }
            else
            {
                nP->sym = 0;
            }
        }
        else if( (dP->sitesP[s].memLoc >= 0) && loopInvariant(dP, vP->lP, dP->sitesP[s].memLoc) )
        {
            nP->sym = 0;
        }
        else
        {
            return 0;
        }
        dfRangeOperand(dP, stP, s, &m);
        lo = ( (sign > 0)?((long long)acP->lo + m.lo):((long long)acP->lo - m.hi) );
        hi = ( (sign > 0)?((long long)acP->hi + m.hi):((long long)acP->hi - m.lo) );
        if( !fits(lo) || !fits(hi) )
        {
            nP->mayOverflow = 1;
        }
        return 1;
    }
    if( (strcmp(opP, "sal") == 0) && oP && (oP->kind == OPND_SHIFT) )
    {
        n = (int)oP->bits;
        nP->coef <<= n;
        nP->konst <<= n;
        nP->symCoef <<= n;
        if( nP->symCoef > 2 )
        {
            nP->sym = 0;
        }
        if( !fits((long long)acP->lo << n) || !fits((long long)acP->hi << n) )
        {
            nP->mayOverflow = 1;
        }
        return 1;
    }
    if( (strcmp(opP, "mul") == 0) && constOperand(iP, &v) && ((s + 2) < end) && isShift(dP->sitesP[s + 1].insnP, "scl", 9) && isShift(dP->sitesP[s + 2].insnP, "scl", 8) && !dP->sitesP[s + 1].insnP->afterSkip && !dP->sitesP[s + 2].insnP->afterSkip && !ivOwnSite(vP, s + 1) && !ivOwnSite(vP, s + 2) )
    {
        nP->coef *= v;
        nP->konst *= v;
        if( nP->symCoef != 0 )
        {
            nP->sym = 0;
            nP->symCoef = 0;
        }
        if( !fits((long long)acP->lo * v) || !fits((long long)acP->hi * v) )
        {
            nP->mayOverflow = 1;
        }
        nP->writesIo = 1;
        return 3;
    }
    return 0;
}

// Returns nonzero when the two runs are the same instructions.
static int
sameText(const DfFunc *dP, const IvRun *aP, const IvRun *bP)
{
const Insn *iP;
const Insn *jP;
int i;

    if( (aP->last - aP->first) != (bP->last - bP->first) )
    {
        return 0;
    }
    for( i = 0; i <= (aP->last - aP->first); i++ )
    {
        iP = dP->sitesP[aP->first + i].insnP;
        jP = dP->sitesP[bP->first + i].insnP;
        if( (strcmp(iP->opP, jP->opP) != 0) || ((iP->argP == NULL) != (jP->argP == NULL)) || (iP->argP && (strcmp(iP->argP, jP->argP) != 0)) )
        {
            return 0;
        }
    }
    return 1;
}

// Ends the run being read at site last, stP the state after it.
// Keeps the run when its word may be stepped, with the counter in it, two
// sites at least, never -0, and its values with the step's within the word,
// or when it is an address.
static void
linClose(Iv *vP, Lin *nP, const DfRangeState *stP, int last, DfWord *liveP)
{
DfFunc *dP;
const Insn *iP;
const DfRange *acP;
IvRun *rP;
long long d;
int address;
int i;

    if( !nP->on )
    {
        return;
    }
    nP->on = 0;
    dP = vP->dP;
    if( (nP->coef == 0) || (last <= nP->first) || (vP->runCount >= IV_RUNS) )
    {
        return;
    }
    acP = &stP->rP[DFL_AC];
    if( acP->mz )
    {
        return;
    }
    d = (long long)nP->coef * vP->c;
    if( !fits(d) || !fits(nP->coef) )
    {
        return;
    }
    iP = dP->sitesP[last].insnP;
    address = ( iP->nodeP && ((iP->nodeP->typeP && typeIsPointer(iP->nodeP->typeP)) || iP->nodeP->isLvalue) );
    // A step by a word steps a run by that word itself, an address with the
    // counter once in it, so that its step is pointer arithmetic.
    if( (vP->stepLoc >= 0) && (!address || (nP->coef != 1)) )
    {
        return;
    }
    // An address is not held to the word, since C leaves an address outside
    // its object undefined, so an address computation that overflows is no
    // program's.
    if( !address && (nP->mayOverflow || !fits((long long)acP->lo + ((d < 0)?d:0)) || !fits((long long)acP->hi + ((d > 0)?d:0))) )
    {
        return;
    }
    if( nP->writesIo )
    {
        if( vP->ioLive )
        {
            return;
        }
        dfLiveAfter(dP, last, liveP);
        if( setHas(liveP, DFL_IO) )
        {
            return;
        }
    }
    rP = &vP->runs[vP->runCount];
    memset(rP, 0, sizeof(IvRun));
    rP->first = nP->first;
    rP->last = last;
    rP->coef = nP->coef;
    rP->sym = nP->sym;
    rP->symP = nP->symP;
    rP->symCoef = nP->symCoef;
    rP->konst = nP->konst;
    rP->same = -1;
    for( i = 0; i < vP->runCount; i++ )
    {
        if( (vP->runs[i].same < 0) && sameText(dP, &vP->runs[i], rP) )
        {
            rP->same = i;
            break;
        }
    }
    vP->runCount++;
}

// Finds the runs of the loop computing a linear value of the counter, in the
// blocks every turn runs.
static void
ivRuns(Iv *vP)
{
DfFunc *dP;
const DfLoop *lP;
DfRangeState *stP;
DfWord *liveP;
const Insn *iP;
Lin lin;
int taken;
int end;
int b;
int i;
int s;
int k;

    dP = vP->dP;
    lP = vP->lP;
    liveP = calloc((size_t)dP->words, sizeof(DfWord));
    if( !liveP )
    {
        diagFatal("out of memory");
    }
    for( i = 0; i < lP->blockCount; i++ )
    {
        b = lP->blocksP[i];
        if( !everyTurn(dP, lP, b) || !(stP = dfRangesEnter(dP, dP->flowP->blocksPP[b])) )
        {
            continue;
        }
        memset(&lin, 0, sizeof(lin));
        end = dP->blockSiteP[b + 1];
        for( s = dP->blockSiteP[b]; s < end; s++ )
        {
            iP = dP->sitesP[s].insnP;
            if( ivOwnSite(vP, s) || untouchable(iP) || iP->afterSkip )
            {
                linClose(vP, &lin, stP, s - 1, liveP);
                dfRangesStep(dP, stP, s);
                continue;
            }
            taken = ( lin.on?linStep(vP, &lin, stP, s, end):0 );
            if( taken > 0 )
            {
                for( k = 0; k < taken; k++ )
                {
                    dfRangesStep(dP, stP, s + k);
                }
                s += taken - 1;
                continue;
            }
            linClose(vP, &lin, stP, s - 1, liveP);
            linStart(vP, &lin, s);
            dfRangesStep(dP, stP, s);
        }
        linClose(vP, &lin, stP, end - 1, liveP);
        dfRangesLeave(stP);
    }
    free(liveP);
}

// Returns nonzero when block bP may hold part of the end test that starts
// at the head.
// That is the head itself or a block the test's earlier blocks alone reach,
// such as the szo's cma or the skip after it, blocks being in the list's
// order.
static int
regionBlock(const Block *bP, int head)
{
int i;

    if( bP->id == head )
    {
        return 1;
    }
    for( i = 0; i < bP->predCount; i++ )
    {
        if( (bP->predPP[i]->id < head) || (bP->predPP[i]->id >= bP->id) )
        {
            return 0;
        }
    }
    return ( bP->predCount > 0 );
}

// Finds the turns a test makes as the counter steps, v = a * w + r
// continuing while cont holds, 0 for v < 0, 1 for v >= 0, 2 for v != 0.
// Returns nonzero with *tripsP set when the count is exact.
static int
tripCount(long a, long r, long w0, long c, int cont, long *tripsP)
{
long long v0;
long long d;
long long t;

    v0 = (long long)a * w0 + r;
    d = (long long)a * c;
    if( cont == 0 )
    {
        if( d <= 0 )
        {
            return 0;
        }
        t = ( (v0 >= 0)?0:((-v0 + d - 1) / d) );
    }
    else if( cont == 1 )
    {
        if( d >= 0 )
        {
            return 0;
        }
        t = ( (v0 < 0)?0:((v0 / -d) + 1) );
    }
    else
    {
        if( ((v0 % d) != 0) || ((-v0 / d) < 0) )
        {
            return 0;
        }
        t = ( -v0 / d );
    }
    if( !fits(v0) || !fits(v0 + (t * d)) || !fits((long long)w0 + (t * c)) || (t >= DF_RANGE_MAX) )
    {
        return 0;
    }
    *tripsP = (long)t;
    return 1;
}

// Returns nonzero when site s names directly a word that may be a loop's
// variable bound, not the counter, a word facts may name, and one no site of
// the loop may write.
// The guard's control also takes a written one.
static int
ivBoundWord(const Iv *vP, int s)
{
const DfFunc *dP;
const Operand *oP;
int l;

    dP = vP->dP;
    oP = dP->sitesP[s].insnP->operandP;
    l = dP->sitesP[s].memLoc;
    // A counter stepped by a word asks it for its end test, -fno-loopvar or
    // not.
    if( !(gLoopsVarBound || (vP->stepLoc >= 0)) || !oP || oP->indirect || (l < DFL_WORDS) || (l == vP->w) || dP->locsP[l].noFact )
    {
        return 0;
    }
    return ( ((vP->stepLoc < 0) && gLoopsVarBoundWritten) || loopInvariant(dP, vP->lP, l) );
}

// Finds the guarded count of a test against a variable bound B,
// v = a * w - a * B continuing while cont holds, as for tripCount, the
// counter stepping by 1 from w0.
// Returns nonzero when the test may be so rewritten, the guard's facts in vP.
static int
ivGuard(Iv *vP, long a, long r, int cont, int bound)
{
DfFunc *dP;
const DfLoop *lP;
DfRangeState *stP;
long lo;
long hi;
long k;
int mz;

    dP = vP->dP;
    lP = vP->lP;
    if( (r != 0) || (vP->c != 1) || (lP->exitCount != 1) )
    {
        return 0;
    }
    if( !(((cont == 0) && (a == 1)) || ((cont == 1) && (a == -1)) || (cont == 2)) )
    {
        return 0;
    }
    stP = rangesAtEnd(dP, lP->pre);
    if( !stP )
    {
        return 0;
    }
    lo = stP->rP[bound].lo;
    hi = stP->rP[bound].hi;
    mz = stP->rP[bound].mz;
    dfRangesLeave(stP);
    // The tests are i < B (a = 1, cont 0), i <= B (a = -1, cont 1) and
    // i != B (cont 2).
    // The turns are B - w0, B - w0 + 1 and B - w0, none where that is not
    // above 0, so the count -(turns) is K - B, K = w0 or w0 - 1, and the
    // guard leaves the loop where it is not below 0.
    // B's interval at the preheader's end must show the count within the
    // word, B + 1 within it for <=, and B at least w0 for !=, which would
    // otherwise wrap.
    k = vP->w0 - ( (cont == 1)?1:0 );
    // A sas tells -0 from +0, so a -0 bound may never end a != loop.
    if( (cont == 2) && (mz || (lo < vP->w0)) )
    {
        return 0;
    }
    if( (cont == 1) && (hi >= DF_RANGE_MAX) )
    {
        return 0;
    }
    if( !fits((long long)k - hi) )
    {
        return 0;
    }
    // Where K > 0 and B's low end does not show K - B within the word, B is
    // tested for its sign first, a B of 0 or less then making no turn.
    vP->guardPre = !fits((long long)k - lo);
    vP->bound = bound;
    vP->guardK = k;
    vP->lastOne = ( cont == 1 );
    vP->boundMz = mz;
    return 1;
}

// Reads the end test of a counter stepped by a word as tripCount's
// v = a * w + r - a * B continuing while cont holds, B a bound word or none.
// Returns nonzero when it is w < N, N kept in vP for ivPtrFits.
static int
ivPtrTest(Iv *vP, long a, long r, int cont, int bound, int ovLive)
{
    // w < N for a = 1 and cont 0 (N = B - r), or for a = -1 and cont 1
    // (N = B + r + 1), in a loop with one way out, as the guard asks.
    // ovLive is set when the flag the test's szo cleared may be set on a
    // way in and is read after, which a test with no szo would leave set.
    if( ovLive || (vP->lP->exitCount != 1) || !(((cont == 0) && (a == 1)) || ((cont == 1) && (a == -1))) )
    {
        return 0;
    }
    vP->ptrBound = bound;
    vP->ptrNk = ( (cont == 0)?-r:(r + 1) );
    vP->ptrOk = 1;
    return 1;
}

// Returns nonzero when run rP, an address S + konst + w, S a symbol's
// address, may stand for the counter w in its end test.
// w < N becomes S + konst + w < S + konst + N, where no value of either side
// nor their difference may wrap.
static int
ivPtrFits(const Iv *vP, const IvRun *rP)
{
DfRangeState *stP;
long long sHi;
long long nLo;
long long nHi;
long long wLo;
long long wHi;
long long k;

    if( !vP->ptrOk || !rP->sym || (rP->symCoef == 0) || (rP->coef != 1) || (rP->same >= 0) )
    {
        return 0;
    }
    // d must be at least 1.
    // A step that may be 0 or less never makes the test end a loop the
    // address could not.
    if( (vP->dLo < 1) || vP->dMz || vP->w0Mz )
    {
        return 0;
    }
    nLo = vP->ptrNk;
    nHi = vP->ptrNk;
    if( vP->ptrBound >= 0 )
    {
        stP = rangesAtEnd(vP->dP, vP->lP->pre);
        if( !stP )
        {
            return 0;
        }
        nLo += stP->rP[vP->ptrBound].lo;
        nHi += stP->rP[vP->ptrBound].hi;
        if( stP->rP[vP->ptrBound].mz )
        {
            dfRangesLeave(stP);
            return 0;
        }
        dfRangesLeave(stP);
    }
    // The facts on the way in are w's start, the step d and N's bound, none
    // of which the loop writes.
    // By them every value the test sees is w's start or a value below N
    // stepped by d once.
    // w then stays within [start's low end, the larger of its high end and
    // N - 1 + d's], and S within a word address's 16 bits or a byte's 17
    // (dataflow.c's addresses).
    sHi = ( (rP->symCoef == 1)?0177777L:DF_RANGE_MAX );
    k = rP->konst;
    wLo = vP->w0Lo;
    wHi = nHi - 1 + vP->dHi;
    if( wHi < vP->w0Hi )
    {
        wHi = vP->w0Hi;
    }
    return ( fits(k + wLo) && fits(k + wHi + sHi) && fits(k + nLo) && fits(k + nHi + sHi) && fits(wLo - nHi) && fits(wHi - nLo) );
}

// Reads the end test at the loop's head, the counter against a constant and
// a skip passing over a jmp back into the loop.
// With the counter's start known, it also finds the turns and the counter's
// last value.
static void
ivTest(Iv *vP)
{
DfFunc *dP;
const DfLoop *lP;
const Block *hP;
const Block *skipBlockP;
const Block *exitP;
const Block *bodyP;
DfRangeState *stP;
const Insn *iP;
const char *opP;
Insn *eP;
long a;
long r;
long v;
long k;
int known;
int ops;
int mz;
int cont;
int bound;
int flagCleared;
int flagClear;
int ovLive;
int end;
int s;
int i;

    dP = vP->dP;
    lP = vP->lP;
    vP->testOk = 0;
    vP->bound = -1;
    vP->ptrOk = 0;
    vP->ptrBound = -1;
    bound = -1;
    flagCleared = 0;
    // A step by a word needs no start, since its test is made a stepped
    // address's, whose first value the preheader computes.
    if( !vP->startKnown && (vP->stepLoc < 0) )
    {
        return;
    }
    // The counter, loaded or already in AC, is compared against a constant
    // with at most one add or sub, as a comparison's szo / cma.
    // The skip (spa, sma, sza, sas K) passes over a jmp back into the loop,
    // to an exit block the test's skip alone reaches.
    hP = dP->flowP->blocksPP[lP->head];
    stP = dfRangesEnter(dP, hP);
    if( !stP )
    {
        return;
    }
    known = ( (stP->rel == DFR_COPY) && (stP->relA == vP->w) );
    flagClear = ( stP->rP[DFL_OV].hi == 0 );
    a = ( known?1:0 );
    r = 0;
    ops = 0;
    mz = -1;
    cont = -1;
    k = 0;
    end = dP->siteCount;
    s = dP->blockSiteP[lP->head];
    for( ; s < end; s++ )
    {
        iP = dP->sitesP[s].insnP;
        if( untouchable(iP) || !inLoop(lP, dP->sitesP[s].blockP->id) || !regionBlock(dP->sitesP[s].blockP, lP->head) )
        {
            break;
        }
        opP = iP->infoP->nameP;
        if( (iP->afterSkip) && (strcmp(opP, "cma") != 0) )
        {
            break;
        }
        if( (strcmp(opP, "lac") == 0) || (strcmp(opP, "law") == 0) || (strcmp(opP, "cla") == 0) )
        {
            // A load after the arithmetic is no comparison of one value.
            if( ops > 0 )
            {
                break;
            }
            bound = -1;
            if( strcmp(opP, "cla") == 0 )
            {
                a = 0;
                r = 0;
            }
            else if( namesWord(dP, s, vP->w) )
            {
                a = 1;
                r = 0;
            }
            else if( constOperand(iP, &v) )
            {
                a = 0;
                r = v;
            }
            else if( (strcmp(opP, "lac") == 0) && ivBoundWord(vP, s) )
            {
                // A variable bound, the counter subtracted from it next.
                a = 0;
                r = 0;
                bound = dP->sitesP[s].memLoc;
            }
            else
            {
                break;
            }
            known = 1;
        }
        else if( ((strcmp(opP, "add") == 0) || (strcmp(opP, "sub") == 0)) && known && (ops == 0) )
        {
            if( namesWord(dP, s, vP->w) && (a == 0) )
            {
                a = ( (opP[0] == 'a')?1:-1 );
                // The bound in AC and the counter added, which is no
                // comparison.
                if( (bound >= 0) && (a > 0) )
                {
                    break;
                }
            }
            else if( constOperand(iP, &v) && (a != 0) && (bound < 0) )
            {
                r += ( (opP[0] == 'a')?v:-v );
            }
            else if( (strcmp(opP, "sub") == 0) && (a == 1) && (bound < 0) && ivBoundWord(vP, s) )
            {
                // The counter less a variable bound.
                bound = dP->sitesP[s].memLoc;
            }
            else
            {
                break;
            }
            ops++;
        }
        else if( (strcmp(opP, "szo") == 0) && known && (mz < 0) && ((s + 1) < end) && (strcmp(dP->sitesP[s + 1].insnP->infoP->nameP, "cma") == 0) )
        {
            // The cma runs only on an overflow, whose result is never 0, so
            // the difference's -0 is judged before it.
            mz = stP->rP[DFL_AC].mz;
            flagCleared = 1;
            dfRangesStep(dP, stP, s);
            s++;
        }
        else if( known && (a != 0) && ((strcmp(opP, "spa") == 0) || (strcmp(opP, "sma") == 0) || (strcmp(opP, "sza") == 0) || ((strcmp(opP, "sas") == 0) && (bound < 0) && (constOperand(iP, &k) || ((a == 1) && (r == 0) && ivBoundWord(vP, s))))) )
        {
            if( (mz < 0)?stP->rP[DFL_AC].mz:mz )
            {
                break;
            }
            cont = ( (opP[1] == 'p')?0:((opP[1] == 'm')?1:2) );
            if( (opP[1] == 'a') && constOperand(iP, &k) )
            {
                // sas K, on while v - K != 0.
                r -= k;
            }
            else if( opP[1] == 'a' )
            {
                // sas B, on while the counter is not the bound.
                bound = dP->sitesP[s].memLoc;
            }
            vP->testFirst = dP->blockSiteP[lP->head];
            vP->testSkip = s;
            break;
        }
        else if( known && (a != 0) && (strncmp(opP, "sza sma", 7) == 0) )
        {
            // A combined skip, where sza sma goes on while v > 0, which is
            // -v < 0, and sza sma i while v <= 0, -v >= 0.
            // A -0 v is 0 or below, and its -v, +0, not below 0, so -0 needs
            // no test.
            // v negated is a * w + r - a * B with a and r negated.
            a = -a;
            r = -r;
            cont = ( (opP[7] == '\0')?0:1 );
            vP->testFirst = dP->blockSiteP[lP->head];
            vP->testSkip = s;
            break;
        }
        else
        {
            break;
        }
        dfRangesStep(dP, stP, s);
    }
    dfRangesLeave(stP);
    if( (cont < 0) || ((vP->testSkip + 1) >= end) )
    {
        return;
    }
    // The skip passes over a jmp into the loop.
    // The skip's other way out is the exit, which nothing else reaches.
    iP = dP->sitesP[vP->testSkip + 1].insnP;
    if( untouchable(iP) || (strcmp(iP->infoP->nameP, "jmp") != 0) || !iP->operandP || (iP->operandP->kind != OPND_LABEL) )
    {
        return;
    }
    bodyP = dP->sitesP[vP->testSkip + 1].blockP;
    skipBlockP = dP->sitesP[vP->testSkip].blockP;
    if( (bodyP->succCount != 1) || !inLoop(lP, bodyP->succPP[0]->id) )
    {
        return;
    }
    exitP = NULL;
    for( i = 0; i < skipBlockP->succCount; i++ )
    {
        if( skipBlockP->succPP[i] != bodyP )
        {
            exitP = skipBlockP->succPP[i];
        }
    }
    // The last value, or the guard's way out, goes at the exit, which the
    // test alone must then reach.
    // A stepped address's test needs neither.
    if( !exitP || inLoop(lP, exitP->id) || ((exitP->predCount != 1) && (vP->stepLoc < 0)) )
    {
        return;
    }
    vP->exitBlock = exitP->id;
    if( setHas(dP->liveP->inPP[exitP->id], DFL_AC) || setHas(dP->liveP->inPP[bodyP->succPP[0]->id], DFL_AC) )
    {
        return;
    }
    if( vP->stepLoc >= 0 )
    {
        vP->lastNeeded = setHas(dP->liveP->inPP[exitP->id], vP->w);
        ovLive = ( flagCleared && !flagClear && (setHas(dP->liveP->inPP[exitP->id], DFL_OV) || setHas(dP->liveP->inPP[bodyP->succPP[0]->id], DFL_OV)) );
        if( !vP->lastNeeded && ivPtrTest(vP, a, r, cont, bound, ovLive) )
        {
            vP->exitAfterP = (Insn *)iP;
            vP->testOk = 1;
        }
        return;
    }
    if( bound >= 0 )
    {
        // The test's szo clears the flag on every way into the body and
        // out of the loop.
        // A guarded count clears nothing, and its guard cannot overflow, so
        // the flag must be clear on every way into the head where it is read
        // after.
        if( flagCleared && !flagClear && (setHas(dP->liveP->inPP[exitP->id], DFL_OV) || setHas(dP->liveP->inPP[bodyP->succPP[0]->id], DFL_OV)) )
        {
            return;
        }
        if( !ivGuard(vP, a, r, cont, bound) )
        {
            return;
        }
    }
    else if( !tripCount(a, r, vP->w0, vP->c, cont, &vP->trips) || (vP->trips < 1) )
    {
        return;
    }
    else
    {
        vP->wLast = vP->w0 + (vP->trips * vP->c);
    }
    // A count of at least one turn, guarded or known, may enter the body
    // at its top.
    // The test's jmp names the top, and the preheader's jmp to the head, if
    // it ends in one, is the way in.
    vP->bodyLabelP = iP->argP;
    vP->preJmpP = NULL;
    s = dP->blockSiteP[lP->pre + 1] - 1;
    if( (s >= dP->blockSiteP[lP->pre]) && (strcmp(dP->sitesP[s].insnP->infoP->nameP, "jmp") == 0) )
    {
        vP->preJmpP = dP->sitesP[s].insnP;
    }
    vP->lastNeeded = setHas(dP->liveP->inPP[exitP->id], vP->w);
    // The last value goes after the exit's labels, or after the jmp when it
    // has none.
    vP->exitAfterP = (Insn *)iP;
    for( eP = exitP->firstP; eP; eP = eP->nextP )
    {
        if( eP->labelP && !eP->opP )
        {
            vP->exitAfterP = eP;
        }
        else if( !eP->commentP && !eP->deleted )
        {
            break;
        }
        if( eP == exitP->lastP )
        {
            break;
        }
    }
    vP->testOk = 1;
}

// Returns what becomes of AC from site s to the end of block b.
// Returns 1 when a site reads it before any writes it, 0 when the end test's
// first site, which a rewrite replaces, comes first or a site surely writes
// it, and -1 for neither.
static int
ivAcFate(const Iv *vP, int b, int s)
{
const DfFunc *dP;
int end;

    dP = vP->dP;
    end = dP->blockSiteP[b + 1];
    for( ; s < end; s++ )
    {
        if( vP->testOk && (s == vP->testFirst) )
        {
            return 0;
        }
        if( setHas(dP->sitesP[s].readsP, DFL_AC) )
        {
            return 1;
        }
        if( setHas(dP->sitesP[s].mustP, DFL_AC) )
        {
            return 0;
        }
    }
    return -1;
}

// Returns nonzero when code after the counter's step reads the value the
// step, an idx or lac / add / dac, leaves in AC.
// Propagation lets AC stand for the word, so `i++; if( i == 2 )` reads idx's
// AC.
static int
ivAcReadAfterStep(const Iv *vP)
{
const DfFunc *dP;
const Block *bP;
int fate;
int i;

    dP = vP->dP;
    bP = dP->sitesP[vP->stepLast].blockP;
    // The step's block is read on, or past its end a successor's first
    // sites, the end test's reading alone allowed, since a rewrite replaces
    // it.
    // A successor that reaches its end with AC unread and live counts as a
    // read.
    fate = ivAcFate(vP, bP->id, vP->stepLast + 1);
    if( fate >= 0 )
    {
        return fate;
    }
    if( !setHas(dP->liveP->outPP[bP->id], DFL_AC) )
    {
        return 0;
    }
    for( i = 0; i < bP->succCount; i++ )
    {
        if( ivAcFate(vP, bP->succPP[i]->id, dP->blockSiteP[bP->succPP[i]->id]) != 0 )
        {
            return 1;
        }
    }
    return 0;
}

// Returns nonzero when the counter's step may go with a rewritten test.
// Nothing else in the loop may read the counter, no other exit find it live,
// and no code but the test read the value the step leaves in AC
// (ivAcReadAfterStep).
static int
ivRemovable(const Iv *vP)
{
DfFunc *dP;
const DfLoop *lP;
int inRun;
int i;
int s;
int r;

    dP = vP->dP;
    lP = vP->lP;
    if( !gLoopsIvAcAfterStep && ivAcReadAfterStep(vP) )
    {
        return 0;
    }
    for( i = 0; i < lP->exitCount; i++ )
    {
        if( (dP->sitesP[vP->testSkip].blockP->id != lP->exitFromP[i]) && setHas(dP->liveP->inPP[lP->exitToP[i]], vP->w) )
        {
            return 0;
        }
    }
    for( i = 0; i < lP->blockCount; i++ )
    {
        for( s = dP->blockSiteP[lP->blocksP[i]]; s < dP->blockSiteP[lP->blocksP[i] + 1]; s++ )
        {
            if( ivOwnSite(vP, s) || !setHas(dP->sitesP[s].readsP, vP->w) )
            {
                continue;
            }
            inRun = 0;
            for( r = 0; r < vP->runCount; r++ )
            {
                if( (s >= vP->runs[r].first) && (s <= vP->runs[r].last) )
                {
                    inRun = 1;
                }
            }
            if( !inRun )
            {
                return 0;
            }
        }
    }
    return 1;
}

// Inserts the load of a constant's bits after afterP, as cla, law n,
// law i n, or a pool literal, and returns it.
static Insn *
insertConst(Insn *afterP, long value)
{
char text[32];
unsigned long bits;

    bits = ( (value < 0)?((~(unsigned long)(-value)) & WORD_MASK):(unsigned long)value );
    if( bits == 0 )
    {
        return emitInsertAfter(afterP, "cla", NULL);
    }
    if( bits <= 07777 )
    {
        snprintf(text, sizeof(text), "0%lo", bits);
        return emitInsertAfter(afterP, "law", text);
    }
    if( ((~bits) & WORD_MASK) <= 07777 )
    {
        snprintf(text, sizeof(text), "i 0%lo", (~bits) & WORD_MASK);
        return emitInsertAfter(afterP, "law", text);
    }
    snprintf(text, sizeof(text), "[%07lo]", bits);
    return emitInsertAfter(afterP, "lac", text);
}

// Returns a pool literal's text for a constant.
static const char *
constText(long value)
{
char text[32];
unsigned long bits;

    bits = ( (value < 0)?((~(unsigned long)(-value)) & WORD_MASK):(unsigned long)value );
    snprintf(text, sizeof(text), "[%07lo]", bits);
    return treeStrdup(text);
}

// Returns a pool literal's text for symCoef * symP + konst.
static const char *
addressText(const char *symP, int symCoef, long konst)
{
char text[256];
const char *signP;
unsigned long mag;

    if( symCoef == 0 )
    {
        return constText(konst);
    }
    signP = ( (konst < 0)?"-":"+" );
    mag = (unsigned long)( (konst < 0)?-konst:konst );
    snprintf(text, sizeof(text), "[%s%s%s0%lo]", symP, ( (symCoef == 2)?"*2":"" ), signP, mag);
    return treeStrdup(text);
}

// Returns nonzero when run rP computes an address.
// That is a word or byte address known, or an add or subtract of pointer
// arithmetic in it (INSN_ADDR).
static int
runIsAddress(const DfFunc *dP, const IvRun *rP)
{
int s;

    if( rP->sym && (rP->symCoef != 0) )
    {
        return 1;
    }
    for( s = rP->first; s <= rP->last; s++ )
    {
        if( dP->sitesP[s].insnP->flags & INSN_ADDR )
        {
            return 1;
        }
    }
    return 0;
}

// Returns nonzero when the next instruction after iP carries the label
// labelP.
static int
labelFollows(const Insn *iP, const char *labelP)
{
    for( iP = iP->nextP; iP; iP = iP->nextP )
    {
        if( iP->labelP && (strcmp(iP->labelP, labelP) == 0) )
        {
            return 1;
        }
        if( iP->opP && !iP->deleted && !iP->commentP )
        {
            return 0;
        }
    }
    return 0;
}

// Makes the test a guarded count of a variable bound B, after preP in the
// preheader, the count K - B into its word and the loop left where it is
// not below 0.
// The body is entered at its top, so the count is -(turns).
static void
ivGuardApply(Iv *vP, Insn *preP, Insn *skipP, long *countsP)
{
DfFunc *dP;
Node *nodeP;
Insn *atP;
const char *cntP;
const char *doneP;
const char *boundP;
int s;

    dP = vP->dP;
    nodeP = skipP->nodeP;
    boundP = dP->locsP[vP->bound].nameP;
    cntP = genNewTemp();
    optNoteTemp(cntP);
    doneP = genNewLabel();
    // B's sign is tested first where K - B may overflow.
    if( vP->guardPre && !gLoopsVarNoGuard )
    {
        preP = emitInsertAfter(preP, "lac", boundP);
        preP->nodeP = nodeP;
        preP = emitInsertAfter(preP, "spa", NULL);
        preP->isSkip = 1;
        preP->nodeP = nodeP;
        preP = emitInsertAfter(preP, "jmp", doneP);
        preP->nodeP = nodeP;
    }
    preP = insertConst(preP, vP->guardK);
    preP->nodeP = nodeP;
    preP = emitInsertAfter(preP, gGenSwapSub?"add":"sub", boundP);
    preP->nodeP = nodeP;
    if( !gLoopsVarNoGuard )
    {
        preP = emitInsertAfter(preP, "sma", NULL);
        preP->isSkip = 1;
        preP->nodeP = nodeP;
        preP = emitInsertAfter(preP, "jmp", doneP);
        preP->nodeP = nodeP;
    }
    preP = emitInsertAfter(preP, "dac", cntP);
    preP->nodeP = nodeP;
    // The way in goes to the body's top, past the isp.
    if( vP->preJmpP )
    {
        emitSetInsn(vP->preJmpP, "jmp", vP->bodyLabelP);
        if( labelFollows(vP->preJmpP, vP->bodyLabelP) )
        {
            vP->preJmpP->deleted = 1;
        }
    }
    else
    {
        preP = emitInsertAfter(preP, "jmp", vP->bodyLabelP);
        preP->nodeP = nodeP;
    }
    emitSetInsn(skipP, "isp", cntP);
    skipP->isSkip = 1;
    countsP[OPT_LOOP_END_GUARD]++;
    // The counter's step goes unless keepStep, its last value, B or B + 1,
    // then stored on the loop's way out where it is read, the guard's way
    // out finding the start the preheader stored.
    atP = vP->exitAfterP;
    if( !vP->keepStep )
    {
        for( s = vP->stepFirst; s <= vP->stepLast; s++ )
        {
            dP->sitesP[s].insnP->deleted = 1;
        }
        if( vP->lastNeeded && !gLoopsIvNoLast )
        {
            atP = emitInsertAfter(atP, "lac", boundP);
            atP->nodeP = nodeP;
            // add never leaves -0, so a -0 bound is stored as +0, as the
            // counter's idx would have left it.
            if( vP->lastOne || vP->boundMz )
            {
                atP = emitInsertAfter(atP, "add", constText(vP->lastOne?1:0));
                atP->nodeP = nodeP;
            }
            atP = emitInsertAfter(atP, "dac", vP->wP);
            atP->nodeP = nodeP;
        }
    }
    emitLabelAfter(atP, doneP);
}

// Makes the end test of a counter stepped by a word run rP's (ivPtrFits).
// The test compares its address q against E = S + konst + N, the run's
// address at the counter's end, a constant or computed after preP where N
// has a word.
static void
ivPtrApply(Iv *vP, Insn *codeP, Insn *preP, Insn *skipP, const IvRun *rP, long *countsP)
{
DfFunc *dP;
Node *nodeP;
Insn *iP;
const char *endP;
const char *eP;
long nk;
int s;

    dP = vP->dP;
    nodeP = skipP->nodeP;
    // The control puts the end one word low, so a turn on N - 1 is lost.
    nk = vP->ptrNk - ( gLoopsWordOffByOne?1:0 );
    endP = addressText(rP->symP, rP->symCoef, rP->konst + nk);
    // preP is the preheader's place before the runs' first values, so that
    // AC holds q on both ways into the test, as on the back edge after q's
    // step, and its lac q may go.
    if( vP->ptrBound >= 0 )
    {
        eP = genNewTemp();
        optNoteTemp(eP);
        preP = emitInsertAfter(preP, "lac", endP);
        preP->nodeP = nodeP;
        preP = emitInsertAfter(preP, "add", dP->locsP[vP->ptrBound].nameP);
        preP->nodeP = nodeP;
        preP->flags |= INSN_ADDR;
        preP = emitInsertAfter(preP, "dac", eP);
        preP->nodeP = nodeP;
        endP = eP;
    }
    // The test is lac q / sub E / spa, which cannot wrap, so it needs no
    // szo.
    iP = emitInsertAfter(prevEntry(codeP, skipP), "lac", rP->qP);
    iP->nodeP = nodeP;
    iP = emitInsertAfter(iP, gGenSwapSub?"add":"sub", endP);
    iP->nodeP = nodeP;
    emitSetInsn(skipP, "spa", NULL);
    skipP->isSkip = 1;
    // The counter's step goes, since nothing else reads it and it is dead on
    // the way out (ivTest).
    for( s = vP->stepFirst; s <= vP->stepLast; s++ )
    {
        dP->sitesP[s].insnP->deleted = 1;
    }
    countsP[OPT_LOOP_END_PTR]++;
}

// Returns the preheader's store of the counter's start, or NULL when its
// last write of the counter is no plain store or is read there.
static Insn *
ivStartStore(const Iv *vP)
{
const DfFunc *dP;
const DfSite *sP;
int s;

    dP = vP->dP;
    for( s = dP->blockSiteP[vP->lP->pre + 1] - 1; s >= dP->blockSiteP[vP->lP->pre]; s-- )
    {
        sP = &dP->sitesP[s];
        if( setHas(sP->mayP, vP->w) )
        {
            if( untouchable(sP->insnP) || sP->insnP->afterSkip || !namesWord(dP, s, vP->w) )
            {
                return NULL;
            }
            return ( ((strcmp(sP->insnP->infoP->nameP, "dac") == 0) || (strcmp(sP->insnP->infoP->nameP, "dzm") == 0))?sP->insnP:NULL );
        }
        if( setHas(sP->readsP, vP->w) )
        {
            return NULL;
        }
    }
    return NULL;
}

// Applies a rewrite, every run made its stepped word (useRuns) and the end
// test made endKind, sas on run sasRun's word or, for END_PTR, its address.
static void
ivApply(Iv *vP, Insn *codeP, int useRuns, int endKind, int sasRun, long *countsP)
{
DfFunc *dP;
IvRun *rP;
Insn *preP;
Insn *stepAtP;
Insn *iP;
Insn *skipP;
const char *cntP;
long d;
int enter;
int r;
int s;

    dP = vP->dP;
    preP = vP->preAfterP;
    stepAtP = prevEntry(codeP, dP->sitesP[vP->stepFirst].insnP);
    for( r = 0; useRuns && (r < vP->runCount); r++ )
    {
        rP = &vP->runs[r];
        if( rP->same >= 0 )
        {
            rP->qP = vP->runs[rP->same].qP;
        }
        else
        {
            rP->qP = genNewTemp();
            optNoteTemp(rP->qP);
            // Its first value on the way in, a constant when the run is one
            // of the counter's known start, else the run itself.
            if( rP->sym && vP->startKnown )
            {
                if( rP->symCoef == 0 )
                {
                    preP = insertConst(preP, rP->konst + (rP->coef * vP->w0));
                }
                else
                {
                    preP = emitInsertAfter(preP, "lac", addressText(rP->symP, rP->symCoef, rP->konst + (rP->coef * vP->w0)));
                }
                preP->nodeP = dP->sitesP[rP->last].insnP->nodeP;
            }
            else
            {
                for( s = rP->first; s <= rP->last; s++ )
                {
                    iP = dP->sitesP[s].insnP;
                    preP = emitInsertAfter(preP, iP->opP, iP->argP);
                    preP->nodeP = iP->nodeP;
                }
            }
            preP = emitInsertAfter(preP, "dac", rP->qP);
            preP->nodeP = dP->sitesP[rP->last].insnP->nodeP;
            // Its step, just before the counter's, by the counter's word, an
            // address's step (linClose), or by a constant.
            d = rP->coef * vP->c;
            if( vP->stepLoc >= 0 )
            {
                iP = emitInsertAfter(stepAtP, "lac", rP->qP);
                iP->nodeP = dP->sitesP[rP->last].insnP->nodeP;
                iP = emitInsertAfter(iP, "add", vP->stepWordP);
                iP->nodeP = dP->sitesP[rP->last].insnP->nodeP;
                // Its step past the last turn, an address the program never
                // forms, may wrap where no turn's did, so it takes the
                // clear, as a product's step does.
                // It does not where the facts showed it never wraps, as
                // ivPtrFits does where the end test is the address's.
                // It also does not where the counter's step, kept, clears the
                // flag after it.
                // The add is then left a plain one, which the facts take as
                // able to set the flag, so that the counter's clear stays.
                if( (endKind == END_PTR) && ivPtrFits(vP, rP) )
                {
                    iP->flags |= INSN_ADDR;
                }
                else if( !((endKind == END_KEEP) && vP->stepClear) )
                {
                    iP = emitInsertAfter(iP, "szo i spa sma", NULL);
                    iP->nodeP = dP->sitesP[rP->last].insnP->nodeP;
                }
                iP = emitInsertAfter(iP, "dac", rP->qP);
                countsP[OPT_LOOP_WORD_STEPPED]++;
            }
            else if( d == 1 )
            {
                iP = emitInsertAfter(stepAtP, "idx", rP->qP);
            }
            else
            {
                iP = emitInsertAfter(stepAtP, "lac", rP->qP);
                iP->nodeP = dP->sitesP[rP->last].insnP->nodeP;
                iP = emitInsertAfter(iP, "add", constText(d));
                iP->nodeP = dP->sitesP[rP->last].insnP->nodeP;
                // An address's step is pointer arithmetic, which leaves the
                // flag.
                // A product's step past the last turn may overflow where no
                // turn's product did, so it takes the clear, which the range
                // facts drop where it cannot.
                if( runIsAddress(dP, rP) )
                {
                    iP->flags |= INSN_ADDR;
                }
                else
                {
                    iP = emitInsertAfter(iP, "szo i spa sma", NULL);
                    iP->nodeP = dP->sitesP[rP->last].insnP->nodeP;
                }
                iP = emitInsertAfter(iP, "dac", rP->qP);
            }
            iP->nodeP = dP->sitesP[rP->last].insnP->nodeP;
            countsP[OPT_LOOP_STEPPED]++;
        }
        iP = dP->sitesP[rP->first].insnP;
        emitSetInsn(iP, "lac", rP->qP);
        for( s = rP->first + 1; s <= rP->last; s++ )
        {
            dP->sitesP[s].insnP->deleted = 1;
        }
    }
    if( endKind == END_KEEP )
    {
        if( vP->acRestore >= 0 )
        {
            emitInsertAfter(preP, "lac", dP->locsP[vP->acRestore].nameP);
        }
        return;
    }
    // The test, its skip rewritten, the rest of it deleted.
    for( s = vP->testFirst; s < vP->testSkip; s++ )
    {
        dP->sitesP[s].insnP->deleted = 1;
    }
    skipP = dP->sitesP[vP->testSkip].insnP;
    if( endKind == END_GUARD )
    {
        ivGuardApply(vP, preP, skipP, countsP);
        return;
    }
    if( endKind == END_PTR )
    {
        ivPtrApply(vP, codeP, vP->preAfterP, skipP, &vP->runs[sasRun], countsP);
        return;
    }
    // A known count of at least one turn needs no test on the way in.
    // Where the preheader ends in a jmp to the head, it enters the body at
    // its top, a word and a test less, but not where -O may unroll the
    // loop, whose copies are entered by that jmp to the head.
    // A loop with an __asm statement is entered at its test as before.
    enter = ( gLoopsEnter && !vP->asmLoop && vP->preJmpP && !((gGenOpt == OPT_SPEED) && gLoopsUnroll) );
    if( endKind == END_ISP )
    {
        cntP = genNewTemp();
        optNoteTemp(cntP);
        // The count is -(turns), or a turn early where the way in passes
        // the isp.
        // The control drops a turn.
        preP = insertConst(preP, -(vP->trips + ( enter?0:1 ) - ( gLoopsIspNoGuard?1:0 )));
        preP = emitInsertAfter(preP, "dac", cntP);
        emitSetInsn(skipP, "isp", cntP);
        countsP[OPT_LOOP_END_ISP]++;
        // The dead code keeps the counter's start where it takes an __asm
        // statement to read every word, so its store goes here.
        // The loop no longer reads the counter, and where it is read after
        // the loop its last value is stored.
        if( vP->asmLoop && (iP = ivStartStore(vP)) )
        {
            iP->deleted = 1;
        }
    }
    else
    {
        rP = &vP->runs[sasRun];
        emitSetInsn(skipP, "sas", addressText(rP->symP, rP->symCoef, rP->konst + (rP->coef * vP->wLast)));
        iP = emitInsertAfter(prevEntry(codeP, skipP), "lac", rP->qP);
        iP->nodeP = skipP->nodeP;
        countsP[OPT_LOOP_END_SAS]++;
    }
    skipP->isSkip = 1;
    if( enter )
    {
        emitSetInsn(vP->preJmpP, "jmp", vP->bodyLabelP);
        if( labelFollows(vP->preJmpP, vP->bodyLabelP) )
        {
            vP->preJmpP->deleted = 1;
        }
        countsP[OPT_LOOP_ENTERED]++;
    }
    for( s = vP->stepFirst; s <= vP->stepLast; s++ )
    {
        dP->sitesP[s].insnP->deleted = 1;
    }
    if( vP->lastNeeded && !gLoopsIvNoLast )
    {
        iP = insertConst(vP->exitAfterP, vP->wLast);
        emitInsertAfter(iP, "dac", vP->wP);
    }
}

// The loops of a known count in the function the induction variables are
// rewriting, for the default's trade, each by its turns and the labels its
// head may carry.
// Those labels are the test's as the loop stands and the body's top, where
// the way in enters once ivApply makes the count one.
// gTripsN is -1 until ivTripsFill has run for the function.
typedef struct IvTrip
{
    const char *headP;
    const char *bodyP;
    long trips;
} IvTrip;

static IvTrip gTrips[IV_TRIPS];
static int gTripsN = -1;

static int unrollTrips(DfFunc *dP, int k, Insn *codeP, long *tripsP, int *skipP);
static const char *bareArg(const char *argP);

// Returns nonzero when block bP carries the label among the labels before
// its first instruction.
static int
blockHasLabel(const Block *bP, const char *labelP)
{
Insn *iP;

    for( iP = bP->firstP; iP; iP = iP->nextP )
    {
        if( iP->labelP && (strcmp(iP->labelP, labelP) == 0) )
        {
            return 1;
        }
        if( (iP->opP && !iP->deleted) || (iP == bP->lastP) )
        {
            break;
        }
    }
    return 0;
}

// Fills gTrips with the function's loops whose turns are known, as
// unrolling finds them.
// That is a counter's test or one the induction variables already made an
// isp count or a sas.
static void
ivTripsFill(DfFunc *dP, Insn *codeP)
{
const DfLoop *lP;
const Insn *jP;
long trips;
int skip;
int k;

    gTripsN = 0;
    for( k = 0; (k < dP->loopsP->count) && (gTripsN < IV_TRIPS); k++ )
    {
        lP = &dP->loopsP->loopsP[k];
        if( loopUntouchable(dP, lP) || !unrollTrips(dP, k, codeP, &trips, &skip) || (trips < 1) || ((skip + 1) >= dP->siteCount) )
        {
            continue;
        }
        jP = dP->sitesP[skip + 1].insnP;
        gTrips[gTripsN].headP = blockLabel(dP->flowP->blocksPP[lP->head]);
        gTrips[gTripsN].bodyP = ( (jP->opP && (strcmp(jP->opP, "jmp") == 0) && jP->argP)?bareArg(jP->argP):NULL );
        gTrips[gTripsN].trips = trips;
        gTripsN++;
    }
}

// Returns a loop's weight in the trade's time, its turns where gTrips has
// them, else IV_WEIGHT.
static long
ivTripWeight(const Block *headP)
{
int i;

    for( i = 0; i < gTripsN; i++ )
    {
        if( (gTrips[i].headP && blockHasLabel(headP, gTrips[i].headP)) || (gTrips[i].bodyP && blockHasLabel(headP, gTrips[i].bodyP)) )
        {
            return gTrips[i].trips;
        }
    }
    return IV_WEIGHT;
}

// Measures the function's words and its time, each instruction's time
// weighted by IV_WEIGHT for each loop holding it.
// Counts every word of code and data and each pool literal and temporary
// once.
// With tradeP, also gives the trade's time.
// With asmByText, for a loop that holds an __asm statement, a statement
// passes over the next word only where its text may (gIrAsmByText).
// Otherwise one before the isp of a count would seem to pass over it, which
// makes an inner loop of the body and weighs it twice.
static void
ivMeasure(const char *nameP, int fn, Insn *codeP, int asmByText, long *wordsP, long *timeP, long *tradeP)
{
const Flow *flowP;
DfFunc *dP;
const char **namesPP;
const char *argP;
char prefix[32];
size_t prefixLen;
Insn *iP;
long words;
long time;
long weight;
long trade;
long tradeWeight;
int names;
int cap;
int depth;
int inner;
int t;
int b;
int s;
int i;
int k;

    gIrAsmByText = asmByText;
    flowP = irBuildFlow(nameP, fn, codeP);
    gIrAsmByText = 0;
    dP = dfBuild(flowP);
    dfLoopsTake(dP);
    time = 0;
    trade = 0;
    for( b = 0; b < flowP->count; b++ )
    {
        inner = ( dP->loopsP?dP->loopsP->innermostP[b]:-1 );
        depth = ( (inner >= 0)?dP->loopsP->loopsP[inner].depth:0 );
        weight = 1;
        for( i = 0; (i < depth) && (i < IV_DEPTH_MAX); i++ )
        {
            weight *= IV_WEIGHT;
        }
        // The trade's time weighs each loop by its turns where they are
        // known (ivTripWeight).
        // The product held to TRADE_WEIGHT_MAX, so the sum stays inside a
        // long.
        tradeWeight = 1;
        for( i = 0, k = inner; tradeP && (k >= 0) && (i < IV_DEPTH_MAX); i++, k = dP->loopsP->loopsP[k].parent )
        {
            tradeWeight *= ivTripWeight(flowP->blocksPP[dP->loopsP->loopsP[k].head]);
            if( tradeWeight > TRADE_WEIGHT_MAX )
            {
                tradeWeight = TRADE_WEIGHT_MAX;
            }
        }
        for( s = dP->blockSiteP[b]; s < dP->blockSiteP[b + 1]; s++ )
        {
            t = emitTime(dP->sitesP[s].insnP);
            time += ( (t < 0)?10:t ) * weight;
            trade += ( (t < 0)?10:t ) * tradeWeight;
        }
    }
    dfFree(dP);
    if( tradeP )
    {
        *tradeP = trade;
    }
    snprintf(prefix, sizeof(prefix), "F%dt", fn);
    prefixLen = strlen(prefix);
    cap = 64;
    names = 0;
    namesPP = malloc((size_t)cap * sizeof(const char *));
    if( !namesPP )
    {
        diagFatal("out of memory");
    }
    words = 0;
    for( iP = codeP; iP; iP = iP->nextP )
    {
        if( iP->deleted || iP->commentP || !iP->opP )
        {
            continue;
        }
        if( iP->raw )
        {
            words += ( (iP->raw == 1)?1:0 );
            continue;
        }
        words += ( (iP->infoP && (iP->opP[0] != '\0'))?iP->infoP->words:1 );
        argP = iP->argP;
        if( !argP )
        {
            continue;
        }
        if( (argP[0] == 'i') && (argP[1] == ' ') )
        {
            argP += 2;
        }
        if( (argP[0] != '[') && !((strncmp(argP, prefix, prefixLen) == 0) && (argP[prefixLen] >= '0') && (argP[prefixLen] <= '9')) )
        {
            continue;
        }
        for( i = 0; i < names; i++ )
        {
            if( strcmp(namesPP[i], argP) == 0 )
            {
                break;
            }
        }
        if( i < names )
        {
            continue;
        }
        if( names >= cap )
        {
            cap *= 2;
            namesPP = realloc(namesPP, (size_t)cap * sizeof(const char *));
            if( !namesPP )
            {
                diagFatal("out of memory");
            }
        }
        namesPP[names++] = argP;
    }
    free(namesPP);
    *wordsP = words + names;
    *timeP = time;
}

// Returns nonzero when a rewrite measuring words and time may replace code
// that measured baseWords and baseTime.
// At the default it must be no worse in either, under -O faster, and under
// -Os smaller.
static int
ivTaken(long words, long time, long baseWords, long baseTime)
{
    if( (words <= baseWords) && (time <= baseTime) && ((words < baseWords) || (time < baseTime)) )
    {
        return 1;
    }
    if( gGenOpt == OPT_SPEED )
    {
        return ( (time < baseTime) || ((time == baseTime) && (words < baseWords)) );
    }
    if( gGenOpt == OPT_SPACE )
    {
        return ( (words < baseWords) || ((words == baseWords) && (time < baseTime)) );
    }
    return 0;
}

// Returns nonzero when the default's trade takes a rewrite ivTaken does
// not.
// It costs at most IV_TRADE_WORDS words more than baseWords and cuts the
// trade's time (ivMeasure's tradeP) by at least IV_TRADE_PERCENT percent.
static int
ivTrade(long words, long trade, long baseWords, long baseTrade)
{
    if( (gGenOpt != OPT_DEFAULT) || !gLoopsTrade || (gTripsN < 0) )
    {
        return 0;
    }
    return ( (words <= (baseWords + IV_TRADE_WORDS)) && (((long long)trade * 100) <= ((long long)baseTrade * (100 - IV_TRADE_PERCENT))) );
}

// Returns nonzero when the first measure is better than the second at the
// level.
static int
ivBetter(long words, long time, long otherWords, long otherTime)
{
    if( gGenOpt == OPT_SPACE )
    {
        return ( (words < otherWords) || ((words == otherWords) && (time < otherTime)) );
    }
    return ( (time < otherTime) || ((time == otherTime) && (words < otherWords)) );
}

// Finds the counter w of loop k, its step, its start, the preheader's place
// for added code, the runs and the end test.
// Returns zero when w is no counter.
static int
ivFind(Iv *vP, DfFunc *dP, int k, int w, int asmLoop, Insn *codeP)
{
const DfLoop *lP;
const DfLoc *wlP;
DfRangeState *stP;

    memset(vP, 0, sizeof(Iv));
    vP->exitBlock = -1;
    vP->dP = dP;
    lP = &dP->loopsP->loopsP[k];
    vP->lP = lP;
    vP->loop = k;
    vP->w = w;
    vP->asmLoop = asmLoop;
    wlP = &dP->locsP[w];
    if( !ownWord(dP, w) || wlP->escaped || wlP->isVolatile || wlP->shared || (lP->pre < 0) )
    {
        return 0;
    }
    vP->wP = wlP->nameP;
    vP->stepLoc = -1;
    vP->ptrBound = -1;
    if( !ivStep(vP) )
    {
        return 0;
    }
    vP->preAfterP = preheaderPlace(dP, lP, codeP);
    if( !vP->preAfterP )
    {
        return 0;
    }
    stP = rangesAtEnd(dP, lP->pre);
    if( !stP )
    {
        return 0;
    }
    if( (stP->rP[w].lo == stP->rP[w].hi) && !stP->rP[w].mz )
    {
        vP->startKnown = 1;
        vP->w0 = stP->rP[w].lo;
    }
    vP->w0Lo = stP->rP[w].lo;
    vP->w0Hi = stP->rP[w].hi;
    vP->w0Mz = stP->rP[w].mz;
    if( vP->stepLoc >= 0 )
    {
        vP->dLo = stP->rP[vP->stepLoc].lo;
        vP->dHi = stP->rP[vP->stepLoc].hi;
        vP->dMz = stP->rP[vP->stepLoc].mz;
    }
    vP->acRestore = acRestoreAt(dP, stP, lP->pre);
    vP->ioLive = setHas(dP->liveP->outPP[lP->pre], DFL_IO);
    dfRangesLeave(stP);
    ivTest(vP);
    if( !asmLoop )
    {
        ivRuns(vP);
    }
    vP->removable = ( vP->testOk && ivRemovable(vP) );
    return 1;
}

// Returns nonzero when the function being compiled returns nothing.
// AC is dead at a void exit (dataflow.c's rule), with main excepted as
// there, since its AC is the program's status.
static int
returnsVoid(void)
{
FuncInfo *fnP;
Type *typeP;

    fnP = genCurrent();
    if( !fnP || !fnP->defP || !(typeP = fnP->defP->typeP) || !typeP->baseP )
    {
        return 0;
    }
    if( gDfVoidExit && !gDfVoidExitMain && (fnP == gProgram.mainP) )
    {
        return 0;
    }
    return typeIsVoid(typeP->baseP);
}

// A trial's region, the loop's preheader, its blocks and the blocks its
// exits go to.
// A trial tidies the region alone.
// It is cut from the list as a separate list, each run of its blocks
// followed by a jmp to a sink, and at that list's end the labels its jumps
// leave it by, each with a separate return so that no rule takes two of
// them for one place.
// The rounds run over it with gDfRegionP set (dataflow.c), which gives its
// exits what the rest of the function reads and its preheader the ranges
// the function's facts give there, and with gIrEntriesPP (ir.c) naming the
// exits' blocks the rest of the function also reaches, each a way in where
// nothing is known.
// The runs are then put back and the entire function measured, the code
// outside the region as the rewrite left it.
// The trial's snapshot puts the list back afterward, as for any trial.
typedef struct IvRegion
{
    int ok;                     // zero when the trials take the entire
                                // function
    int loop;                   // the loop it is made for
    char *inRP;                 // by block id, nonzero for a block in it
    Insn *entriesPP[IV_REGION_RUNS];  // the first entry of each other way in
    int entries;
    int runs;
    Insn *firstPP[IV_REGION_RUNS];  // each run's first entry
    Insn *afterPP[IV_REGION_RUNS];  // the entry after it, NULL the list's end
    Insn *markPP[IV_REGION_RUNS];   // a trial's jmp to the sink after it
    Insn *sinkP;                // a trial's sink, its first label
    DfRegion df;                // the region's exits and entry
    const char *sinkLabelP;     // the sink's label, F<fn>L<IV_SINK_LABEL>
    const char *returnP;        // the function's return word, F<fn>r
} IvRegion;

// Compares two names for qsort.
static int
byName(const void *aP, const void *bP)
{
    return strcmp(*(const char *const *)aP, *(const char *const *)bP);
}

// A word's range, by its name, as the region's entry takes it.
typedef struct NamedRange
{
    const char *nameP;
    DfRange range;
} NamedRange;

// Compares two named ranges by name for qsort.
static int
byRangeName(const void *aP, const void *bP)
{
    return strcmp(((const NamedRange *)aP)->nameP, ((const NamedRange *)bP)->nameP);
}

// A word's flags, by its name, as the region's entry takes them.
typedef struct NamedFlags
{
    const char *nameP;
    int flags;
} NamedFlags;

// Compares two named flag words by name for qsort.
static int
byFlagsName(const void *aP, const void *bP)
{
    return strcmp(((const NamedFlags *)aP)->nameP, ((const NamedFlags *)bP)->nameP);
}

// Frees the region's tables and leaves it empty, for no loop.
static void
ivRegionFree(IvRegion *gP)
{
    free(gP->df.liveNamesPP);
    free(gP->df.rangeNamesPP);
    free(gP->df.rangesP);
    free(gP->df.wordNamesPP);
    free(gP->df.wordFlagsP);
    free(gP->inRP);
    memset(gP, 0, sizeof(IvRegion));
    gP->loop = -1;
}

// Returns nonzero when iP's last unit may skip the next, so a run ending in
// it could not be followed by its jmp to the sink.
static int
insnSkips(const Insn *iP)
{
    return ( iP->isSkip || (iP->infoP && (iP->infoP->flags & OPF_SKIP)) );
}

// Puts into liveP what liveness lvP has live where the region is left, inRP
// marking its blocks by id.
// The region is left at each block outside it that a block in it goes to
// and, for a return in it, where the function is left.
static void
exitLive(const DfFunc *lvP, const char *inRP, DfWord *liveP)
{
const Flow *flowP;
const Block *bP;
int b;
int i;
int l;

    flowP = lvP->flowP;
    for( b = 0; b < flowP->count; b++ )
    {
        bP = flowP->blocksPP[b];
        if( !inRP[b] )
        {
            continue;
        }
        for( i = 0; i < bP->succCount; i++ )
        {
            if( !inRP[bP->succPP[i]->id] )
            {
                for( l = 0; l < lvP->words; l++ )
                {
                    liveP[l] |= lvP->liveP->inPP[bP->succPP[i]->id][l];
                }
            }
        }
        if( bP->toExit )
        {
            for( l = 0; l < lvP->words; l++ )
            {
                liveP[l] |= lvP->exitLiveP[l];
            }
        }
    }
}

// Makes loop k's region from the function's flow and ranges (dP), as
// loopsInduction found them, and the rounds' liveness (*liveDPP).
// Sets gP->ok to zero when the region cannot be cut.
// That is a loop with an __asm statement, another way in than its
// preheader, or a block before the preheader, a run that ends in a skip, or
// a function that calls setjmp.
// Notes:
// - An exit's block before the preheader, or one with an __asm statement or
//   the function's entry, is left out, its edge one to the sink.
static void
ivRegionMake(IvRegion *gP, DfFunc *dP, int k, int fn, DfFunc **liveDPP)
{
const Flow *flowP;
const DfLoop *lP;
const Block *bP;
DfRangeState *stP;
DfWord *liveP;
NamedRange *namedP;
NamedFlags *flagsP;
const Insn *lastP;
const Insn *iP;
char label[48];
int named;
int b;
int e;
int i;
int l;

    ivRegionFree(gP);
    gP->loop = k;
    flowP = dP->flowP;
    lP = &dP->loopsP->loopsP[k];
    if( gLoopsIvWhole || (lP->pre < 0) || !dP->liveP || !dP->rangesP )
    {
        return;
    }
    gP->inRP = calloc((size_t)flowP->count + 1, 1);
    if( !gP->inRP )
    {
        diagFatal("out of memory");
    }
    for( b = 0; b < flowP->count; b++ )
    {
        bP = flowP->blocksPP[b];
        if( bP->setjmpRet )
        {
            return;
        }
        if( (b == lP->pre) || setHas(lP->inP, b) )
        {
            if( bP->isAsm || (bP->isEntry && (b != lP->pre)) || (b < lP->pre) )
            {
                return;
            }
            gP->inRP[b] = 1;
        }
    }
    for( e = 0; e < lP->exitCount; e++ )
    {
        b = lP->exitToP[e];
        bP = flowP->blocksPP[b];
        if( (b > lP->pre) && !bP->isAsm && !bP->isEntry )
        {
            gP->inRP[b] = 1;
        }
    }
    // An exit's block reached from outside the region is another way in.
    for( b = 0; b < flowP->count; b++ )
    {
        bP = flowP->blocksPP[b];
        if( !gP->inRP[b] || (b == lP->pre) || setHas(lP->inP, b) )
        {
            continue;
        }
        for( i = 0; i < bP->predCount; i++ )
        {
            if( !gP->inRP[bP->predPP[i]->id] )
            {
                break;
            }
        }
        if( i < bP->predCount )
        {
            if( gP->entries >= IV_REGION_RUNS )
            {
                return;
            }
            gP->entriesPP[gP->entries++] = bP->firstP;
        }
    }
    for( b = lP->pre; b < flowP->count; b++ )
    {
        bP = flowP->blocksPP[b];
        if( !gP->inRP[b] )
        {
            continue;
        }
        if( (b == lP->pre) || !gP->inRP[b - 1] )
        {
            if( gP->runs >= IV_REGION_RUNS )
            {
                return;
            }
            gP->firstPP[gP->runs] = bP->firstP;
        }
        if( ((b + 1) < flowP->count) && gP->inRP[b + 1] )
        {
            continue;
        }
        // The run ends.
        // Its last unit may not skip.
        lastP = NULL;
        for( iP = gP->firstPP[gP->runs]; iP; iP = iP->nextP )
        {
            if( iP->opP && !iP->deleted && !iP->commentP && (iP->opP[0] != '\0') )
            {
                lastP = iP;
            }
            if( iP == bP->lastP )
            {
                break;
            }
        }
        if( !lastP || lastP->raw || insnSkips(lastP) )
        {
            return;
        }
        gP->afterPP[gP->runs] = ( ((b + 1) < flowP->count)?flowP->blocksPP[b + 1]->firstP:NULL );
        gP->runs++;
    }
    // Left, what the function reads past the loop's exits, and past a
    // return in it what its caller reads.
    // These come from the liveness the rounds take over the entire function,
    // *liveDPP, made once for the pass.
    // dP's liveness, which takes IO dead where a function whose result is
    // in AC alone returns, as the common subexpressions do, says whether
    // they may take IO dead at the region's exits.
    if( !*liveDPP )
    {
        *liveDPP = dfBuild(flowP);
        dfLiveness(*liveDPP);
    }
    if( ((*liveDPP)->locCount != dP->locCount) || ((*liveDPP)->words != dP->words) )
    {
        return;
    }
    liveP = calloc((size_t)dP->words, sizeof(DfWord));
    if( !liveP )
    {
        diagFatal("out of memory");
    }
    exitLive(dP, gP->inRP, liveP);
    gP->df.cseIoDead = ( genResultInAc() && !setHas(liveP, DFL_IO) );
    memset(liveP, 0, (size_t)dP->words * sizeof(DfWord));
    exitLive(*liveDPP, gP->inRP, liveP);
    gP->df.liveNamesPP = malloc((size_t)(dP->locCount + 1) * sizeof(const char *));
    namedP = malloc((size_t)(dP->locCount + 1) * sizeof(NamedRange));
    if( !gP->df.liveNamesPP || !namedP )
    {
        diagFatal("out of memory");
    }
    for( l = DFL_AC; l <= DFL_OV; l++ )
    {
        if( setHas(liveP, l) )
        {
            gP->df.regsLive |= ( 1 << l );
        }
    }
    for( l = DFL_WORDS; l < dP->locCount; l++ )
    {
        if( (dP->locsP[l].cls == DFC_OWN) && !dP->locsP[l].escaped && setHas(liveP, l) )
        {
            gP->df.liveNamesPP[gP->df.liveNames++] = dP->locsP[l].nameP;
        }
    }
    free(liveP);
    qsort(gP->df.liveNamesPP, (size_t)gP->df.liveNames, sizeof(const char *), byName);
    // Entered, the ranges the function's facts give at the preheader's
    // start.
    stP = dfRangesEnter(dP, flowP->blocksPP[lP->pre]);
    if( !stP || !stP->reached )
    {
        if( stP )
        {
            dfRangesLeave(stP);
        }
        free(namedP);
        return;
    }
    for( l = 0; l < DFL_WORDS; l++ )
    {
        gP->df.regRanges[l] = stP->rP[l];
        gP->df.regRangedBits |= ( 1 << l );
    }
    named = 0;
    for( l = DFL_WORDS; l < dP->locCount; l++ )
    {
        namedP[named].nameP = dP->locsP[l].nameP;
        namedP[named].range = stP->rP[l];
        named++;
    }
    dfRangesLeave(stP);
    qsort(namedP, (size_t)named, sizeof(NamedRange), byRangeName);
    gP->df.rangeNamesPP = malloc((size_t)(named + 1) * sizeof(const char *));
    gP->df.rangesP = malloc((size_t)(named + 1) * sizeof(DfRange));
    if( !gP->df.rangeNamesPP || !gP->df.rangesP )
    {
        diagFatal("out of memory");
    }
    for( l = 0; l < named; l++ )
    {
        gP->df.rangeNamesPP[l] = namedP[l].nameP;
        gP->df.rangesP[l] = namedP[l].range;
    }
    gP->df.ranges = named;
    free(namedP);
    // The words that escape, or that a KEEP instruction names, in the
    // entire function.
    flagsP = malloc((size_t)(dP->locCount + 1) * sizeof(NamedFlags));
    if( !flagsP )
    {
        diagFatal("out of memory");
    }
    named = 0;
    for( l = DFL_WORDS; l < dP->locCount; l++ )
    {
        flagsP[named].nameP = dP->locsP[l].nameP;
        flagsP[named].flags = ( (dP->locsP[l].escaped?DF_REGION_ESCAPED:0) | (dP->locsP[l].fescaped?DF_REGION_FESCAPED:0) | (dP->locsP[l].keepNamed?DF_REGION_KEEP_NAMED:0) );
        if( flagsP[named].flags != 0 )
        {
            named++;
        }
    }
    qsort(flagsP, (size_t)named, sizeof(NamedFlags), byFlagsName);
    gP->df.wordNamesPP = malloc((size_t)(named + 1) * sizeof(const char *));
    gP->df.wordFlagsP = malloc((size_t)(named + 1) * sizeof(int));
    if( !gP->df.wordNamesPP || !gP->df.wordFlagsP )
    {
        diagFatal("out of memory");
    }
    for( l = 0; l < named; l++ )
    {
        gP->df.wordNamesPP[l] = flagsP[l].nameP;
        gP->df.wordFlagsP[l] = flagsP[l].flags;
    }
    gP->df.wordNames = named;
    free(flagsP);
    snprintf(label, sizeof(label), "F%dL%d", fn, IV_SINK_LABEL);
    gP->sinkLabelP = treeStrdup(label);
    snprintf(label, sizeof(label), "F%dr", fn);
    gP->returnP = treeStrdup(label);
    gP->ok = 1;
}

// Returns nonzero when entry xP is in one of the region's runs.
static int
ivRegionHas(const IvRegion *gP, const Insn *xP)
{
const Insn *iP;
int i;

    for( i = 0; i < gP->runs; i++ )
    {
        for( iP = gP->firstPP[i]; iP && (iP != gP->afterPP[i]); iP = iP->nextP )
        {
            if( iP == xP )
            {
                return 1;
            }
        }
    }
    return 0;
}

// Adds nameP to a growing array of names.
static void
namesAdd(const char ***namesPPP, int *countP, int *capP, const char *nameP)
{
    if( *countP >= *capP )
    {
        *capP = ( (*capP > 0)?(*capP * 2):32 );
        *namesPPP = realloc(*namesPPP, (size_t)*capP * sizeof(const char *));
        if( !*namesPPP )
        {
            diagFatal("out of memory");
        }
    }
    (*namesPPP)[(*countP)++] = nameP;
}

// Returns a label entry, linked to nothing.
static Insn *
labelEntry(const char *labelP)
{
Insn *iP;

    iP = treeAlloc(sizeof(Insn));
    memset(iP, 0, sizeof(Insn));
    iP->labelP = labelP;
    return iP;
}

// Cuts the region's runs from the list, the rewrite applied.
// Each run is followed by its jmp to the sink, the sink comes last, and a
// label for each label outside the region the runs jump to follows, each
// followed by a return.
// Returns zero, the list untouched, when a run is not where the region
// found it.
// Notes:
// - The returns keep the labels at separate places, as they are in the
//   function.
//   Together at the list's end, a jmp to one would be a jmp to the next word
//   after a run whose jmp to the sink went, and a skip between two of them
//   would skip nothing.
// - The jmps to the sink are kept (INSN_KEEP), unreached or not (INSN_SINK),
//   so each run still ends where it did.
static int
ivRegionCut(IvRegion *gP)
{
const char **definedPP;
const char **sinksPP;
const char *targetP;
Insn *tailsPP[IV_REGION_RUNS];
const Insn *lastP;
Insn *iP;
Insn *sP;
int defined;
int definedCap;
int sinks;
int sinkCap;
int ok;
int i;
int t;

    definedPP = NULL;
    sinksPP = NULL;
    defined = 0;
    definedCap = 0;
    sinks = 0;
    sinkCap = 0;
    ok = 1;
    for( i = 0; ok && (i < gP->runs); i++ )
    {
        tailsPP[i] = NULL;
        lastP = NULL;
        for( iP = gP->firstPP[i]; iP && (iP != gP->afterPP[i]); iP = iP->nextP )
        {
            tailsPP[i] = iP;
            if( iP->commentP || iP->deleted )
            {
                continue;
            }
            if( !iP->opP )
            {
                namesAdd(&definedPP, &defined, &definedCap, iP->labelP);
                continue;
            }
            if( iP->opP[0] != '\0' )
            {
                lastP = iP;
            }
            if( iP->raw || !iP->infoP || !(iP->infoP->flags & OPF_JUMP) || (iP->flags & INSN_TAIL) )
            {
                continue;
            }
            if( (strcmp(iP->opP, "jmp") == 0) && iP->argP )
            {
                namesAdd(&sinksPP, &sinks, &sinkCap, iP->argP);
            }
            for( t = 0; t < iP->targetCount; t++ )
            {
                namesAdd(&sinksPP, &sinks, &sinkCap, iP->targetsPP[t]);
            }
        }
        // The run is where the region found it, and its last unit, as the
        // rewrite left it, does not skip.
        if( !tailsPP[i] || (iP != gP->afterPP[i]) || !lastP || lastP->raw || insnSkips(lastP) )
        {
            ok = 0;
        }
    }
    if( ok )
    {
        // The sink, its label first, then each label jumped to that no run
        // holds.
        qsort(definedPP, (size_t)defined, sizeof(const char *), byName);
        qsort(sinksPP, (size_t)sinks, sizeof(const char *), byName);
        gP->sinkP = labelEntry(gP->sinkLabelP);
        sP = emitInsertAfter(gP->sinkP, "jmp i", gP->returnP);
        for( t = 0; t < sinks; t++ )
        {
            targetP = sinksPP[t];
            if( ((t > 0) && (strcmp(sinksPP[t - 1], targetP) == 0)) || bsearch(&targetP, definedPP, (size_t)defined, sizeof(const char *), byName) )
            {
                continue;
            }
            sP->nextP = labelEntry(targetP);
            sP = emitInsertAfter(sP->nextP, "jmp i", gP->returnP);
        }
        for( i = 0; i < gP->runs; i++ )
        {
            gP->markPP[i] = emitInsertAfter(tailsPP[i], "jmp", gP->sinkLabelP);
            gP->markPP[i]->flags |= INSN_KEEP | INSN_SINK;
            gP->markPP[i]->nextP = ( ((i + 1) < gP->runs)?gP->firstPP[i + 1]:gP->sinkP );
        }
    }
    free(definedPP);
    free(sinksPP);
    return ok;
}

// Puts the tidied runs back where they were cut from.
// Returns zero, the list left to the trial's snapshot, when the rounds
// moved a run's jmp to the sink or put an entry after it.
static int
ivRegionSplice(IvRegion *gP)
{
Insn *tailsPP[IV_REGION_RUNS];
Insn *iP;
int i;

    for( i = 0; i < gP->runs; i++ )
    {
        for( iP = gP->firstPP[i]; iP && (iP->nextP != gP->markPP[i]); iP = iP->nextP )
        {
        }
        if( !iP || (gP->markPP[i]->nextP != ( ((i + 1) < gP->runs)?gP->firstPP[i + 1]:gP->sinkP )) )
        {
            return 0;
        }
        tailsPP[i] = iP;
    }
    for( i = 0; i < gP->runs; i++ )
    {
        tailsPP[i]->nextP = gP->afterPP[i];
    }
    return 1;
}

// Runs one trial over the loop's region (gP), the rewrite applied, the
// region tidied, the function measured, and the list taken back.
// Returns zero, with nothing measured, when the region could not be cut or
// put back.
static int
ivTrialRegion(Iv *vP, IvRegion *gP, const char *nameP, int fn, Insn *codeP, int useRuns, int endKind, int sasRun, long *countsP, long *wordsP, long *timeP, long *tradeP)
{
OptSnap *snapP;
DfRegion df;
const char **namesPP;
int stepGone;
int ok;
int i;
int n;

    snapP = optSnapTake(codeP);
    ivApply(vP, codeP, useRuns, endKind, sasRun, countsP);
    // A counter whose steps the rewrite deleted is dead where the loop is
    // left for an exit's block outside the region, its last value stored
    // there where it is read, unless that store is in the region, or the
    // loop has other exits.
    // With the exit's block in the region, the counter is live where the
    // region is left as the function's liveness has it, since the exit's
    // block may set it again for code after it.
    df = gP->df;
    namesPP = NULL;
    stepGone = vP->dP->sitesP[vP->stepFirst].insnP->deleted;
    if( stepGone && (vP->lP->exitCount == 1) && (vP->exitBlock >= 0) && !gP->inRP[vP->exitBlock] && !(vP->lastNeeded && ivRegionHas(gP, vP->exitAfterP)) )
    {
        namesPP = malloc((size_t)(df.liveNames + 1) * sizeof(const char *));
        if( !namesPP )
        {
            diagFatal("out of memory");
        }
        for( i = 0, n = 0; i < df.liveNames; i++ )
        {
            if( strcmp(df.liveNamesPP[i], vP->wP) != 0 )
            {
                namesPP[n++] = df.liveNamesPP[i];
            }
        }
        df.liveNamesPP = namesPP;
        df.liveNames = n;
    }
    ok = ivRegionCut(gP);
    if( ok )
    {
        gDfRegionP = &df;
        gIrEntriesPP = gP->entriesPP;
        gIrEntries = gP->entries;
        optRounds(nameP, fn, gP->firstPP[0]);
        gIrEntries = 0;
        gIrEntriesPP = NULL;
        gDfRegionP = NULL;
        ok = ivRegionSplice(gP);
    }
    if( ok )
    {
        ivMeasure(nameP, fn, codeP, vP->asmLoop, wordsP, timeP, tradeP);
    }
    free(namesPP);
    optSnapRestore(snapP);
    optSnapFree(snapP);
    return ok;
}

// Runs one trial, the rewrite applied and tidied, measured, and taken back.
// The trial runs over the loop's region (gP) where it can be cut, else over
// the entire function.
static void
ivTrial(Iv *vP, IvRegion *gP, const char *nameP, int fn, Insn *codeP, int useRuns, int endKind, int sasRun, long *countsP, long *wordsP, long *timeP, long *tradeP)
{
OptSnap *snapP;

    if( gP->ok && ivTrialRegion(vP, gP, nameP, fn, codeP, useRuns, endKind, sasRun, countsP, wordsP, timeP, tradeP) )
    {
        return;
    }
    snapP = optSnapTake(codeP);
    ivApply(vP, codeP, useRuns, endKind, sasRun, countsP);
    optRounds(nameP, fn, codeP);
    ivMeasure(nameP, fn, codeP, vP->asmLoop, wordsP, timeP, tradeP);
    optSnapRestore(snapP);
    optSnapFree(snapP);
}

// Runs the induction variables' pass over the loops with no __asm statement
// or, with asmLoops, over those that hold one.
// The first loop counter, innermost loops first, whose rewrite the level
// takes is rewritten and tidied.
// Returns nonzero when one was.
// Notes:
// - A loop with an __asm statement is read by the statement's text
//   (gIrAsmByText), and an isp count of its known turns is its one rewrite.
// - The trials and the rounds take the statement to touch every word, as
//   every other pass does.
static int
inductionPass(const char *nameP, int fn, Insn *codeP, int asmLoops, long *countsP)
{
const Flow *flowP;
DfFunc *dP;
const DfLoop *lP;
const char *labelP;
Iv iv;
IvRegion region;
DfFunc *liveDP;
char key[256];
int *orderP;
long baseWords;
long baseTime;
long baseTrade;
long words;
long time;
long trade;
long bestWords;
long bestTime;
long bestTrade;
long *tradeP;
int bestKind;
int bestRuns;
int bestSas;
int bestKeep;
int bestTraded;
int useRuns;
int kind;
int taken;
int traded;
int count;
int done;
int i;
int j;
int k;
int w;
int r;
int o;

    gTripsN = -1;
    gIrAsmByText = asmLoops;
    flowP = irBuildFlow(nameP, fn, codeP);
    dP = dfBuild(flowP);
    gIrAsmByText = 0;
    // No caller reads IO after a function whose result is in AC alone, nor
    // AC after one that returns nothing, so what a rewrite leaves there at
    // the exit is no result.
    if( genResultInAc() )
    {
        dP->exitLiveP[DFL_IO / DF_WORD_BITS] &= ~( (DfWord)1 << (DFL_IO % DF_WORD_BITS) );
    }
    if( returnsVoid() )
    {
        dP->exitLiveP[DFL_AC / DF_WORD_BITS] &= ~( (DfWord)1 << (DFL_AC % DF_WORD_BITS) );
    }
    dfLiveness(dP);
    dfLoopsTake(dP);
    dfRanges(dP);
    if( !dP->rangesP || !dP->loopsP || (dP->loopsP->count == 0) )
    {
        dfFree(dP);
        return 0;
    }
    count = dP->loopsP->count;
    orderP = malloc((size_t)count * sizeof(int));
    if( !orderP )
    {
        diagFatal("out of memory");
    }
    // The deepest loops first, each depth in the code's order.
    for( i = 0; i < count; i++ )
    {
        orderP[i] = i;
    }
    for( i = 1; i < count; i++ )
    {
        k = orderP[i];
        for( j = i; (j > 0) && (dP->loopsP->loopsP[orderP[j - 1]].depth < dP->loopsP->loopsP[k].depth); j-- )
        {
            orderP[j] = orderP[j - 1];
        }
        orderP[j] = k;
    }
    ivMeasure(nameP, fn, codeP, asmLoops, &baseWords, &baseTime, NULL);
    memset(&region, 0, sizeof(region));
    liveDP = NULL;
    region.loop = -1;
    // The trade's time is measured from the first trial the trade might
    // take on, the known counts found then, once a call.
    tradeP = NULL;
    baseTrade = 0;
    done = 0;
    for( i = 0; (i < count) && !done; i++ )
    {
        k = orderP[i];
        lP = &dP->loopsP->loopsP[k];
        if( loopHolds(dP, lP) != ( asmLoops?HOLDS_ASM:0 ) )
        {
            continue;
        }
        labelP = blockLabel(flowP->blocksPP[lP->head]);
        for( w = DFL_WORDS; (w < dP->locCount) && !done; w++ )
        {
            snprintf(key, sizeof(key), "%s:%d:%s", ( labelP?labelP:"-" ), lP->head, dP->locsP[w].nameP);
            if( rejected(key, 0) || !ivFind(&iv, dP, k, w, asmLoops, codeP) )
            {
                continue;
            }
            if( region.loop != k )
            {
                ivRegionMake(&region, dP, k, fn, &liveDP);
            }
            bestKind = -1;
            bestRuns = 0;
            bestSas = -1;
            bestKeep = 0;
            bestTraded = 0;
            bestWords = 0;
            bestTime = 0;
            bestTrade = 0;
            for( o = 0; o < (3 + iv.runCount); o++ )
            {
                // o is 0 for the runs alone, 1 for an isp count, or a
                // variable bound's guarded count, 2 + runCount for a guarded
                // count with no run stepped, and otherwise sas on run o - 2,
                // or for a step by a word the end test on run o - 2's
                // address.
                useRuns = 1;
                r = o - 2;
                iv.keepStep = 0;
                if( asmLoops && ((o != 1) || (iv.stepLoc >= 0) || (iv.bound >= 0)) )
                {
                    continue;
                }
                if( o == 0 )
                {
                    if( (iv.runCount == 0) || (iv.acRestore == -2) )
                    {
                        continue;
                    }
                    kind = END_KEEP;
                }
                else if( iv.stepLoc >= 0 )
                {
                    // A step by a word, its end test on run r's address.
                    if( (o < 2) || (r >= iv.runCount) || !iv.removable || !ivPtrFits(&iv, &iv.runs[r]) )
                    {
                        continue;
                    }
                    kind = END_PTR;
                }
                else if( iv.bound >= 0 )
                {
                    // A counter read elsewhere stays, stepped, and only its
                    // test goes.
                    if( !iv.testOk || ((o >= 2) && ((o != (2 + iv.runCount)) || (iv.runCount == 0))) )
                    {
                        continue;
                    }
                    kind = END_GUARD;
                    useRuns = ( o == 1 );
                    iv.keepStep = ( !iv.removable || !useRuns );
                }
                else if( !iv.removable || (o == (2 + iv.runCount)) )
                {
                    continue;
                }
                else if( o == 1 )
                {
                    kind = END_ISP;
                }
                else if( (iv.runs[r].same >= 0) || !iv.runs[r].sym )
                {
                    continue;
                }
                else
                {
                    kind = END_SAS;
                }
                ivTrial(&iv, &region, nameP, fn, codeP, useRuns, kind, r, countsP, &words, &time, tradeP);
                taken = ivTaken(words, time, baseWords, baseTime);
                // The first trial the trade might take finds the known
                // counts and the trade's times, and is tried again.
                if( !taken && !tradeP && (gGenOpt == OPT_DEFAULT) && gLoopsTrade && (words <= (baseWords + IV_TRADE_WORDS)) )
                {
                    ivTripsFill(dP, codeP);
                    ivMeasure(nameP, fn, codeP, asmLoops, &baseWords, &baseTime, &baseTrade);
                    tradeP = &trade;
                    ivTrial(&iv, &region, nameP, fn, codeP, useRuns, kind, r, countsP, &words, &time, tradeP);
                }
                traded = ( !taken && tradeP && ivTrade(words, trade, baseWords, baseTrade) );
                // A rewrite no worse in either goes before any trade.
                // Trades are ranked by the trade's time.
                if( !(taken || traded) )
                {
                    continue;
                }
                if( (bestKind < 0) || (taken && bestTraded) || (taken && ivBetter(words, time, bestWords, bestTime)) || (traded && bestTraded && ivBetter(words, trade, bestWords, bestTrade)) )
                {
                    bestKind = kind;
                    bestRuns = useRuns;
                    bestSas = r;
                    bestKeep = iv.keepStep;
                    bestTraded = traded;
                    bestWords = words;
                    bestTime = time;
                    bestTrade = ( tradeP?trade:0 );
                }
            }
            if( bestKind < 0 )
            {
                rejected(key, 1);
                continue;
            }
            iv.keepStep = bestKeep;
            ivApply(&iv, codeP, bestRuns, bestKind, bestSas, countsP);
            if( bestTraded )
            {
                countsP[OPT_LOOP_TRADE]++;
            }
            if( ((bestKind == END_ISP) || (bestKind == END_SAS)) && (gCountedN < IV_REJECTS) )
            {
                gCounted[gCountedN].skipP = dP->sitesP[iv.testSkip].insnP;
                gCounted[gCountedN].trips = iv.trips;
                gCountedN++;
            }
            optRounds(nameP, fn, codeP);
            done = 1;
        }
    }
    ivRegionFree(&region);
    if( liveDP )
    {
        dfFree(liveDP);
    }
    free(orderP);
    dfFree(dP);
    return done;
}

// Marks the word after each __asm statement that cannot skip it as no
// skip's word, or with skipped as one again, as the rounds mark every word
// after an __asm statement.
static void
asmSkipMarks(Insn *codeP, int skipped)
{
Insn *firstP;
Insn *lastP;
Insn *iP;

    firstP = NULL;
    lastP = NULL;
    for( iP = codeP; iP; iP = iP->nextP )
    {
        if( iP->deleted || iP->commentP || !iP->opP )
        {
            continue;
        }
        if( iP->raw )
        {
            firstP = ( firstP?firstP:iP );
            lastP = iP;
            continue;
        }
        if( firstP && !irAsmSkips(firstP, lastP) )
        {
            iP->afterSkip = skipped;
        }
        firstP = NULL;
    }
}

// Runs the induction variables' pass, first over the loops with no __asm
// statement.
// When it changes none of them, it goes over the loops that hold one.
// Returns nonzero when it rewrote a counter.
int
loopsInduction(const char *nameP, int fn, Insn *codeP, long *countsP)
{
const Insn *iP;
int done;

    if( inductionPass(nameP, fn, codeP, 0, countsP) )
    {
        return 1;
    }
    for( iP = codeP; iP && (iP->deleted || !iP->raw); iP = iP->nextP )
    {
    }
    if( !gLoopsAsm || !iP )
    {
        return 0;
    }
    asmSkipMarks(codeP, 0);
    done = inductionPass(nameP, fn, codeP, 1, countsP);
    if( !done )
    {
        asmSkipMarks(codeP, 1);
    }
    return done;
}

// Invariant code.

#define INV_GROUPS 16
#define INV_CHAIN 32
#define INV_LABELS 16

int gLoopsInvariant = 1;
int gLoopsInvariantNoKill = 0;
int gLoopsInvLoad = 1;
int gLoopsInvLoadOverStore = 0;
int gLoopsInvLoadNamedStore = 0;

// One hoist, runs of one expression in a loop computed once in its
// preheader into a temporary, each run made a load of it.
typedef struct Inv
{
    int loop;                   // the loop the runs leave
    Insn *preAfterP;            // the preheader's added code goes after this
    int acRestore;              // AC's word, reloaded after, -1 not live,
                                // -3 the constant acValue
    long acValue;
    int clearOv;                // the run may set the overflow flag, which
                                // is read after the preheader, so szo / nop
                                // after it clears the flag
    int viaPointer;             // the run loads through a pointer
    int runCount;
    int runsP[IV_RUNS];         // the runs, by index, the first copied
    int loadLoc;                // a load through this word, not a run, is
                                // hoisted, -1 a run's hoist
    int siteCount;
    int sitesP[IV_RUNS];        // the load's sites, each made to read the
                                // temporary
} Inv;

// Returns nonzero when location l is one of the function's temporaries.
static int
ownTempLoc(const DfFunc *dP, int l)
{
    return ( (l >= DFL_WORDS) && (dP->locsP[l].cls == DFC_OWN) && (dP->locsP[l].part == 't') );
}

// Returns nonzero for a register or a temporary, what a run writes for
// itself.
static int
scratchLoc(const DfFunc *dP, int l)
{
    return ( (l == DFL_AC) || (l == DFL_IO) || (l == DFL_OV) || ownTempLoc(dP, l) );
}

// Returns the operand's word or label as written, "i " left off.
static const char *
bareArg(const char *argP)
{
    if( argP && (argP[0] == 'i') && (argP[1] == ' ') )
    {
        return argP + 2;
    }
    return argP;
}

// Returns nonzero when the entire run's code may be copied, with nothing in
// it a run may not hold.
// The run is one block, as the common subexpressions take it, or several,
// as for a conversion's sma / jmp.
static int
invCopyable(const DfFunc *dP, const OptRun *rP, const Insn *codeP, int *readsOwnP)
{
const char *labelsPP[INV_LABELS];
const Insn *iP;
const Insn *endP;
const DfSite *sP;
const char *argP;
DfWord *writtenP;
int labels;
int prefix;
int inside;
int ok;
int s;
int l;
int i;

    *readsOwnP = rP->readsOwn;
    if( rP->first < 0 )
    {
        return 0;
    }
    if( rP->ok )
    {
        return 1;
    }
    writtenP = calloc((size_t)dP->words, sizeof(DfWord));
    if( !writtenP )
    {
        diagFatal("out of memory");
    }
    // The run's labels must be its own, each named by its jumps alone and
    // each of its jumps a jmp to one of them.
    // No skip may be its last word, and no skip may pass over its first.
    // *readsOwnP is set when it reads AC, IO or a temporary before writing
    // it, a write after its first skip, jump or label taken as made on one
    // way only.
    *readsOwnP = 0;
    endP = rP->genP->lastP;
    labels = 0;
    prefix = 1;
    ok = 1;
    s = rP->first;
    for( iP = rP->genP->beforeP->nextP; iP && ok; iP = iP->nextP )
    {
        if( !iP->deleted && !iP->commentP && !iP->opP )
        {
            if( labels >= INV_LABELS )
            {
                ok = 0;
            }
            else
            {
                labelsPP[labels++] = iP->labelP;
            }
            prefix = 0;
        }
        else if( !iP->deleted && !iP->commentP )
        {
            sP = &dP->sitesP[s];
            if( (s > rP->last) || (sP->insnP != iP) || iP->raw || !iP->infoP || (iP->opP[0] == '\0') || (iP->flags & (INSN_KEEP | INSN_TAIL)) || (iP->infoP->flags & (OPF_CALL | OPF_IOT)) || ((iP->infoP->reads | iP->infoP->writes) & LOC_ALL) || (iP->infoP->words != 1) || (emitTime(iP) < 0) || (iP->operandP && (iP->operandP->kind == OPND_OPAQUE)) || ((s == rP->first) && iP->afterSkip) )
            {
                ok = 0;
                break;
            }
            for( l = 0; l < dP->locCount; l++ )
            {
                if( (l != DFL_OV) && scratchLoc(dP, l) && setHas(sP->readsP, l) && !setHas(writtenP, l) )
                {
                    *readsOwnP = 1;
                }
                if( setHas(sP->mayP, l) && !scratchLoc(dP, l) )
                {
                    ok = 0;
                }
            }
            if( prefix )
            {
                for( l = 0; l < dP->words; l++ )
                {
                    writtenP[l] |= sP->mustP[l];
                }
            }
            if( iP->infoP->flags & OPF_JUMP )
            {
                if( (strcmp(iP->infoP->nameP, "jmp") != 0) || !iP->operandP || (iP->operandP->kind != OPND_LABEL) || iP->operandP->indirect )
                {
                    ok = 0;
                }
                prefix = 0;
            }
            if( iP->isSkip || (iP->infoP->flags & OPF_SKIP) )
            {
                if( iP == endP )
                {
                    ok = 0;
                }
                prefix = 0;
            }
            s++;
        }
        if( iP == endP )
        {
            break;
        }
    }
    free(writtenP);
    if( !ok || (s != (rP->last + 1)) || ((rP->last - rP->first) < 1) )
    {
        return 0;
    }
    // Each jump inside to a label inside, and each label inside named from
    // inside alone.
    inside = 0;
    for( iP = codeP; iP; iP = iP->nextP )
    {
        if( iP == rP->genP->beforeP->nextP )
        {
            inside = 1;
        }
        if( !iP->deleted && iP->opP && iP->argP )
        {
            argP = bareArg(iP->argP);
            for( i = 0; (i < labels) && (strcmp(argP, labelsPP[i]) != 0); i++ )
            {
            }
            // A jump inside to a label outside, or a word outside naming a
            // label inside.
            if( inside && (i == labels) && iP->operandP && (iP->operandP->kind == OPND_LABEL) )
            {
                return 0;
            }
            if( !inside && (i < labels) )
            {
                return 0;
            }
        }
        if( !iP->deleted && iP->targetCount && !inside )
        {
            for( l = 0; l < iP->targetCount; l++ )
            {
                for( i = 0; i < labels; i++ )
                {
                    if( strcmp(iP->targetsPP[l], labelsPP[i]) == 0 )
                    {
                        return 0;
                    }
                }
            }
        }
        if( iP == endP )
        {
            inside = 0;
        }
    }
    return 1;
}

// Returns nonzero when every block the run's sites are in is one of the
// loop's.
static int
runInLoop(const DfFunc *dP, const DfLoop *lP, const OptRun *rP)
{
int s;

    for( s = rP->first; s <= rP->last; s++ )
    {
        if( !inLoop(lP, dP->sitesP[s].blockP->id) )
        {
            return 0;
        }
    }
    return 1;
}

// Returns nonzero for an instruction that reads or writes memory through
// its operand's word, not the word itself.
// A jmp i W reads W.
static int
throughPointer(const Insn *iP)
{
    return ( !iP->raw && iP->infoP && iP->operandP && iP->operandP->indirect && !(iP->infoP->flags & OPF_INDIRECT) && (iP->infoP->reads & LOC_MEM) );
}

// Returns nonzero when site s may write location l, the controls aside.
static int
invKills(const DfFunc *dP, int s, int l, int viaPointer)
{
const Insn *iP;
int plain;

    if( !setHas(dP->sitesP[s].mayP, l) )
    {
        return 0;
    }
    iP = dP->sitesP[s].insnP;
    plain = ( !iP->raw && iP->infoP && (iP->infoP->writes & LOC_MEM) && iP->operandP && !(iP->infoP->flags & OPF_CALL) );
    // Under the control a plain store kills nothing.
    // For a word the run reads only through a pointer, viaPointer, under its
    // controls a store through a pointer, or a plain store, kills nothing.
    if( gLoopsInvariantNoKill && iP->infoP && (strcmp(iP->infoP->nameP, "dac") == 0) && iP->operandP && !iP->operandP->indirect )
    {
        return 0;
    }
    if( viaPointer && plain && iP->operandP->indirect && gLoopsInvLoadOverStore )
    {
        return 0;
    }
    if( viaPointer && plain && !iP->operandP->indirect && gLoopsInvLoadNamedStore )
    {
        return 0;
    }
    return 1;
}

// Returns nonzero when location l is one a pointer may reach (dataflow.c's
// alias set).
// That is a word the function does not name, a static, a word at a number,
// another function's frame word, or an escaped word of this function.
static int
aliasLoc(const DfFunc *dP, int l)
{
const DfLoc *locP;

    if( l == DFL_OTHER )
    {
        return 1;
    }
    if( l < DFL_WORDS )
    {
        return 0;
    }
    locP = &dP->locsP[l];
    return ( (locP->cls == DFC_STATIC) || (locP->cls == DFC_ABS) || (locP->cls == DFC_FRAME) || ((locP->cls == DFC_OWN) && locP->escaped) );
}

// Returns nonzero when the load through a pointer at site s may be taken as
// invariant code's, its tree node known and reading nothing volatile.
static int
loadNotVolatile(const DfFunc *dP, int s)
{
const Insn *iP;

    // gen.c's genHasVolatile takes a read through a pointer to volatile
    // though check.c gives the value read its type unqualified.
    // Such a load is KEEP as well, which the checks refuse first.
    // This test is the second guard, and -fcontrol-volatile-ptr-unkept drops
    // both.
    iP = dP->sitesP[s].insnP;
    return ( iP->nodeP && !genHasVolatile(iP->nodeP) );
}

// Returns nonzero when the run loads through a pointer and such a load may
// be taken as invariant.
// That needs the pass's switch on, no load through a pointer to volatile
// (genHasVolatile), and no break or signal handler in the program.
static int
invLoadsThrough(const DfFunc *dP, const OptRun *rP)
{
int found;
int s;

    // A break or signal handler may change any word a pointer reaches.
    if( !gLoopsInvLoad || gEmitSharedP || (rP->first < 0) )
    {
        return 0;
    }
    found = 0;
    for( s = rP->first; s <= rP->last; s++ )
    {
        if( !dP->sitesP[s].insnP->deleted && throughPointer(dP->sitesP[s].insnP) )
        {
            if( !loadNotVolatile(dP, s) )
            {
                return 0;
            }
            found = 1;
        }
    }
    return found;
}

// Returns nonzero when the run names location l itself, not only through a
// pointer, as an operand's word, a pointer word included.
static int
runNames(const DfFunc *dP, const OptRun *rP, int l)
{
int s;

    for( s = rP->first; s <= rP->last; s++ )
    {
        if( !dP->sitesP[s].insnP->deleted && (dP->sitesP[s].memLoc == l) )
        {
            return 1;
        }
    }
    return 0;
}

// Returns nonzero when nothing the run reads may change in the loop.
// No site of the loop may write it, and it may be no word a fact may not
// name, nor, in a program with a break handler, a word whose address is
// taken.
static int
invReadsFixed(const DfFunc *dP, const DfLoop *lP, const OptRun *rP)
{
const DfLoc *locP;
int through;
int via;
int i;
int s;
int l;

    through = invLoadsThrough(dP, rP);
    for( l = DFL_OTHER; l < dP->locCount; l++ )
    {
        if( !setHas(rP->readsP, l) )
        {
            continue;
        }
        locP = &dP->locsP[l];
        // A word the run reads only through a pointer, where invLoadsThrough
        // allows it, need only be one no site of the loop may write.
        // Nothing stores to it behind the loop's back, so its value at the
        // preheader is its value on every turn.
        via = ( through && aliasLoc(dP, l) && !runNames(dP, rP, l) );
        if( via )
        {
            if( locP->isVolatile || locP->shared || locP->keepNamed )
            {
                return 0;
            }
        }
        else if( (l == DFL_OTHER) || locP->noFact || locP->isVolatile || locP->shared || (gEmitSharedP && locP->escaped) )
        {
            return 0;
        }
        for( i = 0; i < lP->blockCount; i++ )
        {
            for( s = dP->blockSiteP[lP->blocksP[i]]; s < dP->blockSiteP[lP->blocksP[i] + 1]; s++ )
            {
                if( invKills(dP, s, l, via) )
                {
                    return 0;
                }
            }
        }
    }
    return 1;
}

// Returns nonzero when the run, made a load of its value, changes nothing
// read later.
// What it writes, except AC and the overflow flag, must be dead after it.
static int
invLeavesNothing(const DfFunc *dP, const OptRun *rP, DfWord *liveP)
{
int l;

    dfLiveAfter(dP, rP->last, liveP);
    for( l = 0; l < dP->locCount; l++ )
    {
        if( (l != DFL_AC) && (l != DFL_OV) && setHas(rP->writesP, l) && setHas(liveP, l) )
        {
            return 0;
        }
    }
    return 1;
}

// Returns nonzero when the overflow flag is known clear after the run's
// last site, so the run never sets it, on any turn and in the preheader
// alike, its operands' values being the same.
// No instruction of a run clears the flag.
static int
invFlagClear(DfFunc *dP, const OptRun *rP)
{
DfRangeState *stP;
int b;
int s;
int clear;

    b = dP->sitesP[rP->last].blockP->id;
    stP = dfRangesEnter(dP, dP->flowP->blocksPP[b]);
    if( !stP )
    {
        return 0;
    }
    for( s = dP->blockSiteP[b]; s <= rP->last; s++ )
    {
        dfRangesStep(dP, stP, s);
    }
    clear = ( stP->rP[DFL_OV].hi == 0 );
    dfRangesLeave(stP);
    return clear;
}

// Returns nonzero when loop lP's preheader may take the run.
// It needs a place for code, AC given back if it is live there, and nothing
// else the run writes live there.
// AC is given back by reloading a word it copies, or by loading a constant
// it holds that is not a -0.
static int
invPreheaderOk(DfFunc *dP, const DfLoop *lP, const OptRun *rP, Insn *codeP, Insn **afterPP, int *acRestoreP, long *acValueP, int *clearOvP)
{
DfRangeState *stP;
const DfWord *outP;
int l;

    *clearOvP = 0;
    *afterPP = preheaderPlace(dP, lP, codeP);
    if( !*afterPP )
    {
        return 0;
    }
    stP = rangesAtEnd(dP, lP->pre);
    if( !stP )
    {
        return 0;
    }
    *acRestoreP = acRestoreAt(dP, stP, lP->pre);
    if( (*acRestoreP == -2) && (stP->rP[DFL_AC].lo == stP->rP[DFL_AC].hi) && !stP->rP[DFL_AC].mz )
    {
        *acRestoreP = -3;
        *acValueP = stP->rP[DFL_AC].lo;
    }
    dfRangesLeave(stP);
    if( *acRestoreP == -2 )
    {
        return 0;
    }
    outP = dP->liveP->outPP[lP->pre];
    for( l = 0; l < dP->locCount; l++ )
    {
        if( (l == DFL_AC) || !setHas(rP->writesP, l) || !setHas(outP, l) )
        {
            continue;
        }
        // The overflow flag, live there and perhaps set by the run, as by a
        // conversion's add of -0, is cleared after it (*clearOvP).
        // The loop's first test would otherwise read what the run left,
        // where the code as written runs the test first.
        if( l == DFL_OV )
        {
            *clearOvP = !invFlagClear(dP, rP);
            continue;
        }
        return 0;
    }
    return 1;
}

// Returns nonzero for a site that only reads through its operand's word,
// such as lac i w, add i w and sad i w, a load a hoist may make a read of
// its temporary.
// The site must be no volatile access, KEEP or to volatile, and no call or
// IOT.
static int
loadSite(const DfFunc *dP, int s)
{
const Insn *iP;

    iP = dP->sitesP[s].insnP;
    return ( !iP->deleted && throughPointer(iP) && (iP->opP[0] != '\0') && (iP->infoP->role == ROLE_MEM) && !(iP->infoP->writes & LOC_MEM) && !(iP->infoP->flags & (OPF_CALL | OPF_IOT | OPF_JUMP)) && !(iP->flags & (INSN_KEEP | INSN_TAIL)) && (iP->infoP->words == 1) && (dP->sitesP[s].memLoc >= DFL_WORDS) && loadNotVolatile(dP, s) );
}

// Returns nonzero when some site of the loop may write a word a pointer may
// reach, in aliasP, the alias set, the controls' stores aside.
static int
aliasWritten(const DfFunc *dP, const DfLoop *lP, const DfWord *aliasP)
{
const Insn *iP;
int plain;
int i;
int s;
int w;

    for( i = 0; i < lP->blockCount; i++ )
    {
        for( s = dP->blockSiteP[lP->blocksP[i]]; s < dP->blockSiteP[lP->blocksP[i] + 1]; s++ )
        {
            iP = dP->sitesP[s].insnP;
            plain = ( !iP->raw && iP->infoP && (iP->infoP->writes & LOC_MEM) && iP->operandP && !(iP->infoP->flags & OPF_CALL) );
            if( plain && ((iP->operandP->indirect && gLoopsInvLoadOverStore) || (!iP->operandP->indirect && gLoopsInvLoadNamedStore)) )
            {
                continue;
            }
            for( w = 0; w < dP->words; w++ )
            {
                if( dP->sitesP[s].mayP[w] & aliasP[w] )
                {
                    return 1;
                }
            }
        }
    }
    return 0;
}

// Puts the alias set of dataflow.c into aliasP.
// Returns zero when it holds a word that a load through a pointer may not
// be taken to read as a fact, so no such load is hoisted.
// Such a word is a volatile, a word a break handler writes, or a KEEP's.
static int
aliasSet(const DfFunc *dP, DfWord *aliasP)
{
const DfLoc *locP;
int l;

    memset(aliasP, 0, (size_t)dP->words * sizeof(DfWord));
    for( l = DFL_OTHER; l < dP->locCount; l++ )
    {
        if( !aliasLoc(dP, l) )
        {
            continue;
        }
        locP = &dP->locsP[l];
        if( locP->isVolatile || locP->shared || locP->keepNamed )
        {
            return 0;
        }
        aliasP[l / DF_WORD_BITS] |= ( (DfWord)1 << (l % DF_WORD_BITS) );
    }
    return 1;
}

// Puts the hoist of the load at site s into *hP.
// Returns zero when it has none.
// The hoist is in the outermost loop holding the load in which no site may
// write its pointer word or any word a pointer may reach.
static int
invLoadFind(DfFunc *dP, int s, Insn *codeP, const DfWord *aliasP, Inv *hP)
{
const DfLoop *lP;
OptRun load;
DfWord *writesP;
Insn *afterP;
int chain[INV_CHAIN];
int acRestore;
long acValue;
int clearOv;
int depth;
int w;
int k;
int i;
int t;

    w = dP->sitesP[s].memLoc;
    if( dP->locsP[w].noFact || dP->locsP[w].isVolatile || dP->locsP[w].shared || dP->locsP[w].keepNamed )
    {
        return 0;
    }
    depth = 0;
    for( k = dP->loopsP->innermostP[dP->sitesP[s].blockP->id]; (k >= 0) && (depth < INV_CHAIN); k = dP->loopsP->loopsP[k].parent )
    {
        lP = &dP->loopsP->loopsP[k];
        if( loopUntouchable(dP, lP) || !loopInvariant(dP, lP, w) || aliasWritten(dP, lP, aliasP) )
        {
            break;
        }
        chain[depth++] = k;
    }
    // That loop's preheader takes lac i w / dac t, AC given back if live
    // there, and every site of the loop loading through the same word reads
    // t.
    // The hoisted code writes AC alone.
    writesP = calloc((size_t)dP->words, sizeof(DfWord));
    if( !writesP )
    {
        diagFatal("out of memory");
    }
    writesP[DFL_AC / DF_WORD_BITS] |= ( (DfWord)1 << (DFL_AC % DF_WORD_BITS) );
    memset(&load, 0, sizeof(load));
    load.first = s;
    load.last = s;
    load.writesP = writesP;
    afterP = NULL;
    acRestore = -1;
    acValue = 0;
    clearOv = 0;
    for( i = depth - 1; i >= 0; i-- )
    {
        if( invPreheaderOk(dP, &dP->loopsP->loopsP[chain[i]], &load, codeP, &afterP, &acRestore, &acValue, &clearOv) )
        {
            break;
        }
    }
    free(writesP);
    if( i < 0 )
    {
        return 0;
    }
    memset(hP, 0, sizeof(Inv));
    hP->loop = chain[i];
    hP->preAfterP = afterP;
    hP->acRestore = acRestore;
    hP->acValue = acValue;
    hP->viaPointer = 1;
    hP->loadLoc = w;
    lP = &dP->loopsP->loopsP[hP->loop];
    for( i = 0; (i < lP->blockCount) && (hP->siteCount < IV_RUNS); i++ )
    {
        for( t = dP->blockSiteP[lP->blocksP[i]]; (t < dP->blockSiteP[lP->blocksP[i] + 1]) && (hP->siteCount < IV_RUNS); t++ )
        {
            if( loadSite(dP, t) && (dP->sitesP[t].memLoc == w) )
            {
                hP->sitesP[hP->siteCount++] = t;
            }
        }
    }
    return ( hP->siteCount > 0 );
}

// Applies a load's hoist, lac i w / dac t in the preheader, AC reloaded if
// it was live there, and each of the load's sites made to read t.
static void
invLoadApply(DfFunc *dP, const Inv *hP, long *countsP)
{
const Insn *firstP;
const char *tP;
Insn *preP;
Insn *iP;
int i;

    tP = genNewTemp();
    optNoteTemp(tP);
    firstP = dP->sitesP[hP->sitesP[0]].insnP;
    preP = emitInsertAfter(hP->preAfterP, "lac", firstP->argP);
    preP->nodeP = firstP->nodeP;
    preP = emitInsertAfter(preP, "dac", tP);
    preP->nodeP = firstP->nodeP;
    if( hP->acRestore >= 0 )
    {
        emitInsertAfter(preP, "lac", dP->locsP[hP->acRestore].nameP);
    }
    else if( hP->acRestore == -3 )
    {
        insertConst(preP, hP->acValue);
    }
    for( i = 0; i < hP->siteCount; i++ )
    {
        iP = dP->sitesP[hP->sitesP[i]].insnP;
        emitSetInsn(iP, iP->opP, tP);
    }
    countsP[OPT_LOOP_INVARIANT]++;
    countsP[OPT_LOOP_INV_LOAD]++;
}

// Applies a hoist.
// The first run's code is copied to the preheader with its labels renamed
// and a store of a fresh temporary after, AC reloaded if live there.
// Each run is made a load of the temporary, its other words and labels
// deleted.
static void
invApply(DfFunc *dP, const OptRun *runsP, const Inv *hP, long *countsP)
{
const char *oldPP[INV_LABELS];
const char *newPP[INV_LABELS];
const OptRun *rP;
const char *tP;
const char *argP;
char text[64];
Insn *preP;
Insn *iP;
int labels;
int i;
int r;
int s;

    if( hP->loadLoc >= 0 )
    {
        invLoadApply(dP, hP, countsP);
        return;
    }
    tP = genNewTemp();
    optNoteTemp(tP);
    preP = hP->preAfterP;
    rP = &runsP[hP->runsP[0]];
    labels = 0;
    for( iP = rP->genP->beforeP->nextP; iP; iP = iP->nextP )
    {
        if( !iP->deleted && !iP->commentP && !iP->opP && (labels < INV_LABELS) )
        {
            oldPP[labels] = iP->labelP;
            newPP[labels] = genNewLabel();
            labels++;
        }
        if( iP == rP->genP->lastP )
        {
            break;
        }
    }
    for( iP = rP->genP->beforeP->nextP; iP; iP = iP->nextP )
    {
        if( !iP->deleted && !iP->commentP )
        {
            argP = iP->argP;
            for( i = 0; i < labels; i++ )
            {
                if( !iP->opP && (strcmp(iP->labelP, oldPP[i]) == 0) )
                {
                    emitLabelAfter(preP, newPP[i]);
                    preP = preP->nextP;
                }
                if( iP->opP && argP && (strcmp(bareArg(argP), oldPP[i]) == 0) )
                {
                    snprintf(text, sizeof(text), "%s%s", ( (argP != bareArg(argP))?"i ":"" ), newPP[i]);
                    argP = treeStrdup(text);
                }
            }
            if( iP->opP )
            {
                preP = emitInsertAfter(preP, iP->opP, argP);
                preP->nodeP = iP->nodeP;
                preP->isSkip = iP->isSkip;
            }
        }
        if( iP == rP->genP->lastP )
        {
            break;
        }
    }
    preP = emitInsertAfter(preP, "dac", tP);
    preP->nodeP = dP->sitesP[rP->last].insnP->nodeP;
    if( hP->clearOv )
    {
        preP = emitInsertAfter(preP, "szo", NULL);
        preP->isSkip = 1;
        preP = emitInsertAfter(preP, "nop", NULL);
    }
    if( hP->acRestore >= 0 )
    {
        emitInsertAfter(preP, "lac", dP->locsP[hP->acRestore].nameP);
    }
    else if( hP->acRestore == -3 )
    {
        insertConst(preP, hP->acValue);
    }
    for( r = 0; r < hP->runCount; r++ )
    {
        rP = &runsP[hP->runsP[r]];
        emitSetInsn(dP->sitesP[rP->first].insnP, "lac", tP);
        dP->sitesP[rP->first].insnP->isSkip = 0;
        for( s = rP->first + 1; s <= rP->last; s++ )
        {
            dP->sitesP[s].insnP->deleted = 1;
        }
        for( iP = rP->genP->beforeP->nextP; iP; iP = iP->nextP )
        {
            if( !iP->commentP && !iP->opP )
            {
                iP->deleted = 1;
            }
            if( iP == rP->genP->lastP )
            {
                break;
            }
        }
    }
    countsP[OPT_LOOP_INVARIANT]++;
    if( hP->viaPointer )
    {
        countsP[OPT_LOOP_INV_LOAD]++;
    }
}

// Puts the run's hoist into *hP.
// The hoist is the outermost loop holding the run that it may leave, every
// loop between included, and the runs of the same expression in that loop
// that may also leave it.
// Returns zero when it has none.
static int
invFind(DfFunc *dP, const OptRun *runsP, const int *usableP, int count, int r, Insn *codeP, DfWord *liveP, Inv *hP)
{
const DfLoop *lP;
const OptRun *rP;
const OptRun *oP;
Insn *afterP;
int chain[INV_CHAIN];
int acRestore;
long acValue;
int clearOv;
int depth;
int k;
int b;
int i;
int o;

    rP = &runsP[r];
    if( !usableP[r] || !invLeavesNothing(dP, rP, liveP) )
    {
        return 0;
    }
    b = dP->sitesP[rP->first].blockP->id;
    depth = 0;
    for( k = dP->loopsP->innermostP[b]; (k >= 0) && (depth < INV_CHAIN); k = dP->loopsP->loopsP[k].parent )
    {
        lP = &dP->loopsP->loopsP[k];
        if( loopUntouchable(dP, lP) || !runInLoop(dP, lP, rP) || !invReadsFixed(dP, lP, rP) )
        {
            break;
        }
        chain[depth++] = k;
    }
    // The outermost loop whose preheader takes it.
    afterP = NULL;
    acRestore = -1;
    acValue = 0;
    clearOv = 0;
    for( i = depth - 1; i >= 0; i-- )
    {
        if( invPreheaderOk(dP, &dP->loopsP->loopsP[chain[i]], rP, codeP, &afterP, &acRestore, &acValue, &clearOv) )
        {
            break;
        }
    }
    if( i < 0 )
    {
        return 0;
    }
    memset(hP, 0, sizeof(Inv));
    hP->loadLoc = -1;
    hP->loop = chain[i];
    hP->preAfterP = afterP;
    hP->acRestore = acRestore;
    hP->acValue = acValue;
    hP->clearOv = clearOv;
    hP->viaPointer = invLoadsThrough(dP, rP);
    lP = &dP->loopsP->loopsP[hP->loop];
    hP->runsP[hP->runCount++] = r;
    for( o = 0; (o < count) && (hP->runCount < IV_RUNS); o++ )
    {
        oP = &runsP[o];
        if( (o == r) || !usableP[o] || !runInLoop(dP, lP, oP) )
        {
            continue;
        }
        if( !optSameRun(rP->genP, oP->genP) || !invReadsFixed(dP, lP, oP) || !invLeavesNothing(dP, oP, liveP) )
        {
            continue;
        }
        // Not a run overlapping another of the hoist's.
        for( i = 0; i < hP->runCount; i++ )
        {
            if( (oP->first <= runsP[hP->runsP[i]].last) && (oP->last >= runsP[hP->runsP[i]].first) )
            {
                break;
            }
        }
        if( i == hP->runCount )
        {
            hP->runsP[hP->runCount++] = o;
        }
    }
    return 1;
}

// Runs the invariant code's pass.
// Each hoist of the runs in loops that no turn changes, largest first, is
// tried as the induction variables' rewrites are, and the best the level
// takes is applied and tidied.
// Returns nonzero when one was.
int
loopsInvariant(const char *nameP, int fn, Insn *codeP, long *countsP)
{
const Flow *flowP;
DfFunc *dP;
OptRun *runsP;
OptSnap *snapP;
DfWord *liveP;
Inv hoist;
Inv best;
char key[64];
int *orderP;
int *usableP;
DfWord *aliasP;
int loadWords[INV_GROUPS];
int loadsTried;
int own;
int s;
long baseWords;
long baseTime;
long words;
long time;
long bestWords;
long bestTime;
int haveBest;
int tried;
int count;
int i;
int j;
int k;

    flowP = irBuildFlow(nameP, fn, codeP);
    dP = dfBuild(flowP);
    // As for the induction variables, no caller reads IO after a function
    // whose result is in AC alone, nor AC after one that returns nothing.
    if( genResultInAc() )
    {
        dP->exitLiveP[DFL_IO / DF_WORD_BITS] &= ~( (DfWord)1 << (DFL_IO % DF_WORD_BITS) );
    }
    if( returnsVoid() )
    {
        dP->exitLiveP[DFL_AC / DF_WORD_BITS] &= ~( (DfWord)1 << (DFL_AC % DF_WORD_BITS) );
    }
    dfLiveness(dP);
    dfLoopsTake(dP);
    dfRanges(dP);
    if( !dP->rangesP || !dP->loopsP || (dP->loopsP->count == 0) )
    {
        dfFree(dP);
        return 0;
    }
    runsP = optRuns(dP, &count);
    orderP = malloc(((size_t)count + 1) * sizeof(int));
    usableP = malloc(((size_t)count + 1) * sizeof(int));
    liveP = calloc((size_t)dP->words, sizeof(DfWord));
    if( !orderP || !usableP || !liveP )
    {
        diagFatal("out of memory");
    }
    // The runs whose code may be copied, reading no register or temporary
    // before writing it.
    for( i = 0; i < count; i++ )
    {
        usableP[i] = ( invCopyable(dP, &runsP[i], codeP, &own) && !own );
    }
    // The largest runs first, so a run holding another is tried before it.
    for( i = 0; i < count; i++ )
    {
        orderP[i] = i;
    }
    for( i = 1; i < count; i++ )
    {
        k = orderP[i];
        for( j = i; (j > 0) && ((runsP[orderP[j - 1]].last - runsP[orderP[j - 1]].first) < (runsP[k].last - runsP[k].first)); j-- )
        {
            orderP[j] = orderP[j - 1];
        }
        orderP[j] = k;
    }
    ivMeasure(nameP, fn, codeP, 0, &baseWords, &baseTime, NULL);
    memset(&best, 0, sizeof(best));
    haveBest = 0;
    bestWords = 0;
    bestTime = 0;
    tried = 0;
    for( i = 0; (i < count) && (tried < INV_GROUPS); i++ )
    {
        k = orderP[i];
        if( (runsP[k].first < 0) || (dP->loopsP->innermostP[dP->sitesP[runsP[k].first].blockP->id] < 0) )
        {
            continue;
        }
        // A run the best hoist so far covers is not tried by itself.
        for( j = 0; haveBest && (j < best.runCount) && (best.runsP[j] != k); j++ )
        {
        }
        if( haveBest && (j < best.runCount) )
        {
            continue;
        }
        snprintf(key, sizeof(key), "inv:%p", (const void *)runsP[k].genP);
        if( rejected(key, 0) || !invFind(dP, runsP, usableP, count, k, codeP, liveP, &hoist) )
        {
            continue;
        }
        tried++;
        snapP = optSnapTake(codeP);
        invApply(dP, runsP, &hoist, countsP);
        optRounds(nameP, fn, codeP);
        ivMeasure(nameP, fn, codeP, 0, &words, &time, NULL);
        optSnapRestore(snapP);
        optSnapFree(snapP);
        if( !ivTaken(words, time, baseWords, baseTime) )
        {
            rejected(key, 1);
        }
        else if( !haveBest || ivBetter(words, time, bestWords, bestTime) )
        {
            best = hoist;
            haveBest = 1;
            bestWords = words;
            bestTime = time;
        }
    }
    // A load through a pointer word, one instruction no run holds, each
    // word's loads tried once.
    aliasP = calloc((size_t)dP->words, sizeof(DfWord));
    if( !aliasP )
    {
        diagFatal("out of memory");
    }
    if( gLoopsInvLoad && !gEmitSharedP && aliasSet(dP, aliasP) )
    {
        loadsTried = 0;
        for( s = 0; (s < dP->siteCount) && (tried < (2 * INV_GROUPS)); s++ )
        {
            if( !loadSite(dP, s) || (dP->loopsP->innermostP[dP->sitesP[s].blockP->id] < 0) )
            {
                continue;
            }
            for( j = 0; (j < loadsTried) && (loadWords[j] != dP->sitesP[s].memLoc); j++ )
            {
            }
            if( (j < loadsTried) || (loadsTried >= INV_GROUPS) )
            {
                continue;
            }
            loadWords[loadsTried++] = dP->sitesP[s].memLoc;
            snprintf(key, sizeof(key), "invl:%p", (const void *)dP->sitesP[s].insnP);
            if( rejected(key, 0) || !invLoadFind(dP, s, codeP, aliasP, &hoist) )
            {
                continue;
            }
            tried++;
            snapP = optSnapTake(codeP);
            invApply(dP, runsP, &hoist, countsP);
            optRounds(nameP, fn, codeP);
            ivMeasure(nameP, fn, codeP, 0, &words, &time, NULL);
            optSnapRestore(snapP);
            optSnapFree(snapP);
            if( !ivTaken(words, time, baseWords, baseTime) )
            {
                rejected(key, 1);
            }
            else if( !haveBest || ivBetter(words, time, bestWords, bestTime) )
            {
                best = hoist;
                haveBest = 1;
                bestWords = words;
                bestTime = time;
            }
        }
    }
    free(aliasP);
    if( haveBest )
    {
        invApply(dP, runsP, &best, countsP);
    }
    free(orderP);
    free(usableP);
    free(liveP);
    optRunsFree(runsP, count);
    dfFree(dP);
    if( haveBest )
    {
        optRounds(nameP, fn, codeP);
    }
    return haveBest;
}

// Unrolling.

#define UNROLL_BODY_MAX 16      // a body of at most 16 words
#define UNROLL_BY4_MAX 8        // by 4 up to 8 words, else by 2
#define UNROLL_LABELS 32

int gLoopsUnroll = 1;
int gLoopsUnrollNoRest = 0;

// A loop to unroll, a rotated loop, its end test at its head and its body
// the blocks before the head, entered by the preheader's jmp to the head.
typedef struct Unroll
{
    long trips;                 // the turns it makes
    int words;                  // its body's
    Insn *preJmpP;              // the preheader's jmp to the head
    Insn *firstP;               // the body's first entry, its first label
    Insn *lastP;                // its last entry, the one before the head
    const char *countP;         // an isp count's word, NULL for another test
} Unroll;

// Returns nonzero when loop k holds no other loop.
static int
innermostLoop(const DfFunc *dP, int k)
{
const DfLoop *lP;
int i;

    lP = &dP->loopsP->loopsP[k];
    for( i = 0; i < lP->blockCount; i++ )
    {
        if( dP->loopsP->innermostP[lP->blocksP[i]] != k )
        {
            return 0;
        }
    }
    return 1;
}

// Finds the turns loop k makes, and the site of its end test's skip.
// They come from the turns the induction variables recorded for a test they
// made sas or isp, else from a counter's test as ivTest reads it.
// Returns zero when they are not known.
static int
unrollTrips(DfFunc *dP, int k, Insn *codeP, long *tripsP, int *skipP)
{
const DfLoop *lP;
Iv iv;
int i;
int s;
int w;
int c;

    lP = &dP->loopsP->loopsP[k];
    for( i = 0; i < lP->blockCount; i++ )
    {
        if( lP->blocksP[i] < lP->head )
        {
            continue;
        }
        for( s = dP->blockSiteP[lP->blocksP[i]]; s < dP->blockSiteP[lP->blocksP[i] + 1]; s++ )
        {
            for( c = 0; c < gCountedN; c++ )
            {
                if( gCounted[c].skipP == dP->sitesP[s].insnP )
                {
                    *tripsP = gCounted[c].trips;
                    *skipP = s;
                    return 1;
                }
            }
        }
    }
    for( w = DFL_WORDS; w < dP->locCount; w++ )
    {
        if( ivFind(&iv, dP, k, w, 0, codeP) && iv.testOk && (iv.bound < 0) )
        {
            *tripsP = iv.trips;
            *skipP = iv.testSkip;
            return 1;
        }
    }
    return 0;
}

// Returns nonzero when the label is one of the n in labelsPP.
static int
labelIn(const char *labelP, const char **labelsPP, int n)
{
int i;

    for( i = 0; i < n; i++ )
    {
        if( strcmp(labelP, labelsPP[i]) == 0 )
        {
            return 1;
        }
    }
    return 0;
}

// Returns nonzero, with *uP filled, when loop lP, its end test's skip at
// site skip, has the shape unrolling copies.
static int
unrollShape(DfFunc *dP, const DfLoop *lP, int skip, Insn *codeP, Unroll *uP)
{
const char *labelsPP[UNROLL_LABELS];
const Block *hP;
const Block *jbP;
const Block *bbP;
DfRangeState *stP;
Insn *jmpP;
Insn *iP;
Insn *lastOpP;
const char *argP;
int labels;
int inBody;
int flagTest;
int clear;
int body;
int last;
int l;
int s;
int i;

    memset(uP, 0, sizeof(Unroll));
    hP = dP->flowP->blocksPP[lP->head];
    // The skip passes over a jmp back to the body's first label.
    // The body is the blocks from that label to the head, in the list's
    // order, the head's only way in from them its fall-through.
    // The preheader ends in a jmp to the head.
    // The loop's one exit is the skip's.
    if( ((skip + 1) >= dP->siteCount) || (dP->sitesP[skip].blockP->id < lP->head) )
    {
        return 0;
    }
    iP = dP->sitesP[skip].insnP;
    if( untouchable(iP) || !(iP->infoP->flags & OPF_SKIP) )
    {
        return 0;
    }
    jmpP = dP->sitesP[skip + 1].insnP;
    if( untouchable(jmpP) || (strcmp(jmpP->infoP->nameP, "jmp") != 0) || !jmpP->operandP || (jmpP->operandP->kind != OPND_LABEL) )
    {
        return 0;
    }
    jbP = dP->sitesP[skip + 1].blockP;
    if( jbP->succCount != 1 )
    {
        return 0;
    }
    body = jbP->succPP[0]->id;
    if( (body >= lP->head) || (lP->blocksP[0] != body) || (lP->blocksP[lP->blockCount - 1] != jbP->id) || (lP->blockCount != (jbP->id - body + 1)) )
    {
        return 0;
    }
    if( (lP->exitCount != 1) || (lP->exitFromP[0] != dP->sitesP[skip].blockP->id) )
    {
        return 0;
    }
    if( (hP->predCount != 2) || (lP->pre < 0) )
    {
        return 0;
    }
    for( i = 0; i < hP->predCount; i++ )
    {
        if( (hP->predPP[i]->id != lP->pre) && (hP->predPP[i]->id != (lP->head - 1)) )
        {
            return 0;
        }
    }
    // The preheader's jmp to the head.
    last = dP->blockSiteP[lP->pre + 1] - 1;
    if( (last < dP->blockSiteP[lP->pre]) || dP->flowP->blocksPP[lP->pre]->isAsm )
    {
        return 0;
    }
    uP->preJmpP = dP->sitesP[last].insnP;
    if( untouchable(uP->preJmpP) || uP->preJmpP->afterSkip || (strcmp(uP->preJmpP->infoP->nameP, "jmp") != 0) || !uP->preJmpP->operandP || (uP->preJmpP->operandP->kind != OPND_LABEL) )
    {
        return 0;
    }
    // The body's entries, its first label the back jmp's target.
    bbP = dP->flowP->blocksPP[body];
    uP->firstP = NULL;
    for( iP = bbP->firstP; iP && (iP != hP->firstP); iP = iP->nextP )
    {
        if( !iP->deleted && !iP->commentP )
        {
            uP->firstP = iP;
            break;
        }
    }
    if( !uP->firstP || uP->firstP->opP || !uP->firstP->labelP || (strcmp(uP->firstP->labelP, bareArg(jmpP->argP)) != 0) )
    {
        return 0;
    }
    // The body holds at most UNROLL_BODY_MAX words, no call, IOT, __asm,
    // KEEP word or jump table, and no skip last, every jump in it to one of
    // its labels.
    labels = 0;
    lastOpP = NULL;
    uP->lastP = NULL;
    for( iP = uP->firstP; iP && (iP != hP->firstP); iP = iP->nextP )
    {
        uP->lastP = iP;
        if( iP->deleted || iP->commentP )
        {
            continue;
        }
        if( !iP->opP )
        {
            if( iP->labelP )
            {
                if( labels >= UNROLL_LABELS )
                {
                    return 0;
                }
                labelsPP[labels++] = iP->labelP;
            }
            continue;
        }
        if( iP->raw || !iP->infoP || (iP->flags & (INSN_KEEP | INSN_TAIL)) || (iP->infoP->flags & (OPF_CALL | OPF_IOT | OPF_INDIRECT)) || iP->targetsPP )
        {
            return 0;
        }
        uP->words += iP->infoP->words;
        lastOpP = iP;
    }
    if( !iP || !uP->lastP || !lastOpP || lastOpP->isSkip || (uP->words > UNROLL_BODY_MAX) )
    {
        return 0;
    }
    for( iP = uP->firstP; iP; iP = iP->nextP )
    {
        if( !iP->deleted && !iP->commentP && iP->opP && (iP->infoP->flags & OPF_JUMP) )
        {
            if( !iP->operandP || (iP->operandP->kind != OPND_LABEL) || !labelIn(bareArg(iP->argP), labelsPP, labels) )
            {
                return 0;
            }
        }
        if( iP == uP->lastP )
        {
            break;
        }
    }
    // No label of the body named from outside it but by the back jmp.
    inBody = 0;
    for( iP = codeP; iP; iP = iP->nextP )
    {
        if( iP == uP->firstP )
        {
            inBody = 1;
        }
        if( !inBody && !iP->deleted && (iP != jmpP) )
        {
            argP = ( iP->opP?iP->argP:NULL );
            if( argP && labelIn(bareArg(argP), labelsPP, labels) )
            {
                return 0;
            }
            for( i = 0; i < iP->targetCount; i++ )
            {
                if( labelIn(iP->targetsPP[i], labelsPP, labels) )
                {
                    return 0;
                }
            }
        }
        if( iP == uP->lastP )
        {
            inBody = 0;
        }
    }
    // Entering the body past the test must leave every turn as it was, so
    // AC must be dead where the body starts.
    if( setHas(dP->liveP->inPP[body], DFL_AC) )
    {
        return 0;
    }
    // When the test reads or writes the overflow flag, as a comparison's szo
    // does, the flag must also be dead there or clear on the way in.
    // Between the copies no test runs, so a body that leaves the flag set
    // reaches a later test than it did, a known defect.
    // A program it does not touch reads the same either way.
    // A test that neither reads nor writes the flag, such as sas, isp or a
    // comparison whose szo the range facts took, leaves it as the body left
    // it.
    flagTest = 0;
    for( s = dP->blockSiteP[lP->head]; s <= (skip + 1); s++ )
    {
        if( setHas(dP->sitesP[s].readsP, DFL_OV) || setHas(dP->sitesP[s].mayP, DFL_OV) )
        {
            flagTest = 1;
        }
    }
    if( flagTest && setHas(dP->liveP->inPP[body], DFL_OV) )
    {
        stP = rangesAtEnd(dP, lP->pre);
        clear = ( stP && (stP->rP[DFL_OV].lo == 0) && (stP->rP[DFL_OV].hi == 0) );
        if( stP )
        {
            dfRangesLeave(stP);
        }
        if( !clear )
        {
            return 0;
        }
    }
    // The test may write no word, nor IO, but an isp's count, which only the
    // isp reads.
    for( s = dP->blockSiteP[lP->head]; s <= (skip + 1); s++ )
    {
        if( setHas(dP->sitesP[s].mayP, DFL_IO) )
        {
            return 0;
        }
        for( l = DFL_WORDS; l < dP->locCount; l++ )
        {
            if( setHas(dP->sitesP[s].mayP, l) && !((s == skip) && (strcmp(dP->sitesP[s].insnP->infoP->nameP, "isp") == 0) && (l == dP->sitesP[s].memLoc)) )
            {
                return 0;
            }
        }
    }
    if( strcmp(dP->sitesP[skip].insnP->infoP->nameP, "isp") == 0 )
    {
        l = dP->sitesP[skip].memLoc;
        if( (l < DFL_WORDS) || !ownTempLoc(dP, l) )
        {
            return 0;
        }
        for( s = 0; s < dP->siteCount; s++ )
        {
            if( (s != skip) && setHas(dP->sitesP[s].readsP, l) )
            {
                return 0;
            }
        }
        uP->countP = dP->locsP[l].nameP;
    }
    return 1;
}

// Unrolls the loop, the body copied after itself and each copy's labels
// renamed.
// It unrolls by 4 when the body is at most UNROLL_BY4_MAX words and the loop
// turns at least 4 times, else by 2.
static void
unrollApply(const Unroll *uP, Insn *codeP, long *countsP)
{
const char *oldPP[UNROLL_LABELS];
const char *newPP[UNROLL_LABELS];
const char *startsPP[4];
const char *argP;
char text[64];
Insn *atP;
Insn *iP;
Insn *nP;
long groups;
long rest;
long tests;
int labels;
int by;
int c;
int i;
int k;

    by = ( ((uP->words <= UNROLL_BY4_MAX) && (uP->trips >= 4))?4:2 );
    groups = uP->trips / by;
    rest = uP->trips % by;
    startsPP[0] = uP->firstP->labelP;
    labels = 0;
    for( iP = uP->firstP; iP; iP = iP->nextP )
    {
        if( !iP->deleted && !iP->commentP && !iP->opP && iP->labelP )
        {
            oldPP[labels++] = iP->labelP;
        }
        if( iP == uP->lastP )
        {
            break;
        }
    }
    atP = uP->lastP;
    for( c = 1; c < by; c++ )
    {
        for( i = 0; i < labels; i++ )
        {
            newPP[i] = genNewLabel();
        }
        startsPP[c] = newPP[0];
        for( iP = uP->firstP; iP; iP = iP->nextP )
        {
            if( !iP->deleted && !iP->commentP )
            {
                if( !iP->opP )
                {
                    for( i = 0; iP->labelP && (i < labels) && (strcmp(iP->labelP, oldPP[i]) != 0); i++ )
                    {
                    }
                    if( iP->labelP && (i < labels) )
                    {
                        emitLabelAfter(atP, newPP[i]);
                        atP = atP->nextP;
                    }
                }
                else
                {
                    argP = iP->argP;
                    for( i = 0; argP && (i < labels); i++ )
                    {
                        if( strcmp(bareArg(argP), oldPP[i]) == 0 )
                        {
                            snprintf(text, sizeof(text), "%s%s", ( (argP != bareArg(argP))?"i ":"" ), newPP[i]);
                            argP = treeStrdup(text);
                            break;
                        }
                    }
                    nP = emitInsertAfter(atP, iP->opP, argP);
                    nP->nodeP = iP->nodeP;
                    nP->isSkip = iP->isSkip;
                    atP = nP;
                }
            }
            if( iP == uP->lastP )
            {
                break;
            }
        }
    }
    // The test then runs once a group of turns.
    // The leftover turns run first, the preheader's jmp entering the group at
    // the copy that leaves just them before the test.
    // An isp count is loaded with the tests it makes.
    k = ( (rest == 0)?0:(int)(by - rest) );
    tests = groups + ( (rest > 0)?1:0 );
    if( gLoopsUnrollNoRest && uP->countP )
    {
        k = 0;
        tests = groups;
    }
    emitSetInsn(uP->preJmpP, "jmp", startsPP[k]);
    if( uP->countP )
    {
        iP = insertConst(prevEntry(codeP, uP->preJmpP), -tests);
        emitInsertAfter(iP, "dac", uP->countP);
    }
    countsP[OPT_LOOP_UNROLLED]++;
}

// Runs unrolling's pass, under -O.
// The first innermost loop, in the code's order, whose turns are known, at
// least 2, and whose shape unrolling copies, is unrolled and tidied.
// Returns nonzero when one was.
int
loopsUnroll(const char *nameP, int fn, Insn *codeP, long *countsP)
{
const Flow *flowP;
DfFunc *dP;
const DfLoop *lP;
const char *labelP;
Unroll u;
char key[256];
long trips;
int skip;
int done;
int c;
int k;

    flowP = irBuildFlow(nameP, fn, codeP);
    dP = dfBuild(flowP);
    // As for the induction variables, no caller reads IO after a function
    // whose result is in AC alone, nor AC after one that returns nothing.
    if( genResultInAc() )
    {
        dP->exitLiveP[DFL_IO / DF_WORD_BITS] &= ~( (DfWord)1 << (DFL_IO % DF_WORD_BITS) );
    }
    if( returnsVoid() )
    {
        dP->exitLiveP[DFL_AC / DF_WORD_BITS] &= ~( (DfWord)1 << (DFL_AC % DF_WORD_BITS) );
    }
    dfLiveness(dP);
    dfLoopsTake(dP);
    // Without the range facts only a test the induction variables recorded
    // gives the turns, and the overflow flag must be dead in the body.
    dfRanges(dP);
    if( !dP->loopsP || (dP->loopsP->count == 0) )
    {
        dfFree(dP);
        return 0;
    }
    done = 0;
    for( k = 0; (k < dP->loopsP->count) && !done; k++ )
    {
        lP = &dP->loopsP->loopsP[k];
        if( !innermostLoop(dP, k) || loopUntouchable(dP, lP) )
        {
            continue;
        }
        labelP = blockLabel(flowP->blocksPP[lP->head]);
        snprintf(key, sizeof(key), "unroll:%s:%d", ( labelP?labelP:"-" ), lP->head);
        if( rejected(key, 0) )
        {
            continue;
        }
        if( unrollTrips(dP, k, codeP, &trips, &skip) && (trips >= 2) && unrollShape(dP, lP, skip, codeP, &u) )
        {
            u.trips = trips;
            unrollApply(&u, codeP, countsP);
            // Its test runs once a group of turns, so the turns recorded
            // for it go.
            for( c = 0; c < gCountedN; c++ )
            {
                if( gCounted[c].skipP == dP->sitesP[skip].insnP )
                {
                    gCounted[c] = gCounted[--gCountedN];
                    break;
                }
            }
            done = 1;
        }
        rejected(key, 1);
    }
    dfFree(dP);
    if( done )
    {
        optRounds(nameP, fn, codeP);
    }
    return done;
}

// The weights for bank 0's room.

// Stamps each entry of a function's list with its weight, WEIGH_BASE to the
// power of the depth of the innermost natural loop holding its block, at
// most WEIGH_DEPTH, and 1 outside every loop.
void
loopsWeigh(const char *nameP, int fn, Insn *codeP)
{
const Flow *flowP;
const Block *bP;
DfFunc *dP;
Insn *iP;
int weight;
int depth;
int inner;
int b;
int k;

    // This runs once the function's passes are done, on the code the
    // peephole pass left.
    // banks.c ranks the functions for bank 0's room by it.
    flowP = irBuildFlow(nameP, fn, codeP);
    dP = dfBuild(flowP);
    dfLoopsTake(dP);
    for( b = 0; b < flowP->count; b++ )
    {
        bP = flowP->blocksPP[b];
        inner = ( dP->loopsP?dP->loopsP->innermostP[b]:-1 );
        depth = ( (inner >= 0)?dP->loopsP->loopsP[inner].depth:0 );
        if( depth > WEIGH_DEPTH )
        {
            depth = WEIGH_DEPTH;
        }
        weight = 1;
        for( k = 0; k < depth; k++ )
        {
            weight *= WEIGH_BASE;
        }
        for( iP = bP->firstP; iP; iP = iP->nextP )
        {
            iP->weight = weight;
            if( iP == bP->lastP )
            {
                break;
            }
        }
    }
    dfFree(dP);
}

// A decided test threaded.
// A jmp is followed through at most THREAD_BLOCKS blocks whose sites write
// the registers alone, while the range facts on its way let each block only
// one way out.
// It is sent instead to D, the first block the walk does not pass.
// When that block cannot take it, having no label or a register the walk
// wrote not as it was, D is the last block before it on the walk that can.

// The blocks a jump's walk may pass.
#define THREAD_BLOCKS 4

// Returns the registers' bits a site writes, (1 << DFL_AC), (1 << DFL_IO)
// and (1 << DFL_OV).
// Returns -1 when it writes any other location, or is an instruction no
// rewrite may pass.
static int
threadRegs(const DfFunc *dP, int s)
{
const Insn *iP;
int regs;
int l;

    iP = dP->sitesP[s].insnP;
    if( untouchable(iP) || (iP->infoP->flags & OPF_IOT) )
    {
        return -1;
    }
    regs = 0;
    for( l = 0; l < dP->locCount; l++ )
    {
        if( !setHas(dP->sitesP[s].mayP, l) )
        {
            continue;
        }
        if( l > DFL_OV )
        {
            return -1;
        }
        regs |= 1 << l;
    }
    return regs;
}

// Returns nonzero for "isp t", t named directly, writing t and the
// registers alone.
static int
threadIsp(const DfFunc *dP, int s, int t)
{
const Insn *iP;
int l;

    iP = dP->sitesP[s].insnP;
    if( (t < 0) || untouchable(iP) || (strcmp(iP->infoP->nameP, "isp") != 0) || !iP->operandP || iP->operandP->indirect || (dP->sitesP[s].memLoc != t) )
    {
        return 0;
    }
    for( l = 0; l < dP->locCount; l++ )
    {
        if( setHas(dP->sitesP[s].mayP, l) && (l > DFL_OV) && (l != t) )
        {
            return 0;
        }
    }
    return 1;
}

// Returns nonzero when the two ranges hold the same one value, its bits the
// same, so a 0 must be +0 in both.
static int
threadSame(const DfRange *aP, const DfRange *bP)
{
    return ( (aP->lo == aP->hi) && (bP->lo == bP->hi) && (aP->lo == bP->lo) && ((aP->lo != 0) || (!aP->mz && !bP->mz)) );
}

// Returns nonzero when the constant loads by cla or law, with no pool word.
static int
threadShortConst(long value)
{
    return ( (value >= -07777) && (value <= 07777) );
}

// Sends the jmp ending block j past the tests the range facts on its way
// decide, to D.
// Returns 0 when it did not, 1 when it did, and 2 when it did and a register
// the walk writes is live at D, kept by holding the same value there.
// Notes:
// - doneP marks the blocks whose code an earlier rewrite of this pass
//   changed, which no walk passes or rewrites.
// - A rewrite whose registers are all dead at D shrinks the liveness and
//   leaves the facts the other jumps' walks read as they were.
//   One that keeps a live register makes it live at the jump, so the pass
//   ends there and the next round takes the liveness again.
static int
threadJump(DfFunc *dP, int j, char *doneP, long *countsP)
{
const Flow *flowP;
const Block *jP;
const Block *wP;
const Block *toP;
const Block *seenPP[THREAD_BLOCKS + 1];
const Block *candPP[THREAD_BLOCKS + 1];
DfRangeState *atJumpP;
DfRangeState *curP;
DfRangeState *nextP;
DfRangeState *swapP;
DfRange candRegs[THREAD_BLOCKS + 1][DFL_OV + 1];
DfRange endRegs[DFL_OV + 1];
DfRange jumpRegs[DFL_OV + 1];
DfRange atD[DFL_OV + 1];
int candWritten[THREAD_BLOCKS + 1];
int candIsp[THREAD_BLOCKS + 1];
int cands;
int lowest;
int c;
Insn *jmpP;
Insn *constP;
Insn *iP;
const char *labelP;
long v;
int written;
int blockRegs;
int regs;
int walked;
int ispSite;
int ispHere;
int t;
int s;
int first;
int last;
int k;
int reached;
int kept;
int ok;
int r;

    flowP = dP->flowP;
    jP = flowP->blocksPP[j];
    first = dP->blockSiteP[j];
    last = dP->blockSiteP[j + 1] - 1;
    if( jP->isAsm || jP->toExit || (jP->succCount != 1) || (last < first) )
    {
        return 0;
    }
    jmpP = dP->sitesP[last].insnP;
    if( untouchable(jmpP) || (strcmp(jmpP->infoP->nameP, "jmp") != 0) || !jmpP->operandP || jmpP->operandP->indirect )
    {
        return 0;
    }
    atJumpP = rangesAtEnd(dP, j);
    if( !atJumpP )
    {
        return 0;
    }
    // A count stored on the way in, cla or law / dac t / jmp L, an isp of
    // which the walk may pass.
    t = -1;
    v = 0;
    constP = NULL;
    if( last - 2 >= first )
    {
        constP = dP->sitesP[last - 2].insnP;
        iP = dP->sitesP[last - 1].insnP;
        r = dP->sitesP[last - 1].memLoc;
        if( !untouchable(constP) && !untouchable(iP) && !constP->afterSkip && ((strcmp(constP->infoP->nameP, "law") == 0) || ((strcmp(constP->infoP->nameP, "cla") == 0) && !constP->argP)) && (strcmp(iP->infoP->nameP, "dac") == 0) && iP->operandP && !iP->operandP->indirect && (r >= 0) && ownWord(dP, r) && (atJumpP->rP[r].lo == atJumpP->rP[r].hi) && !atJumpP->rP[r].mz )
        {
            t = r;
            v = atJumpP->rP[r].lo;
        }
    }
    for( r = DFL_AC; r <= DFL_OV; r++ )
    {
        jumpRegs[r] = atJumpP->rP[r];
    }
    curP = dfRangesNew(dP);
    nextP = dfRangesNew(dP);
    ok = 0;
    wP = jP->succPP[0];
    if( !dfRangesEdge(dP, jP, wP, atJumpP, curP) )
    {
        goto done;
    }
    written = 0;
    walked = 0;
    ispSite = -1;
    cands = 0;
    for( ;; )
    {
        for( r = DFL_AC; r <= DFL_OV; r++ )
        {
            endRegs[r] = curP->rP[r];
        }
        // Each block the walk reaches past the first, a label on it, is a
        // place the jmp may go, with what the walk wrote on the way.
        if( (walked > 0) && (wP != jP) && blockLabel(wP) )
        {
            candPP[cands] = wP;
            candWritten[cands] = written;
            candIsp[cands] = ispSite;
            for( r = DFL_AC; r <= DFL_OV; r++ )
            {
                candRegs[cands][r] = endRegs[r];
            }
            cands++;
        }
        if( (walked >= THREAD_BLOCKS) || (wP == jP) || wP->isAsm || wP->toExit || doneP[wP->id] )
        {
            break;
        }
        for( k = 0; (k < walked) && (seenPP[k] != wP); k++ )
        {
        }
        if( k < walked )
        {
            break;
        }
        // Each site writes the registers alone, but for one isp of the
        // count stored on the way in.
        blockRegs = 0;
        ispHere = -1;
        for( s = dP->blockSiteP[wP->id]; s < dP->blockSiteP[wP->id + 1]; s++ )
        {
            regs = threadRegs(dP, s);
            if( (regs < 0) && (ispSite < 0) && (ispHere < 0) && threadIsp(dP, s, t) )
            {
                ispHere = s;
                regs = 1 << DFL_AC;
            }
            if( regs < 0 )
            {
                break;
            }
            blockRegs |= regs;
        }
        if( s < dP->blockSiteP[wP->id + 1] )
        {
            break;
        }
        // The block's one way out on this path.
        for( s = dP->blockSiteP[wP->id]; s < dP->blockSiteP[wP->id + 1]; s++ )
        {
            dfRangesStep(dP, curP, s);
            if( (s == ispHere) && ((curP->rP[t].lo != v + 1) || (curP->rP[t].hi != v + 1) || curP->rP[t].mz || !threadShortConst(v + 1)) )
            {
                goto done;
            }
        }
        toP = NULL;
        reached = 0;
        for( k = 0; k < wP->succCount; k++ )
        {
            if( dfRangesEdge(dP, wP, wP->succPP[k], curP, nextP) && (wP->succPP[k] != toP) )
            {
                toP = wP->succPP[k];
                reached++;
            }
        }
        if( reached == 0 )
        {
            goto done;
        }
        if( reached > 1 )
        {
            break;
        }
        dfRangesEdge(dP, wP, toP, curP, nextP);
        swapP = curP;
        curP = nextP;
        nextP = swapP;
        seenPP[walked] = wP;
        walked++;
        written |= blockRegs;
        if( ispHere >= 0 )
        {
            ispSite = ispHere;
        }
        wP = toP;
    }
    // D, the last place on the walk where each register the walk wrote
    // that D reads holds the jump's value.
    // The first block the walk does not pass is tried first.
    // One before it serves when it has no label, as when the walk passed a
    // div that cannot fail into the block after its unreached fault call.
    kept = 0;
    lowest = 0;
    if( gLoopsThreadFirstOnly )
    {
        // The control takes the first block not passed, or none.
        lowest = ( ((cands > 0) && (candPP[cands - 1] == wP))?(cands - 1):cands );
    }
    for( c = cands - 1; c >= lowest; c-- )
    {
        wP = candPP[c];
        for( r = DFL_AC; r <= DFL_OV; r++ )
        {
            atD[r] = jumpRegs[r];
        }
        if( candIsp[c] >= 0 )
        {
            // The load becomes v + 1's, which AC then holds at the jump.
            atD[DFL_AC].lo = v + 1;
            atD[DFL_AC].hi = v + 1;
            atD[DFL_AC].mz = 0;
            atD[DFL_AC].nz = ( v + 1 != 0 );
        }
        kept = 0;
        for( r = DFL_AC; r <= DFL_OV; r++ )
        {
            if( (candWritten[c] & (1 << r)) && setHas(dP->liveP->inPP[wP->id], r) )
            {
                if( !threadSame(&atD[r], &candRegs[c][r]) && !gLoopsThreadLiveReg )
                {
                    break;
                }
                kept = 1;
            }
        }
        if( r > DFL_OV )
        {
            break;
        }
    }
    if( c < lowest )
    {
        goto done;
    }
    labelP = blockLabel(wP);
    ispSite = candIsp[c];
    if( ispSite >= 0 )
    {
        iP = insertConst(constP, v + 1);
        iP->nodeP = constP->nodeP;
        constP->deleted = 1;
    }
    emitSetInsn(jmpP, "jmp", labelP);
    if( !jmpP->afterSkip && labelFollows(jmpP, labelP) )
    {
        jmpP->deleted = 1;
    }
    doneP[j] = 1;
    countsP[OPT_TEST_THREADED]++;
    ok = ( kept?2:1 );
done:
    dfRangesLeave(nextP);
    dfRangesLeave(curP);
    dfRangesLeave(atJumpP);
    return ok;
}

// Returns nonzero when block j ends in a direct jmp to a block whose every
// site a walk may pass, writing the registers alone or an isp's word.
// This is threadJump's check of its first block, made before the range
// facts and the liveness are taken, which a function with no such jump does
// not need.
static int
threadCandidate(const DfFunc *dP, int j)
{
const Block *jP;
const Block *lP;
const Insn *iP;
int last;
int s;

    jP = dP->flowP->blocksPP[j];
    last = dP->blockSiteP[j + 1] - 1;
    if( jP->isAsm || jP->toExit || (jP->succCount != 1) || (last < dP->blockSiteP[j]) )
    {
        return 0;
    }
    iP = dP->sitesP[last].insnP;
    if( untouchable(iP) || (strcmp(iP->infoP->nameP, "jmp") != 0) || !iP->operandP || iP->operandP->indirect )
    {
        return 0;
    }
    lP = jP->succPP[0];
    if( (lP == jP) || lP->isAsm || lP->toExit )
    {
        return 0;
    }
    for( s = dP->blockSiteP[lP->id]; s < dP->blockSiteP[lP->id + 1]; s++ )
    {
        iP = dP->sitesP[s].insnP;
        if( (threadRegs(dP, s) < 0) && !(!untouchable(iP) && (strcmp(iP->infoP->nameP, "isp") == 0)) )
        {
            return 0;
        }
    }
    return 1;
}

// Runs one pass of the decided tests threaded over the function's jumps.
// Returns the number of jumps sent on.
// opt.c runs it on loopsRanges' DfFunc where that pass changed nothing, so
// the range facts it took are used, not taken again.
int
loopsThread(DfFunc *dP, long *countsP)
{
const Flow *flowP;
char *doneP;
int changed;
int done;
int b;

    for( b = 0; (b < dP->flowP->count) && !threadCandidate(dP, b); b++ )
    {
    }
    if( b == dP->flowP->count )
    {
        return 0;
    }
    if( !dP->rangesP )
    {
        dfRanges(dP);
    }
    if( !dP->rangesP )
    {
        return 0;
    }
    dfLiveness(dP);
    flowP = dP->flowP;
    doneP = calloc((size_t)flowP->count + 1, 1);
    if( !doneP )
    {
        diagFatal("out of memory");
    }
    changed = 0;
    for( b = 0; b < flowP->count; b++ )
    {
        done = ( threadCandidate(dP, b)?threadJump(dP, b, doneP, countsP):0 );
        if( done > 0 )
        {
            changed++;
        }
        if( done == 2 )
        {
            break;
        }
    }
    free(doneP);
    return changed;
}
