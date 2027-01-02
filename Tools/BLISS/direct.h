// direct.h - what is written as machine instructions.

#ifndef _DIRECT_H
#define _DIRECT_H

#include "tree.h"

bool isAm1Operand(const Node *nodeP);
bool isInReach(const Routine *routineP, const Node *addressP);
Am1Part *makeMachineText(struct Compiler *compP, const Routine *routineP, const Node *nodeP, Object *valueP);
Node *parseAm1Function(struct Compiler *compP, const Symbol *symbolP, MachineCode code, SourcePos pos);

#endif
