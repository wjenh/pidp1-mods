// opt.h - c1's passes on the intermediate form.
// They are constant and copy propagation, with the machine's arithmetic
// they fold by, the dead code, the common subexpressions, and the counts
// -opt-counts reports.

#ifndef OPT_H
#define OPT_H

#include <stdio.h>

#include "emit.h"

// The rules -opt-counts counts, in the order it writes them.
typedef enum OptRule
{
    OPT_LOAD_DELETED,           // a load of what the register holds
    OPT_STORE_DELETED,          // a store of what the word holds
    OPT_LOAD_CONSTANT,          // a load of a known word made cla, cli, law
    OPT_FOLDED,                 // AC's operation folded to cla or law
    OPT_SKIP_NEVER,             // a skip that never skips, deleted
    OPT_SKIP_ALWAYS,            // one that always skips, with what it skips
    OPT_BLOCK_UNREACHED,        // the instructions of a block no edge reaches
    OPT_DEAD_DELETED,           // an instruction whose every write is dead
    OPT_ADD_SWAPPED,            // `dac a; lac b; add a` made add b, a dead
                                // after it
    OPT_ZERO_DZM,               // `cla; dac x` made dzm x, AC dead after it
    OPT_CONST_PAIR,             // `lac [k]; and [m]` made one load of k & m,
                                // or ior, xor, add, sub
    OPT_CMA_CANCELED,          // `cma; cma` deleted
    OPT_COPY_DELETED,           // a lia or lai of the bits the other
                                // register holds already
    OPT_CSE_REUSED,             // a run made lac t, its value reused
    OPT_CSE_STORED,             // a dac t after a run whose value is reused
    OPT_RANGE_MUL_NORMALIZE,    // a product's add [0] deleted, never -0
    OPT_RANGE_NORMALIZE,        // any other add [0] of a value never -0
    OPT_RANGE_MUL_SHIFTED,      // a multiply by a constant made shifts
    OPT_RANGE_COMPARE,          // a comparison's szo and cma deleted
    OPT_RANGE_UNSIGNED_WRAP,    // an unsigned add's or subtract's wrap
                                // deleted, or its flag clear
    OPT_RANGE_UNSIGNED_SHORT,   // an unsigned's wide sequence made a short
                                // form, its operands below 2^17
    OPT_RANGE_MOD_POW2,         // an int's % by 2^k made an and, its
                                // dividend 0 or more
    OPT_RANGE_DIV_CONST,        // a / by a constant made a multiply, its
                                // dividend's range having one
    OPT_RANGE_CLA_ZERO,         // a cla where AC is +0 already, as on the
                                // way a sza skips
    OPT_RANGE_SKIP,             // any other skip the ranges decide
    OPT_LOOP_STEPPED,           // a word computed from a loop's counter
                                // made a word stepped beside it
    OPT_LOOP_END_SAS,           // a loop's end test made sas on such a word
    OPT_LOOP_END_ISP,           // a loop's end test made an isp count
    OPT_LOOP_INDIRECT_COPY,     // an indirection through a copy of a word
                                // made through the word itself
    OPT_LOOP_INVARIANT,         // a run no turn of a loop changes, computed
                                // once before the loop
    OPT_LOOP_UNROLLED,          // a counted loop's body copied, its test
                                // made once a group of turns (-O)
    OPT_SHARE_SAVED,            // frame words a function's slots save
                                // (frames.c)
    OPT_SHARE_GAP,              // slots over the bound where the search
                                // stopped at its step limit
    OPT_PUSH_DROPPED,           // words a push of a saved run leaves out,
                                // counted at each push or call
    OPT_CYCLE_TAIL,             // a call to another member of the cycle
                                // made a tail call
    OPT_IO_PARKED,              // a value kept in IO, its dac and lac made
                                // lia and lai
    OPT_COPY_COALESCED,         // a copy's two words on one slot, its dac
                                // deleted (frames.c)
    OPT_CONST_PARAM,            // a parameter known from the entry, every
                                // call storing one constant in it
    OPT_JDA_FUNCS,              // a function whose entry takes its first
                                // argument by jda (gen.c)
    OPT_JDA_CALLS,              // a call's dac and jsp made one jda
    OPT_PARK_COALESCED,         // a value the IO parking left to coalescing,
                                // whose word coalescing merged
    OPT_INLINE_ONCE,            // a call of a function called from one place
                                // written as its body (inline.c)
    OPT_INLINE_SMALL,           // one of a callee no bigger than its call
    OPT_INLINE_HINT,            // one of a function declared inline
    OPT_INLINE_SPEED,           // one of -O's small callees
    OPT_INLINE_DROPPED,         // a function every call of which is inlined,
                                // not written
    OPT_PRINTF_SPLIT,           // a printf, sprintf or fprintf call written
                                // as the library's entries (pfsplit.c)
    OPT_PRINTF_ENGINE_DROPPED,  // 1 when the program reaches no format
    OPT_STRING_TAILS,           // a string literal written as another's
                                // tail, its text ending that one's
    OPT_STRING_WORDS,           // the words the tails save
    OPT_TAIL_MERGED,            // a path's tail given up to another path's
                                // copy of it, a jmp in its place
                                // (factor.c)
    OPT_TAIL_WORDS,             // the words the functions lost to it, the
                                // jump rules after it included
    OPT_FACTORED,               // a routine made of a sequence's copies (-Os)
    OPT_FACTOR_CALLS,           // a copy made a call of its routine
    OPT_FACTOR_WORDS,           // the words the bank's functions lost to
                                // the routines, theirs counted
    OPT_FACTOR_STEPS,           // the windows the search looked at
    OPT_NORETURN_FUNCS,         // a function found never to return
                                // (callgraph.c)
    OPT_LOOP_END_GUARD,         // a variable bound's end test made an isp
                                // count, guarded
    OPT_LOOP_WORD_STEPPED,      // an address stepped by an invariant word,
                                // its counter's step
    OPT_LOOP_END_PTR,           // that counter's end test made the stepped
                                // address's against its end's address
    OPT_SKIP_COMBINED,          // a comparison written in its other order
                                // for a combined skip (gen.c)
    OPT_EQ_CONST_NORMAL,        // an add [0] left out before a compare
                                // with a nonzero constant
    OPT_EQ_SWAPPED,             // == or != with its simple operand
                                // second
    OPT_ELEM_OPERAND,           // an element read as its operation's
                                // operand
    OPT_RANGE_MUL_TWO_STEP,     // of OPT_RANGE_MUL_SHIFTED, those in two
                                // shift steps (loops.c)
    OPT_OPERAND_CONST,          // an operand naming a word known constant
                                // made its literal, or the operation of
                                // +0 deleted
    OPT_LOAD_IO,                // a load of a word IO holds made lai
    OPT_SYM_OFFSET,             // an address literal and an add of an
                                // offset made one literal
    OPT_CSE_HELD,               // a class reused from the temporary its
                                // computing runs store it in
    OPT_LOOP_ENTERED,           // a loop of a known count entered at its
                                // body's top (loops.c)
    OPT_LOOP_TRADE,             // a rewrite the default took for time,
                                // at a cost in words
    OPT_NZ_STATIC_OWN,          // a static or static array found never -0
                                // by its stores, where memory may be
                                // (negzero.c)
    OPT_LOOP_INV_LOAD,          // a hoisted run that loads through a
                                // pointer (loops.c)
    OPT_AND_PAIR,               // `and [a]; and [b]` made one and of a & b,
                                // and an and [0] made cla
    OPT_BYTE_REUSE,             // a byte address's split made a copy of an
                                // earlier one's word, IO kept
    OPT_BYTE_RELOAD,            // a char loaded again through an unchanged
                                // address taken from AC or a word holding
                                // it
    OPT_ROUND_DROPPED,          // jsp __frnd before another rounding, or
                                // a store that rounds, deleted
    OPT_FLOAT_RELOAD,           // jsp __fld of the double jsp __fst has
                                // just stored, or a float's, deleted
    OPT_FLOAT_INLINE,           // jsp __fld or __fst of a named double
                                // made its six words, under -O
    OPT_BYTE_RELOAD_TEMP,       // a char loaded again made lac t of a
                                // temporary, under -O
    OPT_SKIP_JMP_NEXT,          // a skip and the jmp it passes over, to
                                // the next word, deleted
    OPT_TEST_THREADED,          // a jmp sent past a test the range facts
                                // on its way decide (loops.c)
    OPT_ADD0_NEXT,              // an add [0] just before an add or a mul,
                                // deleted
    OPT_COPY_RENAMED,           // a copy into a temporary whose reads
                                // were made the word copied's
    OPT_RANGE_SAR_ZERO,         // an int's sar of a value 0 or more below
                                // 2^n made cla (loops.c)
    OPT_POST_STEP,              // an access through *p++ made through p,
                                // p's step after it or dropped
    OPT_PART_TRIMMED,           // the masks and turns before a dap or dip
                                // that it ignores, deleted or made one turn
    OPT_PART_FILLED,            // a lac, an and or ior and a dac of one word
                                // that clear or set a part, made cla or
                                // law i 0 and a dap or dip
    OPT_RULE_COUNT
} OptRule;

struct DfFunc;
struct GenRun;
struct FuncInfo;

// One of gen.c's value runs as the common subexpressions and the loop
// passes of loops.c see it.
typedef struct OptRun
{
    const struct GenRun *genP;
    int first;                  // its first site and its last, -1 for none
    int last;
    int words;
    int time;
    int ok;                     // in one block, and doing only what a run
                                // may (cseRunOk)
    int cls;                    // its class, -1 none
    int readsOwn;               // it reads AC, IO or one of the function's
                                // temporaries before writing it
    int exact;                  // a variable of its tree is read from no
                                // word, only a constant or another word
                                // in its code standing for it, so its
                                // class takes only runs of the same code
    unsigned long *readsP;      // what it reads before writing it, except
                                // the registers and temporaries, as DfWord
                                // sets
    unsigned long *writesP;     // what it may write
} OptRun;

// The passes' switches (-fno-propagate, -fno-dead-code, -fno-cse) and
// -opt-counts.
extern int gOptPropagate;
extern int gOptDeadCode;
extern int gOptCse;
extern int gOptCounts;
// Control: the facts take -0 and +0 as one value, which they are not.
extern int gOptFoldNegZero;
// Control: an address-taken word of the function's frame judged by its
// direct loads alone, so a store read only through a pointer is deleted.
extern int gOptDeadIgnoreEscape;
// Control: a run takes part in the common subexpressions though a load
// the propagation deleted in it does not hold, so a value is reused
// after the word it was computed from changed.
extern int gOptCseStaleLoads;
// Control: a run whose value the dead code deleted still takes part, so what
// is left of it is reused as the value.
extern int gOptCseDeadRuns;
// Control: a program with no room keeps its inline double loads and stores.
extern int gOptFloatInlineKeep;
// The IO parking.
// -fno-io-park clears it.
// Its control takes a read or a write of IO between the store and a load
// as free, so a parked value is lost.
extern int gOptIoPark;
extern int gOptParkOverIo;
// A value stored only to be added to the next load has its add's operands
// swapped.
// -fno-add-swap clears it.
// Its control, -fcontrol-add-swap-live, does not ask the stored word's
// liveness, so a value read again later is lost.
extern int gOptAddSwap;
extern int gOptAddSwapLive;
// A zero stored with AC dead after it, `cla; dac x`, is made dzm x.
// -fno-dzm clears it.
// Its control, -fcontrol-dzm-live, does not ask AC's liveness, so a zero
// read again from AC is lost.
extern int gOptDzm;
extern int gOptDzmLive;
// The small folds.
// A constant load and an operation on a constant are made one load, which
// -fno-const-pair clears.
// A `cma; cma` pair is deleted, which -fno-cma-cancel clears.
// The propagation deletes a register copy of what the other register holds
// already, which -fno-copy-delete clears.
extern int gOptConstPair;
extern int gOptCmaCancel;
extern int gOptCopyDelete;
// Two ands of pool literals one after another are made one and of the masks
// combined, and an and [0] is made cla.
// A word whose two halves are cleared together then becomes dzm.
// -fno-and-pair clears it.
// Its control, -fcontrol-and-pair-ior, combines the masks by ior, so a half
// meant to be cleared is kept.
extern int gOptAndPair;
extern int gOptAndPairIor;
// A small fold whose pair straddles a run's edge marks the run changed, in
// runsSplit, so the common subexpressions never take it for its expression.
// Its control, -fcontrol-pair-runs-kept, leaves such a run unmarked, so a
// run ending and [04] is reused for one ending and [020].
extern int gOptPairRunsKept;
// Under -O, a byte address split again is made a copy of the earlier
// split's word, IO kept.
// This needs every path to have passed a split of it with nothing since
// writing its operands, its word's temporary or IO.
// -fno-byte-reuse clears it.
// Its control, -fcontrol-bytereuse-ignore-io, leaves IO's writes out, so
// the half is read from an IO a multiply wrote.
extern int gOptByteReuse;
extern int gOptByteReuseNoIo;
// Above -O0, a char loaded again through an unchanged address is taken from
// AC or a word holding it.
// This needs every path to have passed a load of it with nothing since that
// may write the address or a word a pointer reaches.
// -fno-byte-reload clears it.
// Under its control, -fcontrol-byte-reload-stale, a write between the loads
// to a word a pointer reaches ends nothing, so the second load reads the
// char the first saw.
extern int gOptByteReload;
extern int gOptByteReloadStale;
// Under -O, a char loaded again that no word holds, its address unchanged,
// is kept in a temporary by dac t after the loads that reach it and read by
// lac t.
// -fno-byte-reload-temp clears it.
// Its control, -fcontrol-byte-reload-temp-first, puts dac t after the first
// such load alone, so a path through another reads a stale t.
extern int gOptByteReloadTemp;
extern int gOptByteReloadTempFirst;
// Above -O0, a skip that only reads, and the jmp it passes over to the
// labels just after it, are deleted, since both paths reach the same word.
// -fno-jmpnext clears it.
extern int gOptJmpNext;
// The most rounds of the passes over one function, OPT_ROUNDS by default.
// The developer option -opt-rounds N sets it, for a test of what follows
// the cap.
// When the rounds reach it, the passes that only delete run on, under
// gOptJmpNext, until nothing changes.
extern int gOptRounds;
// Under -O, a copy `lac W; dac T` into a temporary has T's reads made W's
// where every path has passed the copy with neither written since and T is
// then dead after it.
// The dead code then takes the copy.
// -fno-copy-rename clears it.
extern int gOptCopyRename;
// A test fault that renames a copy's indirect reads through any word, in a
// program of several banks also, and does not note them in the generation
// for bank 0, so a static in another bank is gone through.
// -fcontrol-copy-rename-any-bank sets it.
extern int gOptCopyRenameAnyBank;
// Above -O0, an access through *p++, p a word of the function's frame, is
// made through p before p's step, with no temporary.
// -fno-post-step clears it.
extern int gOptPostStep;
// A test fault that moves the step though p is read before the access is
// done or AC is needed after it.
// -fcontrol-post-step-any sets it.
extern int gOptPostStepAny;
// Above -O0, the masks, turns and shifts of AC before a dap or a dip are
// deleted, or made one turn, where the part stored is the same and AC is
// dead after it.
// -fno-part-trim clears it.
extern int gOptPartTrim;
// A test fault that trims though AC is needed after the store.
// -fcontrol-part-trim-live sets it.
extern int gOptPartTrimLive;
// Above -O0, lac x; and [0770000]; dac x is made cla; dap x, and the same
// with [07777] and with ior, where AC is dead after it.
// -fno-part-fill clears it.
extern int gOptPartFill;
// A test fault that makes it though AC is needed after the store.
// -fcontrol-part-fill-live sets it.
extern int gOptPartFillLive;
// Above -O0, an add [0] just before an add or a mul is deleted once the
// rounds are done, since either makes a -0 operand +0 itself.
// -fno-add0-next clears it.
extern int gOptAdd0Next;
// An operand naming a word known constant is made the constant's literal,
// which -fno-operand-const clears.
// A load of a word IO holds is made lai, which -fno-lai-load clears.
// An address literal and the add of an offset after it are made one
// literal, which -fno-sym-offset clears.
extern int gOptOperandConst;
extern int gOptLaiLoad;
extern int gOptSymOffset;
// A class whose computing runs store their value in one temporary that
// still holds it at every reuse is read from that temporary, with no store
// added.
// -fno-addr-held clears it.
// Its control, -fcontrol-addr-reuse-stale, takes the temporary as holding
// the value though a store between rewrites it.
extern int gOptAddrHeld;
extern int gOptAddrHeldStale;
// A dying value copied into a frame word is left to coalescing, and parked
// once the frames are shared only if coalescing did not take it.
// -fno-park-coalesce clears it.
// Under its control, -fcontrol-park-late-merged, the late parking parks it
// though coalescing merged its word, so the copy's word is never written.
extern int gOptParkCoalesce;
extern int gOptParkLateMerged;

// The machine's arithmetic on 18-bit words (the F15D handbook), for the
// facts.
// Each returns nonzero when it gives a result, in *resultP.
// An add or a subtract also says whether it sets the overflow flag, and
// gives no result where the handbook leaves the flag in doubt.
int optAdd(unsigned long a, unsigned long b, unsigned long *resultP, int *overflowP);
int optSub(unsigned long a, unsigned long b, unsigned long *resultP, int *overflowP);
unsigned long optIndex(unsigned long a);
int optShift(const char *opP, unsigned long a, int count, unsigned long *resultP);
int optLogic(const char *opP, unsigned long a, unsigned long b, unsigned long *resultP);
// Nonzero for a skip, named as an instruction's table entry names it, that
// only reads AC, IO or its operand.
int optSkipReadsOnly(const char *nameP);

// A snapshot of a function's list and of the passes' state, taken before a
// trial rewrite (loops.c) and put back when the rewrite does not pay.
typedef struct OptSnap OptSnap;

void optFloatAllow(int on);
int optFloatAllowed(void);
void optFloatReset(void);
int optFloatMade(void);
void optFunction(const char *nameP, int fn, Insn *codeP);
void optRounds(const char *nameP, int fn, Insn *codeP);
OptSnap *optSnapTake(Insn *codeP);
void optSnapRestore(OptSnap *sP);
void optSnapFree(OptSnap *sP);
void optNoteTemp(const char *nameP);
void optCountsWrite(FILE *outP);
void optCountsSet(const char *nameP, int rule, long value);
void optCountsAdd(const char *nameP, int rule, long value);
int optParkMarked(const Insn *codeP);
int optParkLate(const char *nameP, int fn, Insn *codeP, const struct FuncInfo *fnP);
int optCallReadsNoIo(const Insn *iP);
void optAvailForDump(struct DfFunc *dP);
OptRun *optRuns(struct DfFunc *dP, int *countP);
void optRunsFree(OptRun *runsP, int count);
int optSameRun(const struct GenRun *aP, const struct GenRun *bP);

#endif
