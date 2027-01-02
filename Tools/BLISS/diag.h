// diag.h - errors and warnings.

#ifndef _DIAG_H
#define _DIAG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

struct SourceFile;
struct Compiler;

// A place in the source.
// A null fileP means no place, as for the predeclared names.
typedef struct SourcePos
{
    struct SourceFile *fileP;
    int line;
    const struct MacroUse *useP;    // the macro call whose body has this place, or NULL
} SourcePos;

// The call of a macro.
typedef struct MacroUse
{
    const char *nameP;
    SourcePos pos;
} MacroUse;

typedef enum MessageKind
{
    MESSAGE_ERROR,
    MESSAGE_WARNING,
    MESSAGE_NOTE
} MessageKind;

typedef struct Message
{
    SourcePos pos;
    MessageKind kind;
    size_t order;                   // the order in which messages were made
    char *textP;
    const char *usedP;              // the macro call or structure reference that the message is for, or an empty text
} Message;

typedef struct Diag
{
    Message *messagesP;
    size_t count;
    size_t capacity;
    int errors;
    int warnings;
} Diag;

void reportError(struct Compiler *compP, SourcePos pos, const char *fmtP, ...) __attribute__((format(printf, 3, 4)));
void reportWarning(struct Compiler *compP, SourcePos pos, const char *fmtP, ...) __attribute__((format(printf, 3, 4)));
void reportNote(struct Compiler *compP, SourcePos pos, const char *fmtP, ...) __attribute__((format(printf, 3, 4)));
SourcePos outermostPos(SourcePos pos);
const char *lineText(struct Compiler *compP, SourcePos herePos, SourcePos pos);
void diagPrint(Diag *diagP, FILE *outP, bool quiet);
void diagFree(Diag *diagP);

#endif
