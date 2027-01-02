// chars.h - the character functions, whose names begin with CH$.

#ifndef _CHARS_H
#define _CHARS_H

#include "tree.h"

void declareCharFunctions(struct Compiler *compP);
Node *parseCharFunction(struct Compiler *compP, const Symbol *symbolP, SourcePos pos);

#endif
