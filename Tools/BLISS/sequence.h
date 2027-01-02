// sequence.h - a block that stands for a function or a call.

#ifndef _SEQUENCE_H
#define _SEQUENCE_H

#include "tree.h"

// The actions of a block that stands for a function.
typedef struct Sequence
{
    struct Compiler *compP;
    SourcePos pos;
    NodeList actions;
} Sequence;

void openSequence(Sequence *sequenceP, struct Compiler *compP, SourcePos pos);
Node *closeSequence(Sequence *sequenceP, Node *lastP);
Node *keepValue(Sequence *sequenceP, Node *nodeP);
Node *keepPlace(Sequence *sequenceP, Node *nodeP);

#endif
