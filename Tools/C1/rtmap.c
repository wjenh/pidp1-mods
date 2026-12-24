// rtmap.c - -map's run-time section.
// It lists each run-time package and each optional part of the library the
// program links, each C file of the library, and each package of the Usr
// tree's (-l), with the words am1 assembled for it and the first place in the
// program's own files that reached it.
// A library file's or Usr package's words are its functions' regions, not
// those inlined.
//
// It is read once the program is written, from its .am1 and from the
// listing (.lst) and origin map (.map) that a second assembly with am1 -l
// wrote.
// main.c runs that assembly.
// The .am1 is cut into regions.
// A package runs from its "// run-time: NAME" mark through the pasted
// file's lines, since genPasteRuntime copies the entire file.
// A function runs from its "// NAME" heading and entry label to the next
// blank line.
// The rest, c1's data and tables, is no region.
// A region owns the labels defined in it and reaches the regions whose
// labels it names.
// Only the lines the listing shows are read, so a block a package's #ifdef
// leaves out defines and names nothing.
// A source comment is "// printf.c:384:", or "// 385:" in the file named
// last.
// A function's lines under a source comment whose line is inside a library
// file's #ifdef __C1_FLOAT or __C1_LONG block belong to that optional part.
//
// The origin map ties each word to its file and line ("W addr - F line").
// A word of an included file is its #include line's, the listing's "File"
// headers telling where that was.
// Each address is counted once, by its last W line, so the section's words
// add up to the program's total.
// The constant pools ("P addr") carry no source line, so they are left out
// of the section and counted in bank 0's words.
// So are the words a table reserves there, which the origin map does not
// show.
// The listing's ". = .+N" lines give them.

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gen.h"
#include "tree.h"

#define ADDR_LIMIT 0200000         // 16 banks of 010000 words
#define BANK0_LIMIT 010000
#define LABEL_BUCKETS 4096
#define LINE_MAX_TEXT 4096
#define BREAK_SUFFIX ", the break level's copy"
#define SIGNAL_TABLE "c___c1_sigdisp"

// A region of the .am1, an optional part of the library, or a group, a C file
// of the library or a package of the Usr tree's (-l), whose functions'
// regions are its words.
enum
{
    RN_PACKAGE,
    RN_PART,
    RN_FUNC,
    RN_FILE,
    RN_LIB
};

// A library part's kind, the conditional that compiles it.
enum
{
    PART_FLOAT,
    PART_LONG,
    PART_KINDS
};

typedef struct RtNode
{
    int kind;                   // RN_
    const char *nameP;          // the package's file, the part's name, the
                                // function's C name
    FuncInfo *fnP;              // RN_FUNC
    int own;                    // RN_FUNC in one of the program's own files
    int group;                  // the RN_FILE or RN_LIB node of an RN_FUNC
                                // in the library or a package, else -1
    int bit;                    // its bit in reach, or -1, for RN_FUNC too
    unsigned long long reach;   // the packages, parts and groups it reaches
    long words;
} RtNode;

// A reference from one region to another, at the place in the program's
// own files that the source comments last named.
// fileIndex is 0 for none.
typedef struct RtEdge
{
    int from;
    int to;
    int fileIndex;
    int line;
    const char *baseP;          // the place's file, its base name
    const char *labelP;         // the label named
    const char *viaP;           // the library function inlined there, or NULL
} RtEdge;

typedef struct RtLabel
{
    const char *nameP;
    int node;
    struct RtLabel *nextP;
} RtLabel;

// A library file's optional parts, [kind][line] set for a line inside one.
typedef struct RtLibFile
{
    const char *baseP;
    int lineCount;
    unsigned char *inPartP[PART_KINDS];
    int partNode[PART_KINDS];   // its node, made when a word is found, or -1
    struct RtLibFile *nextP;
} RtLibFile;

// An included file and the .am1 line of its first #include.
typedef struct RtInclude
{
    const char *pathP;
    int line;
    struct RtInclude *nextP;
} RtInclude;

// One of the program's own files, by its base name.
typedef struct RtOwnFile
{
    const char *baseP;
    int fileIndex;
    struct RtOwnFile *nextP;
} RtOwnFile;

struct RtMap
{
    RtNode *nodesP;
    int nodeCount;
    int nodeCap;
    int bitCount;
    RtEdge *edgesP;
    int edgeCount;
    int edgeCap;
    RtLabel *labelsPP[LABEL_BUCKETS];
    RtLibFile *libsP;
    RtInclude *includesP;
    RtOwnFile *ownP;
    char **linesPP;             // the .am1's lines, [1] the first
    int lineCount;
    unsigned char *activeP;     // by line, set when the listing shows it
    int *lineNodeP;             // by line, its region, or -1
    int *linePartP;             // by line, its library part's node, or -1
    int *lineOwnFileP;          // by line, the program's file its region is at
    int *lineOwnLineP;
    const char **lineOwnBasePP;
    const char **lineViaPP;     // by line, the library function whose
                                // inlined code it is, or NULL
    unsigned char *reservedP;   // by address, set for a table's word in bank 0
    long totalWords;
    long bank0Words;
};

static const char *const gPartWords[PART_KINDS] = { "floating", "long" };
static const char *const gPartMacros[PART_KINDS] = { "__C1_FLOAT", "__C1_LONG" };

// Returns the text after the last '/' of pathP.
static const char *
baseName(const char *pathP)
{
const char *slashP;

    slashP = strrchr(pathP, '/');
    return ( slashP?(slashP + 1):pathP );
}

// Returns the label table's bucket for nameP.
static unsigned
labelHash(const char *nameP)
{
unsigned h;

    h = 0;
    while( *nameP )
    {
        h = ((h * 31u) + (unsigned char)*nameP);
        nameP++;
    }
    return ( h % LABEL_BUCKETS );
}

// Returns the region owning the label, or -1.
static int
labelNode(const RtMap *mP, const char *nameP)
{
RtLabel *lP;

    for( lP = mP->labelsPP[labelHash(nameP)]; lP; lP = lP->nextP )
    {
        if( strcmp(lP->nameP, nameP) == 0 )
        {
            return lP->node;
        }
    }
    return -1;
}

// Enters the label as defined in region node.
// A name defined twice, as bytes.am1's are in each bank, keeps its first.
static void
labelAdd(RtMap *mP, const char *nameP, int node)
{
RtLabel *lP;
unsigned h;

    if( labelNode(mP, nameP) >= 0 )
    {
        return;
    }
    h = labelHash(nameP);
    lP = treeAlloc(sizeof(RtLabel));
    lP->nameP = treeStrdup(nameP);
    lP->node = node;
    lP->nextP = mP->labelsPP[h];
    mP->labelsPP[h] = lP;
}

// Makes a new node and returns its index.
// All but a function get a bit in the reach sets while there are bits.
static int
nodeAdd(RtMap *mP, int kind, const char *nameP)
{
RtNode *nP;

    if( mP->nodeCount == mP->nodeCap )
    {
        mP->nodeCap = ( mP->nodeCap?(mP->nodeCap * 2):256 );
        mP->nodesP = realloc(mP->nodesP, ((size_t)mP->nodeCap * sizeof(RtNode)));
        if( !mP->nodesP )
        {
            diagFatal("out of memory");
        }
    }
    nP = &mP->nodesP[mP->nodeCount];
    memset(nP, 0, sizeof(RtNode));
    nP->kind = kind;
    nP->nameP = treeStrdup(nameP);
    nP->group = -1;
    nP->bit = -1;
    if( (kind != RN_FUNC) && (mP->bitCount < 64) )
    {
        nP->bit = mP->bitCount;
        mP->bitCount++;
    }
    mP->nodeCount++;
    return ( mP->nodeCount - 1 );
}

// Returns the package node named nameP, made on first sight.
// bytes.am1's copies in several banks are one package.
static int
packageNode(RtMap *mP, const char *nameP)
{
int i;

    for( i = 0; i < mP->nodeCount; i++ )
    {
        if( (mP->nodesP[i].kind == RN_PACKAGE) && (strcmp(mP->nodesP[i].nameP, nameP) == 0) )
        {
            return i;
        }
    }
    return nodeAdd(mP, RN_PACKAGE, nameP);
}

// Returns the node of the library's C file or the Usr package named nameP, by
// kind, RN_FILE or RN_LIB, made on first sight.
static int
groupNode(RtMap *mP, int kind, const char *nameP)
{
char nameText[256];
int i;

    snprintf(nameText, sizeof(nameText), "%s%s", ( (kind == RN_LIB)?"package ":"" ), nameP);
    for( i = 0; i < mP->nodeCount; i++ )
    {
        if( (mP->nodesP[i].kind == kind) && (strcmp(mP->nodesP[i].nameP, nameText) == 0) )
        {
            return i;
        }
    }
    return nodeAdd(mP, kind, nameText);
}

// Returns the function node of fnP, made on first sight, with its group's
// node when the library or a package defines it.
static int
funcNode(RtMap *mP, FuncInfo *fnP, int own)
{
const char *packageP;
int group;
int i;
int node;

    for( i = 0; i < mP->nodeCount; i++ )
    {
        if( mP->nodesP[i].fnP == fnP )
        {
            return i;
        }
    }
    packageP = ( fnP->defP?progPackageOf(fnP->fileIndex):NULL );
    group = -1;
    if( packageP )
    {
        group = groupNode(mP, RN_LIB, packageP);
    }
    else if( fnP->defP && fnP->defP->loc.fileP && progIsLibraryFile(fnP->fileIndex) )
    {
        group = groupNode(mP, RN_FILE, baseName(fnP->defP->loc.fileP));
    }
    node = nodeAdd(mP, RN_FUNC, fnP->nameP);
    mP->nodesP[node].fnP = fnP;
    mP->nodesP[node].own = own;
    mP->nodesP[node].group = group;
    return node;
}

// Adds a reference from region from to region to, made at .am1 line line.
static void
edgeAdd(RtMap *mP, int from, int to, int line, const char *labelP)
{
RtEdge *eP;

    if( mP->edgeCount == mP->edgeCap )
    {
        mP->edgeCap = ( mP->edgeCap?(mP->edgeCap * 2):1024 );
        mP->edgesP = realloc(mP->edgesP, ((size_t)mP->edgeCap * sizeof(RtEdge)));
        if( !mP->edgesP )
        {
            diagFatal("out of memory");
        }
    }
    eP = &mP->edgesP[mP->edgeCount];
    eP->from = from;
    eP->to = to;
    eP->fileIndex = mP->lineOwnFileP[line];
    eP->line = mP->lineOwnLineP[line];
    eP->baseP = mP->lineOwnBasePP[line];
    eP->labelP = labelP;
    eP->viaP = mP->lineViaPP[line];
    mP->edgeCount++;
}

// Returns the index of the program's own file whose base name is baseP, or
// 0.
static int
ownFile(const RtMap *mP, const char *baseP)
{
RtOwnFile *oP;

    for( oP = mP->ownP; oP; oP = oP->nextP )
    {
        if( strcmp(oP->baseP, baseP) == 0 )
        {
            return oP->fileIndex;
        }
    }
    return 0;
}

// Collects the program's own files, named as the source comments name them,
// from the functions they define.
static void
readOwnFiles(RtMap *mP)
{
FuncInfo *fnP;
RtOwnFile *oP;
const char *baseP;

    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !fnP->defP || !fnP->defP->loc.fileP || progIsLibraryFile(fnP->fileIndex) )
        {
            continue;
        }
        baseP = baseName(fnP->defP->loc.fileP);
        if( ownFile(mP, baseP) )
        {
            continue;
        }
        oP = treeAlloc(sizeof(RtOwnFile));
        oP->baseP = treeStrdup(baseP);
        oP->fileIndex = fnP->fileIndex;
        oP->nextP = mP->ownP;
        mP->ownP = oP;
    }
}

// Returns the library file whose base name is baseP, or NULL.
static RtLibFile *
libFile(const RtMap *mP, const char *baseP)
{
RtLibFile *lP;

    for( lP = mP->libsP; lP; lP = lP->nextP )
    {
        if( strcmp(lP->baseP, baseP) == 0 )
        {
            return lP;
        }
    }
    return NULL;
}

// Reads one library file's #ifdef __C1_FLOAT and __C1_LONG blocks, and the
// #else of an #ifndef of either, following nested conditionals.
// Returns NULL when the file has no such block or cannot be read.
static RtLibFile *
readLibFile(const char *pathP)
{
// Each open conditional's part its current branch is in, or -1.
int stack[64];
int negated[64];
char line[LINE_MAX_TEXT];
char word[64];
RtLibFile *lP;
FILE *fP;
const char *pP;
int depth;
int lineNo;
int cap;
int any;
int k;
int d;

    fP = fopen(pathP, "r");
    if( !fP )
    {
        return NULL;
    }
    lP = treeAlloc(sizeof(RtLibFile));
    lP->baseP = treeStrdup(baseName(pathP));
    cap = 4096;
    for( k = 0; k < PART_KINDS; k++ )
    {
        lP->inPartP[k] = treeAlloc((size_t)cap);
        lP->partNode[k] = -1;
    }
    depth = 0;
    lineNo = 0;
    any = 0;
    while( fgets(line, sizeof(line), fP) )
    {
        lineNo++;
        if( lineNo >= cap )
        {
            for( k = 0; k < PART_KINDS; k++ )
            {
                lP->inPartP[k] = realloc(lP->inPartP[k], (size_t)(cap * 2));
                if( !lP->inPartP[k] )
                {
                    diagFatal("out of memory");
                }
                memset((lP->inPartP[k] + cap), 0, (size_t)cap);
            }
            cap = (cap * 2);
        }
        pP = line;
        while( (*pP == ' ') || (*pP == '\t') )
        {
            pP++;
        }
        if( *pP == '#' )
        {
            pP++;
            while( (*pP == ' ') || (*pP == '\t') )
            {
                pP++;
            }
            if( (strncmp(pP, "ifdef", 5) == 0) || (strncmp(pP, "ifndef", 6) == 0) || (strncmp(pP, "if", 2) == 0) )
            {
                if( depth < 64 )
                {
                    stack[depth] = -1;
                    negated[depth] = 0;
                    word[0] = '\0';
                    if( (strncmp(pP, "ifdef", 5) == 0) || (strncmp(pP, "ifndef", 6) == 0) )
                    {
                        negated[depth] = ( pP[2] == 'n' );
                        sscanf((pP + (negated[depth]?6:5)), "%63s", word);
                        for( k = 0; k < PART_KINDS; k++ )
                        {
                            if( strcmp(word, gPartMacros[k]) == 0 )
                            {
                                // The part, or -2 - k for an #ifndef
                                // until its #else.
                                stack[depth] = ( negated[depth]?(-2 - k):k );
                            }
                        }
                    }
                }
                depth++;
            }
            else if( (strncmp(pP, "else", 4) == 0) || (strncmp(pP, "elif", 4) == 0) )
            {
                if( (depth > 0) && (depth <= 64) )
                {
                    d = stack[depth - 1];
                    if( d >= 0 )
                    {
                        stack[depth - 1] = -1;
                    }
                    else if( (d <= -2) && (pP[2] == 's') )
                    {
                        stack[depth - 1] = (-2 - d);
                    }
                    else
                    {
                        stack[depth - 1] = -1;
                    }
                }
            }
            else if( strncmp(pP, "endif", 5) == 0 )
            {
                if( depth > 0 )
                {
                    depth--;
                }
            }
            continue;
        }
        for( d = 0; (d < depth) && (d < 64); d++ )
        {
            if( stack[d] >= 0 )
            {
                lP->inPartP[stack[d]][lineNo] = 1;
                any = 1;
            }
        }
    }
    fclose(fP);
    lP->lineCount = lineNo;
    return ( any?lP:NULL );
}

// Reads every library file's optional parts.
static void
readLibrary(RtMap *mP, const char *libDirP)
{
char pathText[4096];
struct dirent *eP;
RtLibFile *lP;
DIR *dirP;
size_t len;

    dirP = opendir(libDirP);
    if( !dirP )
    {
        return;
    }
    while( (eP = readdir(dirP)) )
    {
        len = strlen(eP->d_name);
        if( (len < 3) || (strcmp(eP->d_name + len - 2, ".c") != 0) )
        {
            continue;
        }
        snprintf(pathText, sizeof(pathText), "%s/%s", libDirP, eP->d_name);
        lP = readLibFile(pathText);
        if( lP )
        {
            lP->nextP = mP->libsP;
            mP->libsP = lP;
        }
    }
    closedir(dirP);
}

// Returns the lines in a run-time file, as genPasteRuntime copies it, or -1
// when it cannot be read.
static int
runtimeLines(const char *dirP, const char *fileP)
{
char pathText[4096];
char line[1024];
FILE *fP;
int count;
size_t len;

    snprintf(pathText, sizeof(pathText), "%s/%s", dirP, fileP);
    fP = fopen(pathText, "r");
    if( !fP )
    {
        return -1;
    }
    count = 0;
    while( fgets(line, sizeof(line), fP) )
    {
        // A line longer than the buffer is read in pieces and still counts
        // as one line.
        len = strlen(line);
        if( (len > 0) && (line[len - 1] == '\n') )
        {
            count++;
        }
        else if( feof(fP) )
        {
            count++;
        }
    }
    fclose(fP);
    return count;
}

// Reads the .am1's lines.
// Returns nonzero when the .am1 cannot be read.
static int
readAm1(RtMap *mP, const char *am1P)
{
char line[LINE_MAX_TEXT];
FILE *fP;
int cap;
size_t len;

    fP = fopen(am1P, "r");
    if( !fP )
    {
        return 1;
    }
    cap = 4096;
    mP->linesPP = malloc((size_t)cap * sizeof(char *));
    mP->lineCount = 0;
    while( mP->linesPP && fgets(line, sizeof(line), fP) )
    {
        if( (mP->lineCount + 2) >= cap )
        {
            cap = (cap * 2);
            mP->linesPP = realloc(mP->linesPP, ((size_t)cap * sizeof(char *)));
            if( !mP->linesPP )
            {
                break;
            }
        }
        len = strlen(line);
        while( (len > 0) && ((line[len - 1] == '\n') || (line[len - 1] == '\r')) )
        {
            line[--len] = '\0';
        }
        mP->lineCount++;
        mP->linesPP[mP->lineCount] = treeStrdup(line);
    }
    fclose(fP);
    if( !mP->linesPP )
    {
        diagFatal("out of memory");
    }
    mP->linesPP[0] = treeStrdup("");
    mP->activeP = treeAlloc((size_t)(mP->lineCount + 1));
    mP->lineNodeP = treeAlloc((size_t)(mP->lineCount + 1) * sizeof(int));
    mP->linePartP = treeAlloc((size_t)(mP->lineCount + 1) * sizeof(int));
    mP->lineOwnFileP = treeAlloc((size_t)(mP->lineCount + 1) * sizeof(int));
    mP->lineOwnLineP = treeAlloc((size_t)(mP->lineCount + 1) * sizeof(int));
    mP->lineOwnBasePP = treeAlloc((size_t)(mP->lineCount + 1) * sizeof(char *));
    mP->lineViaPP = treeAlloc((size_t)(mP->lineCount + 1) * sizeof(char *));
    return 0;
}

// Returns the include point of pathP, or 0.
static int
includeLine(const RtMap *mP, const char *pathP)
{
RtInclude *iP;

    for( iP = mP->includesP; iP; iP = iP->nextP )
    {
        if( strcmp(iP->pathP, pathP) == 0 )
        {
            return iP->line;
        }
    }
    return 0;
}

// Marks a table's words, from a listing line's text after its "N:".
// am1 lists "table N" as "AAAAAA 000000     . = .+N", N octal, and the
// origin map has no line for these words, so the count of bank 0, or the
// home bank, takes them here.
static void
readReserved(RtMap *mP, const char *pP)
{
long addr;
long words;
long i;

    addr = strtol(pP, (char **)&pP, 8);
    (void)strtol(pP, (char **)&pP, 8);
    while( *pP == ' ' )
    {
        pP++;
    }
    if( strncmp(pP, ". = .+", 6) != 0 )
    {
        return;
    }
    words = strtol(pP + 6, NULL, 8);
    if( (addr >> 12) != gHomeBank )
    {
        return;
    }
    addr &= (BANK0_LIMIT - 1);
    for( i = addr; (i >= 0) && (i < (addr + words)) && (i < BANK0_LIMIT); i++ )
    {
        mP->reservedP[i] = 1;
    }
}

// Reads from the listing which .am1 lines am1 assembled, each included
// file's first #include line, and the words each table reserves in bank 0.
// Returns nonzero when the listing cannot be read.
static int
readListing(RtMap *mP, const char *lstP, const char *mainP)
{
char line[LINE_MAX_TEXT];
char nameText[LINE_MAX_TEXT];
char currentText[LINE_MAX_TEXT];
RtInclude *iP;
FILE *fP;
const char *pP;
int inMain;
int lastMain;
int point;
int n;
size_t len;

    fP = fopen(lstP, "r");
    if( !fP )
    {
        return 1;
    }
    inMain = 1;
    lastMain = 0;
    strcpy(currentText, mainP);
    mP->reservedP = treeAlloc(BANK0_LIMIT);
    while( fgets(line, sizeof(line), fP) )
    {
        len = strlen(line);
        while( (len > 0) && ((line[len - 1] == '\n') || (line[len - 1] == '\r')) )
        {
            line[--len] = '\0';
        }
        if( strncmp(line, "File ", 5) == 0 )
        {
            snprintf(nameText, sizeof(nameText), "%s", (line + 5));
            if( strcmp(nameText, mainP) == 0 )
            {
                inMain = 1;
            }
            else
            {
                // An include inside an include is placed at the outer
                // include's line.
                point = ( inMain?lastMain:includeLine(mP, currentText) );
                if( !includeLine(mP, nameText) && (point > 0) )
                {
                    iP = treeAlloc(sizeof(RtInclude));
                    iP->pathP = treeStrdup(nameText);
                    iP->line = point;
                    iP->nextP = mP->includesP;
                    mP->includesP = iP;
                }
                inMain = 0;
            }
            strcpy(currentText, nameText);
            continue;
        }
        pP = line;
        while( *pP == ' ' )
        {
            pP++;
        }
        if( (*pP < '0') || (*pP > '9') )
        {
            continue;
        }
        n = (int)strtol(pP, (char **)&pP, 10);
        if( *pP == ':' )
        {
            // An included file's tables are also bank 0's words.
            readReserved(mP, pP + 1);
        }
        if( (*pP != ':') || !inMain || (n <= 0) || (n > mP->lineCount) )
        {
            continue;
        }
        // am1 lists a line only when its conditionals take it.
        mP->activeP[n] = 1;
        lastMain = n;
    }
    fclose(fP);
    return 0;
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

// Copies to nameText the label a line defines at its start, "NAME," or
// "NAME=".
// Returns 0 when the line defines none, else 1.
static int
lineLabel(const char *lineP, char *nameText, size_t size)
{
size_t n;

    if( !nameStart((unsigned char)lineP[0]) )
    {
        return 0;
    }
    n = 0;
    while( nameChar((unsigned char)lineP[n]) )
    {
        n++;
    }
    if( ((lineP[n] != ',') && (lineP[n] != '=')) || (n >= size) )
    {
        return 0;
    }
    memcpy(nameText, lineP, n);
    nameText[n] = '\0';
    return 1;
}

// Reads a source comment, "// FILE:LINE: text" or "// LINE: text", into
// *lineNoP and fileText, the file's base name, "" for the file named last.
// Returns 0 when the line is no such comment.
static int
sourceComment(const char *lineP, char *fileText, size_t size, int *lineNoP)
{
const char *pP;
const char *colonP;
size_t n;

    if( strncmp(lineP, "// ", 3) != 0 )
    {
        return 0;
    }
    pP = (lineP + 3);
    fileText[0] = '\0';
    if( (*pP < '0') || (*pP > '9') )
    {
        colonP = strchr(pP, ':');
        if( !colonP || (colonP == pP) )
        {
            return 0;
        }
        n = (size_t)(colonP - pP);
        if( (n >= size) || memchr(pP, ' ', n) )
        {
            return 0;
        }
        memcpy(fileText, pP, n);
        fileText[n] = '\0';
        pP = (colonP + 1);
        if( (*pP < '0') || (*pP > '9') )
        {
            return 0;
        }
    }
    *lineNoP = (int)strtol(pP, (char **)&pP, 10);
    return ( (pP[0] == ':') && (pP[1] == ' ') );
}

// Returns a function's name as -map's run-time section gives it.
// The printf family's entries that a split call names, __pf_con, __pf_int
// and the rest, are shown as the call the program wrote.
static const char *
shownName(const char *nameP)
{
    return ( (strncmp(nameP, "__pf_", 5) == 0)?"the printf family":nameP );
}

// Returns the name of the last function defined in the file baseP at or
// before line lineNo, a library's when library is set, else the program's.
// Returns NULL when there is none.
static const char *
functionAt(const char *baseP, int lineNo, int library)
{
FuncInfo *fnP;
FuncInfo *bestP;

    bestP = NULL;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !fnP->defP || !fnP->defP->loc.fileP || (fnP->defP->loc.line > lineNo)
            || ((progIsLibraryFile(fnP->fileIndex) != 0) != (library != 0)) || (strcmp(baseName(fnP->defP->loc.fileP), baseP) != 0) )
        {
            continue;
        }
        if( !bestP || (fnP->defP->loc.line > bestP->defP->loc.line) )
        {
            bestP = fnP;
        }
    }
    return ( bestP?shownName(bestP->nameP):NULL );
}

// Returns the node of the function whose heading is at line k, or -1.
// A heading is "// NAME" after a blank line, with the entry label next.
static int
headingAt(RtMap *mP, int k)
{
char nameText[256];
const char *lineP;
FuncInfo *fnP;
size_t n;

    lineP = mP->linesPP[k];
    if( (k < 2) || (k >= mP->lineCount) || (mP->linesPP[k - 1][0] != '\0') || (strncmp(lineP, "// ", 3) != 0) )
    {
        return -1;
    }
    lineP += 3;
    n = 0;
    while( nameChar((unsigned char)lineP[n]) )
    {
        n++;
    }
    if( (n == 0) || (lineP[n] != '\0') )
    {
        return -1;
    }
    if( !lineLabel(mP->linesPP[k + 1], nameText, sizeof(nameText)) )
    {
        return -1;
    }
    fnP = progFuncByLabel(nameText);
    if( !fnP || (strncmp(fnP->nameP, lineP, n) != 0) || (fnP->nameP[n] != '\0') )
    {
        return -1;
    }
    return funcNode(mP, fnP, ( fnP->defP && !progIsLibraryFile(fnP->fileIndex) ));
}

// Returns the part node of a library file's line, or -1.
static int
partOf(RtMap *mP, const char *baseP, int lineNo)
{
char nameText[256];
RtLibFile *lP;
int k;

    lP = libFile(mP, baseP);
    if( !lP || (lineNo <= 0) || (lineNo > lP->lineCount) )
    {
        return -1;
    }
    for( k = 0; k < PART_KINDS; k++ )
    {
        if( lP->inPartP[k][lineNo] )
        {
            if( lP->partNode[k] < 0 )
            {
                snprintf(nameText, sizeof(nameText), "%s %s", lP->baseP, gPartWords[k]);
                lP->partNode[k] = nodeAdd(mP, RN_PART, nameText);
            }
            return lP->partNode[k];
        }
    }
    return -1;
}

// Cuts the .am1 into regions, giving each line its region, its part and its
// place in the program's own files, and enters each region's labels.
// Returns nonzero when a pasted run-time file cannot be read.
static int
readRegions(RtMap *mP, const char *runtimeDirP)
{
char nameText[LINE_MAX_TEXT];
char fileText[256];
const char *lineP;
const char *curBaseP;
const char *ownBaseP;
RtNode *nP;
int region;
int regionEnd;
int ownIndex;
int ownLine;
int lineNo;
int isBreak;
int lines;
int count;
int node;
int k;
size_t len;

    region = -1;
    regionEnd = 0;
    curBaseP = NULL;
    ownIndex = 0;
    ownLine = 0;
    ownBaseP = NULL;
    for( k = 1; k <= mP->lineCount; k++ )
    {
        lineP = mP->linesPP[k];
        if( (region >= 0) && (regionEnd > 0) && (k > regionEnd) )
        {
            region = -1;
            regionEnd = 0;
        }
        if( strncmp(lineP, "// run-time: ", 13) == 0 )
        {
            snprintf(nameText, sizeof(nameText), "%s", (lineP + 13));
            len = strlen(nameText);
            isBreak = ( (len > strlen(BREAK_SUFFIX)) && (strcmp(nameText + len - strlen(BREAK_SUFFIX), BREAK_SUFFIX) == 0) );
            count = 0;
            if( isBreak )
            {
                nameText[len - strlen(BREAK_SUFFIX)] = '\0';
                // genPasteBreakCopy writes a #define and an #undef around
                // the copy.
                if( (k < mP->lineCount) && (strncmp(mP->linesPP[k + 1], "#define C1_BRKCOPY", 18) == 0) )
                {
                    count = 2;
                }
            }
            lines = runtimeLines(runtimeDirP, nameText);
            if( lines < 0 )
            {
                fprintf(stderr, "c1: cannot read the run-time file %s/%s\n", runtimeDirP, nameText);
                return 1;
            }
            count += lines;
            if( isBreak )
            {
                strcat(nameText, BREAK_SUFFIX);
            }
            region = packageNode(mP, nameText);
            regionEnd = (k + count);
            ownIndex = 0;
            ownLine = 0;
            ownBaseP = NULL;
        }
        else if( (regionEnd == 0) && (lineP[0] == '\0') )
        {
            region = -1;
        }
        else if( (regionEnd == 0) && ((node = headingAt(mP, k)) >= 0) )
        {
            region = node;
            curBaseP = NULL;
            nP = &mP->nodesP[node];
            ownIndex = 0;
            ownLine = 0;
            ownBaseP = NULL;
            if( nP->own )
            {
                ownIndex = nP->fnP->fileIndex;
                ownLine = nP->fnP->defP->loc.line;
                ownBaseP = treeStrdup(baseName(nP->fnP->defP->loc.fileP));
            }
        }
        mP->lineNodeP[k] = region;
        mP->linePartP[k] = -1;
        mP->lineViaPP[k] = NULL;
        if( (region >= 0) && (mP->nodesP[region].kind == RN_FUNC) && sourceComment(lineP, fileText, sizeof(fileText), &lineNo) )
        {
            if( fileText[0] )
            {
                curBaseP = treeStrdup(fileText);
            }
            if( curBaseP && ownFile(mP, curBaseP) )
            {
                ownIndex = ownFile(mP, curBaseP);
                ownLine = lineNo;
                ownBaseP = curBaseP;
            }
            else if( curBaseP && mP->nodesP[region].own )
            {
                // The line is a library function's body inlined in one of
                // the program's own functions.
                mP->lineViaPP[k] = functionAt(curBaseP, lineNo, 1);
            }
            // A package's file is never the library's, whatever its name.
            node = mP->nodesP[region].group;
            if( curBaseP && ((node < 0) || (mP->nodesP[node].kind != RN_LIB)) )
            {
                // The line's part holds until the next source comment.
                mP->linePartP[k] = partOf(mP, curBaseP, lineNo);
            }
        }
        else if( (k > 1) && (region >= 0) && (region == mP->lineNodeP[k - 1]) )
        {
            mP->linePartP[k] = mP->linePartP[k - 1];
            mP->lineViaPP[k] = mP->lineViaPP[k - 1];
        }
        mP->lineOwnFileP[k] = ownIndex;
        mP->lineOwnLineP[k] = ownLine;
        mP->lineOwnBasePP[k] = ownBaseP;
        if( (region >= 0) && mP->activeP[k] && lineLabel(lineP, nameText, sizeof(nameText)) )
        {
            labelAdd(mP, nameText, region);
        }
    }
    return 0;
}

// Returns nonzero when node is the run-time package named nameP, or the break
// level's copy of it.
static int
isPackage(const RtMap *mP, int node, const char *nameP)
{
    return ( (mP->nodesP[node].kind == RN_PACKAGE) && (strncmp(mP->nodesP[node].nameP, nameP, strlen(nameP)) == 0) );
}

// Gives signal.am1 the library's table of handlers as a label.
// signal stores there and names nothing in signal.am1, which c1 links for
// the table's sake, and the table, being data, is in no region.
static void
readSignalTable(RtMap *mP)
{
int i;

    for( i = 0; i < mP->nodeCount; i++ )
    {
        if( isPackage(mP, i, "signal.am1") )
        {
            labelAdd(mP, SIGNAL_TABLE, i);
            return;
        }
    }
}

// Enters the references, each name a region's assembled lines use that
// another region, or a library part's lines, owns.
static void
readReferences(RtMap *mP)
{
char nameText[LINE_MAX_TEXT];
const char *lineP;
const char *endP;
int region;
int part;
int target;
int k;
size_t n;

    for( k = 1; k <= mP->lineCount; k++ )
    {
        region = mP->lineNodeP[k];
        lineP = mP->linesPP[k];
        if( (region < 0) || !mP->activeP[k] || (lineP[0] == '#') )
        {
            continue;
        }
        part = mP->linePartP[k];
        if( (part >= 0) && (strncmp(lineP, "//", 2) != 0) )
        {
            edgeAdd(mP, region, part, k, NULL);
        }
        // Scan past a label defined at the line's start, up to a comment.
        if( lineLabel(lineP, nameText, sizeof(nameText)) )
        {
            lineP += (strlen(nameText) + 1);
        }
        endP = strstr(lineP, "//");
        if( !endP )
        {
            endP = (lineP + strlen(lineP));
        }
        while( lineP < endP )
        {
            if( !nameStart((unsigned char)*lineP) )
            {
                // A number is no name, nor is a letter after its digits,
                // as in "1s".
                if( nameChar((unsigned char)*lineP) )
                {
                    while( (lineP < endP) && nameChar((unsigned char)*lineP) )
                    {
                        lineP++;
                    }
                }
                else
                {
                    lineP++;
                }
                continue;
            }
            n = 0;
            while( ((lineP + n) < endP) && nameChar((unsigned char)lineP[n]) )
            {
                n++;
            }
            if( n < sizeof(nameText) )
            {
                memcpy(nameText, lineP, n);
                nameText[n] = '\0';
                target = labelNode(mP, nameText);
                if( (target >= 0) && (target != region) )
                {
                    edgeAdd(mP, region, target, k, treeStrdup(nameText));
                }
            }
            lineP += n;
        }
    }
}

// Returns nonzero when the reference is no reason for what it names, since
// the package making it names the other only when something else links it.
// These are all that crt0.am1 and fault.am1 name, to start the program and
// to end it, and a package's names in signal.am1.
// crt0.am1 also calls main and holds exit, so without this a call of exit
// would seem to need all that the program does.
static int
namesLinked(const RtMap *mP, const RtEdge *eP)
{
    if( isPackage(mP, eP->from, "crt0.am1") || isPackage(mP, eP->from, "fault.am1") )
    {
        return 1;
    }
    return ( (mP->nodesP[eP->from].kind == RN_PACKAGE) && isPackage(mP, eP->to, "signal.am1") );
}

// Computes each node's reach, the packages and parts it needs, and theirs.
static void
readReach(RtMap *mP)
{
RtEdge *eP;
RtNode *toP;
unsigned long long add;
int changed;
int group;
int i;

    // A function reaches its group.
    for( i = 0; i < mP->nodeCount; i++ )
    {
        group = mP->nodesP[i].group;
        if( (group >= 0) && (mP->nodesP[group].bit >= 0) )
        {
            mP->nodesP[i].reach |= (1ULL << mP->nodesP[group].bit);
        }
    }
    do
    {
        changed = 0;
        for( i = 0; i < mP->edgeCount; i++ )
        {
            eP = &mP->edgesP[i];
            if( namesLinked(mP, eP) )
            {
                continue;
            }
            toP = &mP->nodesP[eP->to];
            add = toP->reach;
            if( toP->bit >= 0 )
            {
                add |= (1ULL << toP->bit);
            }
            if( (mP->nodesP[eP->from].reach | add) != mP->nodesP[eP->from].reach )
            {
                mP->nodesP[eP->from].reach |= add;
                changed = 1;
            }
        }
    } while( changed );
}

// Counts the origin map's words, each address by its last W line, for that
// line's part, package or group, else the program's own, and bank 0's W and P
// words, or the home bank's.
// Returns nonzero when the map cannot be read.
static int
readWords(RtMap *mP, const char *mapP)
{
char line[LINE_MAX_TEXT];
char pathText[LINE_MAX_TEXT];
char addrText[64];
const char **filesPP;
int *ownerP;
unsigned char *bank0P;
FILE *fP;
long addr;
int fileCap;
int file;
int lineNo;
int owner;
int i;

    fP = fopen(mapP, "r");
    if( !fP )
    {
        return 1;
    }
    fileCap = 64;
    filesPP = treeAlloc((size_t)fileCap * sizeof(char *));
    // An owner of -2 is an address with no W line, -1 the program's own
    // words.
    ownerP = malloc(ADDR_LIMIT * sizeof(int));
    bank0P = treeAlloc(BANK0_LIMIT);
    if( !ownerP )
    {
        diagFatal("out of memory");
    }
    for( i = 0; i < ADDR_LIMIT; i++ )
    {
        ownerP[i] = -2;
    }
    while( fgets(line, sizeof(line), fP) )
    {
        if( (line[0] == 'F') && (line[1] == ' ') && (sscanf(line + 2, "%d %4095[^\n]", &file, pathText) == 2) )
        {
            if( (file >= 0) && (file < fileCap) )
            {
                filesPP[file] = treeStrdup(pathText);
            }
            continue;
        }
        if( (line[0] == 'P') && (line[1] == ' ') && (sscanf(line + 2, "%63s", addrText) == 1) )
        {
            addr = strtol(addrText, NULL, 8);
            if( (addr >= 0) && ((addr >> 12) == gHomeBank) )
            {
                bank0P[addr & (BANK0_LIMIT - 1)] = 1;
            }
            continue;
        }
        if( (line[0] != 'W') || (line[1] != ' ')
            || (sscanf(line + 2, "%63s %*s %d %d", addrText, &file, &lineNo) != 3) )
        {
            continue;
        }
        addr = strtol(addrText, NULL, 8);
        if( (addr < 0) || (addr >= ADDR_LIMIT) )
        {
            continue;
        }
        if( (addr >> 12) == gHomeBank )
        {
            bank0P[addr & (BANK0_LIMIT - 1)] = 1;
        }
        // A word of an included file is its #include line's.
        if( (file > 0) && (file < fileCap) && filesPP[file] )
        {
            lineNo = includeLine(mP, filesPP[file]);
        }
        owner = -1;
        if( (lineNo > 0) && (lineNo <= mP->lineCount) )
        {
            if( mP->linePartP[lineNo] >= 0 )
            {
                owner = mP->linePartP[lineNo];
            }
            else if( (mP->lineNodeP[lineNo] >= 0) && (mP->nodesP[mP->lineNodeP[lineNo]].kind == RN_PACKAGE) )
            {
                owner = mP->lineNodeP[lineNo];
            }
            else if( (mP->lineNodeP[lineNo] >= 0) && (mP->nodesP[mP->lineNodeP[lineNo]].group >= 0) )
            {
                owner = mP->nodesP[mP->lineNodeP[lineNo]].group;
            }
        }
        ownerP[addr] = owner;
    }
    fclose(fP);
    mP->totalWords = 0;
    for( i = 0; i < ADDR_LIMIT; i++ )
    {
        if( ownerP[i] == -2 )
        {
            continue;
        }
        mP->totalWords++;
        if( ownerP[i] >= 0 )
        {
            mP->nodesP[ownerP[i]].words++;
        }
    }
    mP->bank0Words = 0;
    for( i = 0; i < BANK0_LIMIT; i++ )
    {
        mP->bank0Words += ( bank0P[i] | mP->reservedP[i] );
    }
    free(ownerP);
    return 0;
}

// Reads -map's run-time section from the program's .am1, the .lst and .map
// am1 -l wrote for it, runtimeDirP's run-time files and libDirP's library.
// Returns NULL when a file cannot be read.
RtMap *
rtmapRead(const char *am1P, const char *lstP, const char *mapP, const char *runtimeDirP, const char *libDirP)
{
RtMap *mP;

    mP = treeAlloc(sizeof(RtMap));
    if( readAm1(mP, am1P) || readListing(mP, lstP, baseName(am1P)) )
    {
        return NULL;
    }
    readOwnFiles(mP);
    readLibrary(mP, libDirP);
    if( readRegions(mP, runtimeDirP) )
    {
        return NULL;
    }
    readSignalTable(mP);
    readReferences(mP);
    readReach(mP);
    if( readWords(mP, mapP) )
    {
        return NULL;
    }
    return mP;
}

// Returns bank 0's words, or the home bank's, what am1 placed there, the constant pool's
// included, and what its tables reserve.
int
rtmapBank0Words(const RtMap *mP)
{
    return (int)mP->bank0Words;
}

// Returns nonzero when place a is before place b in the program's own
// files, compared by file, then line.
static int
placeBefore(const RtEdge *aP, const RtEdge *bP)
{
    if( aP->fileIndex != bP->fileIndex )
    {
        return ( aP->fileIndex < bP->fileIndex );
    }
    return ( aP->line < bP->line );
}

// Returns nonzero when the .am1 has the line "#define NAME", NAME a complete
// word.
static int
amDefines(const RtMap *mP, const char *nameP)
{
size_t len;
const char *tP;
int i;

    len = strlen(nameP);
    for( i = 1; i <= mP->lineCount; i++ )
    {
        tP = mP->linesPP[i];
        if( (strncmp(tP, "#define ", 8) == 0) && (strncmp(tP + 8, nameP, len) == 0)
            && ((tP[8 + len] == '\0') || (tP[8 + len] == '\n') || (tP[8 + len] == ' ')) )
        {
            return 1;
        }
    }
    return 0;
}

// Returns the parts of display.am1 the program links, or NULL for none.
// genWriteDeviceHeader's C1_ defines name them, so a program drawing on the
// Type 30 with the Type 33 is not told of the 340.
static const char *
displayFeature(const RtMap *mP)
{
static char text[128];
const char *partsP[3];
int n;
int i;

    n = 0;
    if( amDefines(mP, "C1_PENAP") )
    {
        partsP[n++] = "the pen's aperture";
    }
    if( amDefines(mP, "C1_T340") )
    {
        partsP[n++] = "the Type 340";
    }
    if( amDefines(mP, "C1_T33TAB") )
    {
        partsP[n++] = "the Type 33 and its glyphs";
    }
    else if( amDefines(mP, "C1_T33") )
    {
        partsP[n++] = "the Type 33";
    }
    if( n == 0 )
    {
        return NULL;
    }
    text[0] = '\0';
    for( i = 0; i < n; i++ )
    {
        if( i > 0 )
        {
            strcat(text, ( (i == (n - 1))?" and ":", " ));
        }
        strcat(text, partsP[i]);
    }
    return text;
}

// Returns what a package or part is for, by its name, or NULL.
// direct is set when the place names it, not another region, and narrow when
// it names long.am1's unsigned __lu, float.am1's float __ff and __frnd, or
// the table signal stores a handler in.
static const char *
feature(const char *nameP, int direct, int narrow)
{
static const struct
{
    const char *fileP;
    const char *featureP;
} features[] =
{
    { "console.am1", "the console" },
    { "dcs.am1", "DCS2" },
    { "devio.am1", "a device" },
    { "fault.am1", "a run-time check" },
    { "setjmp.am1", "setjmp" },
    { "sbs.am1", "#pragma interrupt" },
    { "bytes.am1", "a char through a pointer" },
    { "block.am1", "a block copied or cleared" },
    { NULL, NULL }
};
size_t len;
int i;

    if( strncmp(nameP, "long.am1", 8) == 0 )
    {
        return ( (direct && narrow)?"unsigned long":"long" );
    }
    if( strncmp(nameP, "float.am1", 9) == 0 )
    {
        if( !direct )
        {
            return "floating point";
        }
        return ( narrow?"float":"double" );
    }
    if( strncmp(nameP, "signal.am1", 10) == 0 )
    {
        return ( narrow?"signal":"raise" );
    }
    // setjmp and a signal handler use the stack without any recursion.
    if( strncmp(nameP, "stack.am1", 9) == 0 )
    {
        return ( direct?"recursion":"the recursion stack" );
    }
    len = strlen(nameP);
    if( (len > 9) && (strcmp(nameP + len - 9, " floating") == 0) )
    {
        return "a floating type";
    }
    if( (len > 5) && (strcmp(nameP + len - 5, " long") == 0) )
    {
        return "a long";
    }
    for( i = 0; features[i].fileP; i++ )
    {
        if( strncmp(nameP, features[i].fileP, strlen(features[i].fileP)) == 0 )
        {
            return features[i].featureP;
        }
    }
    return NULL;
}

// Writes the first place in the program's own files whose code names node
// p, or a region reaching it.
// Without one, it writes the first region that does, by its .am1 place.
static void
writeReason(FILE *outP, const RtMap *mP, int p)
{
const RtNode *pP;
const RtEdge *bestP;
const RtEdge *eP;
const RtNode *toP;
const char *featureP;
const char *funcP;
int narrow;
int other;
int i;

    pP = &mP->nodesP[p];
    if( isPackage(mP, p, "crt0.am1") )
    {
        fprintf(outP, "always");
        return;
    }
    bestP = NULL;
    other = -1;
    for( i = 0; i < mP->edgeCount; i++ )
    {
        eP = &mP->edgesP[i];
        toP = &mP->nodesP[eP->to];
        if( (eP->to != p) && ((pP->bit < 0) || !(toP->reach & (1ULL << pP->bit))) )
        {
            continue;
        }
        if( (eP->fileIndex > 0) && mP->nodesP[eP->from].own )
        {
            if( !bestP || placeBefore(eP, bestP) )
            {
                bestP = eP;
            }
        }
        else if( (other < 0) && (eP->from != p) && (mP->nodesP[eP->from].group != p) )
        {
            other = eP->from;
        }
    }
    if( !bestP )
    {
        if( other >= 0 )
        {
            fprintf(outP, "reached by %s", mP->nodesP[other].nameP);
        }
        else
        {
            fprintf(outP, "reached by c1's own code");
        }
        return;
    }
    // A program's function inlined in another is named by its line.
    funcP = functionAt(bestP->baseP, bestP->line, 0);
    fprintf(outP, "reached by %s (%s:%d)", ( funcP?funcP:mP->nodesP[bestP->from].nameP ), bestP->baseP, bestP->line);
    // long.am1's operand words serve both kinds, so every name the place
    // uses is read.
    narrow = 0;
    for( i = 0; i < mP->edgeCount; i++ )
    {
        eP = &mP->edgesP[i];
        if( (eP->to == p) && (eP->from == bestP->from) && (eP->fileIndex == bestP->fileIndex) && (eP->line == bestP->line)
            && eP->labelP && ((strncmp(eP->labelP, "__lu", 4) == 0) || (strncmp(eP->labelP, "__ff", 4) == 0)
                              || (strcmp(eP->labelP, "__frnd") == 0) || (strcmp(eP->labelP, SIGNAL_TABLE) == 0)) )
        {
            narrow = 1;
        }
    }
    if( strncmp(pP->nameP, "display.am1", 11) == 0 )
    {
        featureP = displayFeature(mP);
    }
    else
    {
        featureP = feature(pP->nameP, (bestP->to == p), narrow);
    }
    if( featureP )
    {
        fprintf(outP, ", %s", featureP);
    }
    // A library function inlined where the program named it is named, else
    // the region it called.
    if( bestP->viaP )
    {
        fprintf(outP, ", through %s", bestP->viaP);
    }
    else if( bestP->to != p )
    {
        fprintf(outP, ", through %s", shownName(mP->nodesP[bestP->to].nameP));
    }
}

// Writes -map's run-time section, a line for each run-time package in paste
// order, each library file, library part and Usr package with words, then the
// program's own words and the total.
void
rtmapWrite(FILE *outP, const RtMap *mP)
{
static const int kinds[] = { RN_PACKAGE, RN_FILE, RN_PART, RN_LIB };
char wordsText[32];
long rest;
int width;
int pass;
int i;
int len;

    width = 0;
    rest = mP->totalWords;
    for( i = 0; i < mP->nodeCount; i++ )
    {
        if( (mP->nodesP[i].kind != RN_FUNC) && (mP->nodesP[i].words > 0) )
        {
            len = (int)strlen(mP->nodesP[i].nameP);
            width = ( (len > width)?len:width );
            rest -= mP->nodesP[i].words;
        }
    }
    fprintf(outP, "run-time, in words assembled (constant pools left out):\n");
    for( pass = 0; pass < (int)(sizeof(kinds) / sizeof(kinds[0])); pass++ )
    {
        for( i = 0; i < mP->nodeCount; i++ )
        {
            if( (mP->nodesP[i].kind != kinds[pass]) || (mP->nodesP[i].words <= 0) )
            {
                continue;
            }
            snprintf(wordsText, sizeof(wordsText), "%ld", mP->nodesP[i].words);
            fprintf(outP, "  %-*s %7s words  ", width, mP->nodesP[i].nameP, wordsText);
            writeReason(outP, mP, i);
            fprintf(outP, "\n");
        }
    }
    fprintf(outP, "  the program's own: %ld words, of %ld\n", rest, mP->totalWords);
}
