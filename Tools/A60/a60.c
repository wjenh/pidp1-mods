// a60.c - an ALGOL 60 compiler for the PDP-1.
// This is a fully-compliant ALGOL 60 based on the Modified Report, 1976, with some Burroughs extensions.
// It reads an ALGOL 60 program, checks it, and reports every error it finds.
// It then writes a C program from it and runs c1 to make the binary tape.
// The binary is rim loadable and self-contained.
//
// The exit status is 0 for success, 1 for one with errors from this or c1,
// and 2 for an invalid command line or a file that can't be read or written.
//
// 28-Dec-2026 wje - initial release

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "analyze.h"
#include "check.h"
#include "cwrite.h"
#include "parse.h"
#include "symbols.h"
#include "where.h"

#define VERSION "1.0"
#define MAX_STACK 65535
#define MAX_CALL_STACK 61440        // the most c1 takes, banks 1 to 15
#define STACK_WORDS 4096            // unless -stack says otherwise

typedef struct Options
{
    const char *fileNameP;
    const char *outputP;            // the name given by -o, or NULL
    const char *addressP;           // the one given by -where, or NULL
    const char *consoleP;           // the one given by -console, or NULL
    int stackWords;
    int callStackWords;             // for c1's stack, or 0 to choose it from stackWords
    bool syntaxOnly;
    bool cOnly;
    bool check;
    bool dumpSymbols;
    bool dumpTree;
    bool dumpCalls;
    bool quiet;
    bool marked;
    bool strict;
    bool timing;
    bool wait;
    bool help;
    bool version;
    // What is passed on to c1, options and then files.
    const char **passedPP;
    int passedCount;
    const char **filesPP;
    int fileCount;
    const char **includeDirsPP;     // those of -I with room for one more
    int includeDirCount;
} Options;

// The options that are c1's, passed to it directly.
static const char *const c1Options[] =
{
    "-O0", "-O", "-Os", "-map", "-size"
};

// The options of c1 that have a value after them.
static const char *const c1ValueOptions[] =
{
    "-I", "-console", "-banks", "-homebank"
};

// The files for the runtime library that every program is given.
// c1 optimizes out every function that is not used.
static const char *const commonFiles[] =
{
    "a_core.c", "a_math.c", "a_chan.c"
};

// Prints how to use the command.
static void
usage(FILE *outP)
{
    fprintf(outP,
        "usage: a60 [-o prog] [-S] [-check] [-marked] [-strict] [-stack n] [-callstack n]\n"
        "           [-timing] [-wait] [-v] [-w] [-I dir]\n"
        "           [-O0 | -O | -Os] [-console auto|punch|tty|dcs] [-banks n] [-homebank n]\n"
        "           [-map] [-size] [-fsyntax-only] [-dump-symbols] [-dump-tree] [-dump-calls]\n"
        "           file.a60 [file.c ...] [file.am1 ...]\n"
        "       a60 -where address prog\n"
        "  -o prog         names the output file, otherwise it is the program's file name\n"
        "  -S              creates prog.c and stops\n"
        "  -check          bounds checks subscripts, function values, the stack, and real arithmetic\n"
        "                  This is a runtime check and increases runtime\n"
        "  -marked         reads keywords in quotes, e.g. 'begin'\n"
        "  -strict         anything not in the Modified Report is an error\n"
        "  -stack n        sets the ALGOL stack size for recursion and arrays with computed sizes,\n"
        "                  defaults to %d\n"
        "  -callstack n    sets the size of c1's stack, otherwise the same as -stack,\n"
        "                  the two combined are at most %d\n"
        "  -timing         makes the program print its execution time when it ends\n"
        "  -wait           makes a program that uses the console print 'Waiting...' and wait for\n"
        "                  a return before starting\n"
        "  -v              prints the version number\n"
        "  -w              omits warnings\n"
        "  -I dir          looks in dir for included files and passed to c1\n"
        "  -fsyntax-only   checks the program, does not compile it\n"
        "  -dump-symbols   prints each symbol read\n"
        "  -dump-tree      prints the program's tree\n"
        "  -dump-calls     prints what each procedure calls and where its variables are\n"
        "  -where address  prints the source line of an octal address given a run-time fault\n"
        "  -h              prints this\n"
        "The other options are c1's, and are passed to it.\n"
        "A file named - is the standard input, and needs -o.\n", STACK_WORDS, BOTH_STACKS);
}

// Returns true if the text is in the list, else false.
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

// Returns true if the text ends with the ending and is not zero length, else false.
static bool
endsWith(const char *textP, const char *endingP)
{
size_t length;

    length = strlen(textP);
    return( (length > strlen(endingP)) && !strcmp(textP + length - strlen(endingP), endingP) );
}

// Reads the number of words after an option, from 1 to most.
// Returns false after printing an error if it is not one.
static bool
readWords(const char *optionP, const char *textP, int most, int *wordsP)
{
char *endP;
long words;

    words = strtol(textP, &endP, 10);
    if( (endP == textP) || *endP || (words < 1) || (words > most) )
    {
        fprintf(stderr, "a60: %s needs from 1 to %d words, not %s\n", optionP, most, textP);
        return( false );
    }
    *wordsP = (int)words;
    return( true );
}

// Reads an option that has no argument.
// Returns false if it is not valid, else true.
static bool
readFlag(const char *textP, Options *optionsP)
{
    if( !strcmp(textP, "-fsyntax-only") )
    {
        optionsP->syntaxOnly = true;
    }
    else if( !strcmp(textP, "-S") )
    {
        optionsP->cOnly = true;
    }
    else if( !strcmp(textP, "-check") )
    {
        optionsP->check = true;
    }
    else if( !strcmp(textP, "-marked") )
    {
        optionsP->marked = true;
    }
    else if( !strcmp(textP, "-strict") )
    {
        optionsP->strict = true;
    }
    else if( !strcmp(textP, "-timing") )
    {
        optionsP->timing = true;
    }
    else if( !strcmp(textP, "-wait") )
    {
        optionsP->wait = true;
    }
    else if( !strcmp(textP, "-w") )
    {
        optionsP->quiet = true;
    }
    else if( !strcmp(textP, "-v") )
    {
        optionsP->version = true;
    }
    else if( !strcmp(textP, "-dump-symbols") )
    {
        optionsP->dumpSymbols = true;
    }
    else if( !strcmp(textP, "-dump-tree") )
    {
        optionsP->dumpTree = true;
    }
    else if( !strcmp(textP, "-dump-calls") )
    {
        optionsP->dumpCalls = true;
    }
    else if( !strcmp(textP, "-h") )
    {
        optionsP->help = true;
    }
    else
    {
        return( false );
    }
    return( true );
}

// Reads a file's name.
// Returns false after printing an error if more than one a60 file is given, else true.
static bool
readFileName(const char *textP, Options *optionsP)
{
    if( endsWith(textP, ".c") || endsWith(textP, ".am1") )
    {
        optionsP->filesPP[optionsP->fileCount++] = textP;
        return( true );
    }

    if( optionsP->fileNameP )
    {
        fprintf(stderr, "a60: only one program can be compiled at a time\n");
        return( false );
    }
    optionsP->fileNameP = textP;
    return( true );
}

// Checks that the options make sense together.
// Returns false after printing an error if they do not, else true.
static bool
checkOptions(const Options *optionsP)
{
    if( optionsP->help || optionsP->version )
    {
        return( true );
    }
    if( !optionsP->fileNameP )
    {
        fprintf(stderr, "a60: %s\n", optionsP->addressP?"-where needs a program name":"no file to compile");
        return( false );
    }
    if( optionsP->addressP )
    {
        return( true );
    }
    if( !strcmp(optionsP->fileNameP, "-") && !optionsP->outputP && !optionsP->syntaxOnly && !optionsP->dumpSymbols
        && !optionsP->dumpCalls )
    {
        fprintf(stderr, "a60: standard input needs -o to name an output file\n");
        return( false );
    }
    if( optionsP->wait && optionsP->consoleP && !strcmp(optionsP->consoleP, "punch") )
    {
        fprintf(stderr, "a60: -wait needs a console with input, not the punch\n");
        return( false );
    }
    return( true );
}

// Reads the command line.
// Returns false after printing an error if it is invalid, else true.
static bool
readOptions(int argc, char **argv, Options *optionsP)
{
int i;
bool isOutput;
bool isStack;
bool isCallStack;
bool isWhere;

    for( i = 1; i < argc; i++ )
    {
        if( readFlag(argv[i], optionsP) )
        {
            continue;
        }
        if( isListed(argv[i], c1Options, sizeof(c1Options) / sizeof(c1Options[0])) )
        {
            optionsP->passedPP[optionsP->passedCount++] = argv[i];
            continue;
        }
        isOutput = !strcmp(argv[i], "-o");
        isStack = !strcmp(argv[i], "-stack");
        isCallStack = !strcmp(argv[i], "-callstack");
        isWhere = !strcmp(argv[i], "-where");
        if( isOutput || isStack || isCallStack || isWhere
            || isListed(argv[i], c1ValueOptions, sizeof(c1ValueOptions) / sizeof(c1ValueOptions[0])) )
        {
            if( (i + 1) == argc )
            {
                fprintf(stderr, "a60: %s needs a value\n", argv[i]);
                return( false );
            }
            i++;
            if( isOutput )
            {
                optionsP->outputP = argv[i];
            }
            else if( isWhere )
            {
                optionsP->addressP = argv[i];
            }
            else if( isStack )
            {
                if( !readWords("-stack", argv[i], MAX_STACK, &optionsP->stackWords) )
                {
                    return( false );
                }
            }
            else if( isCallStack )
            {
                if( !readWords("-callstack", argv[i], MAX_CALL_STACK, &optionsP->callStackWords) )
                {
                    return( false );
                }
            }
            else
            {
                if( !strcmp(argv[i - 1], "-I") )
                {
                    optionsP->includeDirsPP[optionsP->includeDirCount++] = argv[i];
                }
                else if( !strcmp(argv[i - 1], "-console") )
                {
                    optionsP->consoleP = argv[i];
                }
                optionsP->passedPP[optionsP->passedCount++] = argv[i - 1];
                optionsP->passedPP[optionsP->passedCount++] = argv[i];
            }
        }
        else if( (argv[i][0] == '-') && argv[i][1] )
        {
            fprintf(stderr, "a60: unknown option %s\n", argv[i]);
            return( false );
        }
        else if( !readFileName(argv[i], optionsP) )
        {
            return( false );
        }
    }
    return( checkOptions(optionsP) );
}

// Returns the output file name with no suffix.
// Without -o it is the program file's name in the current directory.
static const char *
outputName(Compiler *compP, const Options *optionsP)
{
static const char *const endings[] = { ".c", ".am1", ".rim", ".a60" };
const char *nameP;
size_t i;

    if( optionsP->outputP )
    {
        nameP = optionsP->outputP;
    }
    else
    {
        nameP = strrchr(optionsP->fileNameP, '/');
        nameP = nameP?(nameP + 1):optionsP->fileNameP;
    }
    for( i = 0; i < (sizeof(endings) / sizeof(endings[0])); i++ )
    {
        if( endsWith(nameP, endings[i]) )
        {
            return( arenaText(&compP->arena, nameP, strlen(nameP) - strlen(endings[i])) );
        }
    }
    return( nameP );
}

// Returns false after printing an error if writing the C file would replace a file
// that a60 did not write, else true.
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
    fprintf(stderr, "a60: %s exists, a60 would overwrite it.\nUse -o to give the output another name\n", nameP);
    return( false );
}

// Writes the C file.
// Returns false after printing an error on failure, else true.
static bool
writeFile(Compiler *compP, const Options *optionsP, const char *nameP)
{
bool failed;
FILE *outP;
WriteOptions writeOptions;

    if( !canReplace(nameP) )
    {
        return( false );
    }
    if( !(outP = fopen(nameP, "w")) )
    {
        fprintf(stderr, "a60: cannot write %s: %s\n", nameP, strerror(errno));
        return( false );
    }
    writeOptions.fileNameP = optionsP->fileNameP;
    writeOptions.check = optionsP->check;
    writeOptions.stackWords = optionsP->stackWords;
    writeOptions.callStackWords = optionsP->callStackWords;
    writeOptions.timing = optionsP->timing;
    writeOptions.wait = optionsP->wait;

    compP->usesConsole = (optionsP->fileCount > 0);
    writeProgram(compP, &writeOptions, outP);
    failed = ferror(outP);
    if( fclose(outP) || failed )
    {
        fprintf(stderr, "a60: cannot write %s: %s\n", nameP, strerror(errno));
        return( false );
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
        fprintf(stderr, "a60: cannot run %s: %s\n", argumentsPP[0], strerror(errno));
        _exit(127);
    }
    if( (child < 0) || (waitpid(child, &status, 0) < 0) )
    {
        fprintf(stderr, "a60: cannot run %s: %s\n", argumentsPP[0], strerror(errno));
        return( -1 );
    }
    if( !WIFEXITED(status) )
    {
        fprintf(stderr, "a60: %s was stopped by signal %d\n", argumentsPP[0], WTERMSIG(status));
        return( -1 );
    }
    return( (WEXITSTATUS(status) == 127)?-1:WEXITSTATUS(status) );
}

// Runs c1 on the C file and the runtime library.
// Returns the exit status for a60.
static int
buildTape(Compiler *compP, const Options *optionsP, const char *nameP, const char *cNameP)
{
int needed;
int count;
int i;
int status;
const char **argumentsPP;
const char *libraryP;
const char *neededPP[MAX_LIBRARY];
size_t library;

    libraryP = place("A60_LIB", A60_LIB_DIR);
    library = sizeof(commonFiles) / sizeof(commonFiles[0]);
    argumentsPP = arenaAlloc(&compP->arena,
        ((size_t)optionsP->passedCount + (size_t)optionsP->fileCount + library + (2 * MAX_LIBRARY) + 12)
        * sizeof(char *));
    count = 0;
    argumentsPP[count++] = place("A60_C1", A60_C1_NAME);
    argumentsPP[count++] = "-o";
    argumentsPP[count++] = nameP;
    argumentsPP[count++] = "-I";
    argumentsPP[count++] = libraryP;
    if( optionsP->quiet )
    {
        argumentsPP[count++] = "-w";
    }
    if( optionsP->check || compP->isRecursive )
    {
        // c1's stack, for what a recursive call must save.
        argumentsPP[count++] = "-stackcheck";
    }
    if( optionsP->check )
    {
        argumentsPP[count++] = "-fpcheck";
    }
    count += libraryOptions(compP->needs, argumentsPP + count);
    for( i = 0; i < optionsP->passedCount; i++ )
    {
        argumentsPP[count++] = optionsP->passedPP[i];
    }
    argumentsPP[count++] = cNameP;
    for( i = 0; i < (int)library; i++ )
    {
        argumentsPP[count++] = arenaPrint(&compP->arena, "%s/%s", libraryP, commonFiles[i]);
    }
    needed = libraryFiles(compP->needs, neededPP);
    for( i = 0; i < needed; i++ )
    {
        argumentsPP[count++] = arenaPrint(&compP->arena, "%s/%s", libraryP, neededPP[i]);
    }
    for( i = 0; i < optionsP->fileCount; i++ )
    {
        argumentsPP[count++] = optionsP->filesPP[i];
    }
    argumentsPP[count] = NULL;
    status = runCommand(argumentsPP);
    return( (status < 0)?2:(status?1:0) );
}

// Returns false printing the error if c1's .am1 file for the program would
// replace one the command line gives it to read.
// The files are compared and not their names.
static bool
canWriteAm1(Compiler *compP, const Options *optionsP, const char *nameP)
{
int i;
const char *am1NameP;
struct stat made;
struct stat given;

    am1NameP = arenaPrint(&compP->arena, "%s.am1", nameP);
    if( stat(am1NameP, &made) )
    {
        return( true );
    }

    for( i = 0; i < optionsP->fileCount; i++ )
    {
        if( !stat(optionsP->filesPP[i], &given) && (given.st_dev == made.st_dev) && (given.st_ino == made.st_ino) )
        {
            fprintf(stderr, "a60: c1 would write its output over %s, so use -o to give the output another name\n",
                optionsP->filesPP[i]);
            return( false );
        }
    }
    return( true );
}

// Writes a program and builds its tape.
// Returns the exit status.
static int
build(Compiler *compP, const Options *optionsP)
{
const char *nameP;
const char *cNameP;

    nameP = outputName(compP, optionsP);
    cNameP = arenaPrint(&compP->arena, "%s.c", nameP);
    if( !optionsP->cOnly && !canWriteAm1(compP, optionsP, nameP) )
    {
        return( 2 );
    }
    if( !writeFile(compP, optionsP, cNameP) )
    {
        return( 2 );
    }
    return( optionsP->cOnly?0:buildTape(compP, optionsP, nameP, cNameP) );
}

// Compiles one file with the passed option settings.
// Returns the exit status.
static int
compile(Compiler *compP, const Options *optionsP)
{
SourceFile *fileP;
Node *programP;

    if( !(fileP = readSource(compP, optionsP->fileNameP)) )
    {
        fprintf(stderr, "a60: cannot read %s: %s\n", optionsP->fileNameP, strerror(errno));
        return( 2 );
    }
    compP->marked = optionsP->marked;
    compP->strict = optionsP->strict;
    compP->includeDirsPP = optionsP->includeDirsPP;
    compP->includeDirCount = optionsP->includeDirCount;
    compP->includeDirsPP[compP->includeDirCount++] = place("A60_INCLUDE", A60_INCLUDE_DIR);
    programP = NULL;
    if( optionsP->dumpSymbols )
    {
        lexDump(compP, fileP, stdout);
    }
    else
    {
        declareEnvironment(compP);
        programP = parseProgram(compP, fileP);
        checkProgram(compP, programP);
        if( optionsP->dumpTree )
        {
            dumpTree(stdout, programP, 0);
        }
        if( !optionsP->syntaxOnly && !compP->diag.errors )
        {
            analyzeProgram(compP, programP);
        }
        if( optionsP->dumpCalls && !compP->diag.errors )
        {
            dumpCalls(stdout, compP);
        }
    }
    diagPrint(&compP->diag, stderr, optionsP->quiet);
    if( compP->diag.errors )
    {
        return( 1 );
    }
    return( (optionsP->syntaxOnly || optionsP->dumpSymbols || optionsP->dumpCalls)?0:build(compP, optionsP) );
}

int
main(int argc, char **argv)
{
Options options;
Compiler compiler;
int status;

    memset(&compiler, 0, sizeof(compiler));
    memset(&options, 0, sizeof(options));
    options.passedPP = arenaAlloc(&compiler.arena, (size_t)argc * sizeof(char *));
    options.filesPP = arenaAlloc(&compiler.arena, (size_t)argc * sizeof(char *));
    options.includeDirsPP = arenaAlloc(&compiler.arena, (size_t)argc * sizeof(char *));
    options.stackWords = STACK_WORDS;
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
        printf("a60 %s\n", VERSION);
    }
    else if( options.addressP )
    {
        status = whereIs(&compiler.arena, options.addressP, options.fileNameP);
    }
    else
    {
        status = compile(&compiler, &options);
    }
    diagFree(&compiler.diag);
    arenaFree(&compiler.arena);
    return( status );
}
