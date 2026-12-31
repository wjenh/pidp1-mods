// where.c - finding the source line of an address in a program.
// c1's run-time faults print an address.
// am1's origin map gives the line of the .am1 file that made each word, and
// c1 writes each source line there as a comment above its code.
// The .am1 file is assembled again, in a temporary directory, to get the map.

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "where.h"

#define MAP_LABEL "%%am1 origin map%%"
#define RUNTIME_MARK "// run-time: "
#define DATA_MARK "// initialized data"
#define ZEROED_MARK "// uninitialized data"

// The file in the temporary directory that holds what am1 prints.
#define LOG_NAME "prog.log"

// A source line's text in a comment is cut to 120 characters so one this long
// can be only the start of the line.
#define CUT_TEXT 100

// A source line that a comment in the .am1 file names.
typedef struct SourceLine
{
    const char *fileP;              // NULL if there is none
    int line;
    const char *textP;
} SourceLine;

// What is known of the code at one line of the .am1 file.
typedef struct Region
{
    const char *runtimeP;           // the file of c1's runtime it is in, or NULL
    const char *functionP;          // the C function it is in, or NULL
    SourceLine nearest;
    SourceLine algol;               // the nearest in an ALGOL file, in the same function
} Region;

// One word of the origin map.
typedef struct Origin
{
    const char *overlayP;           // NULL for a word that is not in an overlay
    int file;
    int line;
} Origin;

// A source file that the comments have named.
typedef struct NamedFile
{
    const char *nameP;              // with no directory
    const char *textP;              // NULL if it cannot be read
    struct NamedFile *nextP;        // the one named before it
} NamedFile;

typedef struct Where
{
    Arena *arenaP;
    const char *baseP;              // the program's name, with no ending
    unsigned address;
    char *placeP;                   // the temporary directory
    char *am1P;                     // the .am1 file's text
    char *mapP;                     // the origin map's
    NamedFile *filesP;              // the last named is first
} Where;

// Reads a whole file, with a 0 after it.
// Returns NULL if it cannot be read, and errno says why.
static char *
readWhole(Arena *arenaP, const char *nameP, size_t *lengthP)
{
FILE *fileP;
char *textP;
long size;

    if( !(fileP = fopen(nameP, "rb")) )
    {
        return( NULL );
    }
    textP = NULL;
    if( !fseek(fileP, 0, SEEK_END) && ((size = ftell(fileP)) >= 0) && !fseek(fileP, 0, SEEK_SET) )
    {
        textP = arenaAlloc(arenaP, (size_t)size + 1);
        *lengthP = fread(textP, 1, (size_t)size, fileP);
        textP[*lengthP] = 0;
        if( ferror(fileP) )
        {
            textP = NULL;
        }
    }
    fclose(fileP);
    return( textP );
}

// Writes a whole file.
// Returns false if it cannot, and errno says why.
static bool
writeWhole(const char *nameP, const char *textP, size_t length)
{
FILE *fileP;
bool written;

    if( !(fileP = fopen(nameP, "wb")) )
    {
        return( false );
    }
    written = (fwrite(textP, 1, length, fileP) == length);
    return( !fclose(fileP) && written );
}

// Returns an environment variable's value, or the one built in if it is not
// set or empty.
static const char *
setting(const char *variableP, const char *builtInP)
{
const char *valueP;

    valueP = getenv(variableP);
    return( (valueP && *valueP)?valueP:builtInP );
}

// Returns the program's name with no ending of a file that belongs to it.
static const char *
programBase(Arena *arenaP, const char *nameP)
{
static const char *const endings[] = { ".a60", ".am1", ".rim", ".c" };
size_t length;
size_t ending;
size_t i;

    length = strlen(nameP);
    for( i = 0; i < (sizeof(endings) / sizeof(endings[0])); i++ )
    {
        ending = strlen(endings[i]);
        if( (length > ending) && !strcmp(nameP + length - ending, endings[i]) )
        {
            return( arenaText(arenaP, nameP, length - ending) );
        }
    }
    return( nameP );
}

// Runs am1 in the temporary directory, what am1 prints is kept in LOG_NAME.
// Returns false if am1 fails after reporting the failure and what am1 printed.
static bool
runAm1(const Where *whereP)
{
const char *am1P;
const char *includeP;
const char *printedP;
size_t length;
pid_t child;
int status;
int logFile;

    am1P = setting("C1_AM1", A60_AM1_NAME);
    includeP = setting("C1_AM1INCLUDE", A60_AM1_INCLUDE_DIR);
    fflush(stdout);
    if( (child = fork()) == 0 )
    {
        if( chdir(whereP->placeP) )
        {
            _exit(127);
        }
        if( (logFile = open(LOG_NAME, O_WRONLY | O_CREAT | O_TRUNC, 0600)) >= 0 )
        {
            dup2(logFile, 1);
            dup2(logFile, 2);
        }
        execlp(am1P, am1P, "-i", includeP, "-l", "prog.am1", (char *)NULL);
        _exit(127);
    }
    if( (child < 0) || (waitpid(child, &status, 0) < 0) || (WIFEXITED(status) && (WEXITSTATUS(status) == 127)) )
    {
        fprintf(stderr, "a60: cannot run %s\n", am1P);
        return( false );
    }
    if( !WIFEXITED(status) || WEXITSTATUS(status) )
    {
        fprintf(stderr, "a60: am1 cannot assemble %s.am1\n", whereP->baseP);
        if( (printedP = readWhole(whereP->arenaP, arenaPrint(whereP->arenaP, "%s/%s", whereP->placeP, LOG_NAME), &length)) )
        {
            fputs(printedP, stderr);
        }
        return( false );
    }
    return( true );
}

// Warns if the tape just made is not the program's, since the lines can then
// be wrong.
static void
compareTapes(const Where *whereP)
{
const char *madeP;
const char *tapeP;
size_t madeLength;
size_t tapeLength;

    madeP = readWhole(whereP->arenaP, arenaPrint(whereP->arenaP, "%s/prog.rim", whereP->placeP), &madeLength);
    tapeP = readWhole(whereP->arenaP, arenaPrint(whereP->arenaP, "%s.rim", whereP->baseP), &tapeLength);
    if( madeP && tapeP && ((madeLength != tapeLength) || memcmp(madeP, tapeP, madeLength)) )
    {
        fprintf(stderr, "a60: warning: %s.rim was not made from this %s.am1, so the line can be wrong\n",
            whereP->baseP, whereP->baseP);
    }
}

// Removes the temporary directory and what am1 put there.
static void
removePlace(const Where *whereP)
{
static const char *const endings[] = { "am1", "log", "lst", "map", "ovl", "rim" };
size_t i;

    for( i = 0; i < (sizeof(endings) / sizeof(endings[0])); i++ )
    {
        remove(arenaPrint(whereP->arenaP, "%s/prog.%s", whereP->placeP, endings[i]));
    }
    rmdir(whereP->placeP);
}

// Reads the .am1 file and makes its origin map.
// Returns false, having said why, if it cannot.
static bool
makeMap(Where *whereP)
{
const char *nameP;
const char *temporaryP;
size_t length;
bool made;

    nameP = arenaPrint(whereP->arenaP, "%s.am1", whereP->baseP);
    if( !(whereP->am1P = readWhole(whereP->arenaP, nameP, &length)) )
    {
        fprintf(stderr, "a60: cannot read %s: %s\n", nameP, strerror(errno));
        return( false );
    }
    temporaryP = setting("TMPDIR", "/tmp");
    whereP->placeP = arenaPrint(whereP->arenaP, "%s/a60XXXXXX", temporaryP);
    if( !mkdtemp(whereP->placeP) )
    {
        fprintf(stderr, "a60: cannot make a directory in %s: %s\n", temporaryP, strerror(errno));
        return( false );
    }
    made = writeWhole(arenaPrint(whereP->arenaP, "%s/prog.am1", whereP->placeP), whereP->am1P, length);
    if( !made )
    {
        fprintf(stderr, "a60: cannot write in %s: %s\n", whereP->placeP, strerror(errno));
    }
    else if( (made = runAm1(whereP)) )
    {
        compareTapes(whereP);
        whereP->mapP = readWhole(whereP->arenaP, arenaPrint(whereP->arenaP, "%s/prog.map", whereP->placeP), &length);
        if( !whereP->mapP || strncmp(whereP->mapP, MAP_LABEL, strlen(MAP_LABEL)) )
        {
            fprintf(stderr, "a60: am1 made no origin map, and needs to be version 5.16 or later\n");
            made = false;
        }
    }
    removePlace(whereP);
    return( made );
}

// Takes the next line from a text and ends it with a 0.
// Returns NULL after the last.
static char *
nextLine(char **textPP)
{
char *lineP;
char *endP;

    lineP = *textPP;
    if( !*lineP )
    {
        return( NULL );
    }
    if( (endP = strchr(lineP, '\n')) )
    {
        *endP = 0;
        *textPP = endP + 1;
    }
    else
    {
        *textPP = lineP + strlen(lineP);
    }
    return( lineP );
}

// Returns true if a file is ALGOL, which is every one that is not C.
static bool
isAlgol(const char *nameP)
{
size_t length;

    length = strlen(nameP);
    return( (length < 2) || (nameP[length - 2] != '.') || !strchr("ch", nameP[length - 1]) );
}

// Returns the text of a source file that a comment names, or NULL if it
// cannot be read.
// The name has no directory, so the file is looked for where a program's can
// be.
static const char *
readNamed(const Where *whereP, const char *nameP)
{
const char *namesPP[4];
const char *slashP;
const char *textP;
size_t length;
size_t i;

    slashP = strrchr(whereP->baseP, '/');
    namesPP[0] = slashP?arenaPrint(whereP->arenaP, "%.*s/%s", (int)(slashP - whereP->baseP), whereP->baseP, nameP):nameP;
    namesPP[1] = nameP;
    namesPP[2] = arenaPrint(whereP->arenaP, "%s/%s", setting("A60_LIB", A60_LIB_DIR), nameP);
    namesPP[3] = arenaPrint(whereP->arenaP, "%s/%s", setting("A60_INCLUDE", A60_INCLUDE_DIR), nameP);
    for( i = 0; i < (sizeof(namesPP) / sizeof(namesPP[0])); i++ )
    {
        if( (textP = readWhole(whereP->arenaP, namesPP[i], &length)) )
        {
            return( textP );
        }
    }
    return( NULL );
}

// Puts a file that a comment names before the others.
static void
noteFile(Where *whereP, const char *nameP)
{
NamedFile **linkPP;
NamedFile *fileP;

    for( linkPP = &whereP->filesP; *linkPP && strcmp((*linkPP)->nameP, nameP); linkPP = &(*linkPP)->nextP )
    {
    }
    if( (fileP = *linkPP) )
    {
        *linkPP = fileP->nextP;
    }
    else
    {
        fileP = arenaAlloc(whereP->arenaP, sizeof(NamedFile));
        fileP->nameP = nameP;
        fileP->textP = readNamed(whereP, nameP);
    }
    fileP->nextP = whereP->filesP;
    whereP->filesP = fileP;
}

// Returns true if a comment's text is the line of a file, as c1 writes it.
// Notes:
// - c1 drops the blanks at both ends, makes a tab a blank, and writes "?" for
//   a character that am1 might misread.
static bool
isLineOf(const char *fileTextP, int line, const char *textP)
{
const char *atP;
size_t i;

    atP = fileTextP;
    for( i = 1; atP && (i < (size_t)line); i++ )
    {
        atP = strchr(atP, '\n');
        atP = atP?(atP + 1):NULL;
    }
    if( !atP )
    {
        return( false );
    }
    atP += strspn(atP, " \t");
    for( i = 0; textP[i]; i++ )
    {
        if( !*atP || (*atP == '\n') || ((textP[i] != '?') && (textP[i] != ((*atP == '\t')?' ':*atP))) )
        {
            return( false );
        }
        atP++;
    }
    atP += strspn(atP, " \t\r");
    return( !*atP || (*atP == '\n') || (i >= CUT_TEXT) );
}

// Returns the file of a comment that names none.
// Notes:
// - It should be the last one named.
//   But c1 puts a function in line with its comments, and does not name the
//   caller's file again after them, so this works around c1 by the text.
// - A file that cannot be read is the next choice.
//   If every one was read, the source has been changed, and an ALGOL file is
//   the best guess.
static const char *
fileOfLine(const Where *whereP, const SourceLine *sourceP)
{
const NamedFile *fileP;

    for( fileP = whereP->filesP; fileP; fileP = fileP->nextP )
    {
        if( fileP->textP && isLineOf(fileP->textP, sourceP->line, sourceP->textP) )
        {
            return( fileP->nameP );
        }
    }
    for( fileP = whereP->filesP; fileP && fileP->textP; fileP = fileP->nextP )
    {
    }
    if( fileP )
    {
        return( fileP->nameP );
    }
    for( fileP = whereP->filesP; fileP && !isAlgol(fileP->nameP); fileP = fileP->nextP )
    {
    }
    fileP = fileP?fileP:whereP->filesP;
    return( fileP?fileP->nameP:NULL );
}

// Reads a source line's comment, "// file:line: text", or without the file
// for one that c1 takes to be of the same file as the last.
// Returns false if the comment is not one.
static bool
readComment(Where *whereP, const char *lineP, SourceLine *sourceP)
{
const char *startP;
const char *atP;
const char *digitsP;
char *endP;

    if( strncmp(lineP, "// ", 3) )
    {
        return( false );
    }
    startP = lineP + 3;
    for( atP = startP; atP; atP = strchr(atP, ':') )
    {
        digitsP = atP + (*atP == ':');
        if( !isdigit((unsigned char)*digitsP) )
        {
            atP = digitsP;
            continue;
        }
        sourceP->line = (int)strtol(digitsP, &endP, 10);
        if( (endP[0] == ':') && ((endP[1] == ' ') || !endP[1]) )
        {
            sourceP->textP = endP[1]?(endP + 2):"";
            if( digitsP != startP )
            {
                noteFile(whereP, arenaText(whereP->arenaP, startP, (size_t)(digitsP - startP) - 1));
                sourceP->fileP = whereP->filesP->nameP;
            }
            else
            {
                sourceP->fileP = fileOfLine(whereP, sourceP);
            }
            return( sourceP->fileP != NULL );
        }
        atP = digitsP;
    }
    return( false );
}

// Returns true if the comment is the name of a function, which is one word
// with an empty line before it.
static bool
isFunctionName(const char *lineP, bool afterEmpty)
{
    return( afterEmpty && !strncmp(lineP, "// ", 3) && lineP[3]
        && (strspn(lineP + 3, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") == strlen(lineP + 3)) );
}

// Returns true if the text begins with c1's label for a C function, "c_name",
// "cs1_name" for a static one, or "F1i" for one that is in an overlay.
static bool
isFunctionLabel(const char *textP)
{
static const char digits[] = "0123456789";
size_t length;

    if( !strncmp(textP, "c_", 2) )
    {
        return( true );
    }
    if( textP[0] == 'F' )
    {
        length = strspn(textP + 1, digits);
        return( length && !strncmp(textP + 1 + length, "i,", 2) );
    }
    length = strncmp(textP, "cs", 2)?0:strspn(textP + 2, digits);
    return( length && (textP[2 + length] == '_') );
}

// Reads the .am1 file as far as a line, and finds what is there.
// Notes:
// - A function's first words, which check c1's stack, are above its first
//   comment, so it is read on to that for one of those.
static void
readRegion(Where *whereP, int wanted, Region *regionP)
{
SourceLine source;
char *textP;
char *lineP;
bool afterEmpty;
bool isMark;
bool isName;
int number;

    memset(regionP, 0, sizeof(*regionP));
    memset(&source, 0, sizeof(source));
    whereP->filesP = NULL;
    textP = arenaText(whereP->arenaP, whereP->am1P, strlen(whereP->am1P));
    afterEmpty = false;
    for( number = 1; (number <= wanted) || (regionP->functionP && !regionP->nearest.fileP); number++ )
    {
        if( !(lineP = nextLine(&textP)) )
        {
            break;
        }
        isMark = !strncmp(lineP, RUNTIME_MARK, strlen(RUNTIME_MARK)) || !strncmp(lineP, DATA_MARK, strlen(DATA_MARK))
            || !strncmp(lineP, ZEROED_MARK, strlen(ZEROED_MARK));
        // The runtime's comments can be one word too, but the label after
        // them is not a C function's.
        isName = isFunctionName(lineP, afterEmpty) && (!regionP->runtimeP || isFunctionLabel(textP));
        if( (number > wanted) && (isMark || isName) )
        {
            break;
        }
        if( !strncmp(lineP, RUNTIME_MARK, strlen(RUNTIME_MARK)) )
        {
            memset(regionP, 0, sizeof(*regionP));
            regionP->runtimeP = lineP + strlen(RUNTIME_MARK);
        }
        else if( isMark )
        {
            memset(regionP, 0, sizeof(*regionP));
        }
        else if( isName )
        {
            memset(regionP, 0, sizeof(*regionP));
            regionP->functionP = lineP + 3;
        }
        else if( !regionP->runtimeP && readComment(whereP, lineP, &source) )
        {
            regionP->nearest = source;
            if( isAlgol(source.fileP) )
            {
                regionP->algol = source;
            }
        }
        afterEmpty = !*lineP;
    }
}

// Prints a source line as an error message shows one.
static void
printLine(const SourceLine *sourceP)
{
    printf("%s:%d: %s\n", sourceP->fileP, sourceP->line, sourceP->textP);
}

// Prints what is at one word of the program.
// fileP is the file the word came from, when it is not the .am1 file.
// Returns false if it is not in the code.
static bool
printOrigin(Where *whereP, const Origin *originP, const char *fileP)
{
Region region;

    if( fileP )
    {
        printf("in %s, line %d\n", fileP, originP->line);
    }
    else
    {
        readRegion(whereP, originP->line, &region);
        if( region.runtimeP )
        {
            printf("in %s, part of c1's runtime\n", region.runtimeP);
        }
        else if( !region.nearest.fileP )
        {
            return( false );
        }
        else
        {
            if( region.algol.fileP )
            {
                printLine(&region.algol);
            }
            if( !isAlgol(region.nearest.fileP) )
            {
                printLine(&region.nearest);
                if( !region.algol.fileP && region.functionP )
                {
                    printf("in the C function %s\n", region.functionP);
                }
            }
        }
    }
    if( originP->overlayP )
    {
        printf("in the overlay %s\n", originP->overlayP);
    }
    return( true );
}

// Finds the address in the origin map and prints each word that is there.
// Returns false if there is none in the code.
static bool
findAddress(Where *whereP)
{
const char **filesPP;
size_t capacity;
Origin origin;
char *textP;
char *lineP;
char *overlayP;
char *restP;
unsigned address;
int number;
int offset;
bool found;

    filesPP = NULL;
    capacity = 0;
    found = false;
    textP = whereP->mapP;
    while( (lineP = nextLine(&textP)) )
    {
        if( (sscanf(lineP, "F %d %n", &number, &offset) == 1) && (number >= 0) )
        {
            filesPP = growArray(filesPP, &capacity, (size_t)number + 1, sizeof(*filesPP));
            filesPP[number] = lineP + offset;
        }
        else if( (sscanf(lineP, "W %o %n", &address, &offset) == 1) && (address == whereP->address) )
        {
            overlayP = lineP + offset;
            restP = overlayP + strcspn(overlayP, " ");
            if( sscanf(restP, "%d %d", &origin.file, &origin.line) == 2 )
            {
                *restP = 0;
                origin.overlayP = strcmp(overlayP, "-")?overlayP:NULL;
                // The first file is the .am1 file itself.
                found |= printOrigin(whereP, &origin, (origin.file > 0)?filesPP[origin.file]:NULL);
            }
        }
    }
    free(filesPP);
    return( found );
}

// Prints the source line of an octal address in a program.
// Returns the exit status, 0 if it is found, 1 if no instruction is there, or
// 2 if the address or the program's files are not right.
int
whereIs(Arena *arenaP, const char *addressP, const char *programP)
{
Where where;
unsigned long address;
char *endP;

    memset(&where, 0, sizeof(where));
    where.arenaP = arenaP;
    address = strtoul(addressP, &endP, 8);
    if( !isdigit((unsigned char)*addressP) || *endP || (address > 0177777) )
    {
        fprintf(stderr, "a60: -where needs an octal address up to 177777, not %s\n", addressP);
        return( 2 );
    }
    where.address = (unsigned)address;
    where.baseP = programBase(arenaP, programP);
    if( !makeMap(&where) )
    {
        return( 2 );
    }
    if( !findAddress(&where) )
    {
        fprintf(stderr, "a60: %s has no instruction at %06lo\n", where.baseP, address);
        return( 1 );
    }
    return( 0 );
}
