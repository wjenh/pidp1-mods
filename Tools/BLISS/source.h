// source.h - the text of the source files.

#ifndef _SOURCE_H
#define _SOURCE_H

#include <stddef.h>

struct Compiler;

typedef struct SourceFile
{
    const char *nameP;              // as the user gave it, or where it was found
    const char *textP;              // followed by a zero byte
    size_t length;
    int index;                      // the order in which files were read
} SourceFile;

SourceFile *readSource(struct Compiler *compP, const char *nameP);
SourceFile *findSource(struct Compiler *compP, const SourceFile *fromP, const char *nameP);

#endif
