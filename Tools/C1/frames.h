// frames.h - c1's frame sharing.
// Each function's frame words are given slots by the frame liveness, two
// words never live at once sharing one, by a search that proves its minimum
// or stops at a step limit; then each bank's frames share one area, by the
// call graph.

#ifndef FRAMES_H
#define FRAMES_H

#include <stdio.h>

#include "gen.h"

// -fno-share clears it, every frame then written a word each, as layout.c
// lays it out.
extern int gFramesShare;
// -share-steps, the placements the search may try in one graph.
extern long gFramesSteps;
// Control: an escaped block live only where the frame liveness says, not
// from where the code first names it, so a store through a pointer may
// write a word that shares its slot.
extern int gFramesNoEscapeRange;
// Control: a char-sized scalar whose address escapes shares slots as any
// word does, so its word's high half may hold another value's bits.
extern int gFramesByteShared;
// Controls of the bank's sharing, each dropping one of its rules.
// They are no edge at a call from the caller's automatics
// (-fcontrol-share-no-call-edges); a member of a cycle's words placed one
// by one, not as its frame's block (-fcontrol-share-run-split); no edge at
// a call within the caller's cycle (-fcontrol-share-cycle-no-edges); the
// break level's words placed as main's (-fcontrol-share-break-main).
extern int gFramesNoCallEdges;
extern int gFramesRunSplit;
extern int gFramesCycleNoEdges;
extern int gFramesBreakMain;
// Control of the saved run (-fcontrol-push-short), F<n>z one slot before
// the run's end, so a push misses the run's last word.
extern int gFramesPushShort;
// The bank's copies coalesced (-fno-coalesce clears it).
// The control (-fcontrol-coalesce-interfering) puts a copy's two words on
// one slot though they meet, where only an edge between two functions'
// words (a call's) keeps them apart.
extern int gFramesCoalesce;
extern int gFramesCoalesceInterfering;

// A control (-fcontrol-uninit-no-paths) warning "may be used uninitialized"
// from the single set alone, with no path's constants followed.
extern int gFramesUninitNoPaths;

void framesWarnUninit(FuncInfo *fnP);
void framesColor(FuncInfo *fnP);
void framesDumpReserve(const FuncInfo *fnP);
void framesShare(int bankCount, int single);
int framesInArea(const FuncInfo *fnP);
extern int gFramesJdaSplitMerged;
extern int gFramesJdaMoveRun;
int framesTakeWord(FuncInfo *fnP, const char *labelP, int gain);
int framesMerged(const FuncInfo *fnP, const char *labelP);
const FrameSlot *framesEntryWord(FuncInfo *fnP, const char *labelP, int *countP);
void framesWriteArea(FILE *outP, int bank);
void framesMapLine(FILE *outP, int bank);
void framesDumpWrite(FILE *outP);

#endif
