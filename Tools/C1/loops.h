// loops.h - c1's loop passes on the intermediate form, run in optFunction's
// rounds above -O0.
// They are the range facts' rewrites, the induction variables, the invariant
// code and, under -O, unrolling.
// Each loop's rewrite is tried and kept only when it pays.

#ifndef LOOPS_H
#define LOOPS_H

#include "dataflow.h"

// -fno-range turns the range facts' rewrites off.
extern int gLoopsRange;
// A control that shifts a -0 operand, so sal keeps the -0 that mul would
// make +0.
extern int gLoopsShiftNegZero;
// A control that takes every unsigned group's operands as below 2^17, so a
// wide value gets a short form.
extern int gLoopsUnsWide;
// -fno-induction turns the induction variables' pass off, with the
// indirection through a copy.
extern int gLoopsInduction;
// Controls, in order.
// An isp count's entry turn is dropped, so a loop runs one turn short.
// A counter live after its loop is left without its last value.
// A step is deleted though AC, holding its new value, is read after it.
extern int gLoopsIspNoGuard;
extern int gLoopsIvNoLast;
extern int gLoopsIvAcAfterStep;
// A control that tidies each induction trial over the entire function, not
// over its loop's region, IvRegion in loops.c.
extern int gLoopsIvWhole;
// -fno-loopvar keeps a variable bound's end test, which the induction
// variables would otherwise make a guarded isp count.
// Its controls drop the guard, so a loop with no turn runs one, and take a
// bound the loop writes as one it does not.
extern int gLoopsVarBound;
extern int gLoopsVarNoGuard;
extern int gLoopsVarBoundWritten;
// -fno-loopword takes no counter stepped by an invariant word, where the
// induction variables would otherwise step its addresses by that word and
// test one against the address of the counter's end.
// Its control puts that end one word low, so a turn on the last value below
// the end is lost.
extern int gLoopsWordStep;
extern int gLoopsWordOffByOne;
// -fno-loop-entry has the way into a loop of a known count pass the end test,
// which is made an isp count of -(turns + 1) or a sas.
// The default enters the body at its top instead, with an isp count of
// -(turns).
extern int gLoopsEnter;
// -fno-loop-asm keeps the end test of a loop that holds an __asm statement.
// By default a known count is made an isp count there too, where no __asm
// statement of the loop names the counter.
extern int gLoopsAsm;
// -fno-loop-trade has the default take no loop rewrite that costs words
// for time.
extern int gLoopsTrade;
// -fno-invariant turns the invariant code's pass off.
extern int gLoopsInvariant;
// A control making a store in a loop kill no invariant, so a run reading the
// word it stores is computed once before the loop and reads a stale value.
extern int gLoopsInvariantNoKill;
// -fno-invload takes no load through a pointer as invariant.
// By default such a load is invariant when no site of the loop may write a
// word the load may read.
// Its controls take a store through a pointer, or a plain store to a word a
// pointer may reach, as writing none of them, so the load is computed once
// before the loop and reads a stale value.
extern int gLoopsInvLoad;
extern int gLoopsInvLoadOverStore;
extern int gLoopsInvLoadNamedStore;
// -fno-unroll turns unrolling off.
// Unrolling runs under -O alone.
extern int gLoopsUnroll;
// A control that unrolls an isp-counted loop without its leftover turns, so
// the loop runs short by the trip count's remainder.
extern int gLoopsUnrollNoRest;

// A cla is deleted where the range facts give AC +0 already, in the last
// rounds only.
// -fno-cla-zero clears it.
// Its control, -fcontrol-cla-zero-mz, also deletes one where AC may be -0.
extern int gLoopsClaZero;
extern int gLoopsClaZeroMz;
// An int's sar of a value the range facts give as 0 or more and below 2^n,
// n its count, is made cla, which leaves the same +0.
// -fno-range-sar clears it.
extern int gLoopsSarZero;
// An unsigned group's short form takes A from AC at its anchor.
// The anchor is the group's first instruction still in the list, where the
// group must still read AC before it writes it.
// Its control, -fcontrol-uns-anchor-any, takes any anchor.
extern int gLoopsUnsAnchorAny;
// A group is replaced only where the short form leaves what the code after
// it still reads of what the group wrote, its temporaries and IO.
// Its control, -fcontrol-uns-live-any, replaces it whatever is read.
extern int gLoopsUnsLiveAny;
// The short + and - of a small B writes two temporaries, so it is put in only
// where neither holds a value still needed.
// Its control, -fcontrol-uns-scratch-any, puts it in whatever they hold.
extern int gLoopsUnsScratchAny;
// A short +, -, * or step by 1 is put in only where IO is not read after the
// group.
// Its control, -fcontrol-uns-io-any, puts it in though IO is read.
extern int gLoopsUnsIoAny;
// A multiply by 2^m (2^n + 1) or 2^m (2^n - 1), m at least 1, is made two
// shift steps around an add or a subtract.
// -fno-mul-two-step clears it.
extern int gLoopsMulTwoStep;
// A jmp whose way on passes a test that the range facts on the way in decide
// is sent past the test.
// This runs in the last rounds only, after the range facts' rewrites.
// -fno-thread-test clears it, and -fno-range turns it off with them.
// Its control -fcontrol-thread-live-reg sends a jmp on though a register the
// walk writes is live past it and holds another value there.
// Its control -fcontrol-thread-first-only tries only the first block the walk
// does not pass, never one before it.
extern int gLoopsThread;
extern int gLoopsThreadLiveReg;
extern int gLoopsThreadFirstOnly;

int loopsRanges(DfFunc *dP, long *countsP, int clears);
int loopsIndirectCopy(DfFunc *dP, long *countsP);
int loopsThread(DfFunc *dP, long *countsP);
void loopsBegin(void);
int loopsInduction(const char *nameP, int fn, Insn *codeP, long *countsP);
int loopsInvariant(const char *nameP, int fn, Insn *codeP, long *countsP);
int loopsUnroll(const char *nameP, int fn, Insn *codeP, long *countsP);
void loopsWeigh(const char *nameP, int fn, Insn *codeP);

#endif
