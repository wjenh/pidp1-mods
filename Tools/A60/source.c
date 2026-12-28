// source.c - the text of the source files, each read whole into memory.

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "a60.h"

// Returns the named file's text, or NULL with errno set if it cannot be read.
// "-" is the standard input.
SourceFile *
readSource(Compiler *compP, const char *nameP)
{
SourceFile *fileP;
FILE *inP;
char *bufferP;
size_t capacity;
size_t length;
size_t got;
int error;

    inP = strcmp(nameP, "-")?fopen(nameP, "rb"):stdin;
    if( !inP )
    {
        return( NULL );
    }
    bufferP = NULL;
    capacity = 0;
    length = 0;
    do
    {
        bufferP = growArray(bufferP, &capacity, length + BUFSIZ, 1);
        got = fread(bufferP + length, 1, BUFSIZ, inP);
        length += got;
    } while( got > 0 );
    // A directory opens but cannot be read.
    error = ferror(inP)?errno:0;
    if( inP != stdin )
    {
        fclose(inP);
    }
    if( error )
    {
        free(bufferP);
        errno = error;
        return( NULL );
    }
    fileP = arenaAlloc(&compP->arena, sizeof(SourceFile));
    fileP->nameP = strcmp(nameP, "-")?nameP:"<stdin>";
    fileP->textP = arenaText(&compP->arena, bufferP, length);
    fileP->length = length;
    fileP->index = compP->fileCount++;
    free(bufferP);
    return( fileP );
}

// Returns an included file's text, or NULL with errno set.
// It is looked for beside the file that includes it, then in the directories
// of -I, then in a60's Include.
// Notes:
// - The search ends at the first file there is, even one that cannot be read.
SourceFile *
findSource(Compiler *compP, const SourceFile *fromP, const char *nameP)
{
SourceFile *fileP;
const char *slashP;
int i;

    slashP = strrchr(nameP, '/');
    if( !strchr(slashP?slashP:nameP, '.') )
    {
        nameP = arenaPrint(&compP->arena, "%s.a60", nameP);
    }
    slashP = strrchr(fromP->nameP, '/');
    fileP = readSource(compP, ((*nameP == '/') || !slashP)?nameP:
        arenaPrint(&compP->arena, "%.*s/%s", (int)(slashP - fromP->nameP), fromP->nameP, nameP));
    if( fileP )
    {
        fileP->isBuiltIn = fromP->isBuiltIn;
        return( fileP );
    }
    for( i = 0; (i < compP->includeDirCount) && (errno == ENOENT) && (*nameP != '/'); i++ )
    {
        if( (fileP = readSource(compP, arenaPrint(&compP->arena, "%s/%s", compP->includeDirsPP[i], nameP))) )
        {
            // The last directory is a60's Include.
            fileP->isBuiltIn = ((i + 1) == compP->includeDirCount);
            return( fileP );
        }
    }
    return( NULL );
}
