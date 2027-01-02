// cwrite.h - writing a module as C.

#ifndef _CWRITE_H
#define _CWRITE_H

#include <stdio.h>

#include "tree.h"

// The start of every file that this compiler writes.
#define WRITTEN_MARK "// Written by bliss from "

void writeModule(struct Compiler *compP, Module *moduleP, FILE *outP);

#endif
