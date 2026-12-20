// sizes.c - -size, Unix size's line for a c1 program, in words.
//
// Unix size gives a program's text, data and bss.
// Here the three are the program's core use.
// Text is the code.
// It holds the functions, the run-time, the library and packages linked,
// the am1 files, and c1's tables for the start-up code.
// Data is the initialized C data, its -restartable copy, the string
// literals, am1's constant pools and the overlay table.
// Bss is the uninitialized C data, the function frames, the recursion
// stack, the heap and the overlay windows, including the drum text's window.
// A fourth column, overlays, counts every word on the drum, the overlays'
// code and data.
// The totals read "c+o=s", where c is the core words, o the drum's
// words and s their sum, in decimal and in octal.
//
// The figures are measured on the program as written.
// Under -size the writers of the .am1 put a line "//c1-size KIND" where
// their data, strings and frames start, and "//c1-size text" where they
// end.
// sizeMark writes these lines.
// A second assembly with am1 -S -l gives the listing, the origin map and
// the drum's layout.
// Each word am1 placed in core is counted once, by its address, from the
// origin map's W and P lines and the listing's tables.
// am1 lists "table N" as "AAAAAA 000000     . = .+N", N octal, and the
// origin map has a W line only for its first word.
// A word takes the kind of the .am1 line it came from, by the last mark
// above that line, text before any.
// A word of an included file, the run-time's or an am1 file's, is text.
// A constant pool's word, from a "P addr" line, has no .am1 line and is
// data, unless it is in a window, where it is an overlay's.
// An overlay's words are counted from am1's drum layout instead, since
// overlays sharing a window share its addresses.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "diag.h"
#include "sizes.h"

#define ADDR_LIMIT 0200000         // 16 banks of 010000 words
#define LINE_MAX_TEXT 4096
#define MARK_TEXT "//c1-size "
#define NO_KIND (-1)

// Set by -size, so the marks cost nothing otherwise.
static int gSizeMarks = 0;

static const char *const gKindNames[] = { "text", "data", "bss" };

// What sizeMeasure reads, each .am1 line's kind and each core address's
// kind.
typedef struct SizeRead
{
    signed char *lineKindP;     // by line number, from [1]
    int lineCount;
    int lineCap;
    signed char *addrKindP;     // by address, NO_KIND for none
} SizeRead;

// Turns the writers' marks on, for -size.
void
sizeMarksOn(void)
{
    gSizeMarks = 1;
}

// Writes the mark that starts words of kind, when -size is given.
void
sizeMark(FILE *outP, int kind)
{
    if( gSizeMarks )
    {
        fprintf(outP, "%s%s\n", MARK_TEXT, gKindNames[kind]);
    }
}

// Returns nonzero when addr, a full address, is in an overlay window.
static int
inWindow(long addr)
{
Window *wP;
long offset;
int bank;
int first;
int last;

    offset = (addr & 07777);
    if( bankDrumTextWindow(&bank, &first, &last) && ((addr >> 12) == bank) && (offset >= first) && (offset <= last) )
    {
        return 1;
    }
    for( wP = ovlWindows(); wP; wP = wP->nextP )
    {
        if( ((addr >> 12) == wP->bank) && (offset >= wP->first) && (offset <= wP->last) )
        {
            return 1;
        }
    }
    return 0;
}

// Returns the words of the windows a used overlay loads into, the drum
// text's included.
static long
windowWords(void)
{
Window *wP;
Overlay *oP;
long words;
int bank;
int first;
int last;

    words = 0;
    if( bankDrumTextWindow(&bank, &first, &last) )
    {
        words += (last - first + 1);
    }
    for( wP = ovlWindows(); wP; wP = wP->nextP )
    {
        for( oP = ovlOverlays(); oP; oP = oP->nextP )
        {
            if( oP->used && (oP->windowP == wP) )
            {
                words += (wP->last - wP->first + 1);
                break;
            }
        }
    }
    return words;
}

// Returns the kind of the .am1's line n, text for a line not read.
static int
lineKind(const SizeRead *sP, int n)
{
    if( (n < 1) || (n > sP->lineCount) )
    {
        return SIZE_TEXT;
    }
    return sP->lineKindP[n];
}

// Reads each line's kind from the .am1's marks.
// Returns nonzero when it cannot be read.
static int
readAm1(SizeRead *sP, const char *am1P)
{
char line[LINE_MAX_TEXT];
FILE *fP;
size_t len;
size_t markLen;
int kind;
int start;
int k;

    fP = fopen(am1P, "r");
    if( !fP )
    {
        return 1;
    }
    markLen = strlen(MARK_TEXT);
    kind = SIZE_TEXT;
    // A line longer than the buffer comes in pieces, and only its first
    // piece starts a line.
    start = 1;
    while( fgets(line, sizeof(line), fP) )
    {
        len = strlen(line);
        if( start )
        {
            if( (sP->lineCount + 1) >= sP->lineCap )
            {
                sP->lineCap = ( sP->lineCap?(sP->lineCap * 2):4096 );
                sP->lineKindP = realloc(sP->lineKindP, (size_t)sP->lineCap);
                if( !sP->lineKindP )
                {
                    diagFatal("out of memory");
                }
            }
            if( strncmp(line, MARK_TEXT, markLen) == 0 )
            {
                for( k = SIZE_TEXT; k <= SIZE_BSS; k++ )
                {
                    if( (strncmp((line + markLen), gKindNames[k], strlen(gKindNames[k])) == 0)
                        && (line[(markLen + strlen(gKindNames[k]))] == '\n') )
                    {
                        kind = k;
                    }
                }
            }
            sP->lineCount++;
            sP->lineKindP[sP->lineCount] = (signed char)kind;
        }
        start = ( (len > 0) && (line[len - 1] == '\n') );
    }
    fclose(fP);
    return 0;
}

// Sets the kind of the core words a listing's table reserves, and finds
// the address of bank 0's recursion stack, from the listing lstP.
// mainP is the .am1's name, as the listing's "File" headers give it.
// Returns nonzero when it cannot be read.
static int
readListing(SizeRead *sP, const char *lstP, const char *mainP, SizeCounts *cP)
{
char line[LINE_MAX_TEXT];
FILE *fP;
const char *pP;
long addr;
long words;
long i;
size_t len;
int inMain;
int start;
int first;
int n;
int k;

    fP = fopen(lstP, "r");
    if( !fP )
    {
        return 1;
    }
    inMain = 1;
    // A source line longer than the buffer comes in pieces, and a later
    // piece could read as a listing line, so only a first piece is parsed.
    start = 1;
    while( fgets(line, sizeof(line), fP) )
    {
        first = start;
        len = strlen(line);
        start = ( (len > 0) && (line[len - 1] == '\n') );
        if( !first )
        {
            continue;
        }
        if( strncmp(line, "File ", 5) == 0 )
        {
            n = (int)strcspn(line + 5, "\r\n");
            inMain = ( ((size_t)n == strlen(mainP)) && (strncmp(line + 5, mainP, (size_t)n) == 0) );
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
        if( *pP != ':' )
        {
            continue;
        }
        pP++;
        while( *pP == ' ' )
        {
            pP++;
        }
        // The line's address, then its word's value when it has one.
        for( k = 0; (k < 6) && (pP[k] >= '0') && (pP[k] <= '7'); k++ )
        {
        }
        if( (k != 6) || (pP[6] != ' ') )
        {
            continue;
        }
        addr = strtol(pP, NULL, 8);
        pP += 7;
        for( k = 0; (k < 6) && (pP[k] >= '0') && (pP[k] <= '7'); k++ )
        {
        }
        if( (k == 6) && ((pP[6] == ' ') || (pP[6] == '\n')) )
        {
            pP += 6;
        }
        while( *pP == ' ' )
        {
            pP++;
        }
        if( inMain && (strncmp(pP, "__stack,", 8) == 0) )
        {
            cP->stackAt = addr;
            continue;
        }
        if( strncmp(pP, ". = .+", 6) != 0 )
        {
            continue;
        }
        words = strtol(pP + 6, NULL, 8);
        for( i = addr; (i >= 0) && (i < (addr + words)) && (i < ADDR_LIMIT); i++ )
        {
            if( !inWindow(i) )
            {
                sP->addrKindP[i] = (signed char)( inMain?lineKind(sP, n):SIZE_TEXT );
            }
        }
    }
    fclose(fP);
    return 0;
}

// Sets the kind of each core word the origin map mapP shows.
// Returns nonzero when it cannot be read.
static int
readMap(SizeRead *sP, const char *mapP)
{
char line[LINE_MAX_TEXT];
char addrText[64];
char ovlText[LINE_MAX_TEXT];
FILE *fP;
long addr;
int file;
int lineNo;

    fP = fopen(mapP, "r");
    if( !fP )
    {
        return 1;
    }
    while( fgets(line, sizeof(line), fP) )
    {
        if( (line[0] == 'P') && (line[1] == ' ') && (sscanf(line + 2, "%63s", addrText) == 1) )
        {
            addr = strtol(addrText, NULL, 8);
            if( (addr >= 0) && (addr < ADDR_LIMIT) && !inWindow(addr) )
            {
                sP->addrKindP[addr] = SIZE_DATA;
            }
            continue;
        }
        // "W addr overlay file line", the overlay "-" for a core word.
        if( (line[0] != 'W') || (line[1] != ' ')
            || (sscanf(line + 2, "%63s %4095s %d %d", addrText, ovlText, &file, &lineNo) != 4)
            || (strcmp(ovlText, "-") != 0) )
        {
            continue;
        }
        addr = strtol(addrText, NULL, 8);
        if( (addr < 0) || (addr >= ADDR_LIMIT) )
        {
            continue;
        }
        // The last W line of an address is the word am1 kept.
        sP->addrKindP[addr] = (signed char)( (file == 0)?lineKind(sP, lineNo):SIZE_TEXT );
    }
    fclose(fP);
    return 0;
}

// Reads each bank's highest address and the overlays' words from am1 -S's
// report in outP.
// am1 writes "Bank N, 0HHHH (D decimal)", or "Bank N, none", and for each
// overlay a line "overlay NAME, ..., W words, ...", W in octal.
// Returns nonzero when it cannot be read.
static int
readDrum(const char *outP, SizeCounts *cP)
{
char line[LINE_MAX_TEXT];
FILE *fP;
char *endP;
const char *pP;
const char *wordsP;
int bank;

    fP = fopen(outP, "r");
    if( !fP )
    {
        return 1;
    }
    while( fgets(line, sizeof(line), fP) )
    {
        if( strncmp(line, "Bank ", 5) == 0 )
        {
            bank = (int)strtol(line + 5, &endP, 10);
            if( (bank >= 0) && (bank < MAX_BANKS) && (strncmp(endP, ", 0", 3) == 0) )
            {
                cP->highest[bank] = (int)strtol(endP + 2, NULL, 8);
            }
            continue;
        }
        if( (strncmp(line, "overlay ", 8) != 0) || !(wordsP = strstr(line, " words")) )
        {
            continue;
        }
        pP = wordsP;
        while( (pP > line) && (pP[-1] >= '0') && (pP[-1] <= '7') )
        {
            pP--;
        }
        cP->overlays += strtol(pP, NULL, 8);
    }
    fclose(fP);
    return 0;
}

// Measures the program from its .am1, am1P, and from the listing lstP, the
// origin map mapP and the report outP that am1 -S -l wrote for it.
// Returns nonzero when one cannot be read.
int
sizeMeasure(const char *am1P, const char *lstP, const char *mapP, const char *outP, SizeCounts *cP)
{
SizeRead read;
const char *mainP;
long a;
int failed;
int b;

    memset(cP, 0, sizeof(*cP));
    cP->stackAt = -1;
    for( b = 0; b < MAX_BANKS; b++ )
    {
        cP->highest[b] = -1;
    }
    memset(&read, 0, sizeof(read));
    read.addrKindP = malloc(ADDR_LIMIT);
    if( !read.addrKindP )
    {
        diagFatal("out of memory");
    }
    memset(read.addrKindP, NO_KIND, ADDR_LIMIT);
    mainP = strrchr(am1P, '/');
    mainP = ( mainP?(mainP + 1):am1P );
    failed = ( readAm1(&read, am1P) || readListing(&read, lstP, mainP, cP) || readMap(&read, mapP)
               || readDrum(outP, cP) );
    for( a = 0; !failed && (a < ADDR_LIMIT); a++ )
    {
        if( read.addrKindP[a] == SIZE_TEXT )
        {
            cP->text++;
        }
        else if( read.addrKindP[a] == SIZE_DATA )
        {
            cP->data++;
        }
        else if( read.addrKindP[a] == SIZE_BSS )
        {
            cP->bss++;
        }
    }
    cP->windows = windowWords();
    free(read.addrKindP);
    free(read.lineKindP);
    return failed;
}

// Writes Unix size's heading and line, with the overlays' column.
// bss adds the stack's, the heap's and the windows' words to its count.
// The fields are separated by tabs, as size separates them.
void
sizeWrite(FILE *outP, const SizeCounts *cP, long stackWords, long heapWords, const char *nameP)
{
long bss;
long core;
long all;

    bss = (cP->bss + stackWords + heapWords + cP->windows);
    core = (cP->text + cP->data + bss);
    all = (core + cP->overlays);
    fprintf(outP,
        "    text   data    bss overlays     dec     oct filename\n");
    fprintf(outP,
        "  %6ld %6ld %6ld %8ld  %6ld %7lo %s\n",
        cP->text, cP->data, bss, cP->overlays, all, (unsigned long)all, nameP);
}
