// am1unit.c - the am1 files given on c1's command line.
// They are assembled and placed as one unit, in command-line order, and an
// __asm block names the unit's global labels.
// c1 never pastes a file's text into the program.
// It writes an #include of each file by its absolute path, then constants,
// then an #uninclude of each.
// am1 then finds a file's includes, the file's #defines end with
// it, and its constants stay within its words.
// main.c adds the files, has them scanned, measures the unit alone and
// hands its .sym here.
// gen.c asks whether a name is one of the unit's labels, and gen.c and
// banks.c write the unit's text in the bank it is placed in.

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "am1unit.h"
#include "diag.h"
#include "emit.h"
#include "gen.h"
#include "placed.h"
#include "tree.h"

#define UNIT_MAX_FILES 64
#define UNIT_LINE_MAX 8192

// A label the scan found at a file's outer scope, with its line, so a
// refusal of a label the .sym lists can name where it is.
typedef struct UnitDef
{
    const char *nameP;
    SrcLoc loc;
} UnitDef;

// The unit holds its files as given, for messages, and as absolute paths,
// for am1's #include.
// It also holds the labels the scan found, the global labels the measure's
// .sym lists, and its words as am1 measured them.
typedef struct Am1Unit
{
    const char *argsPP[UNIT_MAX_FILES];
    const char *pathsPP[UNIT_MAX_FILES];
    int fileCount;
    UnitDef *defsP;
    int defCount;
    int defCap;
    const char **labelsPP;
    int labelCount;
    int labelCap;
    int words;
    char *namesP;
} Am1Unit;

// A file am1 reads for the unit, by its path and by the name a message
// gives it.
typedef struct UnitSource
{
    const char *pathP;
    const char *showP;
    dev_t dev;
    ino_t ino;
} UnitSource;

// Every file am1 reads for the unit, each once, and the program's output
// they are compared with.
typedef struct SourceList
{
    UnitSource *sourcesP;
    int count;
    int cap;
    const char *outPathP;
    struct stat out;
} SourceList;

static Am1Unit gUnit;

// Adds an am1 file named on the command line, after those before it.
void
unitAddFile(const char *argP)
{
char path[PATH_MAX];

    if( gUnit.fileCount >= UNIT_MAX_FILES )
    {
        diagFatal("too many am1 files");
    }
    if( !realpath(argP, path) )
    {
        diagFatal("cannot find the am1 file %s", argP);
    }
    gUnit.argsPP[gUnit.fileCount] = argP;
    gUnit.pathsPP[gUnit.fileCount] = treeStrdup(path);
    gUnit.fileCount++;
}

// Returns the number of am1 files given, 0 for a program with none.
int
unitCount(void)
{
    return gUnit.fileCount;
}

// Returns nonzero when c can start an am1 name.
static int
nameStart(int c)
{
    return ( ((c >= 'a') && (c <= 'z')) || ((c >= 'A') && (c <= 'Z')) || (c == '_') );
}

// Returns nonzero when c can continue an am1 name.
static int
nameChar(int c)
{
    return ( nameStart(c) || ((c >= '0') && (c <= '9')) );
}

// Returns nonzero for a space or a tab.
static int
blank(int c)
{
    return ( (c == ' ') || (c == '\t') );
}

// Records a label the scan found, with its line.
static void
addDef(const char *nameP, size_t len, SrcLoc loc)
{
char *copyP;

    if( gUnit.defCount >= gUnit.defCap )
    {
        gUnit.defCap = (gUnit.defCap * 2) + 64;
        gUnit.defsP = realloc(gUnit.defsP, (size_t)gUnit.defCap * sizeof(UnitDef));
        if( !gUnit.defsP )
        {
            diagFatal("out of memory");
        }
    }
    copyP = treeAlloc(len + 1);
    memcpy(copyP, nameP, len);
    gUnit.defsP[gUnit.defCount].nameP = copyP;
    gUnit.defsP[gUnit.defCount].loc = loc;
    gUnit.defCount++;
}

// Removes the comments from a line, leaving its code alone.
// am1 takes "//" anywhere and "/*" only at the start of a line.
// *inCommentP is set while a "/*" comment runs on over several lines.
static void
stripComments(char *lineP, int *inCommentP)
{
char *pP;
char *endP;
int quoted;

    pP = lineP;
    if( *inCommentP )
    {
        endP = strstr(pP, "*/");
        if( !endP )
        {
            lineP[0] = '\0';
            return;
        }
        *inCommentP = 0;
        memmove(lineP, endP + 2, strlen(endP + 2) + 1);
    }
    for( pP = lineP; blank(*pP); pP++ )
    {
    }
    if( (pP[0] == '/') && (pP[1] == '*') )
    {
        endP = strstr(pP + 2, "*/");
        if( !endP )
        {
            *inCommentP = 1;
            lineP[0] = '\0';
            return;
        }
        memmove(lineP, endP + 2, strlen(endP + 2) + 1);
    }
    quoted = 0;
    for( pP = lineP; *pP; pP++ )
    {
        if( *pP == '"' )
        {
            quoted = !quoted;
        }
        else if( !quoted && (pP[0] == '/') && (pP[1] == '/') )
        {
            *pP = '\0';
            break;
        }
        else if( (*pP == '\n') || (*pP == '\r') )
        {
            *pP = '\0';
            break;
        }
    }
}

// Checks one statement, reporting at loc what c1 keeps for itself, and
// notes its labels when *depthP, the local blocks it is in, is 0.
// Returns 1 when the statement is refused, else 0.
static int
scanStatement(char *sP, SrcLoc loc, int *depthP)
{
char *pP;
char *qP;
char *rP;
size_t len;

    for( pP = sP; blank(*pP); pP++ )
    {
    }
    if( *pP == '\0' )
    {
        return 0;
    }
    if( (pP[0] == '%') && (pP[1] == '%') )
    {
        diagError(loc, "an am1 %%%% directive is not allowed in an am1 file");
        return 1;
    }
    // An origin is an expression ending in '/' before a blank or the end.
    // "100/ 5" sets the counter, while "100/5" divides.
    for( len = 0; pP[len] && !blank(pP[len]); len++ )
    {
    }
    if( (len > 0) && (pP[len - 1] == '/') )
    {
        diagError(loc, "an origin ('/') is not allowed in an am1 file: c1 places it");
        return 1;
    }
    // The labels, each a name and a comma.
    while( nameStart(*pP) )
    {
        for( qP = pP; nameChar(*qP); qP++ )
        {
        }
        for( rP = qP; blank(*rP); rP++ )
        {
        }
        if( *rP != ',' )
        {
            break;
        }
        if( *depthP == 0 )
        {
            addDef(pP, (size_t)(qP - pP), loc);
        }
        for( pP = rP + 1; blank(*pP); pP++ )
        {
        }
    }
    for( len = 0; pP[len] && !blank(pP[len]); len++ )
    {
    }
    if( (len == 4) && (strncmp(pP, "bank", 4) == 0) )
    {
        diagError(loc, "'bank' is not allowed in an am1 file: c1 places it");
        return 1;
    }
    if( (len == 5) && (strncmp(pP, "start", 5) == 0) )
    {
        diagError(loc, "'start' is not allowed in an am1 file: the C program starts at main");
        return 1;
    }
    if( (len == 5) && (strncmp(pP, "local", 5) == 0) )
    {
        (*depthP)++;
    }
    else if( (((len == 8) && (strncmp(pP, "endlocal", 8) == 0)) || ((len == 6) && (strncmp(pP, "endloc", 6) == 0)))
             && (*depthP > 0) )
    {
        (*depthP)--;
    }
    return 0;
}

// Scans file index's lines, its comments and preprocessor lines left out.
// Returns the number of statements refused.
static int
scanFile(int index)
{
char line[UNIT_LINE_MAX];
char *startP;
char *pP;
size_t len;
SrcLoc loc;
FILE *inP;
int inComment;
int directive;
int quoted;
int refused;
int depth;

    inP = fopen(gUnit.argsPP[index], "r");
    if( !inP )
    {
        diagFatal("cannot read the am1 file %s", gUnit.argsPP[index]);
    }
    loc.fileP = gUnit.argsPP[index];
    loc.line = 0;
    inComment = 0;
    directive = 0;
    refused = 0;
    depth = 0;
    while( fgets(line, sizeof(line), inP) )
    {
        loc.line++;
        // A preprocessor line, and each line its backslash continues, is
        // the preprocessor's.
        len = strlen(line);
        while( (len > 0) && ((line[len - 1] == '\n') || (line[len - 1] == '\r')) )
        {
            line[--len] = '\0';
        }
        for( pP = line; blank(*pP); pP++ )
        {
        }
        if( directive || ((*pP == '#') && !inComment) )
        {
            directive = ( (len > 0) && (line[len - 1] == '\\') );
            continue;
        }
        stripComments(line, &inComment);
        // Statements are split at each ';' outside a string.
        quoted = 0;
        startP = line;
        for( pP = line; ; pP++ )
        {
            if( *pP == '"' )
            {
                quoted = !quoted;
            }
            if( (*pP == '\0') || ((*pP == ';') && !quoted) )
            {
                if( *pP == '\0' )
                {
                    refused += scanStatement(startP, loc, &depth);
                    break;
                }
                *pP = '\0';
                refused += scanStatement(startP, loc, &depth);
                startP = pP + 1;
            }
        }
    }
    fclose(inP);
    return refused;
}

// Scans every file for an origin, bank, start or a %% directive, which c1
// keeps for itself, reporting each at its line, and notes each label's line.
// Returns nonzero when any was found, and nothing is then assembled.
int
unitScan(void)
{
int refused;
int i;

    refused = 0;
    for( i = 0; i < gUnit.fileCount; i++ )
    {
        refused += scanFile(i);
    }
    return ( refused > 0 );
}

// Adds a file to the list unless it is there already, and stops c1 when it
// is the program's output.
// includerP is the name of the file that includes it, or NULL for one given
// on the command line.
// Returns 0 when there is no such file, else 1.
// Notes:
// - Files are compared by device and inode, so another spelling of the path,
//   a symbolic link and a hard link are all the same file.
static int
sourceAdd(SourceList *listP, const char *pathP, const char *showP, const char *includerP)
{
struct stat info;
UnitSource *sourceP;
int i;

    if( (stat(pathP, &info) != 0) || !S_ISREG(info.st_mode) )
    {
        return 0;
    }
    if( (info.st_dev == listP->out.st_dev) && (info.st_ino == listP->out.st_ino) )
    {
        if( includerP )
        {
            diagFatal("the output %s is included by %s, name another output with -o", listP->outPathP, includerP);
        }
        diagFatal("the output %s is an am1 file this program reads, name another output with -o", listP->outPathP);
    }
    for( i = 0; i < listP->count; i++ )
    {
        if( (info.st_dev == listP->sourcesP[i].dev) && (info.st_ino == listP->sourcesP[i].ino) )
        {
            return 1;
        }
    }
    if( listP->count >= listP->cap )
    {
        listP->cap = (listP->cap * 2) + 64;
        listP->sourcesP = realloc(listP->sourcesP, (size_t)listP->cap * sizeof(UnitSource));
        if( !listP->sourcesP )
        {
            diagFatal("out of memory");
        }
    }
    sourceP = &listP->sourcesP[listP->count];
    sourceP->pathP = pathP;
    sourceP->showP = showP;
    sourceP->dev = info.st_dev;
    sourceP->ino = info.st_ino;
    listP->count++;
    return 1;
}

// Returns the file name of an #include or #includeonce line, its closing
// quote or bracket cut off, or NULL for any other line.
// *angledP is set for the <FILE> form.
static char *
includeName(char *lineP, int *angledP)
{
char *pP;
char *endP;
size_t len;

    for( pP = lineP + 1; blank(*pP); pP++ )
    {
    }
    for( len = 0; nameChar(pP[len]); len++ )
    {
    }
    if( !((len == 7) && (strncmp(pP, "include", 7) == 0)) && !((len == 11) && (strncmp(pP, "includeonce", 11) == 0)) )
    {
        return NULL;
    }
    for( pP += len; blank(*pP); pP++ )
    {
    }
    if( (*pP != '"') && (*pP != '<') )
    {
        return NULL;
    }
    *angledP = ( *pP == '<' );
    pP++;
    endP = strchr(pP, *angledP?'>':'"');
    if( !endP )
    {
        return NULL;
    }
    *endP = '\0';
    return pP;
}

// Adds each file that the list's file at index includes, found as am1 finds
// it.
// Notes:
// - An #include that an #if leaves out is followed too, since its file is
//   still the user's source.
static void
sourceIncludes(SourceList *listP, int index, const char *includeRootP)
{
char line[UNIT_LINE_MAX];
const char *pathP;
const char *showP;
const char *slashP;
char *nameP;
char *foundP;
char *pP;
FILE *inP;
size_t dirLen;
size_t size;
size_t len;
int inComment;
int directive;
int angled;

    pathP = listP->sourcesP[index].pathP;
    showP = listP->sourcesP[index].showP;
    inP = fopen(pathP, "r");
    if( !inP )
    {
        return;
    }
    slashP = strrchr(pathP, '/');
    dirLen = ( slashP?(size_t)((slashP - pathP) + 1):0 );
    inComment = 0;
    directive = 0;
    while( fgets(line, sizeof(line), inP) )
    {
        len = strcspn(line, "\r\n");
        line[len] = '\0';
        for( pP = line; blank(*pP); pP++ )
        {
        }
        if( !directive && ((*pP != '#') || inComment) )
        {
            stripComments(line, &inComment);
            continue;
        }
        // A line that continues a directive is part of it.
        nameP = ( directive?NULL:includeName(pP, &angled) );
        directive = ( (len > 0) && (line[len - 1] == '\\') );
        if( !nameP )
        {
            continue;
        }
        if( *nameP == '/' )
        {
            foundP = treeStrdup(nameP);
            sourceAdd(listP, foundP, foundP, showP);
            continue;
        }
        size = dirLen + strlen(includeRootP) + strlen(nameP) + 2;
        foundP = treeAlloc(size);
        snprintf(foundP, size, "%.*s%s", (int)dirLen, pathP, nameP);
        if( angled || !sourceAdd(listP, foundP, foundP, showP) )
        {
            snprintf(foundP, size, "%s/%s", includeRootP, nameP);
            sourceAdd(listP, foundP, foundP, showP);
        }
    }
    fclose(inP);
}

// Stops c1 when its output, outPathP, is one of the am1 files or a file one
// of them includes, which writing the program would destroy.
// includeRootP is am1's include directory.
void
unitCheckOutput(const char *outPathP, const char *includeRootP)
{
SourceList list;
int i;

    memset(&list, 0, sizeof(list));
    list.outPathP = outPathP;
    // An output that does not exist yet is no file am1 reads.
    if( (gUnit.fileCount == 0) || (stat(outPathP, &list.out) != 0) )
    {
        return;
    }
    for( i = 0; i < gUnit.fileCount; i++ )
    {
        sourceAdd(&list, gUnit.pathsPP[i], gUnit.argsPP[i], NULL);
    }
    // The list grows as the includes are found, until no file adds one.
    for( i = 0; i < list.count; i++ )
    {
        sourceIncludes(&list, i, includeRootP);
    }
    free(list.sourcesP);
}

// Writes the unit as am1 reads it, an #include of each file, then the
// constants it named, then an #uninclude of each, which ends its #defines
// and keeps its labels.
void
unitWriteText(FILE *outP)
{
int i;

    fprintf(outP, "\n// the am1 file%s on the command line\n", (gUnit.fileCount > 1)?"s":"");
    for( i = 0; i < gUnit.fileCount; i++ )
    {
        fprintf(outP, "#include \"%s\"\n", gUnit.pathsPP[i]);
    }
    fprintf(outP, "    constants\n");
    for( i = 0; i < gUnit.fileCount; i++ )
    {
        fprintf(outP, "#uninclude \"%s\"\n", gUnit.pathsPP[i]);
    }
}

// Returns nonzero when a global label has the form of a name c1 gives
// its words.
// Notes:
// - c_ starts C's objects and functions, and __ the run-time's words.
// - S and a digit start static locals, F and a digit frames and jump labels.
static int
c1Form(const char *nameP)
{
    return ( ((nameP[0] == 'c') && (nameP[1] == '_'))
             || ((nameP[0] == '_') && (nameP[1] == '_'))
             || (((nameP[0] == 'S') || (nameP[0] == 'F')) && (nameP[1] >= '0') && (nameP[1] <= '9')) );
}

// Records a global label the .sym lists.
static void
addLabel(const char *nameP)
{
    if( gUnit.labelCount >= gUnit.labelCap )
    {
        gUnit.labelCap = (gUnit.labelCap * 2) + 64;
        gUnit.labelsPP = realloc(gUnit.labelsPP, (size_t)gUnit.labelCap * sizeof(const char *));
        if( !gUnit.labelsPP )
        {
            diagFatal("out of memory");
        }
    }
    gUnit.labelsPP[gUnit.labelCount] = treeStrdup(nameP);
    gUnit.labelCount++;
}

// Reads the unit's global labels from the .sym of its measure, which
// lists them and no local label, and refuses each of c1's forms.
// Returns nonzero when one is refused or the .sym cannot be read.
// Notes:
// - The .sym's line numbers name no file, so a refusal gives the line the
//   scan found the label on.
// - A label the scan did not see, made by a macro or an included file, is
//   refused by the files' names.
int
unitReadSymbols(const char *symPathP)
{
char line[512];
char name[256];
char flag;
unsigned addr;
FILE *inP;
SrcLoc none;
int lineNo;
int refused;
int n;
int i;

    inP = fopen(symPathP, "r");
    if( !inP )
    {
        fprintf(stderr, "c1: cannot read the symbols of %s\n", unitNames());
        return 1;
    }
    none.fileP = NULL;
    none.line = 0;
    refused = 0;
    lineNo = 0;
    while( fgets(line, sizeof(line), inP) )
    {
        // The first three lines are a header giving the format, its version
        // and the source.
        lineNo++;
        if( (lineNo <= 3) || (sscanf(line, "%o %c %255s %d", &addr, &flag, name, &n) != 4) || (flag == 'I') )
        {
            continue;
        }
        addLabel(name);
        if( !c1Form(name) )
        {
            continue;
        }
        refused = 1;
        for( i = 0; i < gUnit.defCount; i++ )
        {
            if( strcmp(gUnit.defsP[i].nameP, name) == 0 )
            {
                break;
            }
        }
        diagError((i < gUnit.defCount)?gUnit.defsP[i].loc:none,
                  "the label '%s' has the form of c1's own names (c_, __, S<n>, F<n>): rename it", name);
    }
    fclose(inP);
    return refused;
}

// Sets the unit's words, as am1 measured them alone in a bank with its
// constants.
void
unitSetWords(int words)
{
    gUnit.words = words;
}

// Returns the unit's words, 0 for a program with no am1 file.
int
unitWords(void)
{
    return ( (gUnit.fileCount > 0)?gUnit.words:0 );
}

// Returns the unit's label spelled by [nameP, nameP + len), or NULL when it
// has none of that name.
const char *
unitLabel(const char *nameP, size_t len)
{
int i;

    for( i = 0; i < gUnit.labelCount; i++ )
    {
        if( (strncmp(gUnit.labelsPP[i], nameP, len) == 0) && (gUnit.labelsPP[i][len] == '\0') )
        {
            return gUnit.labelsPP[i];
        }
    }
    return NULL;
}

// Returns the files' names without their directories, "a.am1" or "a.am1,
// b.am1", for messages and the map.
const char *
unitNames(void)
{
const char *slashP;
size_t size;
int i;

    if( gUnit.namesP )
    {
        return gUnit.namesP;
    }
    size = 1;
    for( i = 0; i < gUnit.fileCount; i++ )
    {
        size += strlen(gUnit.argsPP[i]) + 2;
    }
    gUnit.namesP = treeAlloc(size);
    for( i = 0; i < gUnit.fileCount; i++ )
    {
        slashP = strrchr(gUnit.argsPP[i], '/');
        if( i > 0 )
        {
            strcat(gUnit.namesP, ", ");
        }
        strcat(gUnit.namesP, slashP?(slashP + 1):gUnit.argsPP[i]);
    }
    return gUnit.namesP;
}

// Returns nonzero when one of fnP's __asm words names a label of the unit.
int
unitNamedBy(FuncInfo *fnP)
{
Insn *iP;
AsmUse *uP;

    for( iP = fnP->codeP; iP; iP = iP->nextP )
    {
        for( uP = ((iP->deleted || !iP->raw)?NULL:iP->usesP); uP; uP = uP->nextP )
        {
            if( uP->unit )
            {
                return 1;
            }
        }
    }
    return 0;
}

// Returns nonzero when fnP's code is written into the program.
static int
written(FuncInfo *fnP)
{
    return ( fnP->reachable && fnP->defP && !fnP->dropped );
}

// Returns nonzero when an __asm word of the program names a label of the
// unit.
int
unitNamed(void)
{
FuncInfo *fnP;
Placed *pP;
AsmUse *uP;

    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( written(fnP) && unitNamedBy(fnP) )
        {
            return 1;
        }
    }
    for( pP = placedList(); pP; pP = pP->nextP )
    {
        for( uP = pP->usesP; uP; uP = uP->nextP )
        {
            if( uP->unit )
            {
                return 1;
            }
        }
    }
    return 0;
}

// Warns at each break-level __asm block naming the unit when a block at
// main's level also names it, since both levels' calls share its routines'
// return words and temporaries.
// Notes:
// - The warning is by the unit, not the routine, since c1 cannot see
//   whether the unit's routines call each other.
// - A block is warned once, though several of its words name the unit.
void
unitCheckLevels(void)
{
FuncInfo *fnP;
Insn *iP;
AsmUse *uP;
SrcLoc last;

    if( gUnit.fileCount == 0 )
    {
        return;
    }
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( written(fnP) && !fnP->atBreak && unitNamedBy(fnP) )
        {
            break;
        }
    }
    if( !fnP )
    {
        return;
    }
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !written(fnP) || !fnP->atBreak )
        {
            continue;
        }
        last.fileP = NULL;
        last.line = 0;
        for( iP = fnP->codeP; iP; iP = iP->nextP )
        {
            for( uP = ((iP->deleted || !iP->raw)?NULL:iP->usesP); uP; uP = uP->nextP )
            {
                if( !uP->unit || ((uP->loc.fileP == last.fileP) && (uP->loc.line == last.line)) )
                {
                    continue;
                }
                last = uP->loc;
                diagWarning(uP->loc, "__asm in '%s' names the am1 file at the break level, and main's level names it too: their calls share its routines' words",
                            fnP->nameP);
            }
        }
    }
}

// Warns, by the files' names, when no __asm names a label of the unit,
// which is placed in bank all the same.
void
unitWarnUnnamed(int bank)
{
SrcLoc none;

    if( (gUnit.fileCount == 0) || unitNamed() )
    {
        return;
    }
    none.fileP = NULL;
    none.line = 0;
    diagWarning(none, "no __asm names a label of %s, which %s placed in bank %d all the same",
                unitNames(), (gUnit.fileCount > 1)?"are":"is", bank);
}
