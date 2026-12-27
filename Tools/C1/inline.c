// inline.c - which calls c1 writes as their callee's body.
// gen.c generates an inlined call by walking the callee's checked tree again
// inside the caller.
// This file chooses the calls, on each callee's size once its passes are
// done.
// genAll runs callees first, so a caller is chosen for just before its
// passes and generated again with its choices.
//
// By level, above -O0 only:
// - The default and -Os inline a function called from one place, whose
//   copy is then not written.
//   They inline a callee whose body is no more words than the call it
//   replaces, the arguments' stores and the jsp.
//   No caller grows past -inline-limit words, 2048 by default, half a bank,
//   so banks.c can still place it.
//   As the author's hint, they inline a function declared inline of 64
//   words or fewer, each caller growing by at most 256 words through these.
// - -O also inlines a callee of 24 words or fewer, within the same 256
//   words.
// At every level, a call whose body would nest more than INLINE_DEPTH_MAX
// bodies in its caller is kept, so a long chain of calls is inlined in runs
// of that many.
// The run-time enters main, the break handler and the library's close
// routine by their labels, so they are never inlined.
// Neither is a member of a cycle, a variadic callee, a function
// #pragma bank pins, a function in an author's overlay, or a call made from
// one.
// Nothing at all is inlined in a program given c1's overlays, whose
// partition rests on the calls as written (inlineAllow).
//
// A choice is a call node and its callee, so the break level's copy of a
// caller chooses for itself.
// Every walk of a chosen node inlines it, a callee's choices included where
// the callee is itself inlined.
// A function whose every call is chosen, whose address is not taken, and
// which no code still names is not written (inlineDrop).

#include <stdlib.h>
#include <string.h>

#include "diag.h"
#include "gen.h"
#include "opt.h"
#include "types.h"

int gInline = 1;
long gInlineLimit = 2048;

#define HINT_WORDS 64       // an inline function's body at most
#define SPEED_WORDS 24      // -O's callee at most
#define GROWTH_WORDS 256    // a caller's growth through those two at most
#define MARK_BUCKETS 1024

// Why a call is inlined, for -dump-ir and -opt-counts.
enum
{
    WHY_ONCE,
    WHY_SMALL,
    WHY_HINT,
    WHY_SPEED
};

static const char *const gWhyNames[] = { "once", "small", "hint", "speed" };

// A call chosen, with its node, its callee, the caller whose tree holds it.
typedef struct Mark
{
    Node *callP;
    FuncInfo *calleeP;
    FuncInfo *callerP;
    int why;
    struct Mark *hashNextP;
    struct Mark *nextP;
} Mark;

static Mark *gMarksPP[MARK_BUCKETS];
static Mark *gMarksP = NULL;        // every choice, in the order made
static Mark *gMarksTailP = NULL;
static int gAllowed = 1;

// A call site of the caller being chosen for.
typedef struct Site
{
    Node *callP;
    FuncInfo *calleeP;
    int chosen;
} Site;

static Site *gSitesP = NULL;
static int gSiteCount = 0;
static int gSiteCap = 0;
static FuncInfo *gCallerP = NULL;

// Returns the hash bucket of a call node.
static unsigned
markHash(const Node *callP)
{
    return (unsigned)( ((size_t)callP >> 4) % MARK_BUCKETS );
}

// Forgets every choice, before a program of several banks is generated
// again.
void
inlineReset(void)
{
FuncInfo *fnP;

    memset(gMarksPP, 0, sizeof(gMarksPP));
    gMarksP = NULL;
    gMarksTailP = NULL;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        fnP->inlineWords = -1;
        fnP->inlineDepth = 0;
        fnP->inlinedSites = 0;
        fnP->dropped = 0;
    }
}

// Turns inlining on or off.
// banks.c turns it off for a program whose inlined code does not fit its
// banks, and generates it again.
void
inlineAllow(int on)
{
    gAllowed = on;
}

// Returns nonzero when this compile's switches let a call be inlined.
int
inlineCan(void)
{
    return ( gInline && (gGenOpt != OPT_O0) );
}

// Returns nonzero while inlining is allowed.
int
inlineAllowed(void)
{
    return gAllowed;
}

// Returns nonzero when the last generation inlined any call.
int
inlineMade(void)
{
    return ( gMarksP != NULL );
}

// Returns nonzero when the call callP, of calleeP, is to be written as the
// callee's body.
int
inlineAt(Node *callP, FuncInfo *calleeP)
{
Mark *mP;

    for( mP = gMarksPP[markHash(callP)]; mP; mP = mP->hashNextP )
    {
        if( (mP->callP == callP) && (mP->calleeP == calleeP) )
        {
            return 1;
        }
    }
    return 0;
}

// Puts into *callerPP and *calleePP the caller and callee of the call chosen
// after afterP, or of the first when afterP is NULL.
// Returns that choice, to pass as the next afterP, or NULL when there are no
// more.
// Notes:
// - A callee's own choices come before those of the callers that inline it.
const struct Mark *
inlineNext(const struct Mark *afterP, FuncInfo **callerPP, FuncInfo **calleePP)
{
const Mark *mP;

    mP = ( afterP?afterP->nextP:gMarksP );
    if( mP )
    {
        *callerPP = mP->callerP;
        *calleePP = mP->calleeP;
    }
    return mP;
}

// Returns the words a list of instructions takes.
// Each instruction and data word not deleted counts, and an __asm line of
// one word.
int
inlineCodeWords(const Insn *codeP)
{
const Insn *iP;
int words;

    words = 0;
    for( iP = codeP; iP; iP = iP->nextP )
    {
        if( iP->deleted || iP->commentP || !iP->opP || (iP->raw == 2) )
        {
            continue;
        }
        words++;
    }
    return words;
}

// Returns nonzero when the tree below nP, nP's followers included, holds a
// body never inlined.
// That is an __asm statement, a call of the built-in __c1_caller(), which
// reads the function's return word, or a setjmp, whose flow edges and
// return address are its function's.
static int
treeHasAsm(Node *nP)
{
    for( ; nP; nP = nP->nextP )
    {
        if( (nP->kind == N_ASM) || ((nP->kind == N_CALL) && (progIsCaller(nP) || progIsSetjmp(nP))) )
        {
            return 1;
        }
        if( treeHasAsm(nP->aP) || treeHasAsm(nP->bP) || treeHasAsm(nP->cP) || treeHasAsm(nP->dP) )
        {
            return 1;
        }
    }
    return 0;
}

// Returns the words fnP's body takes, from its final code.
// That is the words from its entry on, less the entry's dac and the last
// return's jmp i, which an inlined body does not have, plus the words of its
// jump tables and floating constants, which go with it.
static int
bodyWords(FuncInfo *fnP)
{
const Insn *iP;
const TextLine *lP;
size_t len;
int words;

    for( iP = fnP->codeP; iP; iP = iP->nextP )
    {
        if( !iP->deleted && iP->labelP && !iP->opP && (strcmp(iP->labelP, fnP->labelP) == 0) )
        {
            break;
        }
    }
    words = inlineCodeWords(iP) - 2;
    for( lP = fnP->tablesP; lP; lP = lP->nextP )
    {
        len = strlen(lP->textP);
        if( (len > 0) && (lP->textP[len - 1] != ',') )
        {
            words++;
        }
    }
    return ( (words > 0)?words:0 );
}

// Records, once fnP's passes are done, its body's words for its callers'
// choices, and its choices' counts.
void
inlineSized(FuncInfo *fnP)
{
static const int rules[] = { OPT_INLINE_ONCE, OPT_INLINE_SMALL, OPT_INLINE_HINT, OPT_INLINE_SPEED };
long counts[4];
Mark *mP;
int k;

    // An __asm statement's code belongs to its function.
    // Its lines can name its frame words or jump to its return, and two
    // bodies of it in one caller would define its labels twice.
    fnP->inlineWords = treeHasAsm(fnP->defP->aP)?-1:bodyWords(fnP);
    memset(counts, 0, sizeof(counts));
    for( mP = gMarksP; mP; mP = mP->nextP )
    {
        if( mP->callerP == fnP )
        {
            counts[mP->why]++;
        }
    }
    for( k = 0; k < 4; k++ )
    {
        optCountsSet(fnP->labelP, rules[k], counts[k]);
    }
}

// Returns nonzero when calleeP can be inlined into callerP at all.
static int
mayInline(FuncInfo *callerP, FuncInfo *calleeP)
{
    if( !calleeP || !calleeP->defP || calleeP->runtimeFileP || calleeP->recursive || (calleeP == callerP) )
    {
        return 0;
    }
    if( calleeP->defP->typeP->isVariadic || (calleeP->inlineWords < 0) || (calleeP->atBreak != callerP->atBreak) )
    {
        return 0;
    }
    if( (calleeP == gProgram.mainP) || progIsHandler(calleeP) || (calleeP == gProgram.closeP)
        || progIsHandler(calleeP->twinP) )
    {
        return 0;
    }
    if( calleeP->ovlP || calleeP->copied || callerP->ovlP || callerP->copied || bankPinned(calleeP) )
    {
        return 0;
    }
    return 1;
}

// Adds a call of the tree to the caller's sites, in the order written.
static void
addSite(Node *callP)
{
FuncInfo *calleeP;

    if( progIsBuiltinCall(callP) || progIsPtrCall(callP) )
    {
        return;
    }
    calleeP = progCalleeAt(callP, gCallerP);
    if( !mayInline(gCallerP, calleeP) )
    {
        return;
    }
    if( gSiteCount >= gSiteCap )
    {
        gSiteCap = (gSiteCap * 2) + 32;
        gSitesP = realloc(gSitesP, (size_t)gSiteCap * sizeof(Site));
        if( !gSitesP )
        {
            diagFatal("out of memory");
        }
    }
    gSitesP[gSiteCount].callP = callP;
    gSitesP[gSiteCount].calleeP = calleeP;
    gSitesP[gSiteCount].chosen = 0;
    gSiteCount++;
}

// Adds every call in the tree below nP, nP's followers included, arguments
// before the call, near enough the order genCall writes them.
static void
findSites(Node *nP)
{
    for( ; nP; nP = nP->nextP )
    {
        findSites(nP->aP);
        findSites(nP->bP);
        findSites(nP->cP);
        findSites(nP->dP);
        if( nP->kind == N_CALL )
        {
            addSite(nP);
        }
    }
}

// Returns the words a call of calleeP stores and jumps with, which an
// inlined body can save.
// They are the jsp and each argument's store, a struct's copy aside, which
// the body's words need as much.
static int
callWords(FuncInfo *calleeP)
{
Param *pP;
int words;

    words = 1;
    for( pP = calleeP->defP->typeP->paramsP; pP; pP = pP->nextP )
    {
        if( !typeIsStructOrUnion(pP->typeP) )
        {
            words += layoutWords(pP->typeP);
        }
    }
    return words;
}

// Returns nonzero when the site's callee, inlined with the bodies its code
// nests, would take its caller past INLINE_DEPTH_MAX.
static int
tooDeep(const Site *sP)
{
    return ( (sP->calleeP->inlineDepth + 1) > INLINE_DEPTH_MAX );
}

// Chooses the site, recording why, and raises the caller's depth to hold
// the callee's body.
static void
choose(Site *sP, int why)
{
Mark *mP;
unsigned h;

    sP->chosen = 1;
    if( (sP->calleeP->inlineDepth + 1) > gCallerP->inlineDepth )
    {
        gCallerP->inlineDepth = sP->calleeP->inlineDepth + 1;
    }
    mP = treeAlloc(sizeof(Mark));
    mP->callP = sP->callP;
    mP->calleeP = sP->calleeP;
    mP->callerP = gCallerP;
    mP->why = why;
    h = markHash(sP->callP);
    mP->hashNextP = gMarksPP[h];
    gMarksPP[h] = mP;
    mP->nextP = NULL;
    if( gMarksTailP )
    {
        gMarksTailP->nextP = mP;
    }
    else
    {
        gMarksP = mP;
    }
    gMarksTailP = mP;
    sP->calleeP->inlinedSites++;
}

// Chooses which of callerP's calls to inline, before its passes, once its
// callees' passes are done.
// Returns nonzero when any is, so the caller is generated again.
int
inlineChoose(FuncInfo *callerP)
{
Site *sP;
long size;
long growth;
int body;
int chosen;
int i;

    if( !gInline || !gAllowed || (gGenOpt == OPT_O0) || !callerP->defP || !callerP->codeP )
    {
        return 0;
    }
    gCallerP = callerP;
    gSiteCount = 0;
    findSites(callerP->defP->aP);
    // The caller's words as first generated, before its passes, are more
    // than its final words, so the limit holds.
    size = inlineCodeWords(callerP->codeP);
    chosen = 0;
    // A function called from one place, its copy then not written.
    for( i = 0; i < gSiteCount; i++ )
    {
        sP = &gSitesP[i];
        body = sP->calleeP->inlineWords;
        if( (sP->calleeP->callSites == 1) && !sP->calleeP->addrTaken && ((size + body) <= gInlineLimit) && !tooDeep(sP) )
        {
            choose(sP, WHY_ONCE);
            size += body;
            chosen++;
        }
    }
    // A callee no bigger than its call.
    for( i = 0; i < gSiteCount; i++ )
    {
        sP = &gSitesP[i];
        body = sP->calleeP->inlineWords;
        if( !sP->chosen && (body <= callWords(sP->calleeP)) && ((size + body) <= gInlineLimit) && !tooDeep(sP) )
        {
            choose(sP, WHY_SMALL);
            size += body;
            chosen++;
        }
    }
    // The author's hint, and -O's small callees, within their growth.
    growth = 0;
    for( i = 0; i < gSiteCount; i++ )
    {
        sP = &gSitesP[i];
        body = sP->calleeP->inlineWords;
        if( sP->chosen || ((size + body) > gInlineLimit) || ((growth + body) > GROWTH_WORDS) || tooDeep(sP) )
        {
            continue;
        }
        if( sP->calleeP->defP->symP && sP->calleeP->defP->symP->isInline && (body <= HINT_WORDS) )
        {
            choose(sP, WHY_HINT);
        }
        else if( (gGenOpt == OPT_SPEED) && (body <= SPEED_WORDS) )
        {
            choose(sP, WHY_SPEED);
        }
        else
        {
            continue;
        }
        size += body;
        growth += body;
        chosen++;
    }
    gCallerP = NULL;
    return chosen;
}

// The names the code of the functions kept uses, gathered once a round of
// inlineDrop rather than walked again for every function dropped.
typedef struct Named
{
    const char *nameP;
    const FuncInfo *firstP;     // the first function found naming it
    int others;                 // another function also names it
} Named;

typedef struct NamedSet
{
    Named *namedP;              // open addressed by progTextHash
    unsigned cap;               // a power of two
    unsigned count;
    const Insn **rawPP;         // each __asm word of a function kept,
    const FuncInfo **rawFnPP;   // and its function
    int rawCount;
    int rawCap;
} NamedSet;

// Adds the name nameP, used by fnP's code.
static void
namedAdd(NamedSet *sP, const char *nameP, const FuncInfo *fnP)
{
Named *oldP;
unsigned oldCap;
unsigned mask;
unsigned i;
unsigned k;

    // The table is kept at most half full.
    // A grown table is filled again from the old entries.
    if( ((sP->count + 1) * 2) > sP->cap )
    {
        oldP = sP->namedP;
        oldCap = sP->cap;
        sP->cap = ( (sP->cap == 0)?256:(sP->cap * 2) );
        sP->namedP = calloc(sP->cap, sizeof(Named));
        if( !sP->namedP )
        {
            diagFatal("out of memory");
        }
        mask = sP->cap - 1;
        for( k = 0; k < oldCap; k++ )
        {
            if( oldP[k].nameP )
            {
                for( i = (progTextHash(oldP[k].nameP) & mask); sP->namedP[i].nameP; i = ((i + 1) & mask) )
                {
                }
                sP->namedP[i] = oldP[k];
            }
        }
        free(oldP);
    }
    mask = sP->cap - 1;
    for( i = (progTextHash(nameP) & mask); sP->namedP[i].nameP; i = ((i + 1) & mask) )
    {
        if( strcmp(sP->namedP[i].nameP, nameP) == 0 )
        {
            if( sP->namedP[i].firstP != fnP )
            {
                sP->namedP[i].others = 1;
            }
            return;
        }
    }
    sP->namedP[i].nameP = nameP;
    sP->namedP[i].firstP = fnP;
    sP->namedP[i].others = 0;
    sP->count++;
}

// Gathers what the code of every function kept names.
// That is each operand's base, and each __asm word, whose text names
// labels in no operand.
static void
namedGather(NamedSet *sP)
{
const FuncInfo *fnP;
const Insn *iP;

    if( sP->namedP )
    {
        memset(sP->namedP, 0, (size_t)sP->cap * sizeof(Named));
    }
    sP->count = 0;
    sP->rawCount = 0;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !fnP->reachable || !fnP->defP || fnP->dropped )
        {
            continue;
        }
        for( iP = fnP->codeP; iP; iP = iP->nextP )
        {
            if( iP->deleted )
            {
                continue;
            }
            if( iP->operandP && iP->operandP->baseP )
            {
                namedAdd(sP, iP->operandP->baseP, fnP);
            }
            if( iP->raw && iP->opP )
            {
                if( sP->rawCount >= sP->rawCap )
                {
                    sP->rawCap = (sP->rawCap * 2) + 16;
                    sP->rawPP = realloc(sP->rawPP, (size_t)sP->rawCap * sizeof(const Insn *));
                    sP->rawFnPP = realloc(sP->rawFnPP, (size_t)sP->rawCap * sizeof(const FuncInfo *));
                    if( !sP->rawPP || !sP->rawFnPP )
                    {
                        diagFatal("out of memory");
                    }
                }
                sP->rawPP[sP->rawCount] = iP;
                sP->rawFnPP[sP->rawCount] = fnP;
                sP->rawCount++;
            }
        }
    }
}

// Returns nonzero when another function's code names fnP's entry, as a
// call no choice took.
// The functions kept are those namedGather found.
static int
stillNamed(const NamedSet *sP, const FuncInfo *fnP)
{
const Named *nP;
unsigned mask;
unsigned i;
int k;

    if( sP->cap > 0 )
    {
        mask = sP->cap - 1;
        for( i = (progTextHash(fnP->labelP) & mask); (nP = &sP->namedP[i])->nameP; i = ((i + 1) & mask) )
        {
            if( strcmp(nP->nameP, fnP->labelP) == 0 )
            {
                if( nP->others || (nP->firstP != fnP) )
                {
                    return 1;
                }
                break;
            }
        }
    }
    for( k = 0; k < sP->rawCount; k++ )
    {
        if( (sP->rawFnPP[k] != fnP) && strstr(sP->rawPP[k]->opP, fnP->labelP) )
        {
            return 1;
        }
    }
    return 0;
}

// Returns nonzero when fnP is dropped unless written code still names it.
// Above -O0, unless -fno-drop-unnamed, a function the optimizer's removed
// branches left unnamed is not written, nor are the functions only it names.
// Notes:
// - A function the run-time calls is kept, such as main, the break handler,
//   the library's __c1_ entries and each that #pragma atstart names.
// - Also kept are a function a signal handler can reach, one at break level,
//   one with a twin, and one whose address is taken, which code could reach
//   unnamed.
// - A program with a function already placed in an overlay, or copied into
//   each, drops none this way.
static int
dropUnnamedSeed(const FuncInfo *fnP)
{
static int noOverlay = -1;
const FuncInfo *gP;

    if( (gGenOpt == OPT_O0) || !gGenDropUnnamed )
    {
        return 0;
    }
    if( noOverlay < 0 )
    {
        noOverlay = 1;
        for( gP = gProgram.funcsP; gP; gP = gP->nextP )
        {
            if( gP->ovlP || gP->copied )
            {
                noOverlay = 0;
            }
        }
    }
    if( !noOverlay )
    {
        return 0;
    }
    return ( fnP->reachable && fnP->defP && !fnP->addrTaken && !fnP->atBreak && !fnP->sigSet && !fnP->twinP
             && (fnP != gProgram.mainP) && !progIsHandler(fnP) && (fnP != gProgram.closeP)
             && (fnP != gProgram.dkfsP) && (fnP != gProgram.atexitP) && (fnP != gProgram.argsP)
             && (fnP != gProgram.clockP) && !progIsAtStart(fnP) );
}

// Marks as not written, once every function's passes are done, each
// function every call of which was inlined, whose address is not taken and
// which no code still names.
// Above -O0 it also marks each function no code still names
// (dropUnnamedSeed).
void
inlineDrop(void)
{
NamedSet named;
FuncInfo *fnP;
int changed;
int any;

    any = 0;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        fnP->dropped = ( fnP->reachable && fnP->defP && (fnP->inlinedSites > 0) && (fnP->inlinedSites >= fnP->callSites)
                         && !fnP->addrTaken && (fnP != gProgram.mainP) && !progIsHandler(fnP) && (fnP != gProgram.closeP)
                         && !progIsAtStart(fnP) );
        fnP->dropped |= dropUnnamedSeed(fnP);
        any |= fnP->dropped;
    }
    // A function still named keeps its code, and so do those it names.
    // What is kept is the same in any order, since keeping a function only
    // adds names, so a round tests every function against the names the
    // round began with, gathered once.
    memset(&named, 0, sizeof(named));
    changed = any;
    while( changed )
    {
        changed = 0;
        namedGather(&named);
        for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
        {
            if( fnP->dropped && stillNamed(&named, fnP) )
            {
                fnP->dropped = 0;
                changed = 1;
            }
        }
    }
    free(named.namedP);
    free(named.rawPP);
    free(named.rawFnPP);
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->dropped )
        {
            optCountsSet(fnP->labelP, OPT_INLINE_DROPPED, 1L);
        }
    }
}

// Writes -dump-ir's inlining lines.
// They are each call inlined, with its caller, its callee, its line and
// why, in the order chosen, then each function not written.
void
inlineDumpWrite(FILE *outP)
{
const Mark *mP;
const FuncInfo *fnP;

    for( mP = gMarksP; mP; mP = mP->nextP )
    {
        fprintf(outP, "inline %s: %s line %d %s\n", mP->callerP->labelP, mP->calleeP->labelP, mP->callP->loc.line, gWhyNames[mP->why]);
    }
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->dropped )
        {
            fprintf(outP, "inline dropped %s\n", fnP->labelP);
        }
    }
}
