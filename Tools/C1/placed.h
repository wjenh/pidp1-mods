// placed.h - the __asm blocks outside functions, each at the address its
// #pragma address gives.

#ifndef PLACED_H
#define PLACED_H

#include <stdio.h>

#include "diag.h"
#include "emit.h"
#include "gen.h"
#include "tree.h"

// The lines around the blocks in the .am1, which let a measure of the
// program's own words leave the blocks out.
#define PLACED_MARK "//c1-placed"
#define PLACED_MARK_END "//c1-placed end"

// A break's words, in the machine's bank 0, are 0 to this one.
// Under sbs16 each channel with a handler has four such words, from 4 times
// its number.
// With a home bank sbs.am1's __sbbrg writes a bridge to its __brk as well,
// from the second number (__SBBRG).
// The third is the bridge's first word where a handler leaves.
#define PLACED_BREAK_LAST 03
#define PLACED_BRIDGE_FIRST 07751
#define PLACED_BRIDGE_LEAVE 07754
// The runs of words placedBreakRun knows, each channel's and the bridge.
#define PLACED_BREAK_RUNS (SBS_CHANNELS + 1)

// One placed block.
// bank is c1's number for it, which is 0 for the home bank, as everywhere in
// banks.c.
typedef struct Placed
{
    Node *nodeP;                // its N_ASM
    SrcLoc loc;                 // the pragma's
    int fileIndex;              // the file it is in, for its names
    int given;                  // the bank the pragma names
    int bank;
    int first;                  // its first word's address in the bank
    int last;                   // its last word's, its constants included
    int consts;                 // the words of its constants
    const char *localP;         // its labels, for am1's local
    TextLine *linesP;           // its am1 lines
    AsmUse *usesP;              // the objects and am1 file labels it names
    struct Placed *nextP;
} Placed;

int placedPragma(SrcLoc loc, const char *textP);
void placedTake(SrcLoc loc, Node *nodeP);
void placedNone(void);
void placedInFile(int fileIndex);
Placed *placedList(void);
int placedCount(void);
int placedNames(void);
int placedForceBanks(void);
void placedCheck(void);
Placed *placedCeiling(void);
int placedWords(int bank);
int placedHole(int bank, int start, int end, int *firstP, int *nextP);
int placedAddress(const Placed *pP, int offset);
int placedBreakRun(int k, int *firstP, int *lastP);
void placedWrite(FILE *outP);
void placedMap(FILE *outP);

#endif
