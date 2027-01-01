// emit.h - c1's am1 writer.
// It holds a function's code as a list of instructions, runs the peephole
// pass over it, and writes the text am1 reads.

#ifndef EMIT_H
#define EMIT_H

#include <stdio.h>

#include "diag.h"
#include "ir.h"

// A C object an __asm line names, with its am1 symbol, its C name and where
// the statement is, so banks.c can count the use and refuse one in another
// bank.
// A label of the am1 files on the command line is recorded the same way,
// with unit set and both names the label's, since it ties the block to the
// files' bank (am1unit.c).
typedef struct AsmUse
{
    const char *labelP;
    const char *nameP;
    SrcLoc loc;
    int unit;
    struct AsmUse *nextP;
} AsmUse;

// An instruction's flags.
enum
{
    INSN_KEEP = 01,             // it reads or writes a volatile object, so
                                // no rule deletes, merges or moves it where a
                                // path reaches it, and the words it names are
                                // never a fact
    INSN_TAIL = 02,             // a tail call's jmp to a function's entry,
                                // written as a call when banks.c finds the
                                // callee in an automatic overlay
    INSN_PARK = 04,             // a dac t, and the lac t that is its one
                                // load, which the IO parking left to the
                                // bank's coalescing (opt.c's optParkLate)
    INSN_FACTORED = 010,        // a word of a routine factor.c made, or a
                                // call of one, which no later round takes
                                // for a copy
    INSN_ADDR = 020,            // an add or subtract of pointer arithmetic,
                                // which within C's rules never overflows,
                                // so the facts take it as leaving the
                                // overflow flag as it was
    INSN_DYING = 040,           // a write of AC the round of the dead code
                                // under way deleted (opt.c's runsDying)
    INSN_SINK = 0100            // the jmp to the sink that ends a run of a
                                // loop's trial (loops.c's ivRegionCut), whose
                                // block stays though no path reaches it
};

// The operation an 18-bit unsigned group computes.
// A is in AC before it unless said, B the word its B instruction names.
typedef enum UnsKind
{
    UNS_ADD,                    // AC = A + B
    UNS_SUB,                    // AC = A - B
    UNS_INC,                    // AC = A + 1
    UNS_DEC,                    // AC = A - 1
    UNS_MUL,                    // AC = A * B, B a word or a constant
    UNS_DIV,                    // AC = A / B, IO = A % B, B a variable
    UNS_LESS,                   // AC's sign set when x < y, by y's load, xor
                                // [0400000], dac t, x's load, xor
                                // [0400000], sub t, szo, cma
    UNS_MODPOW2,                // AC = A % 2^k for an int A, not unsigned,
                                // by div, or by and [2^k - 1] where A is
                                // 0 or more and not -0
    UNS_DIVCONST                // AC = A / d by div, d a constant, or by
                                // a multiply where A's range has one, an
                                // int's, or an unsigned's when A is below
                                // 2^17
} UnsKind;

// A wide sequence gen.c wrote for an 18-bit unsigned operation, recorded
// on its first instruction, so the range facts of loops.c can put a short
// form in its place where they show the operands below 2^17.
// A copy of an instruction, made by unrolling or a hoist, carries the
// pointer but is not the one the record names, so only the original is
// taken.
typedef struct UnsGroup
{
    UnsKind kind;
    int bSmall;                 // the B-small form of + or -: B is below
                                // 2^17 already
    struct Insn *firstP;        // its first instruction
    struct Insn *lastP;         // its last entry
    struct Insn *bInsnP;        // an operation naming B (NULL for ++, --)
    const char *tP;             // + and -: the temporaries t and u, for the
    const char *uP;             // B-small form
    struct Insn *partsPP[6];    // UNS_LESS: from its first xor, the xor,
                                // dac t, xor, sub t, szo and cma, with
                                // the record on the two xors
    const char *maskP;          // UNS_MODPOW2: the literal 2^k - 1
    long divisor;               // UNS_DIVCONST: d
    int isUnsigned;             // UNS_DIVCONST: A is unsigned
    struct Insn *aInsnP;        // UNS_DIVCONST: the lio naming A, where A
                                // is not in AC, as for an unsigned's
                                // operand
    int shared;                 // UNS_DIVCONST: a later % takes its div's
                                // remainder, so it stays a div
} UnsGroup;

// One line of code.
// It is a label alone (opP NULL), or an instruction, or a word of data (opP
// "", argP its expression), or a line of an __asm statement (raw set, opP
// its whole text, argP NULL), or a comment (commentP set, labelP and opP
// NULL), which no rule sees.
// An instruction or a data word is decoded as it is appended (ir.c) into its
// row of the opcode table and its operand's record, which follow its text
// whenever a rule changes it (emitSetInsn), and the tree node gen.c was
// generating.
typedef struct Insn
{
    const char *labelP;
    const char *opP;            // the mnemonic, "lac" or "jmp i", or ""
                                // for data
    const char *argP;           // the operand, or NULL
    int isSkip;                 // it may skip the next instruction
    int deleted;
    struct Insn *nextP;
    int raw;                    // an __asm line, 1 one word, 2 none, as
                                // the block's local and endloc, never
                                // rewritten, merged or deleted
    AsmUse *usesP;              // the C objects a raw word names
    int flags;                  // INSN_KEEP, INSN_TAIL, INSN_PARK,
                                // INSN_FACTORED, INSN_ADDR, INSN_DYING
    const char *commentP;       // a comment's text, written after "// "
    const OpInfo *infoP;        // its opcode's row, or NULL for a label,
                                // a comment or an __asm line
    const Operand *operandP;    // its operand's record, or NULL for none
    Node *nodeP;                // the tree node it computes, or NULL
    const char **targetsPP;     // a jump table's jmp i, the table's labels,
                                // which gen.c records for ir.c's flow
                                // graph
    int targetCount;
    int afterSkip;              // the word before it may skip it, so no pass
                                // may delete it, set by opt.c each round
    UnsGroup *unsP;             // the unsigned group it starts, or NULL
    int weight;                 // how often it runs, for bank 0's room,
                                // as 8 to the power of its innermost
                                // loop's depth, stamped above -O0 by
                                // loopsWeigh, or 0 unstamped, taken as 1
} Insn;

// What the peephole pass may do.
// The driver sets them from -O0, -O and -Os.
// The control switches are for testing only, each breaking one rule on
// purpose.
extern int gEmitFacts;          // the AC and IO facts, off under -O0
extern int gEmitJumps;          // the skip and jump rules, off under -O0
extern int gEmitPartHeld;       // control: a word dap or dip stored part of
                                // taken to hold what AC does
extern int gEmitKeepFacts;      // control: memory facts kept over a store
                                // through a pointer
extern int gEmitNoInvert;       // control: a skip's jmp deleted, the skip
                                // left as it was
extern int gEmitIgnoreKeep;     // control: INSN_KEEP ignored
extern int gEmitRegCopyFacts;   // lia and lai copy one register's fact to
                                // the other, as the IO parking does,
                                // cleared with it by -fno-io-park
// Nonzero for a word no fact may be kept about.
// gen.c sets it for a program with a break handler, NULL otherwise.
extern int (*gEmitSharedP)(const char *wordP);
// The flags every instruction appended gets, gen.c's INSN_KEEP while it
// generates an expression reading or writing a volatile object.
extern int gEmitFlags;

void emitBegin(void);
void emitLabel(const char *labelP);
void emitOp(const char *opP, const char *argP);
void emitSkip(const char *opP, const char *argP);
void emitTail(const char *labelP);
void emitWord(const char *textP);
void emitRaw(const char *textP, int words, AsmUse *usesP);
void emitComment(const char *textP);
Insn *emitCommentHold(void);
void emitCommentDrop(Insn *heldP);
Insn *emitLast(void);
void emitSetInsn(Insn *iP, const char *opP, const char *argP);
void emitRenameArg(Insn *iP, const char *argP, const char *baseP);
void emitLabelAfter(Insn *afterP, const char *labelP);
Insn *emitInsertAfter(Insn *afterP, const char *opP, const char *argP);
Insn *emitEnd(void);
int emitPeephole(Insn *firstP);
int emitJumpRules(Insn *firstP);
const char *emitInvertedSkip(const Insn *iP);
void emitWriteCode(FILE *outP, Insn *firstP);
int emitTime(const Insn *iP);

#endif
