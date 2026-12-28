// diag.c - errors and warnings, printed as "file:line: error: text".
// Messages are kept until the compiler is done and printed in source order.
// Several passes find them, and their order would otherwise follow the passes.

#include <stdarg.h>
#include <stdlib.h>

#include "a60.h"

// Returns a place as a message at herePos shows it, "line 12", with the
// file's name if that is another one.
const char *
lineText(Compiler *compP, SourcePos herePos, SourcePos pos)
{
    if( pos.fileP && (!herePos.fileP || (herePos.fileP->index != pos.fileP->index)) )
    {
        return( arenaPrint(&compP->arena, "line %d of %s", pos.line, pos.fileP->nameP) );
    }
    return( arenaPrint(&compP->arena, "line %d", pos.line) );
}

// Adds one message to the list.
static void
addMessage(Compiler *compP, SourcePos pos, bool isError, const char *fmtP, va_list args)
{
Diag *diagP;
Message *messageP;
va_list again;
SourcePos definePos = { 0 };
int length;

    diagP = &compP->diag;
    va_copy(again, args);
    length = vsnprintf(NULL, 0, fmtP, again);
    va_end(again);
    diagP->messagesP = growArray(diagP->messagesP, &diagP->capacity, diagP->count + 1, sizeof(Message));
    messageP = &diagP->messagesP[diagP->count];
    messageP->pos = pos;
    messageP->isError = isError;
    messageP->order = diagP->count++;
    messageP->textP = arenaAlloc(&compP->arena, (size_t)length + 1);
    vsnprintf(messageP->textP, (size_t)length + 1, fmtP, args);
    if( pos.defineP )
    {
        definePos.fileP = pos.defineFileP;
        definePos.line = pos.defineLine;
        messageP->textP = arenaPrint(&compP->arena, "%s, in the text of '%s' defined on %s", messageP->textP,
            pos.defineP, lineText(compP, pos, definePos));
    }
}

// Reports an error at pos.
// The compilation fails, but checking goes on.
void
reportError(Compiler *compP, SourcePos pos, const char *fmtP, ...)
{
va_list args;

    va_start(args, fmtP);
    addMessage(compP, pos, true, fmtP, args);
    va_end(args);
    compP->diag.errors++;
}

// Reports a warning at pos.
void
reportWarning(Compiler *compP, SourcePos pos, const char *fmtP, ...)
{
va_list args;

    va_start(args, fmtP);
    addMessage(compP, pos, false, fmtP, args);
    va_end(args);
    compP->diag.warnings++;
}

// Returns the order of two messages for qsort(), by file, line and age.
static int
compareMessages(const void *leftP, const void *rightP)
{
const Message *aP;
const Message *bP;
int fileA;
int fileB;

    aP = leftP;
    bP = rightP;
    fileA = aP->pos.fileP?aP->pos.fileP->index:-1;
    fileB = bP->pos.fileP?bP->pos.fileP->index:-1;
    if( fileA != fileB )
    {
        return( (fileA < fileB)?-1:1 );
    }
    if( aP->pos.line != bP->pos.line )
    {
        return( (aP->pos.line < bP->pos.line)?-1:1 );
    }
    return( (aP->order < bP->order)?-1:(aP->order > bP->order) );
}

// Prints every message in source order.
// The warnings are left out when quiet is set.
void
diagPrint(Diag *diagP, FILE *outP, bool quiet)
{
Message *messageP;
size_t i;

    if( diagP->count )
    {
        qsort(diagP->messagesP, diagP->count, sizeof(Message), compareMessages);
    }
    for( i = 0; i < diagP->count; i++ )
    {
        messageP = &diagP->messagesP[i];
        if( quiet && !messageP->isError )
        {
            continue;
        }
        fprintf(outP, "%s:%d: %s: %s\n", messageP->pos.fileP?messageP->pos.fileP->nameP:"a60",
            messageP->pos.line, messageP->isError?"error":"warning", messageP->textP);
    }
}

// Frees the list of messages.
void
diagFree(Diag *diagP)
{
    free(diagP->messagesP);
    diagP->messagesP = NULL;
    diagP->count = 0;
    diagP->capacity = 0;
}
