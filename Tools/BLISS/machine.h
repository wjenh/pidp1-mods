// machine.h - linkages, and the functions for what the machine does.

#ifndef _MACHINE_H
#define _MACHINE_H

#include "tree.h"

#define MAX_OUTPUTS 2

// What is between the parentheses of a call.
typedef struct Actuals
{
    Node *inputsP;
    int inputs;
    Node *outputsPP[MAX_OUTPUTS];   // NULL for one that is left out
    int outputs;                    // can be more than MAX_OUTPUTS
    SourcePos outputPos;
} Actuals;

void declareLinkages(struct Compiler *compP);
void parseLinkages(struct Compiler *compP);
void parseBuiltins(struct Compiler *compP);
Node *parseMachineFunction(struct Compiler *compP, const Symbol *symbolP, SourcePos pos);
bool isAm1Linkage(const Linkage *linkageP);
const Linkage *linkageOf(struct Compiler *compP, const Node *addressP);
void setLinkage(struct Compiler *compP, SourcePos pos, Object *objectP, const Linkage *linkageP);
void checkLinkage(struct Compiler *compP, SourcePos pos, const Object *objectP, const Object *definedP);
void checkBody(struct Compiler *compP, SourcePos pos, Routine *routineP);
void checkHandlers(struct Compiler *compP);
Node *makeLinkedCall(struct Compiler *compP, SourcePos pos, Node *addressP, const Linkage *linkageP,
    const Actuals *actualsP, bool isNoValue);

#endif
