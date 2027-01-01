// emit.c - c1's am1 writer.
// gen.c builds each function's code here as a list of instructions and
// labels.
// The peephole pass then deletes the obvious waste, and the list is written
// as am1 text.
// Nothing here knows C.
// An instruction is a mnemonic, an operand, whether it can skip, and its
// flags, along with their decoding by ir.c.
//
// Every peephole rule keeps one hazard in view.
// An instruction that follows a skip is the skip's target, so deleting it,
// or the instruction before it, would make the skip pass over a different
// word.
//
// At every level the rules delete a jump to the next word, a load of the
// word just stored, and code after an unconditional jump that nothing
// reaches.
// Above -O0 there are also the AC and IO facts, which delete a load of what
// a register already holds and a store of what the word already holds, and
// the skip and jump rules.
// A comment is no instruction, and every rule passes over it.

#include <stdlib.h>
#include <string.h>

#include "emit.h"
#include "opt.h"
#include "tree.h"

int gEmitFacts = 1;
int gEmitJumps = 1;
int gEmitKeepFacts = 0;
int gEmitPartHeld = 0;
int gEmitNoInvert = 0;
int gEmitIgnoreKeep = 0;
int gEmitRegCopyFacts = 1;
int (*gEmitSharedP)(const char *wordP) = NULL;
int gEmitFlags = 0;

static Insn *gFirstP = NULL;
static Insn *gLastP = NULL;
static const char *gPendingCommentP = NULL;
static Insn *gHeldFirstP = NULL;
static Insn *gHeldLastP = NULL;

// Starts a new list.
void
emitBegin(void)
{
    gFirstP = NULL;
    gLastP = NULL;
    gPendingCommentP = NULL;
    gHeldFirstP = NULL;
    gHeldLastP = NULL;
    irBeginFunction();
}

// Appends one entry to the list.
static void
emitLink(Insn *iP)
{
    if( gLastP )
    {
        gLastP->nextP = iP;
    }
    else
    {
        gFirstP = iP;
    }
    gLastP = iP;
}

// Appends one entry, after the comments held for the next code and the one
// waiting for it, if any.
static void
emitAppend(Insn *iP)
{
Insn *cP;
Insn *nextP;

    for( cP = gHeldFirstP; cP; cP = nextP )
    {
        nextP = cP->nextP;
        cP->nextP = NULL;
        emitLink(cP);
    }
    gHeldFirstP = NULL;
    gHeldLastP = NULL;
    if( gPendingCommentP )
    {
        cP = treeAlloc(sizeof(Insn));
        cP->commentP = gPendingCommentP;
        gPendingCommentP = NULL;
        emitLink(cP);
    }
    emitLink(iP);
}

// Adds a comment for the code that follows.
// It is written before the next label or instruction, and dropped when
// another comment comes first or the list ends, so a statement that makes
// no code leaves none.
void
emitComment(const char *textP)
{
    gPendingCommentP = treeStrdup(textP);
}

// Keeps the comment waiting for the next code, if any, through the comments
// that come before that code, which are written after it.
// Returns the held comment, for emitCommentDrop, or NULL when none waits.
// Notes:
// - An inlined call's line is held this way, because its body's first line
//   comes next and would replace it when the call's statement has written
//   no code yet.
Insn *
emitCommentHold(void)
{
Insn *cP;

    if( !gPendingCommentP )
    {
        return NULL;
    }
    cP = treeAlloc(sizeof(Insn));
    cP->commentP = gPendingCommentP;
    gPendingCommentP = NULL;
    if( gHeldLastP )
    {
        gHeldLastP->nextP = cP;
    }
    else
    {
        gHeldFirstP = cP;
    }
    gHeldLastP = cP;
    return cP;
}

// Drops heldP, a comment emitCommentHold kept, if no code has come since,
// as a comment not held would be.
// Notes:
// - No code has come since when the inlined body wrote none.
// - The comments held after it were held for code inside that body, so
//   they are dropped with it.
void
emitCommentDrop(Insn *heldP)
{
Insn *cP;

    if( !heldP )
    {
        return;
    }
    if( gHeldFirstP == heldP )
    {
        gHeldFirstP = NULL;
        gHeldLastP = NULL;
        return;
    }
    for( cP = gHeldFirstP; cP; cP = cP->nextP )
    {
        if( cP->nextP == heldP )
        {
            cP->nextP = NULL;
            gHeldLastP = cP;
            return;
        }
    }
}

// Appends a label for the next instruction.
void
emitLabel(const char *labelP)
{
Insn *iP;

    iP = treeAlloc(sizeof(Insn));
    iP->labelP = labelP;
    emitAppend(iP);
}

// Appends an instruction, isSkip saying whether it can skip the next one.
// Returns the instruction.
static Insn *
emitInsn(const char *opP, const char *argP, int isSkip)
{
Insn *iP;
const char *formP;
char form[16];

    iP = treeAlloc(sizeof(Insn));
    iP->opP = opP;
    iP->argP = argP?treeStrdup(argP):NULL;
    iP->isSkip = isSkip;
    iP->flags = gEmitFlags;
    iP->nodeP = gIrNodeP;
    irDecode(iP);
    // A pool constant that AC or IO can load with no memory reference is
    // loaded that way, by cla, law n or law i n, or by cli for IO's 0.
    // That saves the pool word and 5 us.
    // Every generated load passes here, so no generator needs to choose the
    // form itself.
    // An __asm line does not pass here (emitRaw).
    if( iP->operandP && (iP->operandP->kind == OPND_CONST) && !iP->operandP->indirect )
    {
        if( (strcmp(opP, "lac") == 0) && irLoadForm(iP->operandP->bits, &formP, form, sizeof(form)) )
        {
            iP->opP = formP;
            iP->argP = ( form[0]?treeStrdup(form):NULL );
            irDecode(iP);
        }
        else if( (strcmp(opP, "lio") == 0) && (iP->operandP->bits == 0) )
        {
            iP->opP = "cli";
            iP->argP = NULL;
            irDecode(iP);
        }
    }
    emitAppend(iP);
    return iP;
}

// Changes an instruction's mnemonic and operand for a rule's rewrite, and
// its decoding with them, so the record never disagrees with the text.
void
emitSetInsn(Insn *iP, const char *opP, const char *argP)
{
    iP->opP = opP;
    iP->argP = argP;
    irDecode(iP);
}

// Renames an instruction's operand, and its record's name to baseP with it.
// It serves gen.c's break-level run-time labels, which change no kind.
void
emitRenameArg(Insn *iP, const char *argP, const char *baseP)
{
    iP->argP = argP;
    if( iP->operandP )
    {
        iP->operandP = irRenamed(iP->operandP, argP, baseP);
    }
}

// Appends an instruction that never skips.
void
emitOp(const char *opP, const char *argP)
{
    emitInsn(opP, argP, 0);
}

// Appends an instruction that may skip the next one, such as a skip, sad,
// sas, isp or div.
void
emitSkip(const char *opP, const char *argP)
{
    emitInsn(opP, argP, 1);
}

// Appends a tail call's jump to the entry labelP.
void
emitTail(const char *labelP)
{
Insn *iP;

    iP = emitInsn("jmp", labelP, 0);
    iP->flags |= INSN_TAIL;
}

// Appends a word of data in the code, an address expression.
// Its mnemonic is the empty string and its operand the expression, which
// banks.c gives its bank as an address used as a value.
// The routine called just before reads it, as stack.am1 reads the frame
// words after jsp __push.
void
emitWord(const char *textP)
{
    emitInsn("", textP, 0);
}

// Appends a line of an __asm statement, written as it stands.
// words is 1 for a machine word, 0 for the block's local or endloc.
// usesP lists the C objects it names.
void
emitRaw(const char *textP, int words, AsmUse *usesP)
{
Insn *iP;

    iP = treeAlloc(sizeof(Insn));
    iP->opP = treeStrdup(textP);
    iP->raw = ( (words > 0)?1:2 );
    iP->usesP = usesP;
    emitAppend(iP);
}

// Returns the last entry appended, so a label can later be put after it.
Insn *
emitLast(void)
{
    return gLastP;
}

// Puts a label in the list just after afterP, an entry already appended.
void
emitLabelAfter(Insn *afterP, const char *labelP)
{
Insn *iP;

    iP = treeAlloc(sizeof(Insn));
    iP->labelP = labelP;
    iP->nextP = afterP->nextP;
    afterP->nextP = iP;
    if( gLastP == afterP )
    {
        gLastP = iP;
    }
}

// Puts an instruction that never skips in a finished list just after
// afterP, decoded as an appended one is, with no flags and no tree node.
// It serves a pass of opt.c that adds a store.
// Returns the instruction.
Insn *
emitInsertAfter(Insn *afterP, const char *opP, const char *argP)
{
Insn *iP;

    iP = treeAlloc(sizeof(Insn));
    iP->opP = opP;
    iP->argP = argP?treeStrdup(argP):NULL;
    irDecode(iP);
    iP->nextP = afterP->nextP;
    afterP->nextP = iP;
    return iP;
}

// Returns the finished list.
Insn *
emitEnd(void)
{
Insn *firstP;

    firstP = gFirstP;
    gFirstP = NULL;
    gLastP = NULL;
    gPendingCommentP = NULL;
    gHeldFirstP = NULL;
    gHeldLastP = NULL;
    return firstP;
}

// The cost table.

// Returns the microseconds an instruction takes, from ir.c's opcode table.
// That is its time direct, 5 more through an "i W" operand.
// Returns -1 for an instruction the table gives no time, an __asm line, an
// iot, a data word or an overlay call.
int
emitTime(const Insn *iP)
{
int time;

    if( !iP->infoP || (iP->infoP->time < 0) )
    {
        return -1;
    }
    time = iP->infoP->time;
    if( iP->operandP && iP->operandP->indirect )
    {
        time += 5;
    }
    return time;
}

// The rules.

// Returns nonzero for a comment entry.
static int
isComment(const Insn *iP)
{
    return ( iP->commentP != NULL );
}

// Returns nonzero for a label entry.
static int
isLabel(const Insn *iP)
{
    return ( !iP->opP && !iP->commentP );
}

// Returns nonzero when no rule may delete, merge or move the instruction.
static int
kept(const Insn *iP)
{
    return ( (iP->flags & INSN_KEEP) && !gEmitIgnoreKeep );
}

// Returns the next entry not deleted, label or instruction, passing over
// comments.
static Insn *
nextLive(Insn *iP)
{
    for( iP = iP->nextP; iP && (iP->deleted || isComment(iP)); iP = iP->nextP )
    {
    }
    return iP;
}

// Returns nonzero when the operand strings are equal.
static int
sameArg(const char *aP, const char *bP)
{
    return ( aP && bP && (strcmp(aP, bP) == 0) );
}

// Returns nonzero for an unconditional transfer.
// Nothing after it runs unless it is a label or the transfer itself was
// skipped.
static int
isJump(Insn *iP)
{
    return ( iP->opP && !iP->raw && ((strcmp(iP->opP, "jmp") == 0) || (strcmp(iP->opP, "jmp i") == 0)) );
}

// Runs one pass of the rules every level keeps.
// Returns the number of instructions deleted.
static int
peepholePass(Insn *firstP)
{
Insn *iP;
Insn *nP;
Insn *prevP;
int deleted;
int prevSkips;

    deleted = 0;
    // prevP tracks the last live instruction, not a label, whose skip
    // decides what may be touched after it.
    prevP = NULL;
    for( iP = firstP; iP; iP = iP->nextP )
    {
        if( iP->deleted || !iP->opP )
        {
            continue;
        }
        if( iP->raw )
        {
            // An __asm line is the author's, and no rule reads or deletes it.
            prevP = iP;
            continue;
        }
        prevSkips = ( prevP && prevP->isSkip );

        // A jump to the labels that follow it.
        if( !prevSkips && !kept(iP) && (strcmp(iP->opP, "jmp") == 0) )
        {
            for( nP = nextLive(iP); nP && !nP->opP; nP = nextLive(nP) )
            {
                if( sameArg(nP->labelP, iP->argP) )
                {
                    iP->deleted = 1;
                    deleted++;
                    break;
                }
            }
            if( iP->deleted )
            {
                continue;
            }
        }

        // A load of the word just stored.
        // A volatile word's load is never deleted, since the word may have
        // changed, and -O0 also keeps it.
        nP = nextLive(iP);
        if( !prevSkips && nP && nP->opP && !nP->raw && !kept(iP) && !kept(nP) && (strcmp(iP->opP, "dac") == 0) && (strcmp(nP->opP, "lac") == 0) && sameArg(iP->argP, nP->argP) )
        {
            nP->deleted = 1;
            deleted++;
        }

        // Code after an unconditional jump that nothing can reach.
        if( !prevSkips && isJump(iP) )
        {
            for( nP = nextLive(iP); nP && nP->opP && !nP->raw; nP = nextLive(nP) )
            {
                nP->deleted = 1;
                deleted++;
            }
        }
        prevP = iP;
    }
    return deleted;
}

// Returns the inverse of a skip the generator writes, or NULL for one that
// cannot be inverted.
// The operate group's skips invert by their i bit, sad and sas by each
// other.
// isp and div skip on what they compute, a jsp on what its routine finds.
// banks.c inverts a skip again before an overlay call of several words.
const char *
emitInvertedSkip(const Insn *iP)
{
static const char *const skipsPP[] = { "sza", "spa", "sma", "szo", "spi", "sza sma", NULL };
static const char *const invertedPP[] = { "sza i", "spa i", "sma i", "szo i", "spi i", "sza sma i", NULL };
int i;

    if( strcmp(iP->opP, "sad") == 0 )
    {
        return "sas";
    }
    if( strcmp(iP->opP, "sas") == 0 )
    {
        return "sad";
    }
    if( iP->argP )
    {
        return NULL;
    }
    for( i = 0; skipsPP[i]; i++ )
    {
        if( strcmp(iP->opP, skipsPP[i]) == 0 )
        {
            return invertedPP[i];
        }
        if( strcmp(iP->opP, invertedPP[i]) == 0 )
        {
            return skipsPP[i];
        }
    }
    return NULL;
}

// Returns the first instruction at label labelP of the list, passing over
// labels and comments, or NULL when the label is not in the list.
static Insn *
insnAtLabel(Insn *firstP, const char *labelP)
{
Insn *iP;

    for( iP = firstP; iP; iP = iP->nextP )
    {
        if( !iP->deleted && isLabel(iP) && sameArg(iP->labelP, labelP) )
        {
            for( iP = nextLive(iP); iP && isLabel(iP); iP = nextLive(iP) )
            {
            }
            return iP;
        }
    }
    return NULL;
}

// Runs one pass of the skip and jump rules.
// Returns the number of instructions deleted or changed.
static int
jumpPass(Insn *firstP)
{
Insn *iP;
Insn *jP;
Insn *xP;
Insn *nP;
Insn *tP;
Insn *prevP;
const char *invP;
const char *destP;
const char *opP;
int changed;
int hops;
int found;

    changed = 0;
    prevP = NULL;
    for( iP = firstP; iP; iP = iP->nextP )
    {
        if( iP->deleted || !iP->opP )
        {
            continue;
        }
        if( iP->raw )
        {
            prevP = iP;
            continue;
        }

        // A skip that only reads and the jmp it passes over to the labels
        // just after that jmp both go, since either way reaches the same
        // word.
        // The rounds' skipJumpNext does this.
        // Here it takes the pairs the tail merge leaves after the rounds,
        // which -fno-jmpnext keeps.
        if( gOptJmpNext && iP->isSkip && !(prevP && prevP->isSkip) && !kept(iP) && iP->infoP
            && !(iP->infoP->flags & (OPF_CALL | OPF_IOT | OPF_JUMP)) && optSkipReadsOnly(iP->infoP->nameP) )
        {
            jP = nextLive(iP);
            if( jP && jP->opP && !jP->raw && !kept(jP) && !(jP->flags & INSN_TAIL) && (strcmp(jP->opP, "jmp") == 0) && jP->argP )
            {
                found = 0;
                for( nP = nextLive(jP); nP && isLabel(nP); nP = nextLive(nP) )
                {
                    if( sameArg(nP->labelP, jP->argP) )
                    {
                        found = 1;
                        break;
                    }
                }
                if( found )
                {
                    // prevP stays the instruction before the skip.
                    iP->deleted = 1;
                    jP->deleted = 1;
                    changed += 2;
                    continue;
                }
            }
        }

        // A skip, a jmp L, one instruction that is not a skip, then L
        // becomes the skip inverted with the jmp deleted.
        // The skip must not itself be a skip's target, and the instruction
        // must be one word that stays one word, with no data words after it
        // and not a tail call that may become an overlay call.
        // A jsp that the overlays later make an overlay call is still taken.
        // banks.c's writeFunc then writes the skip inverted again, with a jmp.
        if( iP->isSkip && !(prevP && prevP->isSkip) && !kept(iP) && (invP = emitInvertedSkip(iP)) )
        {
            jP = nextLive(iP);
            xP = jP?nextLive(jP):NULL;
            if( jP && xP && jP->opP && !jP->raw && !kept(jP) && !(jP->flags & INSN_TAIL) && (strcmp(jP->opP, "jmp") == 0)
                && xP->opP && !xP->raw && !xP->isSkip && (xP->opP[0] != '\0') && !(xP->flags & INSN_TAIL) && (strcmp(xP->opP, "%%ovcall") != 0) )
            {
                found = 0;
                for( nP = nextLive(xP); nP && isLabel(nP); nP = nextLive(nP) )
                {
                    if( sameArg(nP->labelP, jP->argP) )
                    {
                        found = 1;
                        break;
                    }
                }
                if( found )
                {
                    if( !gEmitNoInvert )
                    {
                        emitSetInsn(iP, invP, iP->argP);
                    }
                    jP->deleted = 1;
                    changed++;
                    prevP = iP;
                    continue;
                }
            }
        }

        // A jmp L whose L starts with jmp M or jmp i W takes that
        // instruction in its place, following a chain of them.
        // A chain that loops is left.
        if( !kept(iP) && !(iP->flags & INSN_TAIL) && (strcmp(iP->opP, "jmp") == 0) && iP->argP )
        {
            destP = iP->argP;
            opP = "jmp";
            for( hops = 0; hops < 16; hops++ )
            {
                tP = insnAtLabel(firstP, destP);
                if( !tP || !tP->opP || tP->raw || (tP->flags & INSN_TAIL) || !isJump(tP) || (tP == iP) )
                {
                    break;
                }
                opP = tP->opP;
                destP = tP->argP;
                if( strcmp(opP, "jmp i") == 0 )
                {
                    hops++;
                    break;
                }
            }
            if( (hops > 0) && (hops < 16) && !(sameArg(opP, iP->opP) && sameArg(destP, iP->argP)) )
            {
                emitSetInsn(iP, opP, destP);
                changed++;
            }
        }
        prevP = iP;
    }
    return changed;
}

// The AC and IO facts.

// What a register or a word is known to hold.
// It is a value number, the same for the same bits, 0 for nothing known.
typedef struct MemFact
{
    const char *wordP;
    int val;
} MemFact;

#define MAX_MEM_FACTS 128
#define MAX_CONSTS 256

typedef struct Facts
{
    int ac;
    int io;
    MemFact mem[MAX_MEM_FACTS];
    int count;
} Facts;

// A constant's bits, or an address constant's text, by its value number.
typedef struct ConstVal
{
    char key[64];
    int val;
} ConstVal;

static ConstVal gConsts[MAX_CONSTS];
static int gConstCount = 0;
static int gNextVal = 1;
static const char **gKeepWordsPP = NULL;
static int gKeepWordCount = 0;
static int gKeepWordCap = 0;

// Returns a value number no fact holds yet.
static int
freshVal(void)
{
    return gNextVal++;
}

// Returns the value number of a constant by its key.
static int
constVal(const char *keyP)
{
int i;

    for( i = 0; i < gConstCount; i++ )
    {
        if( strcmp(gConsts[i].key, keyP) == 0 )
        {
            return gConsts[i].val;
        }
    }
    if( gConstCount >= MAX_CONSTS )
    {
        return freshVal();
    }
    snprintf(gConsts[gConstCount].key, sizeof(gConsts[gConstCount].key), "%s", keyP);
    gConsts[gConstCount].val = freshVal();
    gConstCount++;
    return gConsts[gConstCount - 1].val;
}

// Returns the value number of an 18-bit pattern.
static int
bitsVal(unsigned long bits)
{
char key[24];

    snprintf(key, sizeof(key), "#%lo", (bits & 0777777UL));
    return constVal(key);
}

// Returns nonzero when textP is all octal digits, with their value in
// *bitsP.
static int
octalText(const char *textP, unsigned long *bitsP)
{
char *endP;

    if( !*textP || (*textP < '0') || (*textP > '7') )
    {
        return 0;
    }
    *bitsP = strtoul(textP, &endP, 8);
    return ( *endP == '\0' );
}

// Returns the value a pool literal "[...]" holds, by its bits for a number,
// else by its text as a key.
static int
literalVal(const char *argP)
{
char text[64];
char key[72];
unsigned long bits;
size_t len;

    len = strlen(argP);
    if( (len < 2) || (len - 2 >= sizeof(text)) )
    {
        return freshVal();
    }
    memcpy(text, argP + 1, len - 2);
    text[len - 2] = '\0';
    if( octalText(text, &bits) )
    {
        return bitsVal(bits);
    }
    snprintf(key, sizeof(key), "[%s]", text);
    return constVal(key);
}

// Returns the value law loads.
// That is n, the complement of n for "i n", or an address for a symbol.
static int
lawVal(const char *argP)
{
char key[72];
unsigned long bits;

    if( argP && (argP[0] == 'i') && (argP[1] == ' ') && octalText(argP + 2, &bits) )
    {
        return bitsVal(~bits);
    }
    if( argP && octalText(argP, &bits) )
    {
        return bitsVal(bits);
    }
    snprintf(key, sizeof(key), "@%s", argP?argP:"");
    return constVal(key);
}

// Returns nonzero for an operand naming one word by a symbol, with a word
// offset or not.
// Any other operand, an expression, may alias any word.
static int
plainWord(const char *argP)
{
const char *pP;

    if( !argP || !(((*argP >= 'A') && (*argP <= 'Z')) || ((*argP >= 'a') && (*argP <= 'z')) || (*argP == '_')) )
    {
        return 0;
    }
    for( pP = argP; ((*pP >= 'A') && (*pP <= 'Z')) || ((*pP >= 'a') && (*pP <= 'z')) || ((*pP >= '0') && (*pP <= '9')) || (*pP == '_'); pP++ )
    {
    }
    if( *pP == '+' )
    {
        for( pP++; (*pP >= '0') && (*pP <= '7'); pP++ )
        {
        }
    }
    return ( *pP == '\0' );
}

// Returns nonzero for a word a fact may name.
// That is a plain word, never a volatile word nor one a break handler
// shares.
static int
factWord(const char *argP)
{
int i;

    if( !plainWord(argP) )
    {
        return 0;
    }
    if( !gEmitIgnoreKeep )
    {
        for( i = 0; i < gKeepWordCount; i++ )
        {
            if( strcmp(gKeepWordsPP[i], argP) == 0 )
            {
                return 0;
            }
        }
    }
    if( gEmitSharedP && gEmitSharedP(argP) )
    {
        return 0;
    }
    return 1;
}

// Returns the fact about word W, or 0 when there is none.
static int
memGet(Facts *fP, const char *wordP)
{
int i;

    for( i = 0; i < fP->count; i++ )
    {
        if( strcmp(fP->mem[i].wordP, wordP) == 0 )
        {
            return fP->mem[i].val;
        }
    }
    return 0;
}

// Forgets the fact about word W.
static void
memDrop(Facts *fP, const char *wordP)
{
int i;

    for( i = 0; i < fP->count; i++ )
    {
        if( strcmp(fP->mem[i].wordP, wordP) == 0 )
        {
            fP->mem[i] = fP->mem[fP->count - 1];
            fP->count--;
            return;
        }
    }
}

// Records that word W holds val.
static void
memSet(Facts *fP, const char *wordP, int val)
{
    memDrop(fP, wordP);
    if( fP->count < MAX_MEM_FACTS )
    {
        fP->mem[fP->count].wordP = wordP;
        fP->mem[fP->count].val = val;
        fP->count++;
    }
}

// Clears every fact.
static void
factsClear(Facts *fP)
{
    fP->ac = 0;
    fP->io = 0;
    fP->count = 0;
}

// Keeps in *fP only what *otherP also knows.
// It gives the state after an instruction a skip may have passed over.
static void
factsMeet(Facts *fP, const Facts *otherP)
{
int i;

    if( fP->ac != otherP->ac )
    {
        fP->ac = 0;
    }
    if( fP->io != otherP->io )
    {
        fP->io = 0;
    }
    for( i = 0; i < fP->count; )
    {
        if( memGet((Facts *)otherP, fP->mem[i].wordP) != fP->mem[i].val )
        {
            fP->mem[i] = fP->mem[fP->count - 1];
            fP->count--;
        }
        else
        {
            i++;
        }
    }
}

// Returns nonzero when opP is the mnemonic, or the mnemonic followed by
// " i".
static int
isOp(const char *opP, const char *nameP)
{
size_t len;

    len = strlen(nameP);
    return ( (strncmp(opP, nameP, len) == 0) && ((opP[len] == '\0') || (strcmp(opP + len, " i") == 0)) );
}

// Applies a load of word or constant argP into a register *regP.
// Returns nonzero when the register already holds it.
static int
factLoad(Facts *fP, int *regP, const char *argP, int keep)
{
int val;

    if( argP && (argP[0] == '[') )
    {
        val = literalVal(argP);
    }
    else if( !keep && factWord(argP) )
    {
        val = memGet(fP, argP);
        if( !val )
        {
            // The register and the word now hold the same, unknown, bits.
            val = freshVal();
            memSet(fP, argP, val);
            *regP = val;
            return 0;
        }
    }
    else
    {
        // Through a pointer, or a word no fact may name.
        *regP = freshVal();
        return 0;
    }
    if( *regP && (*regP == val) )
    {
        return 1;
    }
    *regP = val;
    return 0;
}

// Applies a store of register *regP to word argP.
// Returns nonzero when the word already holds what the register does.
static int
factStore(Facts *fP, int *regP, const char *argP, int keep)
{
int val;

    if( argP && (argP[0] == 'i') && (argP[1] == ' ') )
    {
        // Any word may be the one written.
        if( !gEmitKeepFacts )
        {
            fP->count = 0;
        }
        return 0;
    }
    if( !plainWord(argP) )
    {
        // An expression may alias any word.
        fP->count = 0;
        return 0;
    }
    if( keep || !factWord(argP) )
    {
        memDrop(fP, argP);
        return 0;
    }
    val = memGet(fP, argP);
    if( *regP && (val == *regP) )
    {
        return 1;
    }
    if( !*regP )
    {
        *regP = freshVal();
    }
    memSet(fP, argP, *regP);
    return 0;
}

// Applies instruction iP to the facts.
// Returns nonzero when it changes nothing they know, so it may be deleted.
static int
factApply(Facts *fP, Insn *iP)
{
static const char *const quietPP[] = {
    "sza", "spa", "sma", "szo", "spi", "szf", "szs", "sas", "sad",
    "nop", "jmp", "szo i spa sma", "sza sma", NULL
};
static const char *const acOnlyPP[] = {
    "add", "sub", "and", "ior", "xor", "cma", "clc", "ral", "rar",
    "sal", "sar", NULL
};
static const char *const ioOnlyPP[] = { "ril", "rir", "sil", "sir", NULL };
static const char *const bothPP[] = { "mul", "div", "rcl", "rcr", "scl", "scr", NULL };
const char *opP;
const char *argP;
int keep;
int val;
int i;

    opP = iP->opP;
    argP = iP->argP;
    keep = kept(iP);
    if( strcmp(opP, "lac") == 0 )
    {
        return factLoad(fP, &fP->ac, argP, keep);
    }
    if( strcmp(opP, "lio") == 0 )
    {
        return factLoad(fP, &fP->io, argP, keep);
    }
    if( strcmp(opP, "dac") == 0 )
    {
        return factStore(fP, &fP->ac, argP, keep);
    }
    if( strcmp(opP, "dio") == 0 )
    {
        return factStore(fP, &fP->io, argP, keep);
    }
    if( (strcmp(opP, "dap") == 0) || (strcmp(opP, "dip") == 0) )
    {
        // Part of the word is AC's, so the word is another value and AC is
        // as it was.
        // The control switch's deliberate fault takes the word to be AC.
        val = ( gEmitPartHeld?fP->ac:freshVal() );
        factStore(fP, &val, argP, keep);
        return 0;
    }
    if( strcmp(opP, "dzm") == 0 )
    {
        val = bitsVal(0);
        return factStore(fP, &val, argP, keep);
    }
    if( (strcmp(opP, "cla") == 0) && !argP )
    {
        val = bitsVal(0);
        if( fP->ac == val )
        {
            return 1;
        }
        fP->ac = val;
        return 0;
    }
    if( (strcmp(opP, "cli") == 0) && !argP )
    {
        val = bitsVal(0);
        if( fP->io == val )
        {
            return 1;
        }
        fP->io = val;
        return 0;
    }
    if( strcmp(opP, "law") == 0 )
    {
        val = lawVal(argP);
        if( fP->ac == val )
        {
            return 1;
        }
        fP->ac = val;
        return 0;
    }
    if( gEmitRegCopyFacts && ((strcmp(opP, "lia") == 0) || (strcmp(opP, "lai") == 0)) )
    {
        // One register copied to the other leaves both holding the same
        // bits, the IO parking's lia and lai included.
        int *fromP;
        int *toP;

        fromP = ( (opP[1] == 'i')?&fP->ac:&fP->io );
        toP = ( (opP[1] == 'i')?&fP->io:&fP->ac );
        if( *fromP && (*toP == *fromP) )
        {
            return 1;
        }
        if( !*fromP )
        {
            *fromP = freshVal();
        }
        *toP = *fromP;
        return 0;
    }
    if( (strcmp(opP, "idx") == 0) || (strcmp(opP, "isp") == 0) )
    {
        // AC and the word both hold the word stepped.
        fP->ac = freshVal();
        if( argP && (argP[0] == 'i') && (argP[1] == ' ') )
        {
            if( !gEmitKeepFacts )
            {
                fP->count = 0;
            }
        }
        else if( !plainWord(argP) )
        {
            fP->count = 0;
        }
        else if( !keep && factWord(argP) )
        {
            memSet(fP, argP, fP->ac);
        }
        else
        {
            memDrop(fP, argP);
        }
        return 0;
    }
    for( i = 0; quietPP[i]; i++ )
    {
        if( isOp(opP, quietPP[i]) )
        {
            return 0;
        }
    }
    for( i = 0; acOnlyPP[i]; i++ )
    {
        if( strcmp(opP, acOnlyPP[i]) == 0 )
        {
            fP->ac = freshVal();
            return 0;
        }
    }
    for( i = 0; ioOnlyPP[i]; i++ )
    {
        if( strcmp(opP, ioOnlyPP[i]) == 0 )
        {
            fP->io = freshVal();
            return 0;
        }
    }
    for( i = 0; bothPP[i]; i++ )
    {
        if( strcmp(opP, bothPP[i]) == 0 )
        {
            fP->ac = freshVal();
            fP->io = freshVal();
            return 0;
        }
    }
    // Nothing is known after a call, an iot, a data word, or anything the
    // table does not describe.
    factsClear(fP);
    return 0;
}

// Collects the words the list's volatile instructions name, which no fact
// may name.
static void
collectKeepWords(Insn *firstP)
{
Insn *iP;
const char *argP;

    gKeepWordCount = 0;
    for( iP = firstP; iP; iP = iP->nextP )
    {
        if( iP->deleted || !iP->opP || iP->raw || !kept(iP) || !iP->argP )
        {
            continue;
        }
        argP = iP->argP;
        if( (argP[0] == 'i') && (argP[1] == ' ') )
        {
            argP += 2;
        }
        if( gKeepWordCount >= gKeepWordCap )
        {
            gKeepWordCap = (gKeepWordCap * 2) + 16;
            gKeepWordsPP = realloc(gKeepWordsPP, (size_t)gKeepWordCap * sizeof(const char *));
            if( !gKeepWordsPP )
            {
                diagFatal("out of memory");
            }
        }
        gKeepWordsPP[gKeepWordCount] = argP;
        gKeepWordCount++;
    }
}

// Runs one pass of the AC and IO facts over each straight-line run.
// Returns the number of instructions deleted.
static int
factsPass(Insn *firstP)
{
Facts facts;
Facts after;
Insn *iP;
int prevSkips;
int same;
int deleted;

    // Every fact is dropped at a label, a call and anything the table does
    // not describe.
    // An instruction a skip may pass over adds no fact and drops those it
    // would drop, and is never deleted.
    deleted = 0;
    gConstCount = 0;
    collectKeepWords(firstP);
    factsClear(&facts);
    prevSkips = 0;
    for( iP = firstP; iP; iP = iP->nextP )
    {
        if( iP->deleted || isComment(iP) )
        {
            continue;
        }
        if( isLabel(iP) )
        {
            factsClear(&facts);
            prevSkips = 0;
            continue;
        }
        if( iP->raw )
        {
            if( iP->raw == 1 )
            {
                // The author's word, which may be a skip.
                factsClear(&facts);
                prevSkips = 1;
            }
            continue;
        }
        after = facts;
        same = factApply(&after, iP);
        if( same && !prevSkips && !kept(iP) )
        {
            iP->deleted = 1;
            deleted++;
            continue;
        }
        if( prevSkips )
        {
            factsMeet(&after, &facts);
        }
        facts = after;
        prevSkips = iP->isSkip;
    }
    return deleted;
}

// Runs the peephole rules until none applies.
// Returns the number of instructions deleted or changed.
int
emitPeephole(Insn *firstP)
{
int total;
int count;

    total = 0;
    do
    {
        count = peepholePass(firstP);
        if( gEmitJumps )
        {
            count += jumpPass(firstP);
        }
        if( gEmitFacts )
        {
            count += factsPass(firstP);
        }
        total += count;
    } while( count > 0 );
    return total;
}

// Runs the rules of every level and the skip and jump rules, without the
// facts, until none changes anything, for a pass on the finished code.
// Returns the number of instructions deleted or changed.
int
emitJumpRules(Insn *firstP)
{
int total;
int count;

    // factor.c runs it once frames share words, which the facts, keyed by a
    // word's name, would not see.
    total = 0;
    do
    {
        count = peepholePass(firstP);
        if( gEmitJumps )
        {
            count += jumpPass(firstP);
        }
        total += count;
    } while( count > 0 );
    return total;
}

// Writes the list as am1 text, for code in bank 0.
void
emitWriteCode(FILE *outP, Insn *firstP)
{
Insn *iP;

    for( iP = firstP; iP; iP = iP->nextP )
    {
        if( iP->deleted )
        {
            continue;
        }
        if( isComment(iP) )
        {
            fprintf(outP, "// %s\n", iP->commentP);
        }
        else if( !iP->opP )
        {
            fprintf(outP, "%s,\n", iP->labelP);
        }
        else if( iP->opP[0] == '\0' )
        {
            fprintf(outP, "    %s\n", iP->argP);
        }
        else if( iP->argP )
        {
            fprintf(outP, "    %s %s\n", iP->opP, irConstOperand(iP->opP, iP->argP, 0));
        }
        else
        {
            fprintf(outP, "    %s\n", iP->opP);
        }
    }
}
