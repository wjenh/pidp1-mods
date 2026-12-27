// frames.h - c1's frame sharing.
// Each function's frame words are given slots by the frame liveness, two
// words never live at once sharing one.
// A search places them, and either proves its minimum or stops at a step
// limit.
// Each bank's frames then share one area, by the call graph.

#ifndef FRAMES_H
#define FRAMES_H

#include <stdio.h>

#include "gen.h"

// Frame sharing, on by default.
// -fno-share clears it, and every frame is then written a word each, as
// layout.c lays it out.
extern int gFramesShare;
// -share-steps, the placements the search can try in one graph.
extern long gFramesSteps;
// A control that makes an escaped block live only where the frame liveness
// says, not from where the code first names it.
// A store through a pointer can then write a word that shares its slot.
extern int gFramesNoEscapeRange;
// A control that makes a char-sized scalar whose address escapes share
// slots as any word does.
// Its word's high half can then hold another value's bits.
extern int gFramesByteShared;
// Controls of the bank's sharing, each dropping one of its rules:
// - -fcontrol-share-no-call-edges, no edge at a call from the caller's
//   automatics.
// - -fcontrol-share-run-split, a member of a cycle's words placed one by
//   one, not as its frame's block.
// - -fcontrol-share-cycle-no-edges, no edge at a call within the caller's
//   cycle.
// - -fcontrol-share-break-main, the break level's words placed as main's.
// - -fcontrol-share-no-tail-return, the return word not live after a tail
//   call written as an overlay call.
// - -fcontrol-share-no-inlined-ptr, an inlined callee's calls through
//   pointers not taken as its caller's.
extern int gFramesNoCallEdges;
extern int gFramesNoTailReturn;
extern int gFramesNoInlinedPtr;
extern int gFramesRunSplit;
extern int gFramesCycleNoEdges;
extern int gFramesBreakMain;
// The control -fcontrol-push-short of the saved run.
// It places F<n>z one slot before the run's end, so a push misses the run's
// last word.
extern int gFramesPushShort;
// The bank's copies coalesced, cleared by -fno-coalesce.
// The control -fcontrol-coalesce-interfering puts a copy's two words on one
// slot though they meet, where only an edge between two functions' words,
// a call's, keeps them apart.
extern int gFramesCoalesce;
extern int gFramesCoalesceInterfering;

// The control -fcontrol-uninit-no-paths, warning "may be used
// uninitialized" from the single set alone, with no path's constants
// followed.
extern int gFramesUninitNoPaths;
// The control that has the warning take a call that can enter the function
// again as writing its variables.
extern int gFramesUninitCallWrites;

void framesWarnUninit(FuncInfo *fnP);
void framesColor(FuncInfo *fnP);
void framesDumpReserve(const FuncInfo *fnP);
void framesShare(int bankCount, int single);
int framesInArea(const FuncInfo *fnP);
extern int gFramesJdaSplitMerged;
extern int gFramesJdaMoveRun;
// A first parameter's coalesced group moved to the jda entry word, cleared
// by -fno-jda-group, and its control -fcontrol-jda-group-moved.
extern int gFramesJdaGroup;
extern int gFramesJdaGroupMoved;
int framesTakeWord(FuncInfo *fnP, const char *labelP, int gain);
int framesMerged(const FuncInfo *fnP, const char *labelP);
const FrameSlot *framesEntryWord(FuncInfo *fnP, const char *labelP, int *countP);
void framesWriteArea(FILE *outP, int bank);
void framesMapLine(FILE *outP, int bank);
void framesDumpWrite(FILE *outP);

#endif
