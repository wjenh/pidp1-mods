// condition.h - ENABLE, and the functions that signal.

#ifndef _CONDITION_H
#define _CONDITION_H

#include "tree.h"

#define UNWIND_CONDITION 014        // SS$UNW, the condition value that an unwind gives to handlers
#define HANDLER_FORMALS 3

Node *parseSignalFunction(struct Compiler *compP, const Symbol *symbolP, SourcePos pos);
void parseEnable(struct Compiler *compP, SourcePos pos, NodeList *actionsP);
void checkEnable(struct Compiler *compP, const Routine *routineP);
void linkEnable(struct Compiler *compP, Node *enableP);
bool isUnwindName(const char *nameP);

#endif
