// psect.h - program sections, which say what bank data and routines are in.

#ifndef _PSECT_H
#define _PSECT_H

#include "tree.h"

void declarePsects(struct Compiler *compP);
void parsePsects(struct Compiler *compP);
const Psect *parsePsectName(struct Compiler *compP);

#endif
