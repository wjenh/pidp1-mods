// bliss.h - what every module of the compiler shares.

#ifndef _BLISS_H
#define _BLISS_H

#include "diag.h"
#include "lex.h"
#include "memory.h"
#include "source.h"
#include "tree.h"

// The dialect.
#define BITS_PER_VALUE 18
#define BITS_PER_UNIT 18
#define BITS_PER_ADDRESS 16
#define UNITS_PER_VALUE 1

#define WORD_MASK 0777777
#define SIGN_BIT 0400000
#define MAX_SIGNED 0377777          // the largest signed value
#define MAX_ADDRESS 0177777
#define MAX_NAME 31                 // characters of a name

// A structure reference whose body is being parsed, and the reference that contains it.
typedef struct Expansion
{
    const Structure *structureP;
    SourcePos pos;
    const Object *baseP;            // the segment of an ordinary reference, or NULL
    const struct Expansion *outerP;
} Expansion;

// One compilation, of all the modules of a program.
typedef struct Compiler
{
    Arena arena;
    Diag diag;
    Lexer lexer;
    int fileCount;                  // files read so far
    const char **includeDirsPP;
    int includeDirCount;
    const char *libraryDirP;        // where the run-time library is
    int variant;                    // what %VARIANT gives
    bool isNeverDirect;             // the switch DIRECT cannot be turned on
    bool isInterpreted;             // the program is for c1 -interp
    bool usesConditions;            // the program needs Lib/condition.c

    Module *modulesP;
    Module **lastModulePP;
    Module *moduleP;                // the one being compiled
    Routine *routineP;              // the one being compiled, or NULL outside routines
    Scope *scopeP;                  // the innermost
    Scope *predeclaredP;            // the outermost, with the predeclared names
    const Expansion *expansionP;    // the innermost, or NULL
    Loop *loopP;                    // the innermost loop being parsed
    int parens;                     // the parentheses open where the innermost block or SET began
    bool isRecovering;              // a syntax error was reported and its text is not skipped yet
} Compiler;

#endif
