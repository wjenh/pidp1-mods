// a60.h - what every module of the ALGOL 60 compiler shares.
// One Compiler structure is made by main() and passed to each module.
// No module keeps state between calls.

#ifndef _A60_H
#define _A60_H

#include <stdbool.h>

#include "diag.h"
#include "memory.h"
#include "source.h"

struct Scope;
struct Symbol;
struct Unit;

// A device that c1 must be told the program uses.
typedef struct Device
{
    const char *nameP;
    const char *argumentsP;         // what the source gives in parentheses, or NULL
    struct Device *nextP;
} Device;

// What the program needs of the runtime library.
// c1 or gcc is told of each by -D, and is given only the library files with it.
typedef enum LibraryPart
{
    NEEDS_REALS = 1,                // a real value in a READ or WRITE
    NEEDS_FILES = 2,                // a file other than the console's
    NEEDS_PRINTER = 4,
    NEEDS_CHANNELS = 8,             // the channel procedure
    NEEDS_FORMATS = 16,
    NEEDS_TEXT = 32,                // a READ or WRITE of characters
    NEEDS_FREE = 64,
    NEEDS_NAMES = 128,              // a fault in an included file, shown with its name
    NEEDS_TIME = 256,               // -timing, or -wait when it does something
    NEEDS_CHECK = 512               // -check for Linux, where the library tests its real arithmetic
} LibraryPart;

typedef struct Compiler
{
    Arena arena;
    Diag diag;
    bool marked;                    // keywords are written in quotes, but not in those of Include
    bool isLinux;                   // the C is for gcc, to run on Linux
    bool isNative;                  // with isLinux, without the PDP-1's limits on memory
    bool strict;                    // only what the Modified Report has
    const char **includeDirsPP;     // where included files are looked for, a60's Include the last
    int includeDirCount;
    int fileCount;                  // the source files read
    struct Symbol *externalsP;      // the procedures whose bodies are C
    struct Symbol *interruptsP;     // the interrupt procedures
    struct Scope *environmentP;     // the standard procedures
    struct Scope *programP;         // the labels of the program itself
    int scopeCount;
    struct Unit *programUnitP;      // the program itself
    SourcePos endPos;               // the program's last "end"
    struct Unit *unitsP;            // every other C function that is written
    bool usesStack;                 // something is kept on the stack
    bool isRecursive;               // some C function can lead to itself
    bool hasFiles;                  // the program declares one
    bool nestsTransfers;            // evaluating a list can do another READ or WRITE
    bool usesConsole;               // the program may, set by cwrite.c and for C and am1 files
    Device *devicesP;               // in the order the source names them
    bool namesDevices;              // the source has a device declaration
    int needs;                      // of LibraryPart, set by cwrite.c
    int labelCount;                 // the labels numbered for those switches
    int searchCount;                // for Symbol's mark
} Compiler;

#endif
