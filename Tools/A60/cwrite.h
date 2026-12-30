// cwrite.h - writes a program as C, for c1 or for gcc.

#ifndef _CWRITE_H
#define _CWRITE_H

#include <stdio.h>

#include "tree.h"

// The first line of every file a60 writes by which it recognizes the file.
#define WRITTEN_MARK "// Written by a60 from "

// The most that libraryOptions() and libraryFiles() can have.
#define MAX_LIBRARY 12

// The most words that a60's and c1's stacks take together without -callstack.
// It is 11 banks with room for the program's small data, its code has five.
#define BOTH_STACKS 44000

// The file name of a channel that -channel gives to the console.
#define CONSOLE_NAME "console"

// A channel that -channel gives to a device.
typedef struct GivenChannel
{
    int number;
    const char *fileNameP;          // as in a file declaration, or CONSOLE_NAME
    const char *optionsP;           // c1's options with a comma before each, or NULL
} GivenChannel;

typedef struct WriteOptions
{
    const char *fileNameP;          // the ALGOL file, for #line
    bool check;                     // test subscripts and function values
    int stackWords;                 // for activations and arrays
    int callStackWords;             // for c1's recursion stack, or 0 to choose it
    bool buffered;                  // buffer what is written to host files
    bool timing;                    // print the time the program took
    bool wait;                      // wait for a line first if the program uses the console
    const GivenChannel *channelsP;  // those of -channel
    int channelCount;
} WriteOptions;

int libraryOptions(int needs, const char **optionsPP);
int libraryFiles(int needs, const char **filesPP);
void writeProgram(Compiler *compP, const WriteOptions *optionsP, FILE *outP);

#endif
