// declare.h - declarations.

#ifndef _DECLARE_H
#define _DECLARE_H

#include "tree.h"

bool isDeclaration(int code);
void parseDeclaration(struct Compiler *compP, NodeList *actionsP);
void parseSwitches(struct Compiler *compP);
unsigned defaultSwitches(void);
void startDirect(struct Compiler *compP);
bool isDirectHere(const struct Compiler *compP);
bool findSwitch(const struct Compiler *compP, const char *nameP, bool *isSetP);

#endif
