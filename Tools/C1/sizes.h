// sizes.h - -size, Unix size's line in words, measured by am1.
// The writers of the program's .am1 mark where its data and bss lines start
// and end.
// sizes.c reads the marks back with am1's listing and origin map.

#ifndef SIZES_H
#define SIZES_H

#include <stdio.h>

#include "gen.h"

// The kinds of words a mark starts.
enum
{
    SIZE_TEXT,
    SIZE_DATA,
    SIZE_BSS
};

// A program's figures, in words.
// text, data and bss are the words am1 placed in core, each by the kind
// of its line.
// overlays is the words on the drum.
// windows is the words of the windows the overlays load into.
// highest is each bank's highest address as am1 -S gives it, -1 for a bank
// it does not list.
// stackAt is the address of bank 0's recursion stack, the label __stack,
// or -1 when the program has none there.
typedef struct SizeCounts
{
    long text;
    long data;
    long bss;
    long overlays;
    long windows;
    int highest[MAX_BANKS];
    long stackAt;
} SizeCounts;

void sizeMarksOn(void);
void sizeMark(FILE *outP, int kind);
int sizeMeasure(const char *am1P, const char *lstP, const char *mapP, const char *outP, SizeCounts *cP);
void sizeWrite(FILE *outP, const SizeCounts *cP, long stackWords, long heapWords, const char *nameP);

#endif
