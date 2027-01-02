// structure.h - structures and fields, and references to them.

#ifndef _STRUCTURE_H
#define _STRUCTURE_H

#include "tree.h"

void declareStructures(struct Compiler *compP);
void parseStructures(struct Compiler *compP);
void parseFields(struct Compiler *compP);
void parseShape(struct Compiler *compP, Shape *shapeP);
void parseFieldNames(struct Compiler *compP, Shape *shapeP);
Node *parseReference(struct Compiler *compP, const Symbol *symbolP, Node *addressP);
Node *parseGeneralReference(struct Compiler *compP, const Structure *structureP, SourcePos pos);

#endif
