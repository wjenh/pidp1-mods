// factor.h - c1's space rewrites on the finished code.
// Tail merging within a function, and procedural abstraction across a bank's
// functions under -Os.

#ifndef FACTOR_H
#define FACTOR_H

#include "gen.h"

// -fno-tail-merge clears it.
extern int gFactorTailMerge;
// Control: the word before a copy's tail may be a skip, which then skips
// the jump that replaces the tail instead of the tail's first instruction.
extern int gFactorTailSkipBefore;
// Procedural abstraction, under -Os only; -fno-factor clears it.
extern int gFactorAbstract;
// -factor-steps N: the windows the search may look at before it stops.
extern long gFactorSteps;
// Control: every routine entered by jsp, AC taken as dead at each copy's
// start, so a sequence that reads AC first reads the jsp's return word.
extern int gFactorAcDead;
// Control: copies inside a loop taken as any other (normally refused), so
// a loop's turns pay the routine's call and return.
extern int gFactorInLoops;

void factorTailMerge(FuncInfo *fnP);
void factorAbstract(void);
void factorProgram(void);

#endif
