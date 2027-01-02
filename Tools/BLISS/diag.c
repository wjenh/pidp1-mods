// diag.c - errors and warnings, printed as "file:line: error: text".
// Messages are kept until the compiler is done and printed in source order.
// Several passes find them, and their order would otherwise follow the passes.

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "bliss.h"

// Returns a place as a message at herePos shows it, such as "line 12".
// The name of the file is added if it is another file.
const char *
lineText(Compiler *compP, SourcePos herePos, SourcePos pos)
{
    if( pos.fileP && (!herePos.fileP || (herePos.fileP->index != pos.fileP->index)) )
    {
        return( arenaPrint(&compP->arena, "line %d of %s", pos.line, pos.fileP->nameP) );
    }
    return( arenaPrint(&compP->arena, "line %d", pos.line) );
}

// Returns the place of the macro call that a place comes from, outside all macros.
SourcePos
outermostPos(SourcePos pos)
{
    while( pos.useP )
    {
        pos = pos.useP->pos;
    }
    return( pos );
}

// Returns what a message says about the macro call or structure reference that it is for, or
// an empty text.
static const char *
useText(Compiler *compP, SourcePos pos)
{
const Expansion *expansionP;
SourcePos outerPos;

    // A predeclared structure has no source line, so its messages are at the reference.
    for( expansionP = compP->expansionP; expansionP && expansionP->structureP->isPredeclared;
        expansionP = expansionP->outerP )
    {
    }
    if( expansionP )
    {
        return( arenaPrint(&compP->arena, " (in '%s', used on %s)", expansionP->structureP->nameP,
            lineText(compP, pos, expansionP->pos)) );
    }
    if( !pos.useP )
    {
        return( "" );
    }
    if( !pos.useP->pos.useP )
    {
        return( arenaPrint(&compP->arena, " (in '%s', used on %s)", pos.useP->nameP,
            lineText(compP, pos, pos.useP->pos)) );
    }
    outerPos = outermostPos(pos);
    return( arenaPrint(&compP->arena, " (in '%s', used on %s, from %s)", pos.useP->nameP,
        lineText(compP, pos, pos.useP->pos), lineText(compP, pos, outerPos)) );
}

// Adds one message to the list.
// A message that another use of the same macro or structure already gave is left out.
static void
addMessage(Compiler *compP, SourcePos pos, MessageKind kind, const char *fmtP, va_list args)
{
Diag *diagP;
Message *messageP;
va_list again;
int length;
size_t i;

    diagP = &compP->diag;
    va_copy(again, args);
    length = vsnprintf(NULL, 0, fmtP, again);
    va_end(again);
    diagP->messagesP = growArray(diagP->messagesP, &diagP->capacity, diagP->count + 1, sizeof(Message));
    messageP = &diagP->messagesP[diagP->count];
    messageP->pos = pos;
    messageP->kind = kind;
    messageP->order = diagP->count++;
    messageP->textP = arenaAlloc(&compP->arena, (size_t)length + 1);
    vsnprintf(messageP->textP, (size_t)length + 1, fmtP, args);
    messageP->usedP = useText(compP, pos);
    for( i = 0; *messageP->usedP && (i < (diagP->count - 1)); i++ )
    {
        if( *diagP->messagesP[i].usedP && (diagP->messagesP[i].pos.fileP == pos.fileP)
            && (diagP->messagesP[i].pos.line == pos.line) && !strcmp(diagP->messagesP[i].textP, messageP->textP) )
        {
            diagP->count--;
            return;
        }
    }
}

// Reports an error at pos.
// The compilation fails, but checking goes on.
void
reportError(Compiler *compP, SourcePos pos, const char *fmtP, ...)
{
va_list args;

    va_start(args, fmtP);
    addMessage(compP, pos, MESSAGE_ERROR, fmtP, args);
    va_end(args);
    compP->diag.errors++;
}

// Reports a warning at pos.
void
reportWarning(Compiler *compP, SourcePos pos, const char *fmtP, ...)
{
va_list args;

    va_start(args, fmtP);
    addMessage(compP, pos, MESSAGE_WARNING, fmtP, args);
    va_end(args);
    compP->diag.warnings++;
}

// Reports what is neither an error nor a warning.
void
reportNote(Compiler *compP, SourcePos pos, const char *fmtP, ...)
{
va_list args;

    va_start(args, fmtP);
    addMessage(compP, pos, MESSAGE_NOTE, fmtP, args);
    va_end(args);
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
static const char *const kinds[] = { "error", "warning", "note" };
Message *messageP;
size_t i;

    if( diagP->count )
    {
        qsort(diagP->messagesP, diagP->count, sizeof(Message), compareMessages);
    }
    for( i = 0; i < diagP->count; i++ )
    {
        messageP = &diagP->messagesP[i];
        if( quiet && (messageP->kind == MESSAGE_WARNING) )
        {
            continue;
        }
        fprintf(outP, "%s:%d: %s: %s%s\n", messageP->pos.fileP?messageP->pos.fileP->nameP:"bliss",
            messageP->pos.line, kinds[messageP->kind], messageP->textP, messageP->usedP);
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
