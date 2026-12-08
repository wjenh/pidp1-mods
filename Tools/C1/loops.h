// loops.h - c1's loop passes on the intermediate form, run in optFunction's
// rounds above -O0.
// They are the range facts' rewrites, the induction variables and the
// invariant code, each loop's rewrite tried and kept only when it pays, and
// under -O unrolling.

#ifndef LOOPS_H
#define LOOPS_H

#include "dataflow.h"

// -fno-range turns the range facts' rewrites off.
extern int gLoopsRange;
// A control shifting a -0 operand, so sal keeps the -0 mul would make +0.
extern int gLoopsShiftNegZero;
// A control taking every unsigned group's operands as below 2^17, so a wide
// value gets a short form.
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
// A control tidying each induction trial over the whole function, not over
// its loop's region (loops.c's IvRegion).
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
// -fno-loop-entry has the way into a loop of a known count, its end test
// made an isp count (-(turns + 1)) or a sas, pass the test.
// The default enters the body at its top instead (an isp count then
// -(turns)).
extern int gLoopsEnter;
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
// -fno-unroll turns unrolling off; it runs under -O alone.
extern int gLoopsUnroll;
// A control unrolling an isp-counted loop without its turns left over, so it
// runs short by the trip count's remainder.
extern int gLoopsUnrollNoRest;

// A cla where the range facts give AC +0 already is deleted, in the last
// rounds only (-fno-cla-zero clears it).
// Its control (-fcontrol-cla-zero-mz) deletes one where AC may be -0 too.
extern int gLoopsClaZero;
extern int gLoopsClaZeroMz;
// A multiply by 2^m (2^n + 1) or 2^m (2^n - 1), m at least 1, as two shift
// steps around an add or a subtract (-fno-mul-two-step clears it).
extern int gLoopsMulTwoStep;
// A jmp whose way on passes a test the range facts on the way in decide is
// sent past it, in the last rounds only, after the range facts' rewrites
// (-fno-thread-test clears it, and -fno-range turns it off with them).
// Its control (-fcontrol-thread-live-reg) sends one on though a register
// the walk writes is live past it and holds another value there.
extern int gLoopsThread;
extern int gLoopsThreadLiveReg;

int loopsRanges(DfFunc *dP, long *countsP, int clears);
int loopsIndirectCopy(DfFunc *dP, long *countsP);
int loopsThread(DfFunc *dP, long *countsP);
void loopsBegin(void);
int loopsInduction(const char *nameP, int fn, Insn *codeP, long *countsP);
int loopsInvariant(const char *nameP, int fn, Insn *codeP, long *countsP);
int loopsUnroll(const char *nameP, int fn, Insn *codeP, long *countsP);
void loopsWeigh(const char *nameP, int fn, Insn *codeP);

#endif
