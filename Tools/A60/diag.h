// diag.h - errors and warnings.

#ifndef _DIAG_H
#define _DIAG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

struct Arena;
struct SourceFile;
struct Compiler;

// A place in the source.
// A null fileP means no place, as for the standard procedures.
typedef struct SourcePos
{
    struct SourceFile *fileP;
    int line;
    // For a symbol from a definition's text, the definition.
    // The place is then where the definition is used.
    const char *defineP;
    int defineLine;
    struct SourceFile *defineFileP;
} SourcePos;

typedef struct Message
{
    SourcePos pos;
    bool isError;
    size_t order;                   // the order in which messages were made
    char *textP;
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
const char *lineText(struct Compiler *compP, SourcePos herePos, SourcePos pos);
void diagPrint(Diag *diagP, FILE *outP, bool quiet);
void diagFree(Diag *diagP);

#endif
