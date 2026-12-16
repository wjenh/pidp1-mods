// factor.h - c1's space rewrites on the finished code.
// Tail merging within a function, and procedural abstraction across a bank's
// functions under -Os.

#ifndef FACTOR_H
#define FACTOR_H

#include "gen.h"

// Tail merging, which -fno-tail-merge turns off.
extern int gFactorTailMerge;
// A control under which the word before a copy's tail may be a skip, which
// then skips the jump that replaces the tail instead of the tail's first
// instruction.
extern int gFactorTailSkipBefore;
// Procedural abstraction, under -Os only, which -fno-factor turns off.
extern int gFactorAbstract;
// The windows the search may look at before it stops, set by -factor-steps N.
extern long gFactorSteps;
// A control under which every routine is entered by jsp, AC taken as dead
// at each copy's start, so a sequence that reads AC first reads the jsp's
// return word.
extern int gFactorAcDead;
// A control under which copies inside a loop, normally refused, are taken
// as any other, so a loop's turns pay the routine's call and return.
extern int gFactorInLoops;

void factorTailMerge(FuncInfo *fnP);
void factorAbstract(void);
void factorProgram(void);

#endif
