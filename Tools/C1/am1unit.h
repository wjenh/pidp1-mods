// am1unit.h - the am1 files on c1's command line, assembled and placed as
// one unit whose global labels an __asm block names bare.

#ifndef AM1UNIT_H
#define AM1UNIT_H

#include <stddef.h>
#include <stdio.h>

struct FuncInfo;

void unitAddFile(const char *argP);
int unitCount(void);
int unitScan(void);
void unitCheckOutput(const char *outPathP, const char *includeRootP);
void unitWriteText(FILE *outP);
int unitReadSymbols(const char *symPathP);
void unitSetWords(int words);
int unitWords(void);
const char *unitLabel(const char *nameP, size_t len);
const char *unitNames(void);
int unitNamedBy(struct FuncInfo *fnP);
int unitNamed(void);
void unitCheckLevels(void);
void unitWarnUnnamed(int bank);

#endif
