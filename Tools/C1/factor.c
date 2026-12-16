// factor.c - c1's space rewrites on the finished code.
// They run once every function's passes, the frames' sharing, the IO
// parking and the jda entries are done, so no earlier rule meets the code
// they leave.
// Tail merging works within a function, at the default where it costs no
// time and under -Os where it costs one jmp.
// Then, under -Os, procedural abstraction makes a sequence repeated in a
// bank's functions one routine each copy calls.

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "emit.h"
#include "factor.h"
#include "gen.h"
#include "ir.h"
#include "opt.h"

int gFactorTailMerge = 1;
int gFactorTailSkipBefore = 0;
int gFactorAbstract = 1;
long gFactorSteps = 2000000;
int gFactorAcDead = 0;
int gFactorInLoops = 0;

// The list as the rewrites read it.

// A function's list, its instructions and labels in order, comments and
// deleted entries passed over.
// Each has the entry just before it in the list, of any kind, after which a
// label is put to stand before it.
typedef struct Ents
{
    Insn **entsPP;
    Insn **beforePP;
    int count;
} Ents;

// A label of the function and the first label of the run of labels it is
// in.
// Two labels with nothing between them name one place.
typedef struct LabelName
{
    const char *nameP;
    const char *canonP;
} LabelName;

// The place a path's code goes after its tail.
// It is an unconditional jump's mnemonic and operand, a jump to a label
// named by its run's first label.
// A fall-through into labels is "jmp" to the first of them.
typedef struct End
{
    int last;                   // the last instruction of its tail
    int term;                   // its jump, -1 for a fall-through
    int labeledTerm;            // a label stands between last and term, so
                                // it may keep its tail, never give it up
    const char *opP;
    const char *argP;
} End;

// Returns nonzero for a label entry.
static int
isLab(const Insn *iP)
{
    return ( !iP->opP && !iP->commentP );
}

// Returns nonzero for an unconditional transfer, as emit.c's isJump.
static int
isUncond(const Insn *iP)
{
    return ( iP->opP && !iP->raw && ((strcmp(iP->opP, "jmp") == 0) || (strcmp(iP->opP, "jmp i") == 0)) );
}

// Returns nonzero for an instruction a tail may hold, one machine word that
// is not an __asm line, a KEEP volatile access, an overlay call or an
// unconditional jump, since the tail's end is separate.
static int
matchable(const Insn *iP)
{
    return ( iP->opP && !iP->raw && !(iP->flags & INSN_KEEP) && (iP->opP[0] != '%') && !isUncond(iP)
             && (!iP->infoP || (iP->infoP->words == 1)) );
}

// Returns nonzero when two texts, either of which may be NULL, are the same.
static int
sameText(const char *aP, const char *bP)
{
    if( !aP || !bP )
    {
        return ( aP == bP );
    }
    return ( strcmp(aP, bP) == 0 );
}

// Returns nonzero for two instructions that do the same, with the same
// text, the same skip and the same flags.
static int
sameInsn(const Insn *aP, const Insn *bP)
{
    return ( (strcmp(aP->opP, bP->opP) == 0) && sameText(aP->argP, bP->argP) && (aP->isSkip == bP->isSkip) && (aP->flags == bP->flags) );
}

// The local labels (F<n>L<k>) a text names, added to a sorted list's
// unsorted end.
typedef struct Names
{
    const char **namesPP;
    int count;
    int cap;
} Names;

// Adds a copy of the len characters at startP to the list.
static void
namesAdd(Names *nP, const char *startP, size_t len)
{
char *nameP;

    if( nP->count >= nP->cap )
    {
        nP->cap = (nP->cap * 2) + 64;
        nP->namesPP = realloc(nP->namesPP, ((size_t)nP->cap * sizeof(const char *)));
        if( !nP->namesPP )
        {
            diagFatal("out of memory");
        }
    }
    nameP = treeAlloc(len + 1);
    memcpy(nameP, startP, len);
    nameP[len] = '\0';
    nP->namesPP[nP->count++] = nameP;
}

// Adds the local labels textP names to the list.
static void
namesFromText(Names *nP, const char *textP)
{
const char *pP;
const char *startP;

    for( pP = textP; pP && *pP; )
    {
        if( (*pP == 'F') && ((pP == textP) || !(isalnum((unsigned char)pP[-1]) || (pP[-1] == '_'))) )
        {
            startP = pP;
            pP++;
            while( isdigit((unsigned char)*pP) )
            {
                pP++;
            }
            if( (pP > (startP + 1)) && (*pP == 'L') && isdigit((unsigned char)pP[1]) )
            {
                pP++;
                while( isdigit((unsigned char)*pP) )
                {
                    pP++;
                }
                if( !isalnum((unsigned char)*pP) && (*pP != '_') )
                {
                    namesAdd(nP, startP, (size_t)(pP - startP));
                }
            }
            continue;
        }
        pP++;
    }
}

// Orders two names, for qsort and bsearch.
static int
byText(const void *aP, const void *bP)
{
    return strcmp(*(const char *const *)aP, *(const char *const *)bP);
}

// Builds the sorted list of the local labels that a live instruction, jump
// table or table line of fnP names.
// The rewrites pass over a label none names, as no jump goes there.
static void
namedBuild(Names *nP, const FuncInfo *fnP)
{
const Insn *iP;
const TextLine *lP;
int k;

    nP->namesPP = NULL;
    nP->count = 0;
    nP->cap = 0;
    for( iP = fnP->codeP; iP; iP = iP->nextP )
    {
        if( iP->deleted )
        {
            continue;
        }
        if( iP->raw )
        {
            namesFromText(nP, iP->opP);
            continue;
        }
        if( iP->opP && iP->argP )
        {
            namesFromText(nP, iP->argP);
        }
        for( k = 0; k < iP->targetCount; k++ )
        {
            namesFromText(nP, iP->targetsPP[k]);
        }
    }
    for( lP = fnP->tablesP; lP; lP = lP->nextP )
    {
        namesFromText(nP, lP->textP);
    }
    qsort(nP->namesPP, (size_t)nP->count, sizeof(const char *), byText);
}

// Returns nonzero when a label entry is a place, not a local label nothing
// names.
static int
namedLabel(const Names *nP, const Insn *iP)
{
const char *p;

    p = iP->labelP;
    if( (p[0] != 'F') || !isdigit((unsigned char)p[1]) )
    {
        return 1;
    }
    for( p++; isdigit((unsigned char)*p); p++ )
    {
    }
    if( (*p != 'L') || !isdigit((unsigned char)p[1]) )
    {
        return 1;
    }
    for( p++; isdigit((unsigned char)*p); p++ )
    {
    }
    if( *p != '\0' )
    {
        return 1;
    }
    p = iP->labelP;
    return ( bsearch(&p, nP->namesPP, (size_t)nP->count, sizeof(const char *), byText) != NULL );
}

// Builds fnP's list, passing over comments, deleted entries and local
// labels nothing names.
static void
entsBuild(Ents *eP, FuncInfo *fnP)
{
Names named;
Insn *iP;
Insn *prevP;
int count;

    namedBuild(&named, fnP);
    count = 0;
    for( iP = fnP->codeP; iP; iP = iP->nextP )
    {
        count++;
    }
    eP->entsPP = malloc((size_t)(count + 1) * sizeof(Insn *));
    eP->beforePP = malloc((size_t)(count + 1) * sizeof(Insn *));
    if( !eP->entsPP || !eP->beforePP )
    {
        diagFatal("out of memory");
    }
    eP->count = 0;
    prevP = NULL;
    for( iP = fnP->codeP; iP; iP = iP->nextP )
    {
        if( !iP->deleted && !iP->commentP && (iP->opP || namedLabel(&named, iP)) )
        {
            eP->entsPP[eP->count] = iP;
            eP->beforePP[eP->count] = prevP;
            eP->count++;
        }
        prevP = iP;
    }
    free(named.namesPP);
}

// Frees a list's arrays.
static void
entsFree(Ents *eP)
{
    free(eP->entsPP);
    free(eP->beforePP);
}

// Returns the index of the instruction before index i, labels passed over,
// or -1 for none.
static int
prevInsn(const Ents *eP, int i)
{
    for( i--; (i >= 0) && isLab(eP->entsPP[i]); i-- )
    {
    }
    return i;
}

// Returns the index of the instruction after index i, labels passed over,
// or the list's count for none.
static int
nextInsn(const Ents *eP, int i)
{
    for( i++; (i < eP->count) && isLab(eP->entsPP[i]); i++ )
    {
    }
    return i;
}

// Orders two labels by name, for qsort and bsearch.
static int
byName(const void *aP, const void *bP)
{
    return strcmp(((const LabelName *)aP)->nameP, ((const LabelName *)bP)->nameP);
}

// Returns the function's labels, sorted by name, each with its run's first.
static LabelName *
labelsBuild(const Ents *eP, int *countP)
{
LabelName *namesP;
const char *canonP;
int count;
int i;

    namesP = malloc((size_t)(eP->count + 1) * sizeof(LabelName));
    if( !namesP )
    {
        diagFatal("out of memory");
    }
    count = 0;
    canonP = NULL;
    for( i = 0; i < eP->count; i++ )
    {
        if( !isLab(eP->entsPP[i]) )
        {
            canonP = NULL;
            continue;
        }
        if( !canonP )
        {
            canonP = eP->entsPP[i]->labelP;
        }
        namesP[count].nameP = eP->entsPP[i]->labelP;
        namesP[count].canonP = canonP;
        count++;
    }
    qsort(namesP, (size_t)count, sizeof(LabelName), byName);
    *countP = count;
    return namesP;
}

// Returns the first label of nameP's run, or NULL when nameP is not one of
// the function's labels.
static const char *
canonOf(const LabelName *namesP, int count, const char *nameP)
{
LabelName key;
const LabelName *hitP;

    key.nameP = nameP;
    hitP = bsearch(&key, namesP, (size_t)count, sizeof(LabelName), byName);
    return ( hitP?hitP->canonP:NULL );
}

// Orders two ends by the place they go, then by where they are, for qsort.
static int
byPlace(const void *aP, const void *bP)
{
const End *xP;
const End *yP;
int c;

    xP = aP;
    yP = bP;
    c = strcmp(xP->opP, yP->opP);
    if( c == 0 )
    {
        c = strcmp(xP->argP?xP->argP:"", yP->argP?yP->argP:"");
    }
    if( c == 0 )
    {
        c = ( (xP->last < yP->last)?-1:((xP->last > yP->last)?1:0) );
    }
    return c;
}

// Returns every path end of the list whose tail may be merged, sorted so
// the ends that go to one place are together.
// Notes:
// - The ends are each unconditional jump not after a skip, and each
//   instruction that falls into a label.
// - An end whose last instruction skips is left out, as it would skip what
//   follows it, which is not the same place in two copies.
static End *
endsBuild(const Ents *eP, const LabelName *namesP, int names, int *countP)
{
End *endsP;
Insn *iP;
const char *canonP;
int count;
int p;
int i;

    endsP = malloc((size_t)(eP->count + 1) * sizeof(End));
    if( !endsP )
    {
        diagFatal("out of memory");
    }
    count = 0;
    for( i = 0; i < eP->count; i++ )
    {
        iP = eP->entsPP[i];
        if( !iP->opP || iP->raw )
        {
            continue;
        }
        if( isUncond(iP) )
        {
            p = prevInsn(eP, i);
            if( (iP->flags & INSN_KEEP) || (p < 0) || !matchable(eP->entsPP[p]) || eP->entsPP[p]->isSkip )
            {
                continue;
            }
            endsP[count].last = p;
            endsP[count].term = i;
            endsP[count].labeledTerm = ( p != (i - 1) );
            endsP[count].opP = iP->opP;
            endsP[count].argP = iP->argP;
            canonP = ( (strcmp(iP->opP, "jmp") == 0) && iP->argP )?canonOf(namesP, names, iP->argP):NULL;
            if( canonP )
            {
                endsP[count].argP = canonP;
            }
            count++;
            continue;
        }
        if( ((i + 1) < eP->count) && isLab(eP->entsPP[i + 1]) && matchable(iP) && !iP->isSkip )
        {
            endsP[count].last = i;
            endsP[count].term = -1;
            endsP[count].labeledTerm = 0;
            endsP[count].opP = "jmp";
            endsP[count].argP = canonOf(namesP, names, eP->entsPP[i + 1]->labelP);
            count++;
        }
    }
    qsort(endsP, (size_t)count, sizeof(End), byPlace);
    *countP = count;
    return endsP;
}

// Returns nonzero when two ends go to one place.
static int
samePlace(const End *aP, const End *bP)
{
    return ( (strcmp(aP->opP, bP->opP) == 0) && sameText(aP->argP, bP->argP) );
}

// Returns the tail bP may give up to kP, the number of instructions that
// are the same before their jumps or kP's fall-through.
// *kStartP and *bStartP receive where each copy starts.
static int
tailLength(const Ents *eP, const End *kP, const End *bP, int *kStartP, int *bStartP)
{
int a;
int b;
int n;
int sa;
int sb;
int p;
int kEnd;
int bEnd;

    // A label inside bP's copy ends it there, since a jump to it would lose
    // its code, and so does a label before its jump.
    // kP's copy may hold labels, which stay.
    // bP's copy starts neither at a call's data word nor just after a skip,
    // which would skip the jmp put there instead.
    if( (bP->term < 0) || bP->labeledTerm )
    {
        return 0;
    }
    a = kP->last;
    b = bP->last;
    n = 0;
    sa = -1;
    sb = -1;
    while( (a >= 0) && (b >= 0) && (a != b) )
    {
        if( !matchable(eP->entsPP[a]) || !matchable(eP->entsPP[b]) || !sameInsn(eP->entsPP[a], eP->entsPP[b]) )
        {
            break;
        }
        n++;
        sa = a;
        sb = b;
        if( (b > 0) && isLab(eP->entsPP[b - 1]) )
        {
            break;
        }
        a = prevInsn(eP, a);
        b = b - 1;
    }
    // Trim the copy's start to no data word first, no skip just before.
    while( n > 0 )
    {
        p = prevInsn(eP, sb);
        if( (eP->entsPP[sb]->opP[0] == '\0') || ((p >= 0) && eP->entsPP[p]->isSkip && !gFactorTailSkipBefore) )
        {
            n--;
            sb = nextInsn(eP, sb);
            sa = nextInsn(eP, sa);
            continue;
        }
        break;
    }
    if( n == 0 )
    {
        return 0;
    }
    // The two copies may not overlap.
    kEnd = ( (kP->term >= 0)?kP->term:kP->last );
    bEnd = bP->term;
    if( !((kEnd < sb) || (bEnd < sa)) )
    {
        return 0;
    }
    *kStartP = sa;
    *bStartP = sb;
    return n;
}

// Returns a new label of fnP, put in the list just after afterP.
static const char *
labelBefore(FuncInfo *fnP, Insn *afterP)
{
Insn *lP;
char *nameP;

    fnP->labelCount++;
    nameP = treeAlloc(32);
    snprintf(nameP, 32, "F%dL%d", fnP->number, fnP->labelCount);
    lP = treeAlloc(sizeof(Insn));
    lP->labelP = nameP;
    lP->nextP = afterP->nextP;
    afterP->nextP = lP;
    return nameP;
}

// Returns the live words of a list.
static int
listWords(const Insn *iP)
{
int words;

    words = 0;
    for( ; iP; iP = iP->nextP )
    {
        if( !iP->deleted && iP->opP && !iP->commentP )
        {
            if( iP->raw )
            {
                words += ( (iP->raw == 1)?1:0 );
            }
            else
            {
                words += ( iP->infoP?iP->infoP->words:1 );
            }
        }
    }
    return words;
}

// Tail merging.

// Runs one round of tail merging, on the group of ends going to one place
// whose merge saves the most words.
// Each end's tail is given up to the keeper's copy and replaced by a jmp
// to where that copy starts.
// Returns the copies merged.
static int
tailRound(FuncInfo *fnP)
{
Ents ents;
LabelName *namesP;
End *endsP;
const char **labelAtPP;
const char *labelP;
int names;
int ends;
int bestFrom;
int bestTo;
int bestKeep;
int bestSaved;
int from;
int to;
int k;
int b;
int saved;
int ka;
int kb;
int merged;

    entsBuild(&ents, fnP);
    namesP = labelsBuild(&ents, &names);
    endsP = endsBuild(&ents, namesP, names, &ends);
    bestSaved = 0;
    bestFrom = -1;
    bestTo = -1;
    bestKeep = -1;
    // A fall-through keeper costs nothing, as the jmp takes the place of the
    // end's jump.
    // A jump keeper costs a jmp on each path that jumps to it, so only -Os
    // has one.
    for( from = 0; from < ends; from = to )
    {
        for( to = from + 1; (to < ends) && samePlace(&endsP[from], &endsP[to]); to++ )
        {
        }
        if( (to - from) < 2 )
        {
            continue;
        }
        for( k = from; k < to; k++ )
        {
            if( (endsP[k].term >= 0) && (gGenOpt != OPT_SPACE) )
            {
                continue;
            }
            saved = 0;
            for( b = from; b < to; b++ )
            {
                if( b != k )
                {
                    saved += tailLength(&ents, &endsP[k], &endsP[b], &ka, &kb);
                }
            }
            // A fall-through keeper is first among equals, as it costs no
            // time.
            if( (saved > bestSaved) || ((saved == bestSaved) && (saved > 0) && (endsP[k].term < 0) && (endsP[bestKeep].term >= 0)) )
            {
                bestSaved = saved;
                bestFrom = from;
                bestTo = to;
                bestKeep = k;
            }
        }
    }
    merged = 0;
    if( bestSaved > 0 )
    {
        // The keeper's labels are put now, one at each place a copy
        // starts.
        // The indices still name the same entries, as a label put in the
        // list is not in ents.
        labelAtPP = calloc((size_t)(ents.count + 1), sizeof(const char *));
        if( !labelAtPP )
        {
            diagFatal("out of memory");
        }
        irUseTables(fnP->irTablesP);
        for( b = bestFrom; b < bestTo; b++ )
        {
            if( (b == bestKeep) || (tailLength(&ents, &endsP[bestKeep], &endsP[b], &ka, &kb) == 0) )
            {
                continue;
            }
            if( (ka > 0) && isLab(ents.entsPP[ka - 1]) )
            {
                labelP = ents.entsPP[ka - 1]->labelP;
            }
            else
            {
                if( !labelAtPP[ka] )
                {
                    labelAtPP[ka] = labelBefore(fnP, ents.beforePP[ka]);
                }
                labelP = labelAtPP[ka];
            }
            for( k = kb; k <= endsP[b].term; k++ )
            {
                if( ents.entsPP[k]->opP )
                {
                    ents.entsPP[k]->deleted = 1;
                }
            }
            emitInsertAfter(ents.entsPP[endsP[b].term], "jmp", labelP);
            merged++;
        }
        free(labelAtPP);
    }
    free(endsP);
    free(namesP);
    entsFree(&ents);
    return merged;
}

// Merges tails in fnP's finished code.
// Counts what it merged and the words the function lost.
void
factorTailMerge(FuncInfo *fnP)
{
int before;
int merged;
int pass;
int r;

    // Rounds run until none merges, then the jump rules, which may thread a
    // jmp to a jmp or delete a jmp to the next word.
    // A jump so threaded may leave a label nothing names, which blocked a
    // merge, so the rounds run again until a pass merges nothing.
    if( (gGenOpt == OPT_O0) || !gFactorTailMerge || !fnP->codeP )
    {
        return;
    }
    before = listWords(fnP->codeP);
    merged = 0;
    do
    {
        pass = 0;
        do
        {
            r = tailRound(fnP);
            pass += r;
        } while( r > 0 );
        if( pass > 0 )
        {
            emitJumpRules(fnP->codeP);
        }
        merged += pass;
    } while( pass > 0 );
    optCountsSet(fnP->labelP, OPT_TAIL_MERGED, merged);
    optCountsSet(fnP->labelP, OPT_TAIL_WORDS, (before - listWords(fnP->codeP)));
}

// Procedural abstraction.

#define FACTOR_MIN 3                // the shortest sequence searched
#define FACTOR_MAX 32               // and the longest
#define FACTOR_ROUNDS 8             // rounds at most in a bank, each on the
                                    // code the last left

// One entry of a bank's sequence, its functions' code one after another.
// It is an instruction a routine may hold, numbered by its text, or a
// separator, numbered below 0 and unlike any other.
// A separator stands for all else that ends a copy, a label something names,
// an instruction no routine may hold or a function's end.
typedef struct Tok
{
    Insn *iP;                   // NULL for a function's end
    FuncInfo *fnP;
    int id;
    int startOk;                // the word before it never skips, so a
                                // copy may start here, since a skip before
                                // the call would skip the whole copy
} Tok;

typedef struct Seq
{
    Tok *toksP;
    int count;
    int cap;
} Seq;

// The texts' numbers, from 1, in an open table of "op, arg, skip, flags".
typedef struct Intern
{
    char **keysPP;
    int *idsP;
    int size;
    int count;
} Intern;

// A sequence repeated, with its length, where its copies start, whether
// its routine is entered by jda, and the words a routine saves.
typedef struct Cand
{
    int len;
    int jda;
    int saved;
    int *startsP;
    int count;
} Cand;

typedef struct Cands
{
    Cand *candsP;
    int count;
    int cap;
} Cands;

// A window of the sequence, by its text's hash.
typedef struct Win
{
    unsigned long hash;
    int pos;
} Win;

static int gFactorCount;            // routines made, numbering their labels
static long gStepsUsed;             // windows looked at

// Returns nonzero for a function procedural abstraction may take copies
// from and put a routine in, generated C in the root of its bank.
// A break-level copy is refused, as one return word would serve two levels.
static int
abstractFunc(const FuncInfo *fnP)
{
    return ( fnP->reachable && fnP->defP && !fnP->dropped && fnP->codeP && !fnP->atBreak && !fnP->ovlP && !fnP->copied );
}

// Returns nonzero for an instruction a routine may hold.
// Notes:
// - It is one machine word that neither jumps nor calls nor is a call's
//   data word, an __asm line, a KEEP volatile access or a factored word.
// - No operand names am1's location ".", which would move with it.
static int
abstractable(const Insn *iP)
{
const OpInfo *oP;

    oP = iP->infoP;
    if( !iP->opP || iP->commentP || iP->raw || !oP || (iP->opP[0] == '\0') || (iP->opP[0] == '%') )
    {
        return 0;
    }
    if( (iP->flags & (INSN_KEEP | INSN_FACTORED)) || (oP->words != 1) || (oP->flags & (OPF_JUMP | OPF_CALL)) )
    {
        return 0;
    }
    if( (oP->role == ROLE_TARGET) || (oP->role == ROLE_DATA) || (oP->role == ROLE_OVCALL) )
    {
        return 0;
    }
    return !( iP->argP && strchr(iP->argP, '.') );
}

// Returns the FNV-1a hash of a text.
static unsigned long
textHash(const char *pP)
{
unsigned long h;

    h = 2166136261UL;
    for( ; *pP; pP++ )
    {
        h = ( (h ^ (unsigned char)*pP) * 16777619UL );
    }
    return h;
}

// Puts keyP in the table with number id, in the first free slot from its
// hash.
static void
internPut(Intern *tP, char *keyP, int id)
{
unsigned long k;

    k = ( textHash(keyP) & (unsigned long)(tP->size - 1) );
    while( tP->keysPP[k] )
    {
        k = ( (k + 1) & (unsigned long)(tP->size - 1) );
    }
    tP->keysPP[k] = keyP;
    tP->idsP[k] = id;
}

// Returns the number of an instruction's text.
// Two instructions with one number are the same instruction.
static int
internId(Intern *tP, const Insn *iP)
{
char **oldKeysPP;
int *oldIdsP;
char *keyP;
size_t len;
unsigned long k;
int oldSize;
int i;

    if( (tP->count * 2) >= tP->size )
    {
        oldKeysPP = tP->keysPP;
        oldIdsP = tP->idsP;
        oldSize = tP->size;
        tP->size = ( (oldSize > 0)?(oldSize * 2):1024 );
        tP->keysPP = calloc((size_t)tP->size, sizeof(char *));
        tP->idsP = calloc((size_t)tP->size, sizeof(int));
        if( !tP->keysPP || !tP->idsP )
        {
            diagFatal("out of memory");
        }
        for( i = 0; i < oldSize; i++ )
        {
            if( oldKeysPP[i] )
            {
                internPut(tP, oldKeysPP[i], oldIdsP[i]);
            }
        }
        free(oldKeysPP);
        free(oldIdsP);
    }
    len = strlen(iP->opP) + ( iP->argP?strlen(iP->argP):0 ) + 32;
    keyP = malloc(len);
    if( !keyP )
    {
        diagFatal("out of memory");
    }
    snprintf(keyP, len, "%s\t%s\t%d\t%d", iP->opP, iP->argP?iP->argP:"", iP->isSkip, iP->flags);
    k = ( textHash(keyP) & (unsigned long)(tP->size - 1) );
    while( tP->keysPP[k] )
    {
        if( strcmp(tP->keysPP[k], keyP) == 0 )
        {
            free(keyP);
            return tP->idsP[k];
        }
        k = ( (k + 1) & (unsigned long)(tP->size - 1) );
    }
    tP->count++;
    tP->keysPP[k] = keyP;
    tP->idsP[k] = tP->count;
    return tP->count;
}

// Frees the table and its keys.
static void
internFree(Intern *tP)
{
int i;

    for( i = 0; i < tP->size; i++ )
    {
        free(tP->keysPP[i]);
    }
    free(tP->keysPP);
    free(tP->idsP);
}

// Adds an entry to the sequence, numbered id, or a separator when id is 0.
static void
seqAdd(Seq *sP, Insn *iP, FuncInfo *fnP, int id, int startOk)
{
    if( sP->count >= sP->cap )
    {
        sP->cap = (sP->cap * 2) + 1024;
        sP->toksP = realloc(sP->toksP, ((size_t)sP->cap * sizeof(Tok)));
        if( !sP->toksP )
        {
            diagFatal("out of memory");
        }
    }
    sP->toksP[sP->count].iP = iP;
    sP->toksP[sP->count].fnP = fnP;
    sP->toksP[sP->count].id = ( (id > 0)?id:(-1 - sP->count) );
    sP->toksP[sP->count].startOk = startOk;
    sP->count++;
}

// A label's place among a function's entries, for the loops' search.
typedef struct LabelPos
{
    const char *nameP;
    int pos;
} LabelPos;

// Orders two label places by name, for qsort and bsearch.
static int
byLabelName(const void *aP, const void *bP)
{
    return strcmp(((const LabelPos *)aP)->nameP, ((const LabelPos *)bP)->nameP);
}

// Returns a calloc'd flag for each of fnP's labels and instructions, set
// when the entry lies inside a loop.
// The flags keep a routine's call out of a loop's turns.
static char *
loopMarks(const FuncInfo *fnP)
{
LabelPos *labelsP;
LabelPos key;
LabelPos *foundP;
Names names;
const Insn *iP;
char *marksP;
int *depthP;
int labels;
int count;
int depth;
int k;
int n;

    count = 0;
    labels = 0;
    for( iP = fnP->codeP; iP; iP = iP->nextP )
    {
        if( !iP->deleted && !iP->commentP )
        {
            count++;
            if( !iP->opP )
            {
                labels++;
            }
        }
    }
    labelsP = malloc(((size_t)labels + 1) * sizeof(LabelPos));
    depthP = calloc((size_t)count + 2, sizeof(int));
    marksP = calloc((size_t)count + 1, 1);
    if( !labelsP || !depthP || !marksP )
    {
        diagFatal("out of memory");
    }
    labels = 0;
    k = 0;
    for( iP = fnP->codeP; iP; iP = iP->nextP )
    {
        if( iP->deleted || iP->commentP )
        {
            continue;
        }
        if( !iP->opP )
        {
            labelsP[labels].nameP = iP->labelP;
            labelsP[labels].pos = k;
            labels++;
        }
        k++;
    }
    qsort(labelsP, (size_t)labels, sizeof(LabelPos), byLabelName);
    // An entry naming a local label at or before it jumps back, and every
    // entry from that label to it is marked.
    // Each cycle of the code holds such a jump, and their spans cover it.
    // An entry between them that no turn runs, such as an arm that leaves
    // the loop, is marked too, which only refuses a copy.
    // A jump table's lines name its cases, which follow their dispatch.
    // A call from a loop to a function whose copy was factored is not seen.
    names.namesPP = NULL;
    names.cap = 0;
    k = 0;
    for( iP = fnP->codeP; iP; iP = iP->nextP )
    {
        if( iP->deleted || iP->commentP )
        {
            continue;
        }
        names.count = 0;
        if( iP->raw )
        {
            namesFromText(&names, iP->opP);
        }
        else if( iP->opP && iP->argP )
        {
            namesFromText(&names, iP->argP);
        }
        for( n = 0; n < iP->targetCount; n++ )
        {
            namesFromText(&names, iP->targetsPP[n]);
        }
        for( n = 0; n < names.count; n++ )
        {
            key.nameP = names.namesPP[n];
            foundP = bsearch(&key, labelsP, (size_t)labels, sizeof(LabelPos), byLabelName);
            if( foundP && (foundP->pos <= k) )
            {
                depthP[foundP->pos]++;
                depthP[k + 1]--;
            }
        }
        k++;
    }
    depth = 0;
    for( k = 0; k < count; k++ )
    {
        depth += depthP[k];
        marksP[k] = ( depth > 0 );
    }
    free(names.namesPP);
    free(depthP);
    free(labelsP);
    return marksP;
}

// Builds the sequence of bank b's functions.
// An instruction inside a loop ends a copy as a separator does, unless the
// control lets it in.
static void
seqBuild(Seq *sP, Intern *tP, int b)
{
Names named;
FuncInfo *fnP;
Insn *iP;
char *inLoopP;
int prevSkip;
int k;

    sP->count = 0;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !abstractFunc(fnP) || (fnP->bank != b) )
        {
            continue;
        }
        namedBuild(&named, fnP);
        inLoopP = loopMarks(fnP);
        prevSkip = 0;
        k = -1;
        for( iP = fnP->codeP; iP; iP = iP->nextP )
        {
            if( iP->deleted || iP->commentP )
            {
                continue;
            }
            k++;
            if( !iP->opP )
            {
                if( namedLabel(&named, iP) )
                {
                    seqAdd(sP, iP, fnP, 0, 0);
                }
                continue;
            }
            if( abstractable(iP) && (gFactorInLoops || !inLoopP[k]) )
            {
                seqAdd(sP, iP, fnP, internId(tP, iP), !prevSkip);
            }
            else
            {
                seqAdd(sP, iP, fnP, 0, 0);
            }
            // An __asm word may skip, so what follows it never starts a
            // copy.
            prevSkip = ( iP->isSkip || iP->raw );
        }
        seqAdd(sP, NULL, fnP, 0, 0);
        free(named.namesPP);
        free(inLoopP);
    }
}

// Orders two windows by hash, then by position, for qsort.
static int
byWin(const void *aP, const void *bP)
{
const Win *xP;
const Win *yP;

    xP = aP;
    yP = bP;
    if( xP->hash != yP->hash )
    {
        return ( (xP->hash < yP->hash)?-1:1 );
    }
    return ( (xP->pos < yP->pos)?-1:((xP->pos > yP->pos)?1:0) );
}

// Returns nonzero when the copy at pos reads AC before it sets it, or never
// sets it, so its routine is entered by jda, AC kept in the entry word and
// loaded again.
static int
needsJda(const Seq *sP, int pos, int len)
{
const OpInfo *oP;
int i;

    // A copy that sets AC first is entered by jsp, whose return word in AC
    // it never reads.
    // An in-out transfer reads every register.
    if( gFactorAcDead )
    {
        return 0;
    }
    for( i = pos; i < (pos + len); i++ )
    {
        oP = sP->toksP[i].iP->infoP;
        if( oP->reads & (LOC_AC | LOC_ALL) )
        {
            return 1;
        }
        if( oP->writes & LOC_AC )
        {
            return 0;
        }
    }
    return 1;
}

// Returns the words a routine of len instructions takes, its copy included.
// Beyond the copy, jsp's form takes the entry dac, the return word and the
// return, and jda's form the AC word and lac besides.
static int
routineCost(int len, int jda)
{
    return ( len + (jda?5:3) );
}

// Adds a candidate to the list.
static void
candsAdd(Cands *cP, int len, int jda, int saved, int *startsP, int count)
{
    if( cP->count >= cP->cap )
    {
        cP->cap = (cP->cap * 2) + 256;
        cP->candsP = realloc(cP->candsP, ((size_t)cP->cap * sizeof(Cand)));
        if( !cP->candsP )
        {
            diagFatal("out of memory");
        }
    }
    cP->candsP[cP->count].len = len;
    cP->candsP[cP->count].jda = jda;
    cP->candsP[cP->count].saved = saved;
    cP->candsP[cP->count].startsP = startsP;
    cP->candsP[cP->count].count = count;
    cP->count++;
}

// Finds every sequence of FACTOR_MIN to FACTOR_MAX instructions repeated in
// the bank whose routine saves words.
// Stops at the step limit, each window one step, keeping what it found.
static void
candsFind(const Seq *sP, Cands *cP)
{
const Tok *tP;
unsigned long *hashP;
int *runP;
Win *winsP;
int *startsP;
int n;
int len;
int wins;
int i;
int a;
int b;
int k;
int count;
int jda;
int saved;

    tP = sP->toksP;
    n = sP->count;
    runP = malloc((size_t)(n + 1) * sizeof(int));
    hashP = calloc((size_t)(n + 1), sizeof(unsigned long));
    winsP = malloc((size_t)(n + 1) * sizeof(Win));
    if( !runP || !hashP || !winsP )
    {
        diagFatal("out of memory");
    }
    // Windows are hashed by their texts and sorted.
    // Each run of one hash is checked word for word against its first, and
    // its copies are taken left to right, none overlapping the last taken.
    runP[n] = 0;
    for( i = n - 1; i >= 0; i-- )
    {
        runP[i] = ( (tP[i].id > 0)?(runP[i + 1] + 1):0 );
    }
    for( len = 1; (len <= FACTOR_MAX) && (gStepsUsed < gFactorSteps); len++ )
    {
        for( i = 0; (i + len) <= n; i++ )
        {
            if( runP[i] >= len )
            {
                hashP[i] = ( (hashP[i] * 1000003UL) + (unsigned long)tP[i + len - 1].id );
            }
        }
        if( len < FACTOR_MIN )
        {
            continue;
        }
        wins = 0;
        for( i = 0; (i + len) <= n; i++ )
        {
            if( (runP[i] >= len) && tP[i].startOk && !tP[i + len - 1].iP->isSkip )
            {
                winsP[wins].hash = hashP[i];
                winsP[wins].pos = i;
                wins++;
            }
        }
        gStepsUsed += wins;
        qsort(winsP, (size_t)wins, sizeof(Win), byWin);
        for( a = 0; a < wins; a = b )
        {
            for( b = a + 1; (b < wins) && (winsP[b].hash == winsP[a].hash); b++ )
            {
            }
            if( (b - a) < 2 )
            {
                continue;
            }
            startsP = malloc((size_t)(b - a) * sizeof(int));
            if( !startsP )
            {
                diagFatal("out of memory");
            }
            count = 0;
            for( k = a; k < b; k++ )
            {
                if( (count > 0) && (winsP[k].pos < (startsP[count - 1] + len)) )
                {
                    continue;
                }
                for( i = 0; (i < len) && (tP[winsP[a].pos + i].id == tP[winsP[k].pos + i].id); i++ )
                {
                }
                if( i == len )
                {
                    startsP[count++] = winsP[k].pos;
                }
            }
            jda = ( (count >= 2)?needsJda(sP, startsP[0], len):0 );
            saved = (count * len) - count - routineCost(len, jda);
            if( (count >= 2) && (saved > 0) )
            {
                candsAdd(cP, len, jda, saved, startsP, count);
            }
            else
            {
                free(startsP);
            }
        }
    }
    free(runP);
    free(hashP);
    free(winsP);
}

// Orders candidates by words saved, then by length, most first, then by
// their first copy, for qsort.
static int
bySaved(const void *aP, const void *bP)
{
const Cand *xP;
const Cand *yP;

    xP = aP;
    yP = bP;
    if( xP->saved != yP->saved )
    {
        return ( (xP->saved > yP->saved)?-1:1 );
    }
    if( xP->len != yP->len )
    {
        return ( (xP->len > yP->len)?-1:1 );
    }
    return ( (xP->startsP[0] < yP->startsP[0])?-1:((xP->startsP[0] > yP->startsP[0])?1:0) );
}

// Returns a comment entry put in the list just after afterP.
static Insn *
commentAfter(Insn *afterP, const char *textP)
{
Insn *iP;

    iP = treeAlloc(sizeof(Insn));
    iP->commentP = treeStrdup(textP);
    iP->nextP = afterP->nextP;
    afterP->nextP = iP;
    return iP;
}

// Returns a label entry put in the list just after afterP.
static Insn *
labelAfter(Insn *afterP, const char *labelP)
{
Insn *iP;

    iP = treeAlloc(sizeof(Insn));
    iP->labelP = labelP;
    iP->nextP = afterP->nextP;
    afterP->nextP = iP;
    return iP;
}

// Returns an instruction marked as a routine's word, put in the list just
// after afterP.
static Insn *
factoredAfter(Insn *afterP, const char *opP, const char *argP)
{
Insn *iP;

    iP = emitInsertAfter(afterP, opP, argP);
    iP->flags |= INSN_FACTORED;
    return iP;
}

// Makes one routine for a sequence's copies, and puts a call in place of
// each copy.
// The routine's code, the first copy's, goes after the code of the
// function holding most copies, so the bank's words only fall.
static void
routineMake(Seq *sP, const int *startsP, int count, int len, int jda)
{
Tok *tP;
FuncInfo *hostP;
FuncInfo *fnP;
IrTables *savedP;
Insn *lastP;
Insn *iP;
Insn *endP;
char *entryP;
char *retP;
char text[400];
size_t used;
int best;
int c;
int j;
int k;

    tP = sP->toksP;
    hostP = NULL;
    best = 0;
    for( k = 0; k < count; k++ )
    {
        c = 0;
        for( j = 0; j < count; j++ )
        {
            c += ( tP[startsP[j]].fnP == tP[startsP[k]].fnP );
        }
        if( c > best )
        {
            best = c;
            hostP = tP[startsP[k]].fnP;
        }
    }
    gFactorCount++;
    entryP = treeAlloc(32);
    retP = treeAlloc(32);
    snprintf(entryP, 32, "F%d%c%d", hostP->number, jda?'W':'X', gFactorCount);
    snprintf(retP, 32, "F%dY%d", hostP->number, gFactorCount);

    savedP = irTables();
    irUseTables(hostP->irTablesP);
    for( lastP = hostP->codeP; lastP->nextP; lastP = lastP->nextP )
    {
    }
    used = (size_t)snprintf(text, sizeof(text), "a routine for %d copies (-Os), in", count);
    for( k = 0; k < count; k++ )
    {
        fnP = tP[startsP[k]].fnP;
        for( j = 0; (j < k) && (tP[startsP[j]].fnP != fnP); j++ )
        {
        }
        if( (j == k) && (used < (sizeof(text) - 64)) )
        {
            used += (size_t)snprintf(text + used, sizeof(text) - used, "%s %s", (k > 0)?",":"", fnP->nameP);
        }
    }
    // The jsp form is "X, dac Y / copy / jmp i Y / Y, 0", the jda form
    // "W, 0 / dac Y / lac W / copy / jmp i Y / Y, 0".
    // The call returns as a function does, through its return word, with
    // the overflow flag as the copy left it, as jsp and jda put it in AC
    // and leave it.
    lastP = commentAfter(lastP, text);
    lastP = labelAfter(lastP, entryP);
    if( jda )
    {
        lastP = factoredAfter(lastP, "", "0");
    }
    lastP = factoredAfter(lastP, "dac", retP);
    if( jda )
    {
        lastP = factoredAfter(lastP, "lac", entryP);
    }
    endP = tP[startsP[0] + len - 1].iP;
    for( iP = tP[startsP[0]].iP; ; iP = iP->nextP )
    {
        if( !iP->deleted && iP->commentP )
        {
            lastP = commentAfter(lastP, iP->commentP);
        }
        else if( !iP->deleted && iP->opP )
        {
            lastP = factoredAfter(lastP, iP->opP, iP->argP);
            lastP->isSkip = iP->isSkip;
            lastP->flags |= iP->flags;
            lastP->nodeP = iP->nodeP;
        }
        if( iP == endP )
        {
            break;
        }
    }
    lastP = factoredAfter(lastP, "jmp i", retP);
    lastP = labelAfter(lastP, retP);
    factoredAfter(lastP, "", "0");
    optCountsAdd(hostP->labelP, OPT_FACTORED, 1);

    for( k = 0; k < count; k++ )
    {
        fnP = tP[startsP[k]].fnP;
        irUseTables(fnP->irTablesP);
        endP = tP[startsP[k] + len - 1].iP;
        for( iP = tP[startsP[k]].iP; ; iP = iP->nextP )
        {
            if( iP->opP && !iP->commentP )
            {
                iP->deleted = 1;
            }
            if( iP == endP )
            {
                break;
            }
        }
        factoredAfter(endP, jda?"jda":"jsp", entryP);
        optCountsAdd(fnP->labelP, OPT_FACTOR_CALLS, 1);
    }
    irUseTables(savedP);
}

// Runs one round of procedural abstraction in bank b.
// Every candidate, most words saved first, is made a routine with the
// copies no routine of this round has taken, while it still saves words.
// Returns the routines made.
static int
abstractRound(Intern *iP, int b)
{
Seq seq;
Cands cands;
Cand *cP;
char *takenP;
int made;
int keep;
int k;
int i;
int s;

    seq.toksP = NULL;
    seq.cap = 0;
    seqBuild(&seq, iP, b);
    cands.candsP = NULL;
    cands.count = 0;
    cands.cap = 0;
    candsFind(&seq, &cands);
    qsort(cands.candsP, (size_t)cands.count, sizeof(Cand), bySaved);
    takenP = calloc((size_t)(seq.count + 1), 1);
    if( !takenP )
    {
        diagFatal("out of memory");
    }
    made = 0;
    for( k = 0; k < cands.count; k++ )
    {
        cP = &cands.candsP[k];
        keep = 0;
        for( i = 0; i < cP->count; i++ )
        {
            s = cP->startsP[i];
            if( !memchr(takenP + s, 1, (size_t)cP->len) )
            {
                cP->startsP[keep++] = s;
            }
        }
        if( (keep < 2) || (((keep * cP->len) - keep - routineCost(cP->len, cP->jda)) <= 0) )
        {
            continue;
        }
        routineMake(&seq, cP->startsP, keep, cP->len, cP->jda);
        for( i = 0; i < keep; i++ )
        {
            memset(takenP + cP->startsP[i], 1, (size_t)cP->len);
        }
        made++;
    }
    for( k = 0; k < cands.count; k++ )
    {
        free(cands.candsP[k].startsP);
    }
    free(cands.candsP);
    free(takenP);
    free(seq.toksP);
    return made;
}

// Runs procedural abstraction under -Os in each bank, in rounds until one
// makes no routine, the step limit is reached or FACTOR_ROUNDS are done.
// Counts the words the bank's functions lost and the windows looked at.
void
factorAbstract(void)
{
Intern intern;
FuncInfo *fnP;
long before;
long after;
int lastBank;
int b;
int r;

    if( (gGenOpt != OPT_SPACE) || !gFactorAbstract )
    {
        return;
    }
    before = 0;
    lastBank = 0;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( abstractFunc(fnP) )
        {
            before += listWords(fnP->codeP);
            if( fnP->bank > lastBank )
            {
                lastBank = fnP->bank;
            }
        }
    }
    intern.keysPP = NULL;
    intern.idsP = NULL;
    intern.size = 0;
    intern.count = 0;
    gStepsUsed = 0;
    // Each generation of the program, the bank-0 trial, the first placement
    // and the filled one, writes a whole file, so its routines are numbered
    // from 1, whichever generation it is.
    gFactorCount = 0;
    for( b = 0; b <= lastBank; b++ )
    {
        for( r = 0; (r < FACTOR_ROUNDS) && (gStepsUsed < gFactorSteps); r++ )
        {
            if( abstractRound(&intern, b) == 0 )
            {
                break;
            }
        }
    }
    internFree(&intern);
    after = 0;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( abstractFunc(fnP) )
        {
            after += listWords(fnP->codeP);
        }
    }
    optCountsSet("(factor)", OPT_FACTOR_WORDS, (before - after));
    optCountsSet("(factor)", OPT_FACTOR_STEPS, gStepsUsed);
}

// Runs the rewrites on every function's finished code, before it is written.
void
factorProgram(void)
{
FuncInfo *fnP;

    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->reachable && fnP->defP && !fnP->dropped && fnP->codeP )
        {
            factorTailMerge(fnP);
        }
    }
    factorAbstract();
}
