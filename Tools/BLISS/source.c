// source.c - the text of the source files, with each file read entirely into memory.

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bliss.h"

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

// Returns a file's text looked for by its name and then with each suffix that a
// required file can have, or NULL with errno set.
// Notes:
// - The search ends at the first file there is, even one that cannot be read.
static SourceFile *
readWithSuffix(Compiler *compP, const char *nameP)
{
static const char *const suffixes[] = { "", ".req", ".r18", ".bli" };
SourceFile *fileP;
size_t i;

    for( i = 0; i < (sizeof(suffixes) / sizeof(suffixes[0])); i++ )
    {
        fileP = readSource(compP, arenaPrint(&compP->arena, "%s%s", nameP, suffixes[i]));
        if( fileP || (errno != ENOENT) )
        {
            return( fileP );
        }
    }
    return( NULL );
}

// Returns a required file's text, or NULL with errno set.
// Notes:
// - The search begins next to the file that requires it, then goes to the directories of -I,
//   and then to the run-time library.
// - The library's files have names in lower case, and a program can write them in either case.
SourceFile *
findSource(Compiler *compP, const SourceFile *fromP, const char *nameP)
{
SourceFile *fileP;
const char *slashP;
char *lowerP;
int i;

    slashP = strrchr(fromP->nameP, '/');
    fileP = readWithSuffix(compP, ((*nameP == '/') || !slashP)?nameP:
        arenaPrint(&compP->arena, "%.*s/%s", (int)(slashP - fromP->nameP), fromP->nameP, nameP));
    for( i = 0; !fileP && (i < compP->includeDirCount) && (errno == ENOENT) && (*nameP != '/'); i++ )
    {
        fileP = readWithSuffix(compP, arenaPrint(&compP->arena, "%s/%s", compP->includeDirsPP[i], nameP));
    }
    if( !fileP && (errno == ENOENT) && (*nameP != '/') )
    {
        fileP = readWithSuffix(compP, arenaPrint(&compP->arena, "%s/%s", compP->libraryDirP, nameP));
    }
    if( !fileP && (errno == ENOENT) && (*nameP != '/') )
    {
        lowerP = arenaText(&compP->arena, nameP, strlen(nameP));
        for( i = 0; lowerP[i]; i++ )
        {
            lowerP[i] = (char)tolower((unsigned char)lowerP[i]);
        }
        fileP = readWithSuffix(compP, arenaPrint(&compP->arena, "%s/%s", compP->libraryDirP, lowerP));
    }
    return( fileP );
}
