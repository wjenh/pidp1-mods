// t340lit.h - the packing of a __type340 literal, Type 340 character codes
// three to a word as am1's type340 directive packs them.

#ifndef T340LIT_H
#define T340LIT_H

#include "diag.h"

int t340Pack(const unsigned short *textP, int len, unsigned int *wordsP, const SrcLoc *locP);

#endif
