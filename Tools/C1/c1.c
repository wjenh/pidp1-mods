// c1.c - c1, a C cross compiler for the PDP-1, its command line, and the build driver.
//
// Usage: c1 [-o prog] [-I dir] [-D name[=value]] [-U name] [-include file] [-S]
//           [-L dir] [-l name] [-env NAME=value] [-v] [-w]
//           [-O0 | -O | -Os] [-restartable] [-console auto|punch|tty|dcs]
//           [-banks n] [-homebank n] [-map] [-size] [-stackcheck] [-fpcheck]
//           [-heapcheck] [-fsyntax-only] file.c ... [file.am1 ...]
//
// Built with C1_DEVELOPER (the Makefile's DEVELOPER=1), it also has the
// developer options usage() lists, which devOption reads.
// They are each pass's -fno- switch, -share-steps, -factor-steps,
// -inline-limit, -opt-counts, -spread, -dump-tree, -dump-ir, -interp,
// -interp-steps and the -fcontrol- test controls.
// A release build leaves them out.
//
// Each file is run through the host's preprocessor, gcc -E, with only -I's
// directories, then the compiler's Include directory, then the Usr tree's
// include on the include path, so a program sees c1's includes, not the gcc includes.
// -include file is read ahead of each of the program's files, as if
// included on its first line, looked for first in the current directory.
// Package and the library files do not see it.
// The preprocessed text is read through a pipe, parsed, and checked.
// The files are then a single program which c1 writes as prog.am1 and runs am1
// on, creating prog.rim and, if needed, prog.ovl.
// prog is what -o specifies without any .am1 or .rim, otherwise it is the first file's name
// without .c, placed in the current directory.
// -S stops at the .am1 generation and does not run am1.
// -fsyntax-only stops after only syntax checking.
//
// A file named .am1 is an am1 file, assembled with the program.
// All of them are one unit, in command-line order, written as an #include
// of each, so a file's includes and #defines stay its own.
// c1 measures the unit alone and finds its global labels from am1's
// symbol table.
// An __asm block names those labels as normally done in am1 and the unit goes in the bank of
// the first function placed whose __asm names one.
// prog.am1 cannot be one of them, or a file one of them includes.
//
// A package is a library in addition to the standard C library,
// a directory of .c files under the Usr tree's lib directory,
// its includes in the Usr tree's include directory.
// -l name or #pragma library(name) in any of the program's files or in a
// package's files names a library to use.
// -L dir names a library directory to search before the Usr tree's lib.
// Every .c file of each package named is compiled once regardless of how often it
// is named, after the program's files, in the order the packages were
// first named and each package's files in its name order.
// A package not found is an error.
// Every .c file of the library directory is compiled with the program in
// name order after the program's and any package files, unless -fsyntax-only
// was given.
// Only what the program actually uses is emitted.
// A program's definition of a library name replaces the library, as it also does for a package.
// Two packages defining the same name are an error.
// A package's files see the program's name, argv[0] below, as the string
// __C1_PROG_NAME, for messages that name the program.
// The library's files see the program's #pragma device as preprocessor
// names, as defined in devices.c.
// A program using #pragma args or whose main takes (int, char **) has its
// main called by Lib/args.c with the command line, argv[0] being -o's base
// name without its extension or the first file's base name if -o wasn't given.
// -env NAME=value gives getenv the value for NAME, in place of any
// #pragma env's.
// A name given again takes the last value.
// The names and values a program's #pragma env and -env give reach getenv as
// the define __C1_ENV, for the library and the packages.
// A program given none gets no such define.
// Under #pragma args, a word $NAME=value on the command line sets a value
// too when the program calls getenv, by the define __C1_ARGS_ENV.
//
// -O optimizes for speed, -Os for space and -O0 not at all.
// The last one given wins.
// Without any flag, every rule no worse in time or in words is applied,
// as -Os does, and -O adds the rules that buy faster time with more words.
//
// -stackcheck makes each push of a frame onto the recursion stack compare
// the stack pointer with the stack's end, stopping in __fault when it would
// exceed it.
// Without it no check is assembled.
//
// -heapcheck makes free and realloc check the pointer they are given,
// stopping in __fault with code 7 at the program's call when it is not a
// live block of the heap.
// The library is then compiled with __C1_HEAPCHECK, so a program that does
// not use the heap is unchanged.
//
// -fpcheck makes a floating error condition (an overflow, a division by
// zero, a conversion to an integer type out of its range) stop in __fault.
// Without it the result is the type's largest value with the proper sign.
// In a constant expression the same condition is an error, not a warning.
//
// -w writes no warning from c1, from the preprocessor, #warning included,
// or from am1.
// c1's warnings are still counted, so the program built does not change.
//
// -size writes the line of Unix size on stdout once the program is built,
// under -S as well.
// The line gives text, data, bss and overlays in words, then core plus drum
// as c + o = s in decimal and in octal, and the program's name (sizes.c).
// The sizes are measured from a private assembly of the .am1 with am1's
// listing and origin map, guided by marker comments c1 writes into the .am1
// only under -size.
//
// -console names the console a program starts on, the paper-tape punch, the
// typewriter or DCS2 line 0.
// Without it or with -console auto, sense switch 6 chooses at start-up,
// the typewriter if it is on, else DCS2.
// auto is used so a script that otherwise forces a console can ask for the
// default.
// It is an error for a program with #pragma console(none), which has none.
//
// A program is first written in bank 0 and assembled, as a trial, in
// a private directory.
// If it does not fit or #pragma bank or -spread asks for banks, it
// is generated again with the banks -banks allows, 16 by default, the
// entire 64K words of the emulator's memory.
// -map reports each bank's contents on stdout.
// If using multiple banks, a program with no overlays has bank 0's free room
// filled with the functions that call the run-time most, weighted by their
// loops and the data they use.
// The first trial is assembled to measure bank 0's end and the program
// is generated again.
// A program with #pragma heap(all) is measured once written, by a trial
// assembly, and warned of when its heap comes to fewer words than a program
// gets with no pragma.
//
// Above -O0 a call of printf, sprintf or fprintf whose format is a string
// literal can be written as direct calls of the library's __pf_ entries.
// This is always done at -O.
// At -Os, or with no -O flag, it is done only when the program's word
// usage does not grow.
// Two trial builds, each in a child process, then count the total words.
//
// The include directory is C1_INCLUDE_DIR, the library C1_LIBRARY_DIR, the
// run-time sources C1_RUNTIME_DIR, the Usr tree C1_USR_DIR, the assembler
// C1_AM1 and the root of its includes C1_AM1_INCLUDE, all set by the
// Makefile.
// It takes the first four from the source directory, runs am1 from the
// PATH and takes am1's includes from /opt/pidp1-mods/Am1Includes by default.
// The environment variables C1_INCLUDE, C1_LIB, C1_RUNTIME, C1_USR, C1_AM1
// and C1_AM1INCLUDE override them.
//
// Of the developer options, each -fno- option turns one pass or rewrite of
// the optimizer off, and each -fcontrol- option breaks one rule on purpose,
// a fault for the tests to catch.
// -dump-tree writes each file's checked tree to stdout.
// -dump-ir writes to stdout, once the program is generated, each function's
// instructions as gen.c wrote them with their dataflow sets, then the
// frames' slots, the write summaries and the calls inlined.
// -opt-counts writes each pass rule's count for the build on stderr.
// -opt-rounds N caps the optimizer's rounds over a function at N, 32 by
// default.
// -share-steps N stops the search for shared frame slots after N
// placements in one graph, 200000 by default.
// -factor-steps N stops the -Os factoring's search after N windows.
// -inline-limit N keeps inlining from growing a caller past N words, 2048
// by default.
// -spread deals the functions out one bank each and puts the data away from
// its users.
// -interp runs the program once it is assembled, on the host, its IR at the
// addresses a second assembly with am1 -d gives (interp.c).
// What the program punches goes to stdout, and how the run ended to stderr.
// -interp-steps N stops a run at N instructions, 20000000 by default.
//
// The exit status is 0 when every file compiles and assembles with no
// error, 1 otherwise.
// Under -interp it is 0 when the program ends via main returning, exit, or a fault,
// and 2 when it stops with something not modeled, at the step limit, or on an internal
// error of the model.
//
// 07-Dec-2026 wje - first release
// 08-Dec-2026 claude - a program over banks whose bank 0 does not fit is refused by c1 itself
// 11-Dec-2026 claude - -include file for the program's files, and __C1_PROG_NAME for a package
// 13-Dec-2026 claude -  am1 files on the command line
// 16-Dec-2026 claude -  #pragma complement(bits) and its warning,
// 16-Dec-2026 wje - release cleanup, version number support
// 18-Dec-2026 claude -  -opt-counts' "cma-canceled", -opt-rounds description added,
//     -w, no warnings, and -size, Unix style size summary added.
// 19-Dec-2026 wje - #pragma drumtext, general release cleanup
// Excess history trimmed, no longer relevant
// 30-Dec-2022 wje - V1.13 update
// 30-Dec-2026 claude - what is left of an unused expression is not reused as its value,
//     an output that is an am1 file the program reads is refused,
//     a volatile read in code that never runs is deleted with that code
// 31-Dec-2026 wje/claude - rewrite of the floating point package and decimal conversion, about twice as fast now
// 01-Jan-2027 claude - a store in the low 12 or high 6 bits of a word is a dap or dip, x = x + 1 is an idx,
//     a loop of a known count with an __asm in it is counted by isp,
//     a program that does not fit gives up its inline loads and stores of doubles before overlays are made
// 02-Jan-2027 wje - add a loop optimization

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "c1.h"
#include "am1unit.h"
#include "check.h"
#include "dataflow.h"
#include "diag.h"
#include "emit.h"
#include "factor.h"
#include "frames.h"
#include "gen.h"
#include "interp.h"
#include "loops.h"
#include "opt.h"
#include "placed.h"
#include "sizes.h"
#include "symbols.h"
#include "tree.h"

#ifndef C1_INCLUDE_DIR
#define C1_INCLUDE_DIR "include"
#endif
#ifndef C1_RUNTIME_DIR
#define C1_RUNTIME_DIR "runtime"
#endif
#ifndef C1_LIBRARY_DIR
#define C1_LIBRARY_DIR "lib"
#endif
#ifndef C1_USR_DIR
#define C1_USR_DIR "usr"
#endif
#ifndef C1_AM1
#define C1_AM1 "am1"
#endif
#ifndef C1_AM1_INCLUDE
#define C1_AM1_INCLUDE "/opt/pidp1-mods/Am1Includes"
#endif

#define CPP_PROGRAM "gcc"
#define MAX_CPP_ARGS 512
#define MAX_FILES 256
#define MAX_LIB_FILES 64
#define MAX_PACKAGES 32
#define MAX_LIB_DIRS 32
#define MAX_PACKAGE_NAME 64
#define MAX_INCLUDES 16

extern Node *gUnitP;
int yyparse(void);
void lexStart(FILE *inP, const char *fileP);

static const char *gCppArgs[MAX_CPP_ARGS];
static int gCppArgCount = 0;

// The -include files, given to the preprocessor for the program's files
// only.
// A package or the library would otherwise take a program's file of pragmas
// or definitions ahead of each of its files.
static const char *gIncludes[MAX_INCLUDES];
static int gIncludeCount = 0;

// One file's preprocessed text.
typedef struct CppText
{
    char *textP;
    size_t len;
    int failed;                 // the preprocessor did not end cleanly
} CppText;

// The texts of the program's files, each held until it is checked.
static CppText gProgTexts[MAX_FILES];

// Set by -heapcheck, which compiles the library with __C1_HEAPCHECK.
static int gHeapCheck = 0;

// Cleared by the control switch -fcontrol-no-bank0-check, which leaves an
// overfilled bank 0 to am1 alone and keeps the .am1 for inspection.
static int gBank0Check = 1;

// Set by -size, which writes Unix size's line once the program is built.
static int gSizeWanted = 0;

// The program's name, argv[0] when main is given its command line.
static const char *gArgsNameP = NULL;

// A package a -l switch or a #pragma library named, in the order first
// named, and the directory it was found in once looked for.
typedef struct Package
{
    const char *nameP;
    SrcLoc loc;                 // the pragma's, fileP NULL for -l
    const char *dirP;           // NULL until found
} Package;

static Package gPackages[MAX_PACKAGES];
static int gPackageCount = 0;

// The -L directories, searched in order before the Usr tree's lib.
static const char *gLibDirs[MAX_LIB_DIRS];
static int gLibDirCount = 0;

// Adds one argument to the preprocessor's command line.
static void
cppArg(const char *argP)
{
    // preprocessFile adds 14 arguments, two more for each -include, and the
    // end's NULL.
    if( gCppArgCount >= (MAX_CPP_ARGS - 16 - (2 * MAX_INCLUDES)) )
    {
        diagFatal("too many preprocessor options");
    }
    gCppArgs[gCppArgCount] = argP;
    gCppArgCount++;
}

// Writes the usage message and exits with status 1.
static void
usage(void)
{
    fprintf(stderr,
        "usage: c1 [-o prog] [-I dir] [-D name[=value]] [-U name] [-include file] [-S]\n"
        "          [-L dir] [-l name] [-env NAME=value] [-v] [-w]\n"
        "          [-O0 | -O | -Os] [-restartable] [-console auto|punch|tty|dcs]\n"
        "          [-banks n] [-homebank n] [-map] [-size] [-stackcheck] [-fpcheck]\n"
        "          [-heapcheck] [-fsyntax-only] file.c ... [file.am1 ...]\n");
#ifdef C1_DEVELOPER
    fprintf(stderr,
        "developer options:\n"
        "          [-fno-propagate] [-fno-dead-code]\n"
        "          [-fno-cse] [-fno-range] [-fno-induction] [-fno-invariant]\n"
        "          [-fno-unroll] [-fno-share] [-share-steps n] [-opt-counts]\n"
        "          [-fno-push-live] [-fno-io-park] [-fno-coalesce]\n"
        "          [-fno-summaries] [-fno-jda] [-fno-park-coalesce]\n"
        "          [-fno-inline] [-inline-limit n] [-fno-printf-split]\n"
        "          [-fno-str-suffix] [-fno-tail-merge] [-fno-factor]\n"
        "          [-factor-steps n] [-fno-div-pow2] [-fno-div-const]\n"
        "          [-fno-div-share] [-fno-add-swap] [-fno-dzm]\n"
        "          [-fno-const-pair] [-fno-cma-cancel] [-fno-copy-delete]\n"
        "          [-fno-cla-zero] [-fno-range-keep] [-fno-noreturn] [-fno-loopvar]\n"
        "          [-fno-loopword] [-fno-skip-combine] [-fno-eq-const]\n"
        "          [-fno-eq-swap] [-fno-elem-operand] [-fno-mul-two-step]\n"
        "          [-fno-operand-const] [-fno-lai-load] [-fno-sym-offset]\n"
        "          [-fno-addr-held] [-fno-loop-entry] [-fno-loop-trade]\n"
        "          [-fno-negzero-own] [-fno-invload] [-fno-byte-const]\n"
        "          [-fno-and-pair] [-fno-byte-reuse] [-fno-byte-reload]\n"
        "          [-fno-byte-reload-temp] [-fno-round-once] [-fno-float-sign]\n"
        "          [-fno-varshift] [-fno-jmpnext] [-fno-lmod-pow2] [-fno-ldiv-short]\n"
        "          [-fno-ldiv-share] [-spread] [-fno-bank0-fill] [-fno-fill-groups]\n"
        "          [-fno-thread-test] [-fno-negzero-conv] [-fno-negzero-member]\n"
        "          [-fno-negzero-sign] [-fno-add0-next] [-fno-copy-rename]\n"
        "          [-fno-rotate-idiom] [-fno-short-turn] [-opt-rounds n]\n"
        "          [-fno-range-div] [-fno-range-volatile] [-fno-range-ucompare]\n"
        "          [-fno-range-sar] [-fno-void-exit] [-fno-jda-group]\n"
        "          [-fno-long-sect] [-fno-long-io] [-fno-float-fb]\n"
        "          [-fno-long-sign] [-fno-long-widemul] [-fno-rt-sect]\n"
        "          [-fno-drop-unnamed] [-fno-long-mul-pow2] [-fno-post-step]\n"
        "          [-fno-float-copy] [-fno-float-reload] [-fno-float-inline]\n"
        "          [-fno-float-ptr] [-fno-part-store] [-fno-part-trim]\n"
        "          [-fno-part-mask] [-fno-part-fill] [-fno-plus-one]\n"
        "          [-fno-loop-asm]\n"
        "          [-dump-tree] [-dump-ir] [-interp] [-interp-steps n]\n");
#endif
    exit(1);
}

// Sets the optimization level from -O0, -O or -Os.
// -O0 applies no optimizer rule, the default and -Os every rule no worse in
// time or in words, and -O those and the rules that buy time with words.
static void
optLevel(const char *argP)
{
    if( strcmp(argP, "-O0") == 0 )
    {
        gGenOpt = OPT_O0;
        gEmitFacts = 0;
        gEmitJumps = 0;
        return;
    }
    gGenOpt = ( (strcmp(argP, "-O") == 0)?OPT_SPEED:OPT_SPACE );
    gEmitFacts = 1;
    gEmitJumps = 1;
}

// Returns a setting from the environment, or its compiled-in default when
// the variable is unset or empty.
static const char *
setting(const char *envP, const char *defaultP)
{
const char *valueP;

    valueP = getenv(envP);
    return ( valueP && valueP[0] )?valueP:defaultP;
}

// Returns the Usr tree's subdirectory subP, under C1_USR or its built-in root.
static char *
usrPath(const char *subP)
{
const char *rootP;
char *pathP;

    rootP = setting("C1_USR", C1_USR_DIR);
    pathP = treeAlloc(strlen(rootP) + strlen(subP) + 2);
    sprintf(pathP, "%s/%s", rootP, subP);
    return pathP;
}

// Preprocesses fileP into *outP, the -includes first when programFile is set.
// Its include files are looked for in -I's directories, then the C library's,
// then the Usr tree's include.
// Notes:
// - The entire text is read so the program's files can all be scanned for
//   #pragma complement before the first is checked.
static void
preprocessFile(const char *fileP, int programFile, CppText *outP)
{
int fds[2];
pid_t pid;
int status;
const char *argv[MAX_CPP_ARGS];
int argc;
int i;
size_t size;
ssize_t got;

    argc = 0;
    argv[argc++] = CPP_PROGRAM;
    argv[argc++] = "-E";
    // -undef drops the host's predefined names (__linux__, __x86_64__ and
    // the rest), which describe the wrong machine.
    argv[argc++] = "-undef";
    argv[argc++] = "-nostdinc";
    argv[argc++] = "-D__PDP1__=1";
    argv[argc++] = "-D__c1__=1";
    argv[argc++] = "-D__CHAR_BIT__=9";
    for( i = 0; i < gCppArgCount; i++ )
    {
        argv[argc++] = gCppArgs[i];
    }
    for( i = 0; programFile && (i < gIncludeCount); i++ )
    {
        argv[argc++] = "-include";
        argv[argc++] = gIncludes[i];
    }
    argv[argc++] = "-I";
    argv[argc++] = setting("C1_INCLUDE", C1_INCLUDE_DIR);
    argv[argc++] = "-I";
    argv[argc++] = usrPath("include");
    argv[argc++] = "-x";
    argv[argc++] = "c";
    argv[argc++] = fileP;
    argv[argc] = NULL;

    if( pipe(fds) != 0 )
    {
        diagFatal("cannot create a pipe for the preprocessor");
    }
    fflush(stdout);
    fflush(stderr);
    pid = fork();
    if( pid < 0 )
    {
        diagFatal("cannot start the preprocessor");
    }
    if( pid == 0 )
    {
        close(fds[0]);
        dup2(fds[1], 1);
        close(fds[1]);
        execvp(CPP_PROGRAM, (char *const *)argv);
        fprintf(stderr, "c1: cannot run %s\n", CPP_PROGRAM);
        _exit(127);
    }
    close(fds[1]);

    size = 65536;
    outP->textP = malloc(size);
    outP->len = 0;
    if( !outP->textP )
    {
        diagFatal("out of memory for the preprocessor's output");
    }
    for( ;; )
    {
        if( outP->len == size )
        {
            size *= 2;
            outP->textP = realloc(outP->textP, size);
            if( !outP->textP )
            {
                diagFatal("out of memory for the preprocessor's output");
            }
        }
        got = read(fds[0], (outP->textP + outP->len), (size - outP->len));
        if( got < 0 )
        {
            diagFatal("cannot read the preprocessor's output");
        }
        if( got == 0 )
        {
            break;
        }
        outP->len += (size_t)got;
    }
    close(fds[0]);
    if( waitpid(pid, &status, 0) < 0 )
    {
        diagFatal("lost the preprocessor");
    }
    outP->failed = ( !WIFEXITED(status) || (WEXITSTATUS(status) != 0) );
}

// Checks one file's preprocessed text, which it then frees, as one of the
// program's files when programFile is set.
// Returns nonzero when the preprocessor itself failed on the file.
static int
checkText(const char *fileP, CppText *tP, int dumpTree, int programFile)
{
FILE *inP;

    // A read of no bytes would leave fmemopen nothing to open.
    if( tP->len == 0 )
    {
        tP->textP[0] = '\n';
        tP->len = 1;
    }
    inP = fmemopen(tP->textP, tP->len, "r");
    if( !inP )
    {
        diagFatal("cannot read the preprocessor's output");
    }
    checkReset();
    checkProgramFile(programFile);
    lexStart(inP, symIntern(fileP, (int)strlen(fileP)));
    gUnitP = NULL;
    yyparse();
    fclose(inP);
    free(tP->textP);
    tP->textP = NULL;
    if( tP->failed )
    {
        return 1;
    }
    if( dumpTree )
    {
        treeDumpUnit(stdout, gUnitP);
    }
    return 0;
}

// Preprocesses and checks one of the library's or a package's files.
// Returns nonzero when the preprocessor itself failed.
static int
compileFile(const char *fileP, int dumpTree, int programFile)
{
CppText text;

    preprocessFile(fileP, programFile, &text);
    return checkText(fileP, &text, dumpTree, programFile);
}

// Compares two of the library's file names, for qsort.
static int
compareNames(const void *aP, const void *bP)
{
    return strcmp(*(char *const *)aP, *(char *const *)bP);
}

// Compiles each .c file of the directory dirP as a unit numbered on from
// *nextIndexP, and leaves *nextIndexP past the last.
// The files go in name order, so the output does not depend on the
// directory's order.
// packageP names the package the directory is, or is "" for the library.
// Returns nonzero when the preprocessor failed on one of them.
static int
compileDirectory(const char *dirP, int *nextIndexP, const char *packageP)
{
DIR *dP;
struct dirent *eP;
char *namesP[MAX_LIB_FILES];
char *pathP;
size_t len;
int count;
int failed;
int i;

    dP = opendir(dirP);
    if( !dP )
    {
        diagFatal("cannot read the %s directory %s", (packageP[0]?"package":"library"), dirP);
    }
    count = 0;
    while( (eP = readdir(dP)) != NULL )
    {
        len = strlen(eP->d_name);
        if( (len < 3) || (strcmp(eP->d_name + len - 2, ".c") != 0) )
        {
            continue;
        }
        if( count >= MAX_LIB_FILES )
        {
            diagFatal("too many files in the %s directory %s", (packageP[0]?"package":"library"), dirP);
        }
        namesP[count] = treeStrdup(eP->d_name);
        count++;
    }
    closedir(dP);
    qsort(namesP, count, sizeof(namesP[0]), compareNames);

    failed = 0;
    for( i = 0; i < count; i++ )
    {
        pathP = treeAlloc(strlen(dirP) + strlen(namesP[i]) + 2);
        sprintf(pathP, "%s/%s", dirP, namesP[i]);
        if( compileFile(pathP, 0, 0) )
        {
            failed = 1;
        }
        progAddPackageUnit(gUnitP, *nextIndexP, packageP);
        (*nextIndexP)++;
    }
    return failed;
}

// Names the package nameP, from a #pragma library at loc or from a -l
// switch, where loc's fileP is NULL.
// A package named again is passed over.
static void
packageName(const char *nameP, SrcLoc loc)
{
int i;

    for( i = 0; i < gPackageCount; i++ )
    {
        if( strcmp(gPackages[i].nameP, nameP) == 0 )
        {
            return;
        }
    }
    if( gPackageCount >= MAX_PACKAGES )
    {
        diagFatal("more than %d packages named", MAX_PACKAGES);
    }
    gPackages[gPackageCount].nameP = treeStrdup(nameP);
    gPackages[gPackageCount].loc = loc;
    gPackages[gPackageCount].dirP = NULL;
    gPackageCount++;
}

// Returns nonzero when textP is a package's name, 1 to MAX_PACKAGE_NAME letters,
// digits and underscores, as a directory under lib takes it.
static int
packageNameValid(const char *textP, size_t len)
{
size_t i;

    if( (len == 0) || (len > MAX_PACKAGE_NAME) )
    {
        return 0;
    }
    for( i = 0; i < len; i++ )
    {
        if( !(((textP[i] >= 'a') && (textP[i] <= 'z')) || ((textP[i] >= 'A') && (textP[i] <= 'Z'))
              || ((textP[i] >= '0') && (textP[i] <= '9')) || (textP[i] == '_')) )
        {
            return 0;
        }
    }
    return 1;
}

// Takes a #pragma line's text after "pragma" when it is library(NAME),
// naming the package NAME.
// Returns 1 when the pragma is library, its errors reported, else 0.
int
pkgPragma(SrcLoc loc, const char *textP)
{
char nameText[MAX_PACKAGE_NAME + 1];
const char *pP;
const char *startP;
size_t len;

    if( (strncmp(textP, "library", 7) != 0)
        || ((textP[7] != '(') && (textP[7] != ' ') && (textP[7] != '\t') && (textP[7] != '\n') && (textP[7] != '\0')) )
    {
        return 0;
    }
    pP = (textP + 7);
    while( (*pP == ' ') || (*pP == '\t') )
    {
        pP++;
    }
    if( *pP != '(' )
    {
        diagError(loc, "#pragma library needs a package's name in parentheses");
        return 1;
    }
    pP++;
    while( (*pP == ' ') || (*pP == '\t') )
    {
        pP++;
    }
    startP = pP;
    while( (*pP != ')') && (*pP != ' ') && (*pP != '\t') && (*pP != '\n') && (*pP != '\0') )
    {
        pP++;
    }
    len = (size_t)(pP - startP);
    while( (*pP == ' ') || (*pP == '\t') )
    {
        pP++;
    }
    if( (*pP != ')') || !packageNameValid(startP, len) )
    {
        diagError(loc, "#pragma library needs a package's name in parentheses");
        return 1;
    }
    pP++;
    while( (*pP == ' ') || (*pP == '\t') )
    {
        pP++;
    }
    if( (*pP != '\n') && (*pP != '\0') )
    {
        diagError(loc, "unexpected text after #pragma library(...)");
        return 1;
    }
    memcpy(nameText, startP, len);
    nameText[len] = '\0';
    packageName(nameText, loc);
    return 1;
}

// Returns the directory of the package nameP, in the first -L directory
// holding one of that name, else in the Usr tree's lib.
// Returns NULL when none has it.
static const char *
packageFind(const char *nameP)
{
DIR *dP;
char *pathP;
const char *usrLibP;
int i;

    usrLibP = usrPath("lib");
    for( i = 0; i <= gLibDirCount; i++ )
    {
        pathP = treeAlloc(strlen((i < gLibDirCount)?gLibDirs[i]:usrLibP) + strlen(nameP) + 2);
        sprintf(pathP, "%s/%s", ((i < gLibDirCount)?gLibDirs[i]:usrLibP), nameP);
        dP = opendir(pathP);
        if( dP )
        {
            closedir(dP);
            return pathP;
        }
    }
    return NULL;
}

// Finds each package named and not yet looked for, and reports each one not
// found, at its pragma or as its -l switch.
static void
packagesFind(void)
{
Package *pP;
int i;

    for( i = 0; i < gPackageCount; i++ )
    {
        pP = &gPackages[i];
        if( pP->dirP )
        {
            continue;
        }
        pP->dirP = packageFind(pP->nameP);
        if( pP->dirP )
        {
            continue;
        }
        if( pP->loc.fileP )
        {
            diagError(pP->loc, "no package '%s' in a -L directory or in %s", pP->nameP, usrPath("lib"));
        }
        else
        {
            fprintf(stderr, "c1: -l%s: no package '%s' in a -L directory or in %s\n", pP->nameP, pP->nameP,
                    usrPath("lib"));
            gErrorCount++;
        }
        // Found nowhere, it is compiled nowhere, and not reported again.
        pP->dirP = "";
    }
}

// Compiles every file of each package named, in the order first named, as
// units numbered on from *nextIndexP, and leaves *nextIndexP past the last.
// A package that one of their files names is compiled after them.
// Returns nonzero when the preprocessor failed on one of them.
static int
compilePackages(int *nextIndexP)
{
int failed;
int i;

    failed = 0;
    for( i = 0; i < gPackageCount; i++ )
    {
        packagesFind();
        if( gPackages[i].dirP[0] && compileDirectory(gPackages[i].dirP, nextIndexP, gPackages[i].nameP) )
        {
            failed = 1;
        }
    }
    return failed;
}

// Returns the program's base name, its path less .am1 or .rim, which is -o's when
// given, else the first file's name less .c, in the current directory.
static char *
baseName(const char *outP, const char *firstFileP)
{
char *baseP;
const char *slashP;
size_t len;

    if( outP )
    {
        baseP = treeStrdup(outP);
    }
    else
    {
        slashP = strrchr(firstFileP, '/');
        baseP = treeStrdup(slashP?(slashP + 1):firstFileP);
    }
    len = strlen(baseP);
    if( (len > 4) && ((strcmp(baseP + len - 4, ".am1") == 0) || (strcmp(baseP + len - 4, ".rim") == 0)) )
    {
        baseP[len - 4] = '\0';
    }
    else if( !outP && (len > 2) && (strcmp(baseP + len - 2, ".c") == 0) )
    {
        baseP[len - 2] = '\0';
    }
    return baseP;
}

// Returns the program's name, its argv[0], which is -o's base name without its
// directory and extension, else the first file's base name less .c.
static char *
argsName(const char *outP, const char *firstFileP)
{
char *nameP;
char *dotP;
const char *slashP;

    nameP = baseName(outP, firstFileP);
    slashP = strrchr(nameP, '/');
    if( slashP )
    {
        nameP = treeStrdup(slashP + 1);
    }
    dotP = strrchr(nameP, '.');
    if( outP && dotP && (dotP != nameP) )
    {
        *dotP = '\0';
    }
    return nameP;
}

// Warns, at #pragma args, of a main that takes no parameters, since the line
// read at start is then dropped.
static void
argsCheck(void)
{
const char *promptP;
SrcLoc loc;

    if( progArgsPragma(&promptP, &loc) && (gCheckMainParams == 0) )
    {
        diagWarning(loc, "#pragma args, but 'main' takes no parameters: the line read is dropped");
    }
}

// Defines macroP as the program's name, a C string literal, for the
// preprocessor.
static void
nameDefine(const char *macroP)
{
const char *pP;
char *textP;
char *tP;

    // A quote or backslash in the name is escaped.
    textP = treeAlloc((2 * strlen(gArgsNameP)) + strlen(macroP) + 8);
    tP = textP + sprintf(textP, "-D%s=\"", macroP);
    for( pP = gArgsNameP; *pP; pP++ )
    {
        if( (*pP == '"') || (*pP == '\\') )
        {
            *tP = '\\';
            tP++;
        }
        *tP = *pP;
        tP++;
    }
    strcpy(tP, "\"");
    cppArg(textP);
}

// Defines the library's names for main's command line (Lib/args.c) when the
// program names #pragma args or main takes (int, char **).
// A program with neither gets none, and args.c compiles to nothing.
// envDefine gave the packages __C1_ARGS_ENV before it was known whether the
// line's settings are read, so it is taken back here when they are not.
static void
argsDefines(void)
{
const char *promptP;
char *textP;
SrcLoc loc;
int pragma;

    pragma = progArgsPragma(&promptP, &loc);
    if( !pragma && (gCheckMainParams != 2) )
    {
        return;
    }
    cppArg((gCheckMainParams == 2)?"-D__C1_ARGS_MAIN=2":"-D__C1_ARGS_MAIN=0");
    if( pragma )
    {
        cppArg("-D__C1_ARGS_READ=1");
    }
    if( progEnvLineMay() && !progEnvLine() )
    {
        cppArg("-U__C1_ARGS_ENV");
    }
    nameDefine("__C1_ARGS_NAME");
    if( pragma && promptP )
    {
        textP = treeAlloc(strlen(promptP) + 32);
        sprintf(textP, "-D__C1_ARGS_PROMPT=%s", promptP);
        cppArg(textP);
    }
}

// Defines __C1_ENV, the table of getenv's names and values, for a program
// given any by #pragma env or -env, and closes the pragma to the files
// compiled later.
// Defines __C1_ARGS_ENV, under which getenv reads the command line's
// settings first, for a program that may need it.
// A program with neither gets no define, and its getenv returns NULL.
static void
envDefine(void)
{
char *initP;
char *textP;

    progEnvClose();
    if( progEnvLineMay() )
    {
        cppArg("-D__C1_ARGS_ENV=1");
    }
    initP = progEnvInit();
    if( !initP )
    {
        return;
    }
    textP = treeAlloc(strlen(initP) + 16);
    sprintf(textP, "-D__C1_ENV=%s", initP);
    cppArg(textP);
}

// Runs am1 on fileP in dirP, where its outputs go, flagP and flag2P (or
// NULL) before the file, stdout and stderr on outFd and errFd (or -1).
// Returns nonzero on a status other than 0 or no .rim beside the source.
// Notes:
// - Under -w am1's warnings are also turned off.
//   These are the three am1 writes by default, which a program's __asm can
//   draw.
static int
runAm1Flags(const char *dirP, const char *fileP, const char *flagP, const char *flag2P, int outFd, int errFd)
{
const char *argv[12];
char *rimP;
pid_t pid;
size_t len;
int status;
int argc;

    len = strlen(dirP) + strlen(fileP) + 8;
    rimP = treeAlloc(len);
    snprintf(rimP, len, "%s/%s", dirP, fileP);
    len = strlen(rimP);
    if( (len > 4) && (strcmp(rimP + len - 4, ".am1") == 0) )
    {
        strcpy(rimP + len - 4, ".ovl");
        // An old build's overlays beside a new tape would be written to the
        // drum when the tape is loaded.
        // am1 writes a .ovl only when the program has overlays.
        remove(rimP);
        strcpy(rimP + len - 4, ".rim");
    }
    remove(rimP);
    argc = 0;
    argv[argc++] = setting("C1_AM1", C1_AM1);
    argv[argc++] = "-i";
    argv[argc++] = setting("C1_AM1INCLUDE", C1_AM1_INCLUDE);
    if( gDiagQuiet )
    {
        argv[argc++] = "-W=-law";
        argv[argc++] = "-W=-type340";
        argv[argc++] = "-W=-overlay";
    }
    if( flagP )
    {
        argv[argc++] = flagP;
    }
    if( flag2P )
    {
        argv[argc++] = flag2P;
    }
    argv[argc++] = fileP;
    argv[argc] = NULL;

    fflush(stdout);
    fflush(stderr);
    pid = fork();
    if( pid < 0 )
    {
        diagFatal("cannot start am1");
    }
    if( pid == 0 )
    {
        if( (dirP[0] != '\0') && (chdir(dirP) != 0) )
        {
            fprintf(stderr, "c1: cannot enter %s\n", dirP);
            _exit(127);
        }
        if( outFd >= 0 )
        {
            dup2(outFd, 1);
        }
        if( errFd >= 0 )
        {
            dup2(errFd, 2);
        }
        execvp(argv[0], (char *const *)argv);
        fprintf(stderr, "c1: cannot run %s\n", argv[0]);
        _exit(127);
    }
    if( waitpid(pid, &status, 0) < 0 )
    {
        diagFatal("lost am1");
    }
    return ( !WIFEXITED(status) || (WEXITSTATUS(status) != 0) || (access(rimP, F_OK) != 0) );
}

// Runs am1 as runAm1Flags does, with one flag or none.
static int
runAm1(const char *dirP, const char *fileP, const char *flagP, int outFd, int errFd)
{
    return runAm1Flags(dirP, fileP, flagP, NULL, outFd, errFd);
}

static const char *trialDir(void);
static void removeTrialDir(void);

// Runs am1 -S on a program with overlays under -map, and adds to the bank map
// am1's drum layout, since am1 chooses the overlays' tracks.
// Returns nonzero when am1 fails.
static int
assembleWithDrumMap(const char *dirP, const char *am1NameP)
{
char outText[4096];
char line[512];
FILE *fP;
int outFd;
int failed;
int on;

    snprintf(outText, sizeof(outText), "%s/am1-S.out", trialDir());
    outFd = open(outText, (O_WRONLY | O_CREAT | O_TRUNC), 0644);
    if( outFd < 0 )
    {
        diagFatal("cannot write %s", outText);
    }
    failed = runAm1(dirP, am1NameP, "-S", outFd, -1);
    close(outFd);
    fP = fopen(outText, "r");
    on = 0;
    while( fP && fgets(line, sizeof(line), fP) )
    {
        if( strncmp(line, "Overlays on the drum", 20) == 0 )
        {
            on = 1;
        }
        if( on )
        {
            fputs(line, stdout);
        }
    }
    if( fP )
    {
        fclose(fP);
    }
    removeTrialDir();
    return failed;
}

// Runs am1 on the program's .am1, in the program's directory.
// Returns nonzero when am1 fails.
static int
assemble(const char *basePathP)
{
char *dirP;
char *slashP;
const char *fileP;
char *am1NameP;

    dirP = treeStrdup(basePathP);
    slashP = strrchr(dirP, '/');
    if( slashP )
    {
        *slashP = '\0';
        fileP = slashP + 1;
    }
    else
    {
        dirP = treeStrdup(".");
        fileP = basePathP;
    }
    am1NameP = treeAlloc(strlen(fileP) + 8);
    sprintf(am1NameP, "%s.am1", fileP);
    if( !(gBankMap && (ovlUsed() || bankDrumText())) )
    {
        return runAm1(dirP, am1NameP, NULL, -1, -1);
    }
    return assembleWithDrumMap(dirP, am1NameP);
}

// A private directory for trial assemblies, made on first use.
// removeTrialDir removes it with its files.
static char gTrialDir[64] = "";

// Returns the trial directory, made on first use.
static const char *
trialDir(void)
{
    if( gTrialDir[0] == '\0' )
    {
        strcpy(gTrialDir, "/tmp/c1.XXXXXX");
        if( !mkdtemp(gTrialDir) )
        {
            diagFatal("cannot make a directory for the trial assembly");
        }
    }
    return gTrialDir;
}

// Removes a directory and the files in it.
static void
removeDir(const char *pathP)
{
struct dirent *eP;
char pathText[4096];
DIR *dirP;

    dirP = opendir(pathP);
    if( dirP )
    {
        while( (eP = readdir(dirP)) )
        {
            if( (strcmp(eP->d_name, ".") != 0) && (strcmp(eP->d_name, "..") != 0) )
            {
                snprintf(pathText, sizeof(pathText), "%s/%s", pathP, eP->d_name);
                remove(pathText);
            }
        }
        closedir(dirP);
    }
    rmdir(pathP);
}

// Removes the trial directory and its files, when one was made.
static void
removeTrialDir(void)
{
    if( gTrialDir[0] == '\0' )
    {
        return;
    }
    removeDir(gTrialDir);
    gTrialDir[0] = '\0';
}

// Copies a file.
// Returns nonzero when it cannot.
static int
copyFile(const char *fromP, const char *toP)
{
char buffer[8192];
FILE *inP;
FILE *outP;
size_t n;
int failed;

    inP = fopen(fromP, "r");
    if( !inP )
    {
        return 1;
    }
    outP = fopen(toP, "w");
    if( !outP )
    {
        fclose(inP);
        return 1;
    }
    failed = 0;
    while( (n = fread(buffer, 1, sizeof(buffer), inP)) > 0 )
    {
        if( fwrite(buffer, 1, n, outP) != n )
        {
            failed = 1;
        }
    }
    fclose(inP);
    if( fclose(outP) != 0 )
    {
        failed = 1;
    }
    return failed;
}

// Copies a file's text to outP.
static void
copyText(const char *pathP, FILE *outP)
{
char buffer[8192];
FILE *inP;
size_t n;

    inP = fopen(pathP, "r");
    if( !inP )
    {
        return;
    }
    while( (n = fread(buffer, 1, sizeof(buffer), inP)) > 0 )
    {
        fwrite(buffer, 1, n, outP);
    }
    fclose(inP);
}

// Copies a file's text to stderr.
static void
showFile(const char *pathP)
{
    copyText(pathP, stderr);
}

// Assembles a copy of the program's .am1 as nameP in the trial directory,
// with am1's switch flagP, NULL for none, its messages kept there in am1.err.
// Returns nonzero when it fails, which in bank 0 means it does not fit.
static int
trialAssemble(const char *basePathP, const char *nameP, const char *flagP)
{
char fromText[4096];
char toText[4096];
char errText[4096];
int errFd;
int failed;

    snprintf(fromText, sizeof(fromText), "%s.am1", basePathP);
    snprintf(toText, sizeof(toText), "%s/%s", trialDir(), nameP);
    snprintf(errText, sizeof(errText), "%s/am1.err", trialDir());
    if( copyFile(fromText, toText) )
    {
        diagFatal("cannot copy %s for the trial assembly", fromText);
    }
    errFd = open(errText, (O_WRONLY | O_CREAT | O_TRUNC), 0644);
    if( errFd < 0 )
    {
        diagFatal("cannot write %s", errText);
    }
    failed = runAm1(trialDir(), nameP, flagP, errFd, errFd);
    close(errFd);
    return failed;
}

// Returns the bank of the line in nameP, a trial .am1, where am1.err in the
// trial directory says am1 stopped for want of room, by the last "bank"
// line above it, or -1 when am1 stopped for another reason or elsewhere.
static int
amRoomBank(const char *nameP)
{
char pathText[4096];
char line[512];
char fileText[256];
FILE *fP;
int room;
int lineNo;
int at;
int bank;
int n;

    snprintf(pathText, sizeof(pathText), "%s/am1.err", trialDir());
    fP = fopen(pathText, "r");
    if( !fP )
    {
        return -1;
    }
    // am1 names the place on the line after its message.
    // The second text is that of an assert banks.c writes.
    room = 0;
    at = -1;
    while( fgets(line, sizeof(line), fP) )
    {
        if( (strncmp(line, "at line ", 8) == 0) && room
            && (sscanf(line, "at line %d, file %255s", &n, fileText) == 2)
            && (strcmp(fileText, nameP) == 0) )
        {
            at = n;
        }
        room = ( (strstr(line, "memory bank size of 4096 words") != NULL)
                 || (strstr(line, "runs into the read-in loader") != NULL) );
    }
    fclose(fP);
    if( at < 0 )
    {
        return -1;
    }
    snprintf(pathText, sizeof(pathText), "%s/%s", trialDir(), nameP);
    fP = fopen(pathText, "r");
    if( !fP )
    {
        return -1;
    }
    // Without a home bank the program starts in bank 0, by no line.
    // c1 writes each other part after a line "bank N", N in octal.
    bank = 0;
    lineNo = 0;
    while( (lineNo < at) && fgets(line, sizeof(line), fP) )
    {
        lineNo++;
        if( (strncmp(line, "bank ", 5) == 0) && (sscanf(line + 5, "%o", &n) == 1) )
        {
            bank = n;
        }
    }
    fclose(fP);
    return bank;
}

// Checks by a trial assembly that what the written program has in bank 0, or
// in the home bank, fits.
// Returns nonzero, reported, when it does not fit.
// Notes:
// - The placement counts only what it places there, not the start-up code,
//   the run-time and c1's tables, which every program over banks keeps
//   there.
static int
zeroFits(const char *basePathP)
{
char errText[4096];
int funcs;
int code;

    if( (trialAssemble(basePathP, "check.am1", NULL) == 0) || (amRoomBank("check.am1") != gHomeBank) )
    {
        // Another failure is am1's to report at the program's assembly.
        return 0;
    }
    snprintf(errText, sizeof(errText), "%s/am1.err", trialDir());
    showFile(errText);
    fprintf(stderr, "c1: bank %d has no room for the start-up code, the run-time and c1's tables, which a program over banks keeps there\n",
            gHomeBank);
    // The signal handlers' save table, when no bank above had room for it.
    code = genSigTableZero(&funcs);
    if( code > 0 )
    {
        fprintf(stderr, "c1: 0%o words of them save the frames of the %d functions a signal handler can reach\n",
                code, funcs);
    }
    return 1;
}

// Returns -map's run-time section, read from the trial directory's nameP, an
// .am1, and the listing and origin map am1 -l wrote next to it.
// Returns NULL when they cannot be read.
static RtMap *
mapRead(const char *nameP)
{
char am1Text[4096];
char lstText[4096];
char mapText[4096];
size_t len;

    snprintf(am1Text, sizeof(am1Text), "%s/%s", trialDir(), nameP);
    len = strlen(am1Text);
    if( (len < 4) || (strcmp(am1Text + len - 4, ".am1") != 0) )
    {
        return NULL;
    }
    snprintf(lstText, sizeof(lstText), "%.*s.lst", (int)(len - 4), am1Text);
    snprintf(mapText, sizeof(mapText), "%.*s.map", (int)(len - 4), am1Text);
    return rtmapRead(am1Text, lstText, mapText, setting("C1_RUNTIME", C1_RUNTIME_DIR),
                     setting("C1_LIB", C1_LIBRARY_DIR));
}

// Writes -map's report for a program over several banks, with bank 0's words
// and the run-time section measured by a trial assembly with -l.
// When that trial fails, the banks are reported unmeasured.
static void
writeBankMap(const char *basePathP)
{
RtMap *mP;

    mP = NULL;
    if( trialAssemble(basePathP, "map.am1", "-l") == 0 )
    {
        mP = mapRead("map.am1");
    }
    bankMap(mP?rtmapBank0Words(mP):-1);
    if( mP )
    {
        rtmapWrite(stdout, mP);
    }
}

static int banksHighest(const char *basePathP, int *highestP);

// Writes -size's line for the program written at basePathP.am1, named nameP,
// measured by a trial assembly with am1 -S -l (sizes.c).
// Returns 0, or nonzero, reported, when the program cannot be measured.
// Notes:
// - bss takes the stack, the heap and the windows, which hold no word of
//   the tape.
//   A stack in bank 0 runs from __stack to the read-in loader at 07751.
static int
sizeProgram(const char *basePathP, const char *nameP)
{
char fromText[4096];
char am1Text[4096];
char lstText[4096];
char mapText[4096];
char outText[4096];
char errText[4096];
SizeCounts counts;
long stack;
int outFd;
int errFd;
int failed;

    snprintf(fromText, sizeof(fromText), "%s.am1", basePathP);
    snprintf(am1Text, sizeof(am1Text), "%s/size.am1", trialDir());
    snprintf(lstText, sizeof(lstText), "%s/size.lst", trialDir());
    snprintf(mapText, sizeof(mapText), "%s/size.map", trialDir());
    snprintf(outText, sizeof(outText), "%s/size.out", trialDir());
    snprintf(errText, sizeof(errText), "%s/am1.err", trialDir());
    if( copyFile(fromText, am1Text) )
    {
        diagFatal("cannot copy %s for the trial assembly", fromText);
    }
    outFd = open(outText, (O_WRONLY | O_CREAT | O_TRUNC), 0644);
    errFd = open(errText, (O_WRONLY | O_CREAT | O_TRUNC), 0644);
    if( (outFd < 0) || (errFd < 0) )
    {
        diagFatal("cannot write in %s", trialDir());
    }
    failed = runAm1Flags(trialDir(), "size.am1", "-S", "-l", outFd, errFd);
    close(outFd);
    close(errFd);
    if( !failed )
    {
        failed = sizeMeasure(am1Text, lstText, mapText, outText, &counts);
    }
    if( failed )
    {
        showFile(errText);
        fprintf(stderr, "c1: -size: the program could not be measured\n");
        removeTrialDir();
        return 1;
    }
    // The heap starts after the program's own words, not a placed block's.
    if( placedCount() > 0 )
    {
        banksHighest(basePathP, counts.highest);
    }
    stack = 0;
    if( gProgram.recursive )
    {
        stack = ( (counts.stackAt >= 0)?(bankZeroEnd() - (counts.stackAt & 07777)):gProgram.stackSize );
    }
    sizeWrite(stdout, &counts, stack, bankHeapWords(counts.highest), nameP);
    removeTrialDir();
    return 0;
}

// Opens the trial directory's baseP.am1 for a measure in bank 1, a program of
// one word in bank 0 and then bank 1 from 0.
// The caller writes what is measured and closes it with measureBank1.
static FILE *
measureOpen(const char *baseP, const char *whatP)
{
char pathText[4096];
FILE *fP;

    snprintf(pathText, sizeof(pathText), "%s/%s.am1", trialDir(), baseP);
    fP = fopen(pathText, "w");
    if( !fP )
    {
        diagFatal("cannot write %s", pathText);
    }
    fprintf(fP, "c1 measures %s\n100/\n    hlt\nbank 1\n0/\n", whatP);
    return fP;
}

// Closes fP, which measureOpen opened, and assembles it by am1 -S.
// Returns the words bank 1 holds, what was written there and its constants,
// or -1, reported, when it cannot be measured.
static int
measureBank1(FILE *fP, const char *baseP, const char *whatP)
{
char nameText[256];
char outText[4096];
char line[256];
int outFd;
int highest;

    fprintf(fP, "bank 0\nstart 100\n");
    fclose(fP);
    snprintf(nameText, sizeof(nameText), "%s.am1", baseP);
    snprintf(outText, sizeof(outText), "%s/%s.out", trialDir(), baseP);
    outFd = open(outText, (O_WRONLY | O_CREAT | O_TRUNC), 0644);
    if( outFd < 0 )
    {
        diagFatal("cannot write %s", outText);
    }
    highest = -1;
    if( runAm1(trialDir(), nameText, "-S", outFd, outFd) == 0 )
    {
        fP = fopen(outText, "r");
        while( fP && fgets(line, sizeof(line), fP) )
        {
            if( strncmp(line, "Bank 1, ", 8) == 0 )
            {
                highest = (int)strtol(line + 8, NULL, 8);
            }
        }
        if( fP )
        {
            fclose(fP);
        }
    }
    close(outFd);
    if( highest < 0 )
    {
        fprintf(stderr, "c1: cannot measure %s\n", whatP);
        showFile(outText);
        return -1;
    }
    return ( highest + 1 );
}

// Returns the words a copy of bytes.am1 takes alone in a bank, its constants
// included, measured by am1 -S.
// Returns -1, reported, when it cannot be.
static int
bytesWords(const char *runtimeDirP)
{
FILE *fP;

    fP = measureOpen("bytes", "bytes.am1");
    genPasteRuntime(fP, runtimeDirP, "bytes.am1");
    fprintf(fP, "    constants\n");
    return measureBank1(fP, "bytes", "the run-time's bytes.am1");
}

// Returns the words the file system's library, devices.c's devFsLibrary,
// takes alone in a bank, its constants included, measured as bytesWords does.
// Returns -1, reported, when it cannot be.
static int
fsWords(void)
{
FILE *fP;

    fP = measureOpen("fslib", "the file system's library");
    devFsLibrary(fP);
    return measureBank1(fP, "fslib", "the file system's library");
}

// Returns the words the decimal conversions, fconv.am1, take alone in a bank,
// their constants included, measured as bytesWords does.
// Only the halves the program reaches are measured, as the program
// assembles them.
// Returns -1, reported, when they cannot be.
static int
fcvWords(const char *runtimeDirP)
{
FILE *fP;

    fP = measureOpen("fconv", "fconv.am1");
    // No C1_JDA_FCV define, each of which leaves a parameter word out, so
    // the measure is the most they take.
    fprintf(fP, "#define C1_FCVBANK 1\n");
    genFconvDefines(fP);
    genPasteRuntime(fP, runtimeDirP, "fconv.am1");
    fprintf(fP, "    constants\n");
    return measureBank1(fP, "fconv", "the run-time's fconv.am1");
}

// Measures the am1 files on the command line alone in bank 1, as one unit
// with its constants, and gives am1unit.c its words and the global labels
// the .sym of am1 -s lists.
// Returns nonzero, reported, when the unit does not assemble, places a word
// outside bank 1 or holds a label of the form of c1's names.
// Notes:
// - It runs for every program with an am1 file, since the .sym is where c1
//   learns the labels an __asm can name.
static int
unitMeasure(void)
{
char outText[4096];
char symText[4096];
char line[256];
SrcLoc none;
FILE *fP;
int highest;
int outFd;
int failed;
int bank;
int at;

    fP = measureOpen("unit", "the am1 files");
    unitWriteText(fP);
    fprintf(fP, "bank 0\nstart 100\n");
    fclose(fP);
    snprintf(outText, sizeof(outText), "%s/unit.out", trialDir());
    snprintf(symText, sizeof(symText), "%s/unit.sym", trialDir());
    outFd = open(outText, (O_WRONLY | O_CREAT | O_TRUNC), 0644);
    if( outFd < 0 )
    {
        diagFatal("cannot write %s", outText);
    }
    failed = runAm1Flags(trialDir(), "unit.am1", "-S", "-s", outFd, outFd);
    close(outFd);
    if( failed )
    {
        showFile(outText);
        fprintf(stderr, "c1: cannot assemble %s\n", unitNames());
        removeTrialDir();
        return 1;
    }
    // Bank 0 holds the measure's one word at 0100, and bank 1 the unit from
    // 0.
    // A word anywhere else is one the unit placed itself, as an included
    // file's origin or bank would.
    none.fileP = NULL;
    none.line = 0;
    highest = -1;
    fP = fopen(outText, "r");
    while( fP && fgets(line, sizeof(line), fP) )
    {
        if( sscanf(line, "Bank %d, %o", &bank, &at) != 2 )
        {
            continue;
        }
        if( bank == 1 )
        {
            highest = at;
        }
        else if( (bank != 0) || (at != 0100) )
        {
            diagError(none, "%s place%s a word in bank %d, outside c1's place for %s: c1 places an am1 file's words",
                      unitNames(), (unitCount() > 1)?"":"s", bank, (unitCount() > 1)?"them":"it");
            failed = 1;
        }
    }
    if( fP )
    {
        fclose(fP);
    }
    unitSetWords(highest + 1);
    if( !failed && unitReadSymbols(symText) )
    {
        failed = 1;
    }
    removeTrialDir();
    return failed;
}

// Opens base.am1 for writing, and leaves its path in *pathPP and the
// program's title in *titlePP.
static FILE *
openProgram(const char *basePathP, char **pathPP, char **titlePP)
{
const char *nameP;
FILE *outP;

    *pathPP = treeAlloc(strlen(basePathP) + 8);
    sprintf(*pathPP, "%s.am1", basePathP);
    nameP = strrchr(basePathP, '/');
    nameP = nameP?(nameP + 1):basePathP;
    *titlePP = treeAlloc(strlen(nameP) + 32);
    sprintf(*titlePP, "c1 program %s", nameP);
    outP = fopen(*pathPP, "w");
    if( !outP )
    {
        diagFatal("cannot write %s", *pathPP);
    }
    return outP;
}

// A writer of the generated program, genProgram in bank 0 alone or
// bankWrite over several banks.
// Each runs passes that change the code.
typedef int (*ProgramWriter)(FILE *outP, const char *titleP, const char *runtimeDirP);

static int writeInChild(ProgramWriter writeP, FILE *outP, const char *titleP, const char *runtimeDirP, int quiet);

// Writes the generated program into base.am1 in bank 0 alone, and leaves the
// title in *titlePP.
// A child process does it when inChild is set, so this one keeps the code.
// Returns nonzero on failure, the file then removed.
static int
writeProgram(const char *basePathP, int inChild, char **titlePP)
{
const char *runtimeDirP;
char *pathP;
FILE *outP;
int failed;

    runtimeDirP = setting("C1_RUNTIME", C1_RUNTIME_DIR);
    outP = openProgram(basePathP, &pathP, titlePP);
    if( inChild )
    {
        failed = writeInChild(genProgram, outP, *titlePP, runtimeDirP, 0);
    }
    else
    {
        failed = genProgram(outP, *titlePP, runtimeDirP);
    }
    if( fclose(outP) != 0 )
    {
        failed = 1;
    }
    if( failed )
    {
        remove(pathP);
    }
    return failed;
}

// Copies the program at fromP to toP without its placed __asm blocks and the
// checks c1 writes for them, so a measure gives where the program's own words
// end.
// Returns nonzero when it cannot.
static int
copyUnplaced(const char *fromP, const char *toP)
{
char line[4096];
FILE *inP;
FILE *outP;
int inside;
int failed;

    inP = fopen(fromP, "r");
    if( !inP )
    {
        return 1;
    }
    outP = fopen(toP, "w");
    if( !outP )
    {
        fclose(inP);
        return 1;
    }
    // The program can run on past a block's address here, so c1's checks of
    // it, each a line of its own, are left out too.
    inside = 0;
    while( fgets(line, sizeof(line), inP) )
    {
        if( strncmp(line, PLACED_MARK_END, strlen(PLACED_MARK_END)) == 0 )
        {
            inside = 0;
        }
        else if( strncmp(line, PLACED_MARK, strlen(PLACED_MARK)) == 0 )
        {
            inside = 1;
        }
        else if( !inside && (strncmp(line, "    assert ", 11) != 0) )
        {
            fputs(line, outP);
        }
    }
    failed = ferror(outP);
    fclose(inP);
    return ( (fclose(outP) != 0) || failed );
}

// Stores each bank's highest address in base.am1 in highestP[0] to
// highestP[MAX_BANKS - 1], from am1 -S on a copy in the trial directory, -1
// for a bank am1 does not list or lists as holding none.
// Notes:
// - Returns nonzero when it does not assemble, which the program's assembly
//   then reports.
// - The placed __asm blocks are left out, since every reader wants where the
//   other words end.
static int
banksHighest(const char *basePathP, int *highestP)
{
char fromText[4096];
char toText[4096];
char outText[4096];
char line[256];
char *endP;
FILE *fP;
int outFd;
int failed;
int bank;
int b;

    for( b = 0; b < MAX_BANKS; b++ )
    {
        highestP[b] = -1;
    }
    snprintf(fromText, sizeof(fromText), "%s.am1", basePathP);
    snprintf(toText, sizeof(toText), "%s/zero.am1", trialDir());
    snprintf(outText, sizeof(outText), "%s/zero.out", trialDir());
    if( (placedCount() > 0)?copyUnplaced(fromText, toText):copyFile(fromText, toText) )
    {
        diagFatal("cannot copy %s for the trial assembly", fromText);
    }
    outFd = open(outText, (O_WRONLY | O_CREAT | O_TRUNC), 0644);
    if( outFd < 0 )
    {
        diagFatal("cannot write %s", outText);
    }
    failed = runAm1(trialDir(), "zero.am1", "-S", outFd, outFd);
    if( !failed )
    {
        // am1 writes "Bank N, 0HHHH (D decimal)", N in decimal, or "Bank N,
        // none" for a bank named but given no word.
        fP = fopen(outText, "r");
        while( fP && fgets(line, sizeof(line), fP) )
        {
            if( strncmp(line, "Bank ", 5) != 0 )
            {
                continue;
            }
            bank = (int)strtol(line + 5, &endP, 10);
            if( (bank >= 0) && (bank < MAX_BANKS) && (strncmp(endP, ", 0", 3) == 0) )
            {
                highestP[bank] = (int)strtol(endP + 2, NULL, 8);
            }
        }
        if( fP )
        {
            fclose(fP);
        }
    }
    close(outFd);
    return failed;
}

// Returns the highest address in base.am1 of bank 0, or of the home bank, as
// banksHighest measures it, or -1 when it does not assemble.
static int
zeroHighest(const char *basePathP)
{
int highest[MAX_BANKS];

    if( banksHighest(basePathP, highest) )
    {
        return -1;
    }
    return highest[gHomeBank];
}

// Refuses the lowest placed __asm above the start-up code when the program's
// own words, in the bank it starts in, reach it.
// Returns nonzero when they do, reported at its pragma.
static int
ceilingRefused(const char *basePathP)
{
int highest[MAX_BANKS];
Placed *pP;
int after;

    pP = placedCeiling();
    if( !pP || banksHighest(basePathP, highest) )
    {
        return 0;
    }
    after = bankZeroWords();
    if( (highest[gHomeBank] + after) < pP->first )
    {
        return 0;
    }
    if( after > 0 )
    {
        diagError(pP->loc, "the __asm at 0%o is inside the program's own words in bank %d, which end at 0%o with %d more after them for its stack, heap or drum text",
                  placedAddress(pP, pP->first), gHomeBank, placedAddress(pP, highest[gHomeBank]), after);
    }
    else
    {
        diagError(pP->loc, "the __asm at 0%o is inside the program's own words in bank %d, which end at 0%o",
                  placedAddress(pP, pP->first), gHomeBank, placedAddress(pP, highest[gHomeBank]));
    }
    return 1;
}

// Measures the written program's heap under #pragma heap(all), whose runs
// start where am1 ends each bank's words, and warns when it is small.
// A program that does not assemble is left to its assembly to report.
static void
heapFloorCheck(const char *basePathP)
{
int highest[MAX_BANKS];

    if( !gProgram.needHeap || !gProgram.heapAll )
    {
        return;
    }
    if( banksHighest(basePathP, highest) == 0 )
    {
        bankHeapCheck(highest);
    }
}

// Writes the program into outP in a child process, since the writer's passes
// change the code and the next placement over banks is made on it as it is.
// Its diagnostics are discarded when quiet is set.
// Returns the writer's status, nonzero too when the child cannot run.
static int
writeInChild(ProgramWriter writeP, FILE *outP, const char *titleP, const char *runtimeDirP, int quiet)
{
pid_t pid;
int status;
int failed;

    fflush(stdout);
    fflush(stderr);
    fflush(outP);
    pid = fork();
    if( pid < 0 )
    {
        diagFatal("cannot start the program's writing");
    }
    if( pid == 0 )
    {
        if( quiet && !freopen("/dev/null", "w", stderr) )
        {
            _exit(1);
        }
        failed = writeP(outP, titleP, runtimeDirP);
        if( fflush(outP) != 0 )
        {
            failed = 1;
        }
        fflush(stdout);
        fflush(stderr);
        _exit(failed?1:0);
    }
    if( waitpid(pid, &status, 0) != pid )
    {
        return 1;
    }
    return ( !WIFEXITED(status) || (WEXITSTATUS(status) != 0) );
}

// Runs the writer in this process on the code a child wrote, so this
// process's state and counts are the written program's when nothing more is
// placed.
// Its text and its diagnostics are discarded, since the child's were shown.
static void
writeQuiet(ProgramWriter writeP, const char *titleP, const char *runtimeDirP)
{
FILE *nullP;
int savedFd;
int nullFd;

    fflush(stderr);
    savedFd = dup(2);
    nullFd = open("/dev/null", O_WRONLY);
    nullP = fopen("/dev/null", "w");
    if( (savedFd < 0) || (nullFd < 0) || !nullP )
    {
        diagFatal("cannot open /dev/null");
    }
    dup2(nullFd, 2);
    close(nullFd);
    writeP(nullP, titleP, runtimeDirP);
    fclose(nullP);
    fflush(stderr);
    dup2(savedFd, 2);
    close(savedFd);
}

// Writes the program as it is placed into base.am1, in a child process, and
// assembles it.
// Returns the highest address of bank 0, or of the home bank, or -1 when it
// cannot be written or does not assemble, not reported.
static int
measurePlaced(const char *basePathP)
{
char *pathP;
char *titleP;
FILE *outP;
int failed;

    outP = openProgram(basePathP, &pathP, &titleP);
    failed = writeInChild(bankWrite, outP, titleP, setting("C1_RUNTIME", C1_RUNTIME_DIR), 1);
    if( (fclose(outP) != 0) || failed )
    {
        return -1;
    }
    return zeroHighest(basePathP);
}

// Goes on with a program that has no room above bank 0, by opening bank 0 to
// it, or by what comes next when it does not fit even so (bankOpenEnd).
// *openedP is set when bank 0 opened holds it, its room then filled.
// Returns nonzero on failure, reported, or when bankOpenWanted is set again,
// for the program generated smaller.
// Notes:
// - Only am1 knows bank 0's room, so a placement made for that is assembled
//   first.
//   What is placed by it is assembled too before it is accepted, since a
//   program that does not fit bank 0 after all can still have overlays.
static int
placeByOpening(const char *basePathP, int *openedP)
{
int highest;
int held;

    highest = bankPlaceMeasure()?-1:measurePlaced(basePathP);
    held = 0;
    if( (highest >= 0) && !bankPlaceOpen(highest) )
    {
        held = bankOpenHolds(measurePlaced(basePathP));
    }
    *openedP = held;
    return bankOpenEnd(held);
}

// Generates the program again over several banks and writes it into base.am1.
// Returns nonzero on failure, reported, the file then removed.
static int
writeBankProgram(const char *basePathP)
{
const char *runtimeDirP;
char *pathP;
char *titleP;
FILE *outP;
int failed;
int words;
int fs;
int fcv;
int fill;
int opened;
int map;
int highest;
int kept;

    runtimeDirP = setting("C1_RUNTIME", C1_RUNTIME_DIR);
    words = bytesWords(runtimeDirP);
    if( words < 0 )
    {
        return 1;
    }
    fs = 0;
    if( gProgram.needDevio & RT_FSIO )
    {
        fs = fsWords();
        if( fs < 0 )
        {
            return 1;
        }
    }
    // The decimal conversions go in a bank by themselves, when there is one
    // besides bank 0 to take.
    fcv = 0;
    if( (gProgram.needFloat & FL_CONV) && (bankOthers() > 0) )
    {
        fcv = fcvWords(runtimeDirP);
        if( fcv < 0 )
        {
            return 1;
        }
    }
    fill = bankFillMay();
    // -map reports only the final placement, once it is written and
    // measured.
    map = gBankMap;
    gBankMap = 0;
    failed = bankPlace(words, fs, fcv, -1);
    opened = 0;
    while( bankOpenWanted() )
    {
        failed = placeByOpening(basePathP, &opened);
    }
    if( opened )
    {
        // Bank 0's room is filled already.
        fill = 0;
    }
    outP = openProgram(basePathP, &pathP, &titleP);
    // The code is kept unwritten only when a fill placement is to be made on
    // it, which saves generating it again.
    kept = ( !failed && fill && bankFillWanted() );
    if( kept )
    {
        failed = writeInChild(bankWrite, outP, titleP, runtimeDirP, 0);
    }
    else if( !failed )
    {
        failed = bankWrite(outP, titleP, runtimeDirP);
    }
    if( fclose(outP) != 0 )
    {
        failed = 1;
    }
    // With the fill, the first placement, written by a child, is assembled to
    // measure bank 0's end, and the program is placed again on the same code
    // with the room filled.
    highest = -1;
    if( !failed && kept )
    {
        highest = zeroHighest(basePathP);
        if( highest >= 0 )
        {
            outP = openProgram(basePathP, &pathP, &titleP);
            failed = bankPlace(words, fs, fcv, highest);
            if( !failed )
            {
                failed = bankWrite(outP, titleP, runtimeDirP);
            }
            if( fclose(outP) != 0 )
            {
                failed = 1;
            }
        }
    }
    if( kept && (highest < 0) )
    {
        writeQuiet(bankWrite, titleP, runtimeDirP);
    }
    if( !failed && ceilingRefused(basePathP) )
    {
        failed = 1;
    }
    if( !failed && gBank0Check )
    {
        failed = zeroFits(basePathP);
    }
    gBankMap = map;
    // A failed placement was left part way, a layout never built.
    // Its stderr lines say what has no room, and no map follows.
    if( map && !failed )
    {
        writeBankMap(basePathP);
    }
    if( failed )
    {
        remove(pathP);
    }
    return failed;
}

// Writes the program in bank 0 alone and tries its assembly.
// A child process writes it when *inChildP is then set, so this one keeps
// the code.
// Returns 0 when it fits, 1 when it does not assemble, or -1 on a failure,
// reported.
static int
trialZero(const char *basePathP, char **titlePP, int *inChildP)
{
int failed;

    for( ;; )
    {
        // When banks can follow, this process keeps the code unwritten for
        // the placement over banks, which keeps it when it is the same
        // (genAgainForBanks).
        *inChildP = ( (bankOthers() > 0) || optFloatMade() );
        if( writeProgram(basePathP, *inChildP, titlePP) )
        {
            return -1;
        }
        // Under -map the trial lists, so it measures bank 0 and the
        // run-time as well.
        failed = trialAssemble(basePathP, "trial.am1", gBankMap?"-l":NULL);
        if( !failed || (bankOthers() > 0) || !optFloatMade() )
        {
            return ( failed?1:0 );
        }
        // With no other bank, the inline loads and stores of doubles are
        // given up here, as bankPlace gives them up over several banks.
        optFloatAllow(0);
        if( genAgainForZero() )
        {
            return -1;
        }
    }
}

// Writes and assembles the program, in bank 0 when it fits there and nothing
// asks for banks, else over several banks.
// Returns nonzero on failure, reported.
static int
buildProgram(const char *basePathP, int stopAtAsm)
{
char errText[4096];
char amText[4096];
RtMap *mP;
char *titleP;
int failed;
int fs;
int inChild;

    if( (gProgram.needDevio & RT_FSIO) && (bankOthers() == 0) )
    {
        // The library is called by farjda in a bank besides the start-up
        // code's, which -banks 1 does not have.
        // With a home bank, bank 0 is not one it can take.
        fs = fsWords();
        removeTrialDir();
        if( fs >= 0 )
        {
            fprintf(stderr, "c1: #pragma device(fs) needs a bank besides bank %d%s for the file system's library (%d words), and %s has none\n",
                    gHomeBank, (gHomeBank > 0)?" and bank 0":"", fs, bankCountSetting());
        }
        return 1;
    }
    if( bankPlanCheck() )
    {
        return 1;
    }
    // A program already generated for several banks is too big for bank 0.
    if( !bankForced() && !gProgram.multiBank )
    {
        failed = trialZero(basePathP, &titleP, &inChild);
        if( failed < 0 )
        {
            return 1;
        }
        if( !failed )
        {
            // A program a child wrote is written here again, quietly, for
            // -map and the counts.
            if( inChild )
            {
                writeQuiet(genProgram, titleP, setting("C1_RUNTIME", C1_RUNTIME_DIR));
            }
            if( gBankMap )
            {
                mP = mapRead("trial.am1");
                printf("c1 bank map: the whole program is in bank %d\n", gHomeBank);
                if( mP )
                {
                    printf("bank %d: %d of 4096 words\n", gHomeBank, rtmapBank0Words(mP));
                }
                if( gProgram.recursive )
                {
                    printf("  the recursion stack: from __stack to 0%o, at least %d words\n",
                           ((gHomeBank << 12) + bankZeroEnd() - 1),
                           genStackNeed(gProgram.stackWords?gProgram.stackWords:0400));
                }
                if( genSigTableWords() > 0 )
                {
                    printf("  the signal handlers' save table: %d words\n", genSigTableWords());
                }
                if( unitCount() > 0 )
                {
                    printf("  the am1 file%s %s: %d words\n", (unitCount() > 1)?"s":"", unitNames(), unitWords());
                }
                framesMapLine(stdout, 0);
                bankDrumTextZeroMap();
                placedMap(stdout);
                bankHeapMap(stdout);
                if( mP )
                {
                    rtmapWrite(stdout, mP);
                }
            }
            heapFloorCheck(basePathP);
            removeTrialDir();
            unitWarnUnnamed(gHomeBank);
            return ( stopAtAsm?0:assemble(basePathP) );
        }
        if( bankOthers() == 0 )
        {
            snprintf(errText, sizeof(errText), "%s/am1.err", trialDir());
            if( !ceilingRefused(basePathP) )
            {
                showFile(errText);
                // am1's line above says why, no room or another error.
                fprintf(stderr, "c1: the program did not assemble in bank %d, the only bank %s allows%s\n", gHomeBank, bankCountSetting(),
                        (gHomeBank > 0)?" besides bank 0, which is for what the program loads":"");
            }
            removeTrialDir();
            // The bank 0 text written for the trial is no program, and a
            // refused compile leaves no output.
            snprintf(amText, sizeof(amText), "%s.am1", basePathP);
            remove(amText);
            return 1;
        }
    }
    failed = writeBankProgram(basePathP);
    if( !failed )
    {
        heapFloorCheck(basePathP);
    }
    removeTrialDir();
    if( failed )
    {
        return 1;
    }
    unitWarnUnnamed(bankNumber(bankUnitBank()));
    return ( stopAtAsm?0:assemble(basePathP) );
}

// Compiles the packages the program names, then the library for the drivers
// the program and its packages name, with the printf split's entries only
// when gPfSplit is set, then links and generates the code.
// The packages are compiled before the library's defines are added, which
// they do not see except the program's name, -O's, the alarm's and
// getenv's values, and before the library, whose definitions theirs
// replace.
// Returns nonzero on any error, reported.
static int
backEnd(int fileCount)
{
int nextIndex;

    nextIndex = (fileCount + 1);
    // Every program has a name, with or without main's command line, so a
    // package's message can name it as BSD's err() does.
    nameDefine("__C1_PROG_NAME");
    // At -O the library and the packages take the forms that buy time
    // with words.
    if( gGenOpt == OPT_SPEED )
    {
        cppArg("-D__C1_OPT_SPEED=1");
    }
    // Above -O0 the library and the packages take the forms that pay only
    // where the optimizer acts, such as time.c's products widened by mul.
    if( gGenOpt != OPT_O0 )
    {
        cppArg("-D__C1_OPT=1");
    }
    // The packages' waits and the library's take the alarm's test.
    devPackageDefines(cppArg);
    // getenv's values reach the library's getenv and a package's, such as
    // the BSD layer's.
    envDefine();
    if( compilePackages(&nextIndex) || (gErrorCount > 0) )
    {
        return 1;
    }
    devLibraryDefines(cppArg);
    argsDefines();
    if( gHeapCheck )
    {
        cppArg("-D__C1_HEAPCHECK=1");
    }
    if( gPfSplit )
    {
        cppArg("-D__C1_PF_ENTRIES=1");
    }
    // Under -fpcheck the library's feholdexcept answers that the stop cannot
    // be held off.
    if( gGenFpCheck )
    {
        cppArg("-D__C1_FPCHECK=1");
    }
    if( compileDirectory(setting("C1_LIB", C1_LIBRARY_DIR), &nextIndex, "") || (gErrorCount > 0) )
    {
        return 1;
    }
    bankHomeCheck();
    progLink();
    if( gErrorCount > 0 )
    {
        return 1;
    }
    ovlCheck();
    progAtStartCheck();
    progEnvCheck();
    progSbs16Check();
    placedCheck();
    if( gErrorCount > 0 )
    {
        return 1;
    }
    nzAnalyze();
    gGenRuntimeDirP = setting("C1_RUNTIME", C1_RUNTIME_DIR);
    return genAll();
}

// Compares two of mapWords' texts, for qsort.
static int
compareTexts(const void *aP, const void *bP)
{
    return strcmp(*(char *const *)aP, *(char *const *)bP);
}

// Returns a program's words by the W lines of the origin map am1 -l wrote at
// mapP, or -1 when it cannot be read.
// They are the words in core, the distinct addresses, and the words of each
// overlay on the drum.
// Overlays sharing a window share its addresses, so by the addresses alone
// they would count as the longest of them.
static long
mapWords(const char *mapP)
{
char line[512];
char addr[64];
char ovl[256];
char key[sizeof(addr) + sizeof(ovl)];
char **addrsPP;
size_t count;
size_t cap;
size_t i;
long words;
FILE *fP;

    fP = fopen(mapP, "r");
    if( !fP )
    {
        return -1;
    }
    cap = 1024;
    count = 0;
    addrsPP = malloc(cap * sizeof(char *));
    while( addrsPP && fgets(line, sizeof(line), fP) )
    {
        // "W addr overlay file line", the overlay "-" for a core word.
        if( (line[0] != 'W') || (line[1] != ' ') || (sscanf(line + 2, "%63s %255s", addr, ovl) != 2) )
        {
            continue;
        }
        // An overlay's word adds two texts, its address and its own.
        if( (count + 2) > cap )
        {
            cap = (cap * 2);
            addrsPP = realloc(addrsPP, cap * sizeof(char *));
            if( !addrsPP )
            {
                break;
            }
        }
        addrsPP[count] = treeStrdup(addr);
        count++;
        if( strcmp(ovl, "-") != 0 )
        {
            snprintf(key, sizeof(key), "%s %s", addr, ovl);
            addrsPP[count] = treeStrdup(key);
            count++;
        }
    }
    fclose(fP);
    if( !addrsPP )
    {
        return -1;
    }
    qsort(addrsPP, count, sizeof(char *), compareTexts);
    words = 0;
    for( i = 0; i < count; i++ )
    {
        if( (i == 0) || (strcmp(addrsPP[i], addrsPP[i - 1]) != 0) )
        {
            words++;
        }
    }
    free(addrsPP);
    return words;
}

// Builds the checked program at basePathP, from the packages and the library
// to its assembly, and writes what -size, the dumps and -opt-counts ask for.
// sizeNameP is the name in -size's line.
// Returns the exit status, 0 or nonzero, reported.
static int
buildAll(int fileCount, const char *basePathP, const char *sizeNameP, int stopAtAsm)
{
int status;

    if( backEnd(fileCount) )
    {
        return 1;
    }
    unitCheckLevels();
    status = buildProgram(basePathP, stopAtAsm);
    // -size acts under -S too, since the trial assembly measures the .am1
    // written.
    if( (status == 0) && gSizeWanted )
    {
        status = sizeProgram(basePathP, sizeNameP);
    }
    if( gIrDump )
    {
        // After the build, which generates again for several banks.
        irDumpWrite(stdout);
        framesDumpWrite(stdout);
        progSummaryDumpWrite(stdout);
        inlineDumpWrite(stdout);
    }
    if( gOptCounts )
    {
        optCountsWrite(stderr);
    }
    return status;
}

// What a printf trial's child sends back.
typedef struct TrialResult
{
    long words;                 // the program's, -1 when the build failed
    int status;                 // the build's exit status
} TrialResult;

// A printf trial, a whole build of the program in a child process, in a
// directory of its own with the build's stdout and stderr beside it, so the
// one chosen is kept and not built again.
typedef struct Trial
{
    pid_t pid;
    int fd;                     // the pipe its result comes back on
    char dirText[64];           // holds stdout, stderr and prog
    char progText[80];          // prog, where the program is built
    char *basePathP;            // the program's path in prog
    TrialResult result;
} Trial;

// Makes a trial's directory for a program to be written at basePathP.
// Notes:
// - The program keeps its name, which is in its title and its strings.
// - An empty .am1 is left there, so trialKeep can tell a build that never
//   reached its .am1 from one that wrote it and removed it.
static void
trialMake(Trial *tP, const char *basePathP)
{
const char *nameP;
char *pathP;
FILE *fP;

    strcpy(tP->dirText, "/tmp/c1w.XXXXXX");
    if( !mkdtemp(tP->dirText) )
    {
        diagFatal("cannot make a directory for the printf trial");
    }
    snprintf(tP->progText, sizeof(tP->progText), "%s/prog", tP->dirText);
    nameP = strrchr(basePathP, '/');
    nameP = nameP?(nameP + 1):basePathP;
    tP->basePathP = treeAlloc(strlen(tP->progText) + strlen(nameP) + 2);
    sprintf(tP->basePathP, "%s/%s", tP->progText, nameP);
    pathP = treeAlloc(strlen(tP->basePathP) + 8);
    sprintf(pathP, "%s.am1", tP->basePathP);
    fP = NULL;
    if( mkdir(tP->progText, 0777) == 0 )
    {
        fP = fopen(pathP, "w");
    }
    if( !fP )
    {
        diagFatal("cannot write %s", pathP);
    }
    fclose(fP);
}

// Removes a trial's directory and all that is in it.
static void
trialRemove(Trial *tP)
{
    removeDir(tP->progText);
    removeDir(tP->dirText);
}

// Sends stream fd, 1 or 2, to the trial's file nameP.
static void
trialStream(Trial *tP, int fd, const char *nameP)
{
char pathText[128];
int fileFd;

    snprintf(pathText, sizeof(pathText), "%s/%s", tP->dirText, nameP);
    fileFd = open(pathText, (O_WRONLY | O_CREAT | O_TRUNC), 0600);
    if( fileFd < 0 )
    {
        diagFatal("cannot write %s", pathText);
    }
    dup2(fileFd, fd);
    close(fileFd);
}

// Returns the words of the program at basePathP.am1, by am1 -l on a copy, or
// -1 when it does not assemble.
static long
programWords(const char *basePathP)
{
char mapText[4096];
long words;

    words = -1;
    if( trialAssemble(basePathP, "words.am1", "-l") == 0 )
    {
        snprintf(mapText, sizeof(mapText), "%s/words.map", trialDir());
        words = mapWords(mapText);
    }
    removeTrialDir();
    return words;
}

// Starts building the program with its printf calls split or not, in a child
// process, so this one's state stays as the front end left it.
// trialWait reads the result.
static void
trialStart(Trial *tP, int split, int fileCount, const char *sizeNameP, int stopAtAsm)
{
int fds[2];

    fflush(stdout);
    fflush(stderr);
    if( pipe(fds) != 0 )
    {
        diagFatal("cannot make a pipe for the printf trial");
    }
    tP->pid = fork();
    if( tP->pid < 0 )
    {
        diagFatal("cannot start the printf trial");
    }
    if( tP->pid == 0 )
    {
        close(fds[0]);
        trialStream(tP, 1, "stdout");
        trialStream(tP, 2, "stderr");
        gPfSplit = split;
        tP->result.status = buildAll(fileCount, tP->basePathP, sizeNameP, stopAtAsm);
        tP->result.words = ( (tP->result.status == 0)?programWords(tP->basePathP):-1 );
        fflush(stdout);
        fflush(stderr);
        if( write(fds[1], &tP->result, sizeof(tP->result)) != (ssize_t)sizeof(tP->result) )
        {
            _exit(1);
        }
        _exit(0);
    }
    close(fds[1]);
    tP->fd = fds[0];
}

// Waits for the trial's child and takes its result, a failed build when it
// ended without sending one.
static void
trialWait(Trial *tP)
{
int status;

    if( read(tP->fd, &tP->result, sizeof(tP->result)) != (ssize_t)sizeof(tP->result) )
    {
        tP->result.words = -1;
        tP->result.status = 1;
    }
    close(tP->fd);
    waitpid(tP->pid, &status, 0);
}

// Copies the trial's file nameP beside basePathP, where the program goes.
// Returns nonzero, *failedPP the path, when it cannot be written.
static int
trialCopy(Trial *tP, const char *nameP, const char *basePathP, char **failedPP)
{
char fromText[4096];
const char *slashP;
char *toP;
int dirLen;

    slashP = strrchr(basePathP, '/');
    dirLen = ( slashP?(int)(slashP + 1 - basePathP):0 );
    toP = treeAlloc(dirLen + strlen(nameP) + 1);
    sprintf(toP, "%.*s%s", dirLen, basePathP, nameP);
    snprintf(fromText, sizeof(fromText), "%s/%s", tP->progText, nameP);
    if( copyFile(fromText, toP) )
    {
        *failedPP = toP;
        return 1;
    }
    return 0;
}

// Leaves the trial's build at basePathP as if it had been made there, its
// diagnostics and output written and its files copied.
// Returns NULL, or the path of a file that cannot be written.
static char *
trialKeep(Trial *tP, const char *basePathP, int stopAtAsm)
{
struct stat info;
struct dirent *eP;
const char *am1NameP;
char *failedP;
char pathText[4096];
DIR *dirP;

    snprintf(pathText, sizeof(pathText), "%s/stderr", tP->dirText);
    showFile(pathText);
    snprintf(pathText, sizeof(pathText), "%s/stdout", tP->dirText);
    copyText(pathText, stdout);
    snprintf(pathText, sizeof(pathText), "%s.am1", tP->basePathP);
    if( stat(pathText, &info) != 0 )
    {
        // A refused compile leaves no output.
        snprintf(pathText, sizeof(pathText), "%s.am1", basePathP);
        remove(pathText);
        return NULL;
    }
    if( info.st_size == 0 )
    {
        return NULL;
    }
    // The .am1 goes first, so the tape is the newer, as make expects.
    failedP = NULL;
    am1NameP = (strrchr(pathText, '/') + 1);
    if( trialCopy(tP, am1NameP, basePathP, &failedP) || stopAtAsm )
    {
        return failedP;
    }
    am1NameP = treeStrdup(am1NameP);
    // An earlier build's tape and overlays go, as runAm1Flags has it.
    snprintf(pathText, sizeof(pathText), "%s.ovl", basePathP);
    remove(pathText);
    snprintf(pathText, sizeof(pathText), "%s.rim", basePathP);
    remove(pathText);
    dirP = opendir(tP->progText);
    while( dirP && !failedP && (eP = readdir(dirP)) )
    {
        if( (strcmp(eP->d_name, ".") != 0) && (strcmp(eP->d_name, "..") != 0) && (strcmp(eP->d_name, am1NameP) != 0) )
        {
            trialCopy(tP, eP->d_name, basePathP, &failedP);
        }
    }
    if( dirP )
    {
        closedir(dirP);
    }
    return failedP;
}

// Returns whether to split the program's literal-format printf calls, 0 at
// -O0, under -fno-printf-split or with no such call, 1 under -O, and -1
// when trials are to decide.
static int
pfChoose(void)
{
    if( !gPfSplitAllowed || (gGenOpt == OPT_O0) || (pfSplitCandidates() == 0) )
    {
        return 0;
    }
    return ( (gGenOpt == OPT_SPEED)?1:-1 );
}

// Builds the program at basePathP both with its printf calls split and with
// them whole, at once, and sets gPfSplit to the one chosen, the split when
// its words are no more than the whole one's or only it builds.
// The build chosen is the program, unless keep is clear, when both are
// discarded.
// Returns the exit status of the build chosen.
static int
pfTrials(int fileCount, const char *basePathP, const char *sizeNameP, int stopAtAsm, int keep)
{
Trial split;
Trial whole;
Trial *bestP;
char *failedP;

    trialMake(&split, basePathP);
    trialMake(&whole, basePathP);
    trialStart(&split, 1, fileCount, sizeNameP, stopAtAsm);
    trialStart(&whole, 0, fileCount, sizeNameP, stopAtAsm);
    trialWait(&split);
    trialWait(&whole);
    gPfSplit = ( (split.result.words >= 0) && ((whole.result.words < 0) || (split.result.words <= whole.result.words)) );
    bestP = ( gPfSplit?&split:&whole );
    failedP = ( keep?trialKeep(bestP, basePathP, stopAtAsm):NULL );
    trialRemove(&split);
    trialRemove(&whole);
    if( failedP )
    {
        diagFatal("cannot write %s", failedP);
    }
    return bestP->result.status;
}

// Runs the assembled program under -interp, placing the IR by the listing and
// symbol table of a copy assembled again with am1 -d in the trial directory.
// Returns interpRun's status, or INTERP_STOPPED when that assembly fails.
static int
interpProgram(const char *basePathP)
{
char fromText[4096];
char toText[4096];
char errText[4096];
char lstText[4096];
char symText[4096];
int errFd;
int status;

    snprintf(fromText, sizeof(fromText), "%s.am1", basePathP);
    snprintf(toText, sizeof(toText), "%s/interp.am1", trialDir());
    snprintf(errText, sizeof(errText), "%s/am1.err", trialDir());
    snprintf(lstText, sizeof(lstText), "%s/interp.lst", trialDir());
    snprintf(symText, sizeof(symText), "%s/interp.sym", trialDir());
    if( copyFile(fromText, toText) )
    {
        diagFatal("cannot copy %s for -interp", fromText);
    }
    errFd = open(errText, (O_WRONLY | O_CREAT | O_TRUNC), 0644);
    if( errFd < 0 )
    {
        diagFatal("cannot write %s", errText);
    }
    status = runAm1(trialDir(), "interp.am1", "-d", errFd, errFd);
    close(errFd);
    if( status )
    {
        showFile(errText);
        fprintf(stderr, "c1: -interp: am1 -d did not assemble the program again\n");
        removeTrialDir();
        return INTERP_STOPPED;
    }
    status = interpRun(lstText, symText, fromText, setting("C1_RUNTIME", C1_RUNTIME_DIR));
    removeTrialDir();
    return status;
}

#ifdef C1_DEVELOPER
// Takes a developer's option at argv[*iP], a pass's -fno- switch, a test
// control, a dump or the interpreter, all left out of a release build.
// Returns 1 when argv[*iP] was one of them, else 0.
static int
devOption(int argc, char **argv, int *iP, int *dumpTreeP, int *interpP)
{
int i;

    i = *iP;
    if( strcmp(argv[i], "-dump-tree") == 0 )
    {
        *dumpTreeP = 1;
    }
    else if( strcmp(argv[i], "-dump-ir") == 0 )
    {
        gIrDump = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-ir-no-recognize") == 0 )
    {
        gIrNoRecognize = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-call-reads-nothing") == 0 )
    {
        gDfCallReadsNothing = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-ptr-store-writes-nothing") == 0 )
    {
        gDfPtrStoreWritesNothing = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-flive-call-reads-none") == 0 )
    {
        gDfFliveCallReadsNone = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-flive-float-none") == 0 )
    {
        gDfFliveFloatNone = 1;
    }
    else if( strcmp(argv[i], "-fno-propagate") == 0 )
    {
        gOptPropagate = 0;
    }
    else if( strcmp(argv[i], "-fno-summaries") == 0 )
    {
        gProgSummaries = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-summary-own-only") == 0 )
    {
        gProgSummaryOwnOnly = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-const-param-any") == 0 )
    {
        gProgConstParamAny = 1;
    }
    else if( strcmp(argv[i], "-fno-jda") == 0 )
    {
        gGenJda = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-jda-first-early") == 0 )
    {
        gGenJdaFirstEarly = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-jda-ptr-no-store") == 0 )
    {
        gGenJdaPtrNoStore = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-fcvcopy-bank0") == 0 )
    {
        gGenFcvCopyBank0 = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-home-bank0") == 0 )
    {
        gGenHomeBank0 = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-home-noexchange") == 0 )
    {
        gGenHomeNoExchange = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-no-sigsave") == 0 )
    {
        gGenNoSigSave = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-no-bank0-check") == 0 )
    {
        gBank0Check = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-no-setjmp-edges") == 0 )
    {
        gIrNoSetjmpEdges = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-absdirect") == 0 )
    {
        gIrAbsDirect = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-no-tag-pops") == 0 )
    {
        gGenNoTagPops = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-no-ovactive") == 0 )
    {
        gGenNoOvActive = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-no-reload") == 0 )
    {
        gGenNoReload = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-no-skip-rewrite") == 0 )
    {
        gGenNoSkipRewrite = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-open-guess") == 0 )
    {
        // Bank 0 opened to a program is taken to have a bank more room than
        // it has, so what is placed there does not assemble.
        gBankOpenGuess = 010000;
    }
    else if( strcmp(argv[i], "-fcontrol-dtstamp") == 0 )
    {
        // The drum text's check expects the wrong overlay, so every fetch
        // from the drum gives the empty string.
        gBankDtStamp = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-no-sigact") == 0 )
    {
        gGenNoSigAct = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-dcsput-blind") == 0 )
    {
        // The run-time's am1 sees the generator's define, and the library's
        // C sees this one, since a -D reaches only the C.
        gGenDcsPutBlind = 1;
        cppArg("-D_C1_CONTROL_DCSPUT_BLIND=1");
    }
    else if( strcmp(argv[i], "-fcontrol-no-alarm-wait") == 0 )
    {
        // The console's read waits do not test the alarm, C1_ALWAIT unset.
        gGenNoAlarmWait = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-intrwrite=off") == 0 )
    {
        // No console write looks for a ^C, C1_INTRW never defined.
        gGenIntrWriteCtl = INTRW_CTL_OFF;
    }
    else if( strcmp(argv[i], "-fcontrol-intrwrite=all") == 0 )
    {
        // A write looks for a ^C even in a program reaching console_getc.
        gGenIntrWriteCtl = INTRW_CTL_ALL;
    }
    else if( strcmp(argv[i], "-fcontrol-intrwrite=drop") == 0 )
    {
        // A char a write takes that is not a ^C is dropped, not held.
        gGenIntrWriteCtl = INTRW_CTL_DROP;
    }
    else if( strcmp(argv[i], "-fcontrol-lineends-high") == 0 )
    {
        // At -O, fd.c's lineEnds leaves a word's high half as it is.
        cppArg("-D_C1_CONTROL_LINEENDS_HIGH=1");
    }
    else if( strcmp(argv[i], "-fcontrol-tcsetattr-nothing") == 0 )
    {
        // termios.c's tcsetattr succeeds and changes no setting.
        cppArg("-D_C1_CONTROL_TCSETATTR_NOTHING=1");
    }
    else if( strcmp(argv[i], "-fno-inline") == 0 )
    {
        gInline = 0;
    }
    else if( strcmp(argv[i], "-fno-printf-split") == 0 )
    {
        gPfSplitAllowed = 0;
    }
    else if( strcmp(argv[i], "-fno-str-suffix") == 0 )
    {
        gGenStrTails = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-suffix-off-by-one") == 0 )
    {
        gGenStrTailOffByOne = 1;
    }
    else if( strcmp(argv[i], "-fno-tail-merge") == 0 )
    {
        gFactorTailMerge = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-tail-skip-before") == 0 )
    {
        gFactorTailSkipBefore = 1;
    }
    else if( strcmp(argv[i], "-fno-factor") == 0 )
    {
        gFactorAbstract = 0;
    }
    else if( strcmp(argv[i], "-fno-div-pow2") == 0 )
    {
        gGenDivPow2 = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-div-pow2-no-zero") == 0 )
    {
        gGenDivPow2NoZero = 1;
    }
    else if( strcmp(argv[i], "-fno-div-const") == 0 )
    {
        gGenDivConst = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-div-const-no-zero") == 0 )
    {
        gGenDivConstNoZero = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-div-const-m-less") == 0 )
    {
        gGenDivConstMLess = 1;
    }
    else if( strcmp(argv[i], "-fno-div-share") == 0 )
    {
        gGenDivShare = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-div-share-store") == 0 )
    {
        gGenDivShareStore = 1;
    }
    else if( strcmp(argv[i], "-fno-add-swap") == 0 )
    {
        gOptAddSwap = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-add-swap-live") == 0 )
    {
        gOptAddSwapLive = 1;
    }
    else if( strcmp(argv[i], "-fno-dzm") == 0 )
    {
        gOptDzm = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-dzm-live") == 0 )
    {
        gOptDzmLive = 1;
    }
    else if( strcmp(argv[i], "-fno-const-pair") == 0 )
    {
        gOptConstPair = 0;
    }
    else if( strcmp(argv[i], "-fno-cma-cancel") == 0 )
    {
        gOptCmaCancel = 0;
    }
    else if( strcmp(argv[i], "-fno-and-pair") == 0 )
    {
        gOptAndPair = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-and-pair-ior") == 0 )
    {
        gOptAndPairIor = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-pair-runs-kept") == 0 )
    {
        gOptPairRunsKept = 1;
    }
    else if( strcmp(argv[i], "-fno-byte-reuse") == 0 )
    {
        gOptByteReuse = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-bytereuse-ignore-io") == 0 )
    {
        gOptByteReuseNoIo = 1;
    }
    else if( strcmp(argv[i], "-fno-byte-reload") == 0 )
    {
        gOptByteReload = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-byte-reload-stale") == 0 )
    {
        gOptByteReloadStale = 1;
    }
    else if( strcmp(argv[i], "-fno-byte-reload-temp") == 0 )
    {
        gOptByteReloadTemp = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-byte-reload-temp-first") == 0 )
    {
        gOptByteReloadTempFirst = 1;
    }
    else if( strcmp(argv[i], "-fno-copy-delete") == 0 )
    {
        gOptCopyDelete = 0;
    }
    else if( strcmp(argv[i], "-fno-cla-zero") == 0 )
    {
        gLoopsClaZero = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-cla-zero-mz") == 0 )
    {
        gLoopsClaZeroMz = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-uns-anchor-any") == 0 )
    {
        gLoopsUnsAnchorAny = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-uns-live-any") == 0 )
    {
        gLoopsUnsLiveAny = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-uns-scratch-any") == 0 )
    {
        gLoopsUnsScratchAny = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-uns-io-any") == 0 )
    {
        gLoopsUnsIoAny = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-factor-ac-dead") == 0 )
    {
        gFactorAcDead = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-factor-in-loops") == 0 )
    {
        gFactorInLoops = 1;
    }
    else if( strcmp(argv[i], "-factor-steps") == 0 )
    {
        if( (i + 1) >= argc )
        {
            usage();
        }
        i++;
        gFactorSteps = atol(argv[i]);
        if( gFactorSteps < 1 )
        {
            fprintf(stderr, "c1: -factor-steps takes a count of 1 or more, not %s\n", argv[i]);
            usage();
        }
    }
    else if( strcmp(argv[i], "-fcontrol-split-no-width") == 0 )
    {
        gPfSplitNoWidth = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-no-pf-prec") == 0 )
    {
        gPfPrecOff = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-no-pf-flags") == 0 )
    {
        gPfFlagsOff = 1;
    }
    else if( strcmp(argv[i], "-inline-limit") == 0 )
    {
        if( (i + 1) >= argc )
        {
            usage();
        }
        i++;
        gInlineLimit = atol(argv[i]);
        if( gInlineLimit < 0 )
        {
            fprintf(stderr, "c1: -inline-limit takes a count of 0 or more, not %s\n", argv[i]);
            usage();
        }
    }
    else if( strcmp(argv[i], "-fcontrol-inline-static-copy") == 0 )
    {
        gGenInlineStaticCopy = 1;
    }
    else if( strcmp(argv[i], "-fno-dead-code") == 0 )
    {
        gOptDeadCode = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-dead-ignore-escape") == 0 )
    {
        gOptDeadIgnoreEscape = 1;
    }
    else if( strcmp(argv[i], "-fno-cse") == 0 )
    {
        gOptCse = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-cse-stale-loads") == 0 )
    {
        gOptCseStaleLoads = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-float-inline-keep") == 0 )
    {
        gOptFloatInlineKeep = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-cse-dead-runs") == 0 )
    {
        gOptCseDeadRuns = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-cse-no-kill") == 0 )
    {
        gDfAvailNoKill = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-dom-entry-only") == 0 )
    {
        gDfDomEntryOnly = 1;
    }
    else if( strcmp(argv[i], "-fno-range") == 0 )
    {
        gLoopsRange = 0;
    }
    else if( strcmp(argv[i], "-fno-noreturn") == 0 )
    {
        gProgNoReturn = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-noreturn-all") == 0 )
    {
        gProgNoReturnAll = 1;
    }
    else if( strcmp(argv[i], "-fno-range-keep") == 0 )
    {
        gDfRangeKeep = 0;
    }
    else if( strcmp(argv[i], "-fno-range-div") == 0 )
    {
        gDfRangeDiv = 0;
    }
    else if( strcmp(argv[i], "-fno-range-volatile") == 0 )
    {
        gDfRangeVolatile = 0;
    }
    else if( strcmp(argv[i], "-fno-range-ucompare") == 0 )
    {
        gDfRangeUcompare = 0;
    }
    else if( strcmp(argv[i], "-fno-range-sar") == 0 )
    {
        gLoopsSarZero = 0;
    }
    else if( strcmp(argv[i], "-fno-void-exit") == 0 )
    {
        gDfVoidExit = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-void-exit-main") == 0 )
    {
        gDfVoidExitMain = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-range-keep-written") == 0 )
    {
        gDfRangeKeepWritten = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-range-widen-max") == 0 )
    {
        gDfRangeWidenMax = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-range-over-call") == 0 )
    {
        gDfRangeOverCall = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-range-trust-mul") == 0 )
    {
        gDfRangeTrustMul = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-range-mul-sign") == 0 )
    {
        gDfRangeMulSign = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-shift-negzero") == 0 )
    {
        gLoopsShiftNegZero = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-unsigned-short-wide") == 0 )
    {
        gLoopsUnsWide = 1;
    }
    else if( strcmp(argv[i], "-fno-induction") == 0 )
    {
        gLoopsInduction = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-isp-no-guard") == 0 )
    {
        gLoopsIspNoGuard = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-iv-no-last") == 0 )
    {
        gLoopsIvNoLast = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-iv-whole") == 0 )
    {
        gLoopsIvWhole = 1;
    }
    else if( strcmp(argv[i], "-fno-loopvar") == 0 )
    {
        gLoopsVarBound = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-loopvar-no-guard") == 0 )
    {
        gLoopsVarNoGuard = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-loopvar-bound-written") == 0 )
    {
        gLoopsVarBoundWritten = 1;
    }
    else if( strcmp(argv[i], "-fno-loopword") == 0 )
    {
        gLoopsWordStep = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-loopword-off-by-one") == 0 )
    {
        gLoopsWordOffByOne = 1;
    }
    else if( strcmp(argv[i], "-fno-skip-combine") == 0 )
    {
        gGenSkipCombine = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-skip-no-zero") == 0 )
    {
        gGenSkipNoZero = 1;
    }
    else if( strcmp(argv[i], "-fno-eq-const") == 0 )
    {
        gGenEqConst = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-eq-drop-zero") == 0 )
    {
        gGenEqDropZero = 1;
    }
    else if( strcmp(argv[i], "-fno-eq-swap") == 0 )
    {
        gGenEqSwap = 0;
    }
    else if( strcmp(argv[i], "-fno-elem-operand") == 0 )
    {
        gGenElemOperand = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-elem-over-call") == 0 )
    {
        gGenElemOverCall = 1;
    }
    else if( strcmp(argv[i], "-fno-mul-two-step") == 0 )
    {
        gLoopsMulTwoStep = 0;
    }
    else if( strcmp(argv[i], "-fno-operand-const") == 0 )
    {
        gOptOperandConst = 0;
    }
    else if( strcmp(argv[i], "-fno-lai-load") == 0 )
    {
        gOptLaiLoad = 0;
    }
    else if( strcmp(argv[i], "-fno-sym-offset") == 0 )
    {
        gOptSymOffset = 0;
    }
    else if( strcmp(argv[i], "-fno-addr-held") == 0 )
    {
        gOptAddrHeld = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-addr-reuse-stale") == 0 )
    {
        gOptAddrHeldStale = 1;
    }
    else if( strcmp(argv[i], "-fno-loop-asm") == 0 )
    {
        gLoopsAsm = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-loop-asm-named") == 0 )
    {
        gDfAsmNamesNone = 1;
    }
    else if( strcmp(argv[i], "-fno-loop-entry") == 0 )
    {
        gLoopsEnter = 0;
    }
    else if( strcmp(argv[i], "-fno-loop-trade") == 0 )
    {
        gLoopsTrade = 0;
    }
    else if( strcmp(argv[i], "-fno-thread-test") == 0 )
    {
        gLoopsThread = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-thread-live-reg") == 0 )
    {
        gLoopsThreadLiveReg = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-thread-first-only") == 0 )
    {
        gLoopsThreadFirstOnly = 1;
    }
    else if( strcmp(argv[i], "-fno-negzero-own") == 0 )
    {
        gNzOwn = 0;
    }
    else if( strcmp(argv[i], "-fno-negzero-conv") == 0 )
    {
        gNzConv = 0;
    }
    else if( strcmp(argv[i], "-fno-negzero-member") == 0 )
    {
        gNzMember = 0;
    }
    else if( strcmp(argv[i], "-fno-negzero-sign") == 0 )
    {
        gNzSign = 0;
    }
    else if( strcmp(argv[i], "-fno-add0-next") == 0 )
    {
        gOptAdd0Next = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-negzero-static-clean") == 0 )
    {
        gNzStaticClean = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-negzero-array-clean") == 0 )
    {
        gNzArrayClean = 1;
    }
    else if( strcmp(argv[i], "-fno-invload") == 0 )
    {
        gLoopsInvLoad = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-invload-over-store") == 0 )
    {
        gLoopsInvLoadOverStore = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-invload-named-store") == 0 )
    {
        gLoopsInvLoadNamedStore = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-volatile-ptr-unkept") == 0 )
    {
        gGenVolatilePtrUnkept = 1;
    }
    else if( strcmp(argv[i], "-fno-byte-const") == 0 )
    {
        gGenByteConst = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-byteconst-half-swapped") == 0 )
    {
        gGenByteConstSwap = 1;
    }
    else if( strcmp(argv[i], "-fno-round-once") == 0 )
    {
        gGenRoundOnce = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-frnd-drop-all") == 0 )
    {
        gGenRoundDropAll = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-round-pair-any") == 0 )
    {
        gGenRoundPairAny = 1;
    }
    else if( strcmp(argv[i], "-fno-float-sign") == 0 )
    {
        gGenFloatSign = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-fsign-wrong-word") == 0 )
    {
        gGenFsignWrongWord = 1;
    }
    else if( strcmp(argv[i], "-fno-float-copy") == 0 )
    {
        gGenFloatCopy = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-float-copy-short") == 0 )
    {
        gGenFloatCopyShort = 1;
    }
    else if( strcmp(argv[i], "-fno-float-reload") == 0 )
    {
        gGenFloatReload = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-float-reload-any") == 0 )
    {
        gGenFloatReloadAny = 1;
    }
    else if( strcmp(argv[i], "-fno-float-ptr") == 0 )
    {
        gGenFloatPtr = 0;
    }
    else if( strcmp(argv[i], "-fno-float-inline") == 0 )
    {
        gGenFloatInline = 0;
    }
    else if( strcmp(argv[i], "-fno-varshift") == 0 )
    {
        gGenVarShift = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-varshift-off-by-one") == 0 )
    {
        gGenVarShiftOffByOne = 1;
    }
    else if( strcmp(argv[i], "-fno-lmod-pow2") == 0 )
    {
        gGenLmodPow2 = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-lmod-pow2-and") == 0 )
    {
        gGenLmodPow2And = 1;
    }
    else if( strcmp(argv[i], "-fno-ldiv-share") == 0 )
    {
        gGenLdivShare = 0;
    }
    else if( strcmp(argv[i], "-fno-ldiv-short") == 0 )
    {
        gGenLdivShort = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-ldiv-short-all") == 0 )
    {
        gGenLdivShortAll = 1;
    }
    else if( strcmp(argv[i], "-fno-long-sect") == 0 )
    {
        gGenLongSect = 0;
    }
    else if( strcmp(argv[i], "-fno-long-io") == 0 )
    {
        gGenLongIo = 0;
    }
    else if( strcmp(argv[i], "-fno-float-fb") == 0 )
    {
        gGenFloatFb = 0;
    }
    else if( strcmp(argv[i], "-fno-long-sign") == 0 )
    {
        gGenLongSign = 0;
    }
    else if( strcmp(argv[i], "-fno-long-widemul") == 0 )
    {
        gGenLongWideMul = 0;
    }
    else if( strcmp(argv[i], "-fno-long-mul-pow2") == 0 )
    {
        gGenLongMulPow2 = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-long-mul-pow2-zero") == 0 )
    {
        gGenLongMulPow2Zero = 1;
    }
    else if( strcmp(argv[i], "-fno-rt-sect") == 0 )
    {
        gGenRtSect = 0;
    }
    else if( strcmp(argv[i], "-fno-drop-unnamed") == 0 )
    {
        gGenDropUnnamed = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-ldiv-share-stale") == 0 )
    {
        gGenLdivShareStale = 1;
    }
    else if( strcmp(argv[i], "-fno-jmpnext") == 0 )
    {
        gOptJmpNext = 0;
    }
    else if( strcmp(argv[i], "-fno-copy-rename") == 0 )
    {
        gOptCopyRename = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-copy-rename-any-bank") == 0 )
    {
        gOptCopyRenameAnyBank = 1;
    }
    else if( strcmp(argv[i], "-fno-post-step") == 0 )
    {
        gOptPostStep = 0;
    }
    else if( strcmp(argv[i], "-fno-part-store") == 0 )
    {
        gGenPartStore = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-part-store-swap") == 0 )
    {
        gGenPartStoreSwap = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-part-held") == 0 )
    {
        gEmitPartHeld = 1;
    }
    else if( strcmp(argv[i], "-fno-part-trim") == 0 )
    {
        gOptPartTrim = 0;
    }
    else if( strcmp(argv[i], "-fno-part-fill") == 0 )
    {
        gOptPartFill = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-part-fill-live") == 0 )
    {
        gOptPartFillLive = 1;
    }
    else if( strcmp(argv[i], "-fno-plus-one") == 0 )
    {
        gGenPlusOne = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-plus-one-unsigned") == 0 )
    {
        gGenPlusOneUns = 1;
    }
    else if( strcmp(argv[i], "-fno-part-mask") == 0 )
    {
        gGenPartMask = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-part-mask-int") == 0 )
    {
        gGenPartMaskInt = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-part-trim-live") == 0 )
    {
        gOptPartTrimLive = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-post-step-any") == 0 )
    {
        gOptPostStepAny = 1;
    }
    else if( strcmp(argv[i], "-opt-rounds") == 0 )
    {
        if( (i + 1) >= argc )
        {
            usage();
        }
        i++;
        gOptRounds = atoi(argv[i]);
        if( gOptRounds < 1 )
        {
            fprintf(stderr, "c1: -opt-rounds takes a count of 1 or more, not %s\n", argv[i]);
            usage();
        }
    }
    else if( strcmp(argv[i], "-fcontrol-jda-split-merged") == 0 )
    {
        gFramesJdaSplitMerged = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-jda-move-run") == 0 )
    {
        gFramesJdaMoveRun = 1;
    }
    else if( strcmp(argv[i], "-fno-jda-group") == 0 )
    {
        gFramesJdaGroup = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-jda-group-moved") == 0 )
    {
        gFramesJdaGroupMoved = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-uninit-no-paths") == 0 )
    {
        gFramesUninitNoPaths = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-uninit-call-writes") == 0 )
    {
        gFramesUninitCallWrites = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-iv-ac-after-step") == 0 )
    {
        gLoopsIvAcAfterStep = 1;
    }
    else if( strcmp(argv[i], "-fno-invariant") == 0 )
    {
        gLoopsInvariant = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-invariant-no-kill") == 0 )
    {
        gLoopsInvariantNoKill = 1;
    }
    else if( strcmp(argv[i], "-fno-unroll") == 0 )
    {
        gLoopsUnroll = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-unroll-no-rest") == 0 )
    {
        gLoopsUnrollNoRest = 1;
    }
    else if( strcmp(argv[i], "-fno-share") == 0 )
    {
        gFramesShare = 0;
    }
    else if( strcmp(argv[i], "-share-steps") == 0 )
    {
        if( (i + 1) >= argc )
        {
            usage();
        }
        i++;
        gFramesSteps = atol(argv[i]);
        if( gFramesSteps < 1 )
        {
            fprintf(stderr, "c1: -share-steps takes a count of 1 or more, not %s\n", argv[i]);
            usage();
        }
    }
    else if( strcmp(argv[i], "-fcontrol-share-no-escape-range") == 0 )
    {
        gFramesNoEscapeRange = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-share-byte-shared") == 0 )
    {
        gFramesByteShared = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-share-no-call-edges") == 0 )
    {
        gFramesNoCallEdges = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-share-no-tail-return") == 0 )
    {
        gFramesNoTailReturn = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-share-no-inlined-ptr") == 0 )
    {
        gFramesNoInlinedPtr = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-share-run-split") == 0 )
    {
        gFramesRunSplit = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-share-cycle-no-edges") == 0 )
    {
        gFramesCycleNoEdges = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-share-break-main") == 0 )
    {
        gFramesBreakMain = 1;
    }
    else if( strcmp(argv[i], "-fno-push-live") == 0 )
    {
        gGenPushLive = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-push-short") == 0 )
    {
        gFramesPushShort = 1;
    }
    else if( strcmp(argv[i], "-fno-io-park") == 0 )
    {
        gOptIoPark = 0;
        gEmitRegCopyFacts = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-park-over-io") == 0 )
    {
        gOptParkOverIo = 1;
    }
    else if( strcmp(argv[i], "-fno-coalesce") == 0 )
    {
        gFramesCoalesce = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-coalesce-interfering") == 0 )
    {
        gFramesCoalesceInterfering = 1;
    }
    else if( strcmp(argv[i], "-fno-park-coalesce") == 0 )
    {
        gOptParkCoalesce = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-park-late-merged") == 0 )
    {
        gOptParkLateMerged = 1;
    }
    else if( strcmp(argv[i], "-opt-counts") == 0 )
    {
        gOptCounts = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-propagate-over-call") == 0 )
    {
        gDfCallKeepsFacts = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-fold-negzero") == 0 )
    {
        gOptFoldNegZero = 1;
    }
    else if( strcmp(argv[i], "-interp") == 0 )
    {
        *interpP = 1;
    }
    else if( strcmp(argv[i], "-interp-steps") == 0 )
    {
        if( (i + 1) >= argc )
        {
            usage();
        }
        i++;
        gInterpSteps = atol(argv[i]);
        if( gInterpSteps < 1 )
        {
            fprintf(stderr, "c1: -interp-steps takes a count of 1 or more, not %s\n", argv[i]);
            usage();
        }
    }
    else if( strcmp(argv[i], "-fcontrol-interp-no-carry") == 0 )
    {
        gInterpNoCarry = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-swap-sub") == 0 )
    {
        gGenSwapSub = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-no-implicit-warnings") == 0 )
    {
        gCheckNoImplicitWarnings = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-no-local-warnings") == 0 )
    {
        gCheckNoLocalWarnings = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-rotate-reversed") == 0 )
    {
        gCheckRotateReversed = 1;
    }
    else if( strcmp(argv[i], "-fno-rotate-idiom") == 0 )
    {
        gCheckRotateIdiom = 0;
    }
    else if( strcmp(argv[i], "-fno-short-turn") == 0 )
    {
        gGenShortTurn = 0;
    }
    else if( strcmp(argv[i], "-fcontrol-short-turn-same") == 0 )
    {
        gGenShortTurnSame = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-share-break") == 0 )
    {
        gGenShareBreak = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-no-save") == 0 )
    {
        gGenNoSave = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-shared-activation") == 0 )
    {
        gProgSharedActivation = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-restore-result") == 0 )
    {
        gGenRestoreResult = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-asm-clear") == 0 )
    {
        gGenAsmClear = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-tail-in-cycle") == 0 )
    {
        gGenTailInCycle = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-no-cycle-temp") == 0 )
    {
        gGenNoCycleTemp = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-keep-facts") == 0 )
    {
        gEmitKeepFacts = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-no-normalize") == 0 )
    {
        gGenNoNormalize = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-unsigned-as-int") == 0 )
    {
        gGenUnsAsInt = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-no-ovf-clear") == 0 )
    {
        gGenNoOvClear = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-ulong-as-long") == 0 )
    {
        gGenULongAsLong = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-long-zero-low") == 0 )
    {
        gGenLongZeroLow = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-no-invert") == 0 )
    {
        gEmitNoInvert = 1;
    }
    else if( strcmp(argv[i], "-fcontrol-ignore-keep") == 0 )
    {
        gEmitIgnoreKeep = 1;
    }
    else if( strcmp(argv[i], "-spread") == 0 )
    {
        gBankSpread = 1;
    }
    else if( strcmp(argv[i], "-fno-bank0-fill") == 0 )
    {
        gBankFill = 0;
    }
    else if( strcmp(argv[i], "-fno-fill-groups") == 0 )
    {
        gBankFillGroups = 0;
    }
    else
    {
        return 0;
    }
    *iP = i;
    return 1;
}
#endif

// Takes -L dir, where letter is 'L', a directory searched for packages
// before the Usr tree's lib, or -l name, a package named.
static void
optionLibrary(int letter, const char *textP)
{
SrcLoc loc;

    if( letter == 'L' )
    {
        if( gLibDirCount >= MAX_LIB_DIRS )
        {
            diagFatal("more than %d -L directories", MAX_LIB_DIRS);
        }
        gLibDirs[gLibDirCount] = textP;
        gLibDirCount++;
        return;
    }
    if( !packageNameValid(textP, strlen(textP)) )
    {
        fprintf(stderr, "c1: -l takes a package's name, letters, digits and underscores, not %s\n", textP);
        usage();
    }
    loc.fileP = NULL;
    loc.line = 0;
    packageName(textP, loc);
}

// Reads the command line, checks each file, then links, generates and
// assembles the program.
int
main(int argc, char **argv)
{
const char *files[MAX_FILES];
Node *units[MAX_FILES];
const char *outP;
const char *textP;
const char *sizeNameP;
char *basePathP;
char *am1PathP;
char *endP;
size_t len;
long home;
int letter;
int fileCount;
int syntaxOnly;
int stopAtAsm;
int dumpTree;
int cppFailed;
int interp;
int status;
int i;

    fileCount = 0;
    syntaxOnly = 0;
    stopAtAsm = 0;
    interp = 0;
    dumpTree = 0;
    cppFailed = 0;
    outP = NULL;
    // -v exits after printing the version so it is checked before
    // any other option can stop at an error.
    for( i = 1; i < argc; i++ )
    {
        if( strcmp(argv[i], "-v") == 0 )
        {
            puts(C1VERSION);
            exit(0);
        }
    }

    for( i = 1; i < argc; i++ )
    {
        if( strcmp(argv[i], "-fsyntax-only") == 0 )
        {
            syntaxOnly = 1;
        }
#ifdef C1_DEVELOPER
        else if( devOption(argc, argv, &i, &dumpTree, &interp) )
        {
            // devOption took it.
        }
#endif
        else if( strcmp(argv[i], "-S") == 0 )
        {
            stopAtAsm = 1;
        }
        else if( strcmp(argv[i], "-restartable") == 0 )
        {
            gGenRestartable = 1;
        }
        else if( strcmp(argv[i], "-console") == 0 )
        {
            if( (i + 1) >= argc )
            {
                usage();
            }
            i++;
            gGenConsoleGiven = 1;
            if( strcmp(argv[i], "auto") == 0 )
            {
                gGenConsole = CONS_AUTO;
            }
            else if( strcmp(argv[i], "punch") == 0 )
            {
                gGenConsole = CONS_PUNCH;
            }
            else if( strcmp(argv[i], "tty") == 0 )
            {
                gGenConsole = CONS_TTY;
            }
            else if( strcmp(argv[i], "dcs") == 0 )
            {
                gGenConsole = CONS_DCS;
            }
            else
            {
                fprintf(stderr, "c1: unknown console %s\n", argv[i]);
                usage();
            }
        }
        else if( (strcmp(argv[i], "-O0") == 0) || (strcmp(argv[i], "-O") == 0) || (strcmp(argv[i], "-Os") == 0) )
        {
            // The last level given wins.
            optLevel(argv[i]);
        }
        else if( (argv[i][0] == '-') && (argv[i][1] == 'O') )
        {
            fprintf(stderr, "c1: unknown optimization level %s: -O0, -O or -Os\n", argv[i]);
            usage();
        }
        else if( strcmp(argv[i], "-stackcheck") == 0 )
        {
            gGenStackCheck = 1;
        }
        else if( strcmp(argv[i], "-fpcheck") == 0 )
        {
            gGenFpCheck = 1;
        }
        else if( strcmp(argv[i], "-heapcheck") == 0 )
        {
            gHeapCheck = 1;
        }
        else if( strcmp(argv[i], "-banks") == 0 )
        {
            if( (i + 1) >= argc )
            {
                usage();
            }
            i++;
            gBankOption = atoi(argv[i]);
            if( (gBankOption < 1) || (gBankOption > 16) )
            {
                fprintf(stderr, "c1: -banks takes 1 to 16, not %s\n", argv[i]);
                usage();
            }
            gBankCount = gBankOption;
        }
        else if( strcmp(argv[i], "-homebank") == 0 )
        {
            if( (i + 1) >= argc )
            {
                usage();
            }
            i++;
            home = strtol(argv[i], &endP, 10);
            if( (endP == argv[i]) || (*endP != '\0') || (home < 0) || (home >= MAX_BANKS) )
            {
                fprintf(stderr, "c1: -homebank takes 0 to 15, not %s\n", argv[i]);
                usage();
            }
            bankHomeOption((int)home);
        }
        else if( strcmp(argv[i], "-map") == 0 )
        {
            gBankMap = 1;
        }
        else if( strcmp(argv[i], "-size") == 0 )
        {
            gSizeWanted = 1;
            sizeMarksOn();
        }
        else if( strcmp(argv[i], "-w") == 0 )
        {
            // cpp's warnings and #warning go quiet with c1's.
            gDiagQuiet = 1;
            cppArg("-w");
        }
        else if( strcmp(argv[i], "-o") == 0 )
        {
            if( (i + 1) >= argc )
            {
                usage();
            }
            i++;
            outP = argv[i];
        }
        else if( (argv[i][0] == '-') && ((argv[i][1] == 'l') || (argv[i][1] == 'L')) )
        {
            letter = argv[i][1];
            textP = (argv[i] + 2);
            if( textP[0] == '\0' )
            {
                if( (i + 1) >= argc )
                {
                    usage();
                }
                i++;
                textP = argv[i];
            }
            optionLibrary(letter, textP);
        }
        else if( strcmp(argv[i], "-include") == 0 )
        {
            if( (i + 1) >= argc )
            {
                usage();
            }
            if( gIncludeCount >= MAX_INCLUDES )
            {
                diagFatal("too many -include files");
            }
            i++;
            gIncludes[gIncludeCount] = argv[i];
            gIncludeCount++;
        }
        else if( strcmp(argv[i], "-env") == 0 )
        {
            if( (i + 1) >= argc )
            {
                usage();
            }
            i++;
            if( !progEnvOption(argv[i]) )
            {
                fprintf(stderr, "c1: -env takes NAME=value, not %s\n", argv[i]);
                usage();
            }
        }
        else if( (argv[i][0] == '-') && ((argv[i][1] == 'I') || (argv[i][1] == 'D') || (argv[i][1] == 'U')) )
        {
            cppArg(argv[i]);
            if( (argv[i][2] == '\0') )
            {
                if( (i + 1) >= argc )
                {
                    usage();
                }
                i++;
                cppArg(argv[i]);
            }
        }
        else if( argv[i][0] == '-' )
        {
            fprintf(stderr, "c1: unknown option %s\n", argv[i]);
            usage();
        }
        else if( (strlen(argv[i]) > 4) && (strcmp(argv[i] + strlen(argv[i]) - 4, ".am1") == 0) )
        {
            unitAddFile(argv[i]);
        }
        else
        {
            if( fileCount >= MAX_FILES )
            {
                diagFatal("too many input files");
            }
            files[fileCount] = argv[i];
            fileCount++;
        }
    }
    if( fileCount == 0 )
    {
        usage();
    }
    if( interp && (stopAtAsm || syntaxOnly) )
    {
        fprintf(stderr, "c1: -interp runs the assembled program, which -S and -fsyntax-only stop short of\n");
        usage();
    }
    if( gSizeWanted && syntaxOnly )
    {
        fprintf(stderr, "c1: -size measures the program as built, which -fsyntax-only stops short of\n");
        usage();
    }
    // Every one of the program's files is preprocessed before any is
    // checked, so a #pragma complement(bits) in any of them reaches them all.
    for( i = 0; i < fileCount; i++ )
    {
        preprocessFile(files[i], 1, &gProgTexts[i]);
        checkComplementScan(gProgTexts[i].textP, gProgTexts[i].len);
    }
    // Their trees are dumped once #pragma drumtext has rewritten them.
    for( i = 0; i < fileCount; i++ )
    {
        if( checkText(files[i], &gProgTexts[i], 0, 1) )
        {
            cppFailed = 1;
        }
        units[i] = gUnitP;
        checkDrumTextUnit(gUnitP);
        progAddUnit(gUnitP, (i + 1), 0);
    }
    // Every file that can give #pragma banks is read, so the banks the
    // program can use are known from here on.
    // A package's pragma is refused after this.
    bankCountJoin();
    if( bankHomeJoin() )
    {
        return 1;
    }
    checkDrumText();
    for( i = 0; dumpTree && (i < fileCount); i++ )
    {
        if( !gProgTexts[i].failed )
        {
            treeDumpUnit(stdout, units[i]);
        }
    }
    devCheck();
    argsCheck();
    // The packages named so far are looked for now, so -fsyntax-only
    // reports one found nowhere.
    packagesFind();
    unitScan();
    if( (gErrorCount > 0) || cppFailed )
    {
        return 1;
    }
    if( syntaxOnly )
    {
        return 0;
    }
    basePathP = baseName(outP, files[0]);
    len = strlen(basePathP) + 8;
    am1PathP = treeAlloc(len);
    snprintf(am1PathP, len, "%s.am1", basePathP);
    unitCheckOutput(am1PathP, setting("C1_AM1INCLUDE", C1_AM1_INCLUDE));
    // The am1 files' labels are known before any code is generated, by the
    // printf trials too, which run in children sharing no trial directory.
    if( (unitCount() > 0) && unitMeasure() )
    {
        return 1;
    }
    // argv[0] for the library, before any build compiles it.
    gArgsNameP = argsName(outP, files[0]);
    sizeNameP = ( outP?outP:basePathP );
    // Whether the printf calls are split decides how the library is
    // compiled, so it comes first.
    gPfSplit = pfChoose();
    if( gPfSplit < 0 )
    {
        // -interp runs from the tables of the process that built the
        // program, so under it the trials only choose.
        status = pfTrials(fileCount, basePathP, sizeNameP, stopAtAsm, !interp);
        if( !interp )
        {
            return status;
        }
    }
    status = buildAll(fileCount, basePathP, sizeNameP, stopAtAsm);
    if( (status == 0) && interp )
    {
        status = interpProgram(basePathP);
    }
    return status;
}
