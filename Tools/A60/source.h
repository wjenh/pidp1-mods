// source.h - the text of the source files.

#ifndef _SOURCE_H
#define _SOURCE_H

#include <stdbool.h>
#include <stddef.h>

struct Compiler;

typedef struct SourceFile
{
    const char *nameP;              // as the user gave it, or where it was found
    const char *textP;              // followed by a zero byte
    size_t length;
    int index;                      // the order in which files were read
    bool isBuiltIn;                 // one from a60's Include, which never has marked words
    const struct SourceFile *includerP; // the file that includes this one, or NULL
} SourceFile;

SourceFile *readSource(struct Compiler *compP, const char *nameP);
SourceFile *findSource(struct Compiler *compP, const SourceFile *fromP, const char *nameP);

#endif
