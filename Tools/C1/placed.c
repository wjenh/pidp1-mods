// placed.c - the __asm blocks outside functions, each at the address its
// #pragma address gives.
//
// The pragma is read here, and the next __asm outside a function takes it.
// Once the program is linked, placedCheck makes each block's am1 text, which
// gives its words, and refuses one that cannot be where it is put.
// banks.c then keeps every other word clear of the blocks.
// In a bank above the one the program starts in, a block divides the bank as
// an overlay's window does, and the largest part is used.
// In the bank the program starts in, the words run up from 0100, so the
// lowest block above 0100 is their ceiling.
//
// The blocks are written after everything else, between two marks.
// A measure of where the program's own words end leaves out what is between
// them.
//
// A constant in brackets is a labeled word after the block's words, not one
// of am1's pool.
// am1 shares a constant with every other of its value in the bank, so a
// block copied to another bank could leave its constant behind.

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "placed.h"
#include "sizes.h"
#include "symbols.h"

#define LAST_WORD 07777
// The start-up code's first word.
#define START_WORD 0100
// The read-in loader's words, in the bank the tape starts in.
#define LOADER_FIRST 07751
#define LOADER_LAST 07774

// The pragma waiting for its __asm, when gWaiting is set.
static int gWaiting = 0;
static Placed gNext;

static Placed *gPlacedP = NULL;
static Placed *gPlacedTailP = NULL;
static int gPlacedCount = 0;

// Returns pP moved past blanks.
static const char *
skipBlanks(const char *pP)
{
    while( (*pP == ' ') || (*pP == '\t') )
    {
        pP++;
    }
    return pP;
}

// Moves *pPP past the character c.
// Returns nonzero when c is there, else 0.
static int
expect(const char **pPP, char c)
{
const char *pP;

    pP = skipBlanks(*pPP);
    if( *pP != c )
    {
        return 0;
    }
    *pPP = pP + 1;
    return 1;
}

// Reads a number written as C writes it at *pPP, moving past it.
// Returns nonzero when there is one.
static int
readNumber(const char **pPP, long *valueP)
{
const char *pP;
char *endP;

    pP = skipBlanks(*pPP);
    if( !isdigit((unsigned char)*pP) )
    {
        return 0;
    }
    *valueP = strtol(pP, &endP, 0);
    *pPP = endP;
    return 1;
}

// Reports a pragma still waiting when something other than its __asm follows
// it, and forgets it.
void
placedNone(void)
{
    if( gWaiting )
    {
        diagError(gNext.loc, "#pragma address must be followed by an __asm outside a function");
        gWaiting = 0;
    }
}

// Reads #pragma address(bank, address) at textP, just past "pragma", read at
// loc, and holds it for the next __asm.
// Returns nonzero when the pragma is this one, right or wrong.
int
placedPragma(SrcLoc loc, const char *textP)
{
const char *pP;
long bank;
long address;

    pP = skipBlanks(textP);
    if( (strncmp(pP, "address", 7) != 0) || isalnum((unsigned char)pP[7]) || (pP[7] == '_') )
    {
        return 0;
    }
    pP += 7;
    placedNone();
    if( !expect(&pP, '(') || !readNumber(&pP, &bank) || !expect(&pP, ',') || !readNumber(&pP, &address) || !expect(&pP, ')') )
    {
        diagError(loc, "#pragma address needs (bank, address)");
        return 1;
    }
    pP = skipBlanks(pP);
    if( (*pP != '\n') && (*pP != '\0') )
    {
        diagError(loc, "unexpected text after #pragma address(...)");
        return 1;
    }
    if( bank >= MAX_BANKS )
    {
        diagError(loc, "#pragma address(%ld, %#lo): banks are 0 to 15", bank, address);
        return 1;
    }
    if( address > LAST_WORD )
    {
        diagError(loc, "#pragma address(%ld, %#lo): an address in a bank is 0 to 07777", bank, address);
        return 1;
    }
    if( symLevel() != FILE_SCOPE )
    {
        diagError(loc, "#pragma address places an __asm outside a function, and this is in one");
        return 1;
    }
    if( bankFilesRead() )
    {
        diagError(loc, "#pragma address(%ld, %#lo): only the program's own files place an __asm at an address, not a package's",
                  bank, address);
        return 1;
    }
    memset(&gNext, 0, sizeof(gNext));
    gNext.loc = loc;
    gNext.given = (int)bank;
    gNext.first = (int)address;
    gWaiting = 1;
    return 1;
}

// Takes nodeP, an __asm outside a function read at loc, as the block the
// waiting pragma places, or reports that there is none.
// Notes:
// - nodeP is NULL for one whose text is already reported.
// - The code in the block can store in what it names at any time, so each
//   object it names is one whose address is taken.
void
placedTake(SrcLoc loc, Node *nodeP)
{
Placed *pP;
Node *iP;

    if( !gWaiting )
    {
        diagError(loc, "__asm outside a function needs #pragma address(bank, address) on the line before it");
        return;
    }
    gWaiting = 0;
    if( !nodeP )
    {
        return;
    }
    for( iP = nodeP->aP; iP; iP = iP->nextP )
    {
        iP->symP->addressTaken = 1;
    }
    pP = treeAlloc(sizeof(Placed));
    *pP = gNext;
    pP->nodeP = nodeP;
    if( gPlacedTailP )
    {
        gPlacedTailP->nextP = pP;
    }
    else
    {
        gPlacedP = pP;
    }
    gPlacedTailP = pP;
    gPlacedCount++;
}

// Gives the blocks read since the last call the file they are in.
void
placedInFile(int fileIndex)
{
Placed *pP;

    for( pP = gPlacedP; pP; pP = pP->nextP )
    {
        if( pP->fileIndex == 0 )
        {
            pP->fileIndex = fileIndex;
        }
    }
}

// Returns the program's placed blocks, in the order they are read.
Placed *
placedList(void)
{
    return gPlacedP;
}

// Returns how many placed blocks the program has.
int
placedCount(void)
{
    return gPlacedCount;
}

// Returns nonzero when a block names an object or an am1 file's label, which
// must then be in the block's bank.
int
placedNames(void)
{
Placed *pP;

    for( pP = gPlacedP; pP; pP = pP->nextP )
    {
        if( pP->usesP )
        {
            return 1;
        }
    }
    return 0;
}

// Returns nonzero when a block above bank 0 names an object or an am1 file's
// label, so the program must be placed over banks to put it there.
int
placedForceBanks(void)
{
Placed *pP;

    for( pP = gPlacedP; pP; pP = pP->nextP )
    {
        if( pP->usesP && (pP->bank > 0) )
        {
            return 1;
        }
    }
    return 0;
}

// Returns the full address of a word of pP's bank, as am1 numbers the banks.
int
placedAddress(const Placed *pP, int offset)
{
    return ( (bankNumber(pP->bank) << 12) + offset );
}

// Returns the block of the lowest address above the start-up code's, in the
// bank the program starts in, or NULL when there is none.
// The program's words, its stack and its heap there end below it.
Placed *
placedCeiling(void)
{
Placed *pP;
Placed *lowP;

    lowP = NULL;
    for( pP = gPlacedP; pP; pP = pP->nextP )
    {
        if( (pP->bank == 0) && (pP->first > START_WORD) && (!lowP || (pP->first < lowP->first)) )
        {
            lowP = pP;
        }
    }
    return lowP;
}

// Finds the first block of bank with words in [start, end).
// Returns nonzero when there is one, its first word in *firstP and the word
// after its last in *nextP.
int
placedHole(int bank, int start, int end, int *firstP, int *nextP)
{
Placed *pP;
int found;

    found = 0;
    for( pP = gPlacedP; pP; pP = pP->nextP )
    {
        if( (pP->bank == bank) && (pP->last >= start) && (pP->first < end) )
        {
            end = pP->first;
            *firstP = pP->first;
            *nextP = pP->last + 1;
            found = 1;
        }
    }
    return found;
}

// Returns the words of bank's blocks.
int
placedWords(int bank)
{
Placed *pP;
int words;

    words = 0;
    for( pP = gPlacedP; pP; pP = pP->nextP )
    {
        if( pP->bank == bank )
        {
            words += pP->last - pP->first + 1;
        }
    }
    return words;
}

// Adds a line of am1 text to the end of a block's lines.
static void
addLine(Placed *pP, TextLine **tailPP, const char *textP)
{
TextLine *lP;

    lP = treeAlloc(sizeof(TextLine));
    lP->textP = textP;
    lP->nextP = NULL;
    if( *tailPP )
    {
        (*tailPP)->nextP = lP;
    }
    else
    {
        pP->linesP = lP;
    }
    *tailPP = lP;
}

// Returns the number, from 1, of the constant whose expression is exprP in
// the list *constsPP, adding it at the end when it is not there.
static int
constantOf(TextLine **constsPP, const char *exprP)
{
TextLine *lP;
int n;

    n = 1;
    while( (lP = *constsPP) )
    {
        if( strcmp(lP->textP, exprP) == 0 )
        {
            return n;
        }
        constsPP = &lP->nextP;
        n++;
    }
    lP = treeAlloc(sizeof(TextLine));
    lP->textP = exprP;
    lP->nextP = NULL;
    *constsPP = lP;
    return n;
}

// Returns pP moved past the character it is at, or past all of an am1 char
// in quotes, whose char can be a bracket or a ".".
static const char *
skipChar(const char *pP)
{
const char *endP;

    if( (pP[0] == '\'') && pP[1] && pP[2] )
    {
        endP = strchr(pP + ((pP[1] == '\\')?3:2), '\'');
        if( endP )
        {
            return (endP + 1);
        }
    }
    return (pP + 1);
}

// Returns the am1 text codeP with each constant in brackets replaced by the
// label of its word, and adds the constants to *constsPP.
// Returns NULL, reported at loc, for one that cannot be moved to a word of
// its own.
// Notes:
// - am1 lets the last "]" of a line be left out.
// - "." alone in a constant is where am1 writes it, which is not known to
//   the reader, so it is refused.
//   In "name:." it is the bank, which is the same.
static const char *
constantsOut(const char *codeP, TextLine **constsPP, SrcLoc loc)
{
const char *pP;
const char *endP;
const char *nextP;
char *exprP;
char *outP;
size_t used;
size_t len;

    // A label is at most 4 chars and 10 digits, and a constant at least one.
    outP = treeAlloc((strlen(codeP) * 16) + 1);
    used = 0;
    for( pP = codeP; *pP; pP = nextP )
    {
        nextP = skipChar(pP);
        if( *pP != '[' )
        {
            memcpy(outP + used, pP, (size_t)(nextP - pP));
            used += (size_t)(nextP - pP);
            continue;
        }
        pP = skipBlanks(pP + 1);
        for( endP = pP; *endP && (*endP != ']'); endP = skipChar(endP) )
        {
            if( *endP == '[' )
            {
                diagError(loc, "__asm: a constant in brackets cannot hold another");
                return NULL;
            }
            if( (*endP == '.') && ((endP == pP) || (endP[-1] != ':')) )
            {
                diagError(loc, "__asm: '.' in brackets is not the address of the line it is on");
                return NULL;
            }
        }
        nextP = ( *endP?(endP + 1):endP );
        len = (size_t)(endP - pP);
        while( (len > 0) && ((pP[len - 1] == ' ') || (pP[len - 1] == '\t')) )
        {
            len--;
        }
        if( len == 0 )
        {
            diagError(loc, "__asm: the brackets hold no constant");
            return NULL;
        }
        exprP = treeAlloc(len + 1);
        memcpy(exprP, pP, len);
        exprP[len] = '\0';
        used += (size_t)sprintf(outP + used, "__k%d", constantOf(constsPP, exprP));
    }
    outP[used] = '\0';
    return outP;
}

// Makes pP's am1 lines, its constants after its own words, and sets the
// address of its last word.
// Returns nonzero when they cannot be made, reported.
static int
makeText(Placed *pP)
{
AsmLine line;
TextLine *constsP;
TextLine *tailP;
TextLine *lP;
Node *identP;
const char *blockP;
const char *startP;
const char *endP;
const char *codeP;
char *textP;
char *localP;
size_t size;
int words;
int n;

    blockP = pP->nodeP->nameP;
    identP = pP->nodeP->aP;
    constsP = NULL;
    tailP = NULL;
    words = 0;
    // Each label is in the block's text once, and each constant's is under
    // 16 chars for the one or more it takes there.
    size = (strlen(blockP) * 17) + 8;
    localP = treeAlloc(size);
    localP[0] = '\0';
    for( startP = blockP; ; startP = endP + 1 )
    {
        for( endP = startP; *endP && (*endP != '\n'); endP++ )
        {
        }
        treeAsmLine(startP, (size_t)(endP - startP), &line);
        if( line.labelLen > 0 )
        {
            strcat(localP, localP[0]?", ":"");
            strncat(localP, line.labelP, line.labelLen);
            textP = treeAlloc(line.labelLen + 2);
            memcpy(textP, line.labelP, line.labelLen);
            strcpy(textP + line.labelLen, ",");
            addLine(pP, &tailP, textP);
        }
        if( line.codeLen > 0 )
        {
            codeP = genAsmText(line.codeP, line.codeLen, blockP, &identP, &pP->usesP, pP->fileIndex, pP->nodeP->loc);
            if( !codeP || !(codeP = constantsOut(codeP, &constsP, pP->nodeP->loc)) )
            {
                return 1;
            }
            textP = treeAlloc(strlen(codeP) + 5);
            sprintf(textP, "    %s", codeP);
            addLine(pP, &tailP, textP);
            words++;
        }
        if( !*endP )
        {
            break;
        }
    }
    n = 0;
    for( lP = constsP; lP; lP = lP->nextP )
    {
        n++;
        sprintf(localP + strlen(localP), "%s__k%d", localP[0]?", ":"", n);
        textP = treeAlloc(strlen(lP->textP) + 24);
        sprintf(textP, "__k%d, %s", n, lP->textP);
        addLine(pP, &tailP, textP);
    }
    if( words == 0 )
    {
        diagError(pP->nodeP->loc, "the __asm at %#o holds no word", placedAddress(pP, pP->first));
        return 1;
    }
    pP->consts = n;
    pP->localP = localP;
    pP->last = pP->first + words + n - 1;
    return 0;
}

// Stores in *firstP and *lastP the ends of the kth run of words that breaks
// use in the machine's bank 0.
// Run k is channel k's words, and run SBS_CHANNELS is the home bank's bridge.
// Returns nonzero when the breaks use that run, else 0.
int
placedBreakRun(int k, int *firstP, int *lastP)
{
int channel;

    if( !gProgram.handlerP )
    {
        return 0;
    }
    if( k < SBS_CHANNELS )
    {
        *firstP = 4 * k;
        *lastP = (4 * k) + PLACED_BREAK_LAST;
        return ( gProgram.sbs16?(gProgram.channelsPP[k] != NULL):(k == 0) );
    }
    // Under sbs16 each channel with a handler leaves by a separate word.
    *firstP = PLACED_BRIDGE_FIRST;
    *lastP = PLACED_BRIDGE_LEAVE - 1;
    for( channel = 0; channel < SBS_CHANNELS; channel++ )
    {
        *lastP += ( gProgram.channelsPP[channel] != NULL );
    }
    if( !gProgram.sbs16 )
    {
        *lastP = PLACED_BRIDGE_LEAVE;
    }
    return ( gHomeBank > 0 );
}

// Returns nonzero when pP has a word from first to last of its bank.
static int
touches(const Placed *pP, int first, int last)
{
    return ( (pP->first <= last) && (pP->last >= first) );
}

// Refuses pP when it cannot be where its pragma puts it.
// The blocks before it in the list are already checked.
static void
checkOne(Placed *pP)
{
Placed *qP;
Window *wP;
int channel;
int first;
int last;
int bridge;
int bridgeEnd;

    if( makeText(pP) )
    {
        return;
    }
    first = placedAddress(pP, pP->first);
    last = placedAddress(pP, pP->last);
    if( pP->last > LAST_WORD )
    {
        diagError(pP->loc, "the __asm at %#o has %d words, which run past the end of bank %d", first,
                  (pP->last - pP->first + 1), pP->given);
        return;
    }
    if( (pP->bank == 0) && touches(pP, LOADER_FIRST, LOADER_LAST) )
    {
        diagError(pP->loc, "the __asm at %#o to %#o is in the read-in loader's words, %#o to %#o, which the tape cannot replace",
                  first, last, placedAddress(pP, LOADER_FIRST), placedAddress(pP, LOADER_LAST));
        return;
    }
    if( (pP->bank == 0) && touches(pP, START_WORD, START_WORD) )
    {
        diagError(pP->loc, "the __asm at %#o to %#o is on the program's own words, which start at %#o", first, last,
                  placedAddress(pP, START_WORD));
        return;
    }
    // Under sbs16 each channel with a handler has four words, from 4 times
    // its number.
    for( channel = 0; (bankNumber(pP->bank) == 0) && (channel < SBS_CHANNELS); channel++ )
    {
        if( gProgram.channelsPP[channel] && touches(pP, (4 * channel), ((4 * channel) + PLACED_BREAK_LAST)) )
        {
            diagError(pP->loc, "the __asm at %#o to %#o is on words %#o to %#o of bank 0, which channel %d's break handler uses",
                      first, last, (4 * channel), ((4 * channel) + PLACED_BREAK_LAST), channel);
            return;
        }
    }
    if( (bankNumber(pP->bank) == 0) && gProgram.handlerP && !gProgram.sbs16 && touches(pP, 0, PLACED_BREAK_LAST) )
    {
        diagError(pP->loc, "the __asm at %#o to %#o is on words 0 to 3 of bank 0, which the break handler uses", first, last);
        return;
    }
    if( (bankNumber(pP->bank) == 0) && placedBreakRun(SBS_CHANNELS, &bridge, &bridgeEnd) && touches(pP, bridge, bridgeEnd) )
    {
        diagError(pP->loc, "the __asm at %#o to %#o is on words %#o to %#o of bank 0, which the break handler uses", first, last,
                  bridge, bridgeEnd);
        return;
    }
    for( wP = ovlWindows(); wP; wP = wP->nextP )
    {
        if( (wP->bank == pP->bank) && touches(pP, wP->first, wP->last) )
        {
            diagError(pP->loc, "the __asm at %#o to %#o is in window '%s', where overlays are loaded", first, last, wP->nameP);
            return;
        }
    }
    for( qP = gPlacedP; qP != pP; qP = qP->nextP )
    {
        if( (qP->bank == pP->bank) && touches(pP, qP->first, qP->last) )
        {
            diagError(pP->loc, "the __asm at %#o to %#o overlaps the one at %#o to %#o, line %d of %s", first, last,
                      placedAddress(qP, qP->first), placedAddress(qP, qP->last), qP->nodeP->loc.line, qP->nodeP->loc.fileP);
            return;
        }
    }
}

// Makes each block's text and refuses one that cannot be where it is put,
// once the program is linked and its overlays checked.
void
placedCheck(void)
{
Placed *pP;

    for( pP = gPlacedP; pP; pP = pP->nextP )
    {
        if( !bankInProgram(pP->given) )
        {
            diagError(pP->loc, "#pragma address(%d, %#o): %s", pP->given, pP->first, bankRange(pP->given));
        }
        pP->bank = bankNumber(pP->given);
    }
    if( gErrorCount > 0 )
    {
        return;
    }
    for( pP = gPlacedP; pP; pP = pP->nextP )
    {
        checkOne(pP);
    }
}

// Writes the blocks between their marks, each with am1's check that it is
// the words counted here, and returns am1 to the bank the program starts in.
void
placedWrite(FILE *outP)
{
Placed *pP;
TextLine *lP;

    if( !gPlacedP )
    {
        return;
    }
    fprintf(outP, "\n%s\n", PLACED_MARK);
    sizeMark(outP, SIZE_TEXT);
    for( pP = gPlacedP; pP; pP = pP->nextP )
    {
        fprintf(outP, "// the __asm at %#o, line %d of %s\nbank %o\n0%o/\n", placedAddress(pP, pP->first),
                pP->nodeP->loc.line, pP->nodeP->loc.fileP, bankNumber(pP->bank), pP->first);
        if( pP->localP[0] )
        {
            fprintf(outP, "local %s\n", pP->localP);
        }
        for( lP = pP->linesP; lP; lP = lP->nextP )
        {
            fprintf(outP, "%s\n", lP->textP);
        }
        fprintf(outP, "    assert . == %#o, \"each statement of an __asm must be one word\"\n", (pP->last + 1));
        // am1's origin map has a word for an endloc line, at the location it
        // is on, so the line is put on one of the block's words.
        // Otherwise -map and -size would count a word after the block.
        if( pP->localP[0] )
        {
            fprintf(outP, "0%o/\nendloc\n", pP->first);
        }
    }
    fprintf(outP, "bank %o\n%s\n", gHomeBank, PLACED_MARK_END);
}

// Writes the blocks' lines of -map.
void
placedMap(FILE *outP)
{
Placed *pP;
int words;

    if( !gPlacedP )
    {
        return;
    }
    fprintf(outP, "the __asm blocks at given addresses:\n");
    for( pP = gPlacedP; pP; pP = pP->nextP )
    {
        words = pP->last - pP->first + 1;
        fprintf(outP, "  %#o to %#o: %d word%s", placedAddress(pP, pP->first), placedAddress(pP, pP->last), words,
                (words == 1)?"":"s");
        if( pP->consts > 0 )
        {
            fprintf(outP, ", the last %d %s", pP->consts, (pP->consts == 1)?"a constant":"constants");
        }
        fprintf(outP, ", line %d of %s\n", pP->nodeP->loc.line, pP->nodeP->loc.fileP);
    }
}
