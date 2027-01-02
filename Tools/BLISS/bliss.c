// bliss.c - a BLISS-18 compiler for the PDP-1.
// BLISS-18 is Common BLISS for the PDP-1's 18-bit word size and 1's complement arithmetic.
// It reads the modules of a program, checks them, and reports every error it finds.
// It then writes a C file for each and runs c1 to create the binary rim tape.
//
// The exit status is 0 for success, 1 for a program with errors from bliss or c1, and 2 for
// an invalid command line or a file that can't be read or written.
//
// 02-Jan-2027 wje/claude - initial release

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "bliss.h"
#include "console.h"
#include "cwrite.h"
#include "declare.h"
#include "lower.h"
#include "machine.h"
#include "parse.h"
#include "structure.h"
#include "symbols.h"

#define VERSION "1.0"

typedef struct Options
{
    const char *outputP;            // the name given by -o, or NULL
    bool syntaxOnly;
    bool cOnly;
    bool dumpTree;
    bool quiet;
    bool help;
    bool version;
    const char **modulesPP;         // the BLISS files
    int moduleCount;
    // What is passed on to c1, options and then files.
    const char **passedPP;
    int passedCount;
    const char **filesPP;
    int fileCount;
    const char **includeDirsPP;
    int includeDirCount;
    int variant;
    bool isDirect;
    bool isNeverDirect;
    bool isInterpreted;
} Options;

// The options that are passed on to c1.
static const char *const gC1Options[] =
{
    "-O0", "-O", "-Os", "-map", "-size", "-stackcheck", "-interp"
};

// The options of c1 that have a value after them.
static const char *const gC1ValueOptions[] =
{
    "-console", "-banks", "-homebank"
};

// Prints how to use the command.
static void
usage(FILE *outP)
{
    fprintf(outP,
        "usage: bliss [-o prog] [-S] [-w] [-I dir] [-O0 | -O | -Os] [-console auto|punch|tty|dcs]\n"
        "             [-banks n] [-homebank n] [-stackcheck] [-map] [-size] [-interp] [-fsyntax-only] [-dump-tree]\n"
        "             [-variant n] [-direct | -nodirect] file.bli ... [file.c ...] [file.am1 ...]\n"
        "  -o prog        name the program, which is otherwise the first file's name\n"
        "  -S             write the C and stop\n"
        "  -w             print no warnings\n"
        "  -I dir         look for required files here too\n"
        "  -fsyntax-only  only look for errors\n"
        "  -dump-tree     print each routine as a tree and stop\n"
        "  -variant n     the value of %%VARIANT, which is otherwise 0\n"
        "  -direct        turn the switch DIRECT on in each module that does not set it\n"
        "  -nodirect      turn it off everywhere, as -interp does too\n"
        "  -h, --help     print this\n"
        "  --version      print the version\n"
        "The others are c1's, and -interp needs a c1 built for developers.\n");
}

// Returns true if a text ends with another.
static bool
endsWith(const char *textP, const char *endP)
{
size_t length;
size_t endLength;

    length = strlen(textP);
    endLength = strlen(endP);
    return( (length > endLength) && !strcmp(textP + (length - endLength), endP) );
}

// Returns true if a text is in a list.
static bool
isListed(const char *textP, const char *const *listPP, size_t count)
{
size_t i;

    for( i = 0; i < count; i++ )
    {
        if( !strcmp(textP, listPP[i]) )
        {
            return( true );
        }
    }
    return( false );
}

// Reads the value of -variant.
// Returns false after printing an error if it is not a number of 18 bits, else true.
static bool
readVariant(const char *textP, Options *optionsP)
{
char *endP;
long value;

    value = strtol(textP, &endP, 10);
    if( !*textP || *endP || (value > MAX_SIGNED) || (value < -MAX_SIGNED) )
    {
        fprintf(stderr, "bliss: -variant needs a number from -%d to %d, not %s\n", MAX_SIGNED, MAX_SIGNED, textP);
        return( false );
    }
    optionsP->variant = (int)value;
    return( true );
}

// Reads one option, and its value from the next argument if it has one.
// Returns how many arguments it took, or 0 after printing an error.
static int
readOption(int argc, char **argv, int at, Options *optionsP)
{
const char *textP;
bool hasValue;

    textP = argv[at];
    hasValue = !strcmp(textP, "-o") || !strcmp(textP, "-I") || !strcmp(textP, "-variant")
        || isListed(textP, gC1ValueOptions, sizeof(gC1ValueOptions) / sizeof(gC1ValueOptions[0]));
    if( hasValue && ((at + 1) >= argc) )
    {
        fprintf(stderr, "bliss: %s needs a value\n", textP);
        return( 0 );
    }
    if( !strcmp(textP, "-o") )
    {
        optionsP->outputP = argv[at + 1];
    }
    else if( !strcmp(textP, "-I") )
    {
        optionsP->includeDirsPP[optionsP->includeDirCount++] = argv[at + 1];
    }
    else if( !strcmp(textP, "-variant") )
    {
        if( !readVariant(argv[at + 1], optionsP) )
        {
            return( 0 );
        }
    }
    else if( hasValue )
    {
        optionsP->passedPP[optionsP->passedCount++] = textP;
        optionsP->passedPP[optionsP->passedCount++] = argv[at + 1];
    }
    else if( isListed(textP, gC1Options, sizeof(gC1Options) / sizeof(gC1Options[0])) )
    {
        optionsP->passedPP[optionsP->passedCount++] = textP;
        optionsP->isInterpreted = optionsP->isInterpreted || !strcmp(textP, "-interp");
    }
    else if( !strcmp(textP, "-direct") || !strcmp(textP, "-nodirect") )
    {
        optionsP->isDirect = !strcmp(textP, "-direct");
        optionsP->isNeverDirect = !optionsP->isDirect;
    }
    else if( !strcmp(textP, "-S") )
    {
        optionsP->cOnly = true;
    }
    else if( !strcmp(textP, "-w") )
    {
        optionsP->quiet = true;
    }
    else if( !strcmp(textP, "-fsyntax-only") )
    {
        optionsP->syntaxOnly = true;
    }
    else if( !strcmp(textP, "-dump-tree") )
    {
        optionsP->dumpTree = true;
    }
    else if( !strcmp(textP, "-h") || !strcmp(textP, "--help") )
    {
        optionsP->help = true;
    }
    else if( !strcmp(textP, "--version") )
    {
        optionsP->version = true;
    }
    else
    {
        fprintf(stderr, "bliss: unknown option %s\n", textP);
        return( 0 );
    }
    return( hasValue?2:1 );
}

// Reads the command line.
// Returns false after printing an error if it is wrong, else true.
static bool
readOptions(int argc, char **argv, Options *optionsP)
{
int i;
int taken;

    for( i = 1; i < argc; i += taken )
    {
        taken = 1;
        if( (argv[i][0] == '-') && argv[i][1] )
        {
            if( !(taken = readOption(argc, argv, i, optionsP)) )
            {
                return( false );
            }
        }
        else if( endsWith(argv[i], ".c") || endsWith(argv[i], ".am1") )
        {
            optionsP->filesPP[optionsP->fileCount++] = argv[i];
        }
        else
        {
            optionsP->modulesPP[optionsP->moduleCount++] = argv[i];
        }
    }
    if( !optionsP->moduleCount && !optionsP->help && !optionsP->version )
    {
        fprintf(stderr, "bliss: no BLISS file is given\n");
        return( false );
    }
    return( true );
}

// Returns a file's name without its directory and BLISS suffix.
static const char *
baseName(Compiler *compP, const char *nameP)
{
static const char *const endings[] = { ".bli", ".b18", ".rim" };
const char *slashP;
size_t i;

    slashP = strrchr(nameP, '/');
    nameP = slashP?(slashP + 1):nameP;
    for( i = 0; i < (sizeof(endings) / sizeof(endings[0])); i++ )
    {
        if( endsWith(nameP, endings[i]) )
        {
            return( arenaText(&compP->arena, nameP, strlen(nameP) - strlen(endings[i])) );
        }
    }
    return( nameP );
}

// Returns the program's name with no suffix.
// Without -o it is the first file's name in the current directory.
static const char *
outputName(Compiler *compP, const Options *optionsP)
{
    if( !optionsP->outputP )
    {
        return( baseName(compP, optionsP->modulesPP[0]) );
    }
    if( endsWith(optionsP->outputP, ".rim") )
    {
        return( arenaText(&compP->arena, optionsP->outputP, strlen(optionsP->outputP) - strlen(".rim")) );
    }
    return( optionsP->outputP );
}

// Returns false after printing an error if writing a C file would replace one that
// bliss did not write, else true.
static bool
canReplace(const char *nameP)
{
FILE *fileP;
char start[sizeof(WRITTEN_MARK)];
size_t length;

    if( !(fileP = fopen(nameP, "r")) )
    {
        return( true );
    }
    length = fread(start, 1, sizeof(start) - 1, fileP);
    fclose(fileP);
    start[length] = 0;
    if( (length == 0) || !strcmp(start, WRITTEN_MARK) )
    {
        return( true );
    }
    fprintf(stderr, "bliss: %s exists, bliss would overwrite it.\nUse -o to give the output another name\n", nameP);
    return( false );
}

// Gives each module the name of its C file, in the program's directory.
// The first C file is named after the program, and the others after their BLISS files.
// Returns false after printing an error if a C file cannot be replaced, else true.
static bool
nameFiles(Compiler *compP, const char *nameP)
{
Module *moduleP;
const Module *otherP;
const char *slashP;

    slashP = strrchr(nameP, '/');
    for( moduleP = compP->modulesP; moduleP; moduleP = moduleP->nextP )
    {
        if( moduleP == compP->modulesP )
        {
            moduleP->cFileNameP = arenaPrint(&compP->arena, "%s.c", nameP);
        }
        else
        {
            moduleP->cFileNameP = arenaPrint(&compP->arena, "%.*s%s.c", (int)(slashP?((slashP - nameP) + 1):0), nameP,
                baseName(compP, moduleP->pos.fileP->nameP));
        }
        for( otherP = compP->modulesP; otherP != moduleP; otherP = otherP->nextP )
        {
            if( !strcmp(otherP->cFileNameP, moduleP->cFileNameP) )
            {
                break;
            }
        }
        if( otherP != moduleP )
        {
            // Two modules are in one file, or two files have the same name.
            moduleP->cFileNameP = arenaPrint(&compP->arena, "%.*s_%s.c", (int)(strlen(moduleP->cFileNameP) - 2),
                moduleP->cFileNameP, moduleP->nameP);
        }
        if( !canReplace(moduleP->cFileNameP) )
        {
            return( false );
        }
    }
    return( true );
}

// Writes every module's C file.
// Returns false after printing an error on failure, else true.
static bool
writeFiles(Compiler *compP, const char *nameP)
{
Module *moduleP;
FILE *outP;
bool failed;

    if( !nameFiles(compP, nameP) )
    {
        return( false );
    }
    for( moduleP = compP->modulesP; moduleP; moduleP = moduleP->nextP )
    {
        failed = !(outP = fopen(moduleP->cFileNameP, "w"));
        if( !failed )
        {
            writeModule(compP, moduleP, outP);
            failed = ferror(outP);
            failed = fclose(outP) || failed;
        }
        if( failed )
        {
            fprintf(stderr, "bliss: cannot write %s: %s\n", moduleP->cFileNameP, strerror(errno));
            return( false );
        }
    }
    return( true );
}

// Returns an environment variable's value or the default if it is not set or is empty.
static const char *
place(const char *variableP, const char *builtInP)
{
const char *valueP;

    valueP = getenv(variableP);
    return( (valueP && *valueP)?valueP:builtInP );
}

// Runs a command and returns its exit status, or -1 after printing an error if it
// did not run to its end.
static int
runCommand(const char **argumentsPP)
{
int status;
pid_t child;

    fflush(stdout);
    if( (child = fork()) == 0 )
    {
        execvp(argumentsPP[0], (char *const *)argumentsPP);
        fprintf(stderr, "bliss: cannot run %s: %s\n", argumentsPP[0], strerror(errno));
        _exit(127);
    }
    if( (child < 0) || (waitpid(child, &status, 0) < 0) )
    {
        fprintf(stderr, "bliss: cannot run %s: %s\n", argumentsPP[0], strerror(errno));
        return( -1 );
    }
    if( !WIFEXITED(status) )
    {
        fprintf(stderr, "bliss: %s was stopped by signal %d\n", argumentsPP[0], WTERMSIG(status));
        return( -1 );
    }
    return( (WEXITSTATUS(status) == 127)?-1:WEXITSTATUS(status) );
}

// Returns false after printing an error if c1's .am1 file for the program would
// replace one that the command line gives it to read, else true.
static bool
canWriteAm1(Compiler *compP, const Options *optionsP, const char *nameP)
{
int i;
struct stat made;
struct stat given;

    if( stat(arenaPrint(&compP->arena, "%s.am1", nameP), &made) )
    {
        return( true );
    }
    for( i = 0; i < optionsP->fileCount; i++ )
    {
        if( !stat(optionsP->filesPP[i], &given) && (given.st_dev == made.st_dev) && (given.st_ino == made.st_ino) )
        {
            fprintf(stderr, "bliss: c1 would write its output over %s, so use -o to give the output another name\n",
                optionsP->filesPP[i]);
            return( false );
        }
    }
    return( true );
}

// Runs c1 on the modules' C, the run-time library and the command line's files.
// Returns the exit status for bliss.
static int
runC1(Compiler *compP, const Options *optionsP, const char *nameP)
{
const char **argumentsPP;
const Module *moduleP;
size_t room;
int count;
int i;
int status;

    room = (size_t)optionsP->passedCount + (size_t)optionsP->fileCount + 13;
    for( moduleP = compP->modulesP; moduleP; moduleP = moduleP->nextP )
    {
        room++;
    }
    argumentsPP = arenaAlloc(&compP->arena, room * sizeof(char *));
    count = 0;
    argumentsPP[count++] = place("BLISS_C1", BLISS_C1_NAME);
    argumentsPP[count++] = "-o";
    argumentsPP[count++] = nameP;
    if( optionsP->quiet )
    {
        argumentsPP[count++] = "-w";
    }
    for( i = 0; i < optionsP->passedCount; i++ )
    {
        argumentsPP[count++] = optionsP->passedPP[i];
    }
    if( compP->usesConditions )
    {
        argumentsPP[count++] = "-I";
        argumentsPP[count++] = compP->libraryDirP;
        if( usesConsole(compP, optionsP->filesPP, optionsP->fileCount) )
        {
            argumentsPP[count++] = "-D";
            argumentsPP[count++] = "BL_CONSOLE";
        }
    }
    for( moduleP = compP->modulesP; moduleP; moduleP = moduleP->nextP )
    {
        argumentsPP[count++] = moduleP->cFileNameP;
    }
    argumentsPP[count++] = arenaPrint(&compP->arena, "%s/bliss18.c", compP->libraryDirP);
    if( compP->usesConditions )
    {
        argumentsPP[count++] = arenaPrint(&compP->arena, "%s/condition.c", compP->libraryDirP);
    }
    for( i = 0; i < optionsP->fileCount; i++ )
    {
        argumentsPP[count++] = optionsP->filesPP[i];
    }
    argumentsPP[count] = NULL;
    status = runCommand(argumentsPP);
    return( (status < 0)?2:(status?1:0) );
}

// Prints every routine as a tree.
static void
dumpProgram(const Compiler *compP)
{
const Module *moduleP;
const Routine *routineP;

    for( moduleP = compP->modulesP; moduleP; moduleP = moduleP->nextP )
    {
        for( routineP = moduleP->routinesP; routineP; routineP = routineP->nextP )
        {
            printf("routine %s\n", routineP->objectP->nameP);
            dumpTree(stdout, routineP->bodyP, 1);
        }
    }
}

// Reports a program in which no module, or more than one, names the routine to begin with.
static void
checkMain(Compiler *compP, const Options *optionsP)
{
const Module *moduleP;
const Module *firstP;

    firstP = NULL;
    for( moduleP = compP->modulesP; moduleP; moduleP = moduleP->nextP )
    {
        if( moduleP->mainNameP && firstP )
        {
            reportError(compP, moduleP->mainPos, "a second module has MAIN, the first is on %s",
                lineText(compP, moduleP->mainPos, firstP->mainPos));
        }
        firstP = (moduleP->mainNameP && !firstP)?moduleP:firstP;
    }
    if( !firstP && !optionsP->fileCount && !optionsP->cOnly && !optionsP->syntaxOnly )
    {
        reportError(compP, compP->modulesP->pos, "no module has MAIN, which names the routine to begin with");
    }
}

// Reads every BLISS file.
// Returns false after printing an error if one cannot be read, else true.
static bool
readModules(Compiler *compP, const Options *optionsP)
{
SourceFile *fileP;
int i;

    for( i = 0; i < optionsP->moduleCount; i++ )
    {
        if( !(fileP = readSource(compP, optionsP->modulesPP[i])) )
        {
            fprintf(stderr, "bliss: cannot read %s: %s\n", optionsP->modulesPP[i], strerror(errno));
            return( false );
        }
        parseModules(compP, fileP);
    }
    return( true );
}

// Compiles the program that the command line gives.
// Returns the exit status.
static int
compile(Compiler *compP, const Options *optionsP)
{
const char *nameP;

    compP->includeDirsPP = optionsP->includeDirsPP;
    compP->includeDirCount = optionsP->includeDirCount;
    compP->libraryDirP = place("BLISS_LIB", BLISS_LIB_DIR);
    compP->variant = optionsP->variant;
    compP->isInterpreted = optionsP->isInterpreted;
    compP->isNeverDirect = optionsP->isNeverDirect || optionsP->isInterpreted;
    compP->lastModulePP = &compP->modulesP;
    lexStart(compP);
    declarePredeclared(compP);
    if( optionsP->isDirect && !compP->isNeverDirect )
    {
        startDirect(compP);
    }
    declareStructures(compP);
    if( !readModules(compP, optionsP) )
    {
        return( 2 );
    }
    if( !compP->diag.errors && !optionsP->dumpTree )
    {
        checkMain(compP, optionsP);
        linkModules(compP);
        checkHandlers(compP);
        lowerProgram(compP);
    }
    diagPrint(&compP->diag, stderr, optionsP->quiet);
    if( compP->diag.errors )
    {
        return( 1 );
    }
    if( optionsP->dumpTree )
    {
        dumpProgram(compP);
        return( 0 );
    }
    if( optionsP->syntaxOnly )
    {
        return( 0 );
    }
    nameP = outputName(compP, optionsP);
    if( !canWriteAm1(compP, optionsP, nameP) || !writeFiles(compP, nameP) )
    {
        return( 2 );
    }
    return( optionsP->cOnly?0:runC1(compP, optionsP, nameP) );
}

// Reads the command line and does what it asked for.
// Returns the exit status that the file's header describes.
int
main(int argc, char **argv)
{
Options options;
Compiler compiler;
int status;

    memset(&compiler, 0, sizeof(compiler));
    memset(&options, 0, sizeof(options));
    options.modulesPP = arenaAlloc(&compiler.arena, (size_t)argc * sizeof(char *));
    options.passedPP = arenaAlloc(&compiler.arena, (size_t)argc * sizeof(char *));
    options.filesPP = arenaAlloc(&compiler.arena, (size_t)argc * sizeof(char *));
    options.includeDirsPP = arenaAlloc(&compiler.arena, (size_t)argc * sizeof(char *));
    status = 0;
    if( !readOptions(argc, argv, &options) )
    {
        usage(stderr);
        status = 2;
    }
    else if( options.help )
    {
        usage(stdout);
    }
    else if( options.version )
    {
        printf("bliss %s\n", VERSION);
        exit(0);
    }
    else
    {
        status = compile(&compiler, &options);
    }
    diagFree(&compiler.diag);
    arenaFree(&compiler.arena);
    return( status );
}
