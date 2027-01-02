// sequence.c - a block that stands for a function or a call.
// Its locals hold what later actions need, and no name in the program can reach them.

#include "bliss.h"
#include "sequence.h"
#include "symbols.h"

// Begins the block that stands for a function.
void
openSequence(Sequence *sequenceP, Compiler *compP, SourcePos pos)
{
    sequenceP->compP = compP;
    sequenceP->pos = pos;
    startList(&sequenceP->actions);
}

// Ends the block with one more action, which is its value.
// Returns that action alone if there are no others.
Node *
closeSequence(Sequence *sequenceP, Node *lastP)
{
Node *blockP;

    if( !sequenceP->actions.firstP )
    {
        return( lastP );
    }
    appendNode(&sequenceP->actions, lastP);
    blockP = newNode(sequenceP->compP, NODE_BLOCK, sequenceP->pos);
    blockP->listP = sequenceP->actions.firstP;
    blockP->hasValue = true;
    markNode(blockP);
    return( blockP );
}

// Returns the value of an expression as it is now, for a use after later actions.
// A value that can change is stored in a local.
Node *
keepValue(Sequence *sequenceP, Node *nodeP)
{
Compiler *compP;
Object *localP;
Node *fetchP;

    compP = sequenceP->compP;
    nodeP->nextP = NULL;
    if( isLinkTime(nodeP) || (nodeP->kind == NODE_NAME) )
    {
        return( nodeP );
    }
    localP = newLocal(compP, compP->routineP, "KEPT", sequenceP->pos, STORE_LOCAL, 1);
    appendNode(&sequenceP->actions, makeAssign(compP, sequenceP->pos, makeName(compP, sequenceP->pos, localP), nodeP));
    fetchP = makeFetch(compP, sequenceP->pos, makeName(compP, sequenceP->pos, localP));
    return( fetchP );
}

// Returns an address as it is now, with its field if it has one, for an assignment after
// later actions.
Node *
keepPlace(Sequence *sequenceP, Node *nodeP)
{
Node *addressP;
Node *positionP;

    if( nodeP->kind != NODE_FIELD )
    {
        return( keepValue(sequenceP, nodeP) );
    }
    addressP = keepValue(sequenceP, nodeP->leftP);
    positionP = keepValue(sequenceP, nodeP->positionP);
    return( makeField(sequenceP->compP, nodeP->pos, addressP, positionP, keepValue(sequenceP, nodeP->sizeP),
        nodeP->isSigned) );
}
