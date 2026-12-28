// overlays.c - c1's drum overlays.
// It reads the pragmas that declare windows and overlays, puts each function
// in its overlay, and checks the overlay manager's rules on the call graph.
// What the manager would halt on, ovErrNest, is refused at compile time
// instead.
// It also makes the automatic overlays when a program declares none, and
// reads #pragma drumtext, whose places check.c resolves and banks.c writes.
//
// An overlay's code runs in its window.
// The manager, Am1Includes/DRUM/overlay.ac, reads it from the drum when the
// root calls it by am1's %%ovcall.
// An overlay function can call the root and its overlay.
// Nothing it reaches through the root can call into any overlay, its own
// included, since the manager is then already running one.
// The exception is a nested entry, a function #pragma nested names.
// It can be called while an overlay runs, directly from another overlay
// through its stub in the root, or through root functions.
// The manager, assembled with OV_NEST, then runs the two calls
// simultaneously.
// banks.c places the overlays and writes them.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gen.h"

// Where an overlay starts or ends in a file.
// From line on, definitions are in ovlP's overlay.
// A NULL ovlP, from #pragma endoverlay, puts them in none.
typedef struct OvlRange
{
    const char *fileP;
    int line;
    Overlay *ovlP;
    struct OvlRange *nextP;
} OvlRange;

static Window *gWindowsP = NULL;
static Window *gWindowTailP = NULL;
static Overlay *gOverlaysP = NULL;
static Overlay *gOverlayTailP = NULL;
static OvlRange *gRangesP = NULL;
static OvlRange *gRangeTailP = NULL;
static char *gReserveP = NULL;

// A #pragma resident(fn), which keeps fn in the root under automatic
// overlays.
typedef struct Resident
{
    const char *nameP;
    SrcLoc loc;
    struct Resident *nextP;
} Resident;

static Resident *gResidentsP = NULL;

// The #pragma nested(fn) lines, kept in the same form.
static Resident *gNestedP = NULL;

// The places #pragma drumtext names, in order.
static DtPlace *gDtPlacesP = NULL;
static DtPlace *gDtTailP = NULL;

static void resolveResidents(void);
static void resolveNested(void);
static void markStubs(void);
static int placeable(FuncInfo *fnP);

// Reading the pragmas.

// Returns pP moved past any spaces and tabs.
static const char *
skipBlanks(const char *pP)
{
    while( (*pP == ' ') || (*pP == '\t') )
    {
        pP++;
    }
    return pP;
}

// Returns nonzero when the line has nothing left but blanks.
static int
atEnd(const char *pP)
{
    pP = skipBlanks(pP);
    return ( (*pP == '\n') || (*pP == '\0') );
}

// Returns nonzero when textP starts with the word, not followed by a name
// char.
static int
isWord(const char *textP, const char *wordP)
{
size_t len;
char c;

    len = strlen(wordP);
    if( strncmp(textP, wordP, len) != 0 )
    {
        return 0;
    }
    c = textP[len];
    return !( ((c >= 'a') && (c <= 'z')) || ((c >= 'A') && (c <= 'Z')) || ((c >= '0') && (c <= '9')) || (c == '_') );
}

// Reads a name at *pPP into an interned string, moving past it.
// Returns NULL when there is none.
static const char *
readName(const char **pPP)
{
const char *startP;
const char *pP;

    pP = skipBlanks(*pPP);
    startP = pP;
    if( !( ((*pP >= 'a') && (*pP <= 'z')) || ((*pP >= 'A') && (*pP <= 'Z')) || (*pP == '_') ) )
    {
        return NULL;
    }
    while( ((*pP >= 'a') && (*pP <= 'z')) || ((*pP >= 'A') && (*pP <= 'Z')) || ((*pP >= '0') && (*pP <= '9')) || (*pP == '_') )
    {
        pP++;
    }
    *pPP = pP;
    return symIntern(startP, (int)(pP - startP));
}

// Reads a number at *pPP written as C writes it, 0 for octal and 0x for
// hex, moving past it.
// Returns nonzero when there is one.
static int
readNumber(const char **pPP, long *valueP)
{
const char *pP;
char *endP;

    pP = skipBlanks(*pPP);
    if( !((*pP >= '0') && (*pP <= '9')) )
    {
        return 0;
    }
    *valueP = strtol(pP, &endP, 0);
    *pPP = endP;
    return 1;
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

// Returns the window named nameP, or NULL.
static Window *
findWindow(const char *nameP)
{
Window *wP;

    for( wP = gWindowsP; wP; wP = wP->nextP )
    {
        if( wP->nameP == nameP )
        {
            return wP;
        }
    }
    return NULL;
}

// Returns the overlay named nameP, or NULL.
static Overlay *
findOverlay(const char *nameP)
{
Overlay *oP;

    for( oP = gOverlaysP; oP; oP = oP->nextP )
    {
        if( oP->nameP == nameP )
        {
            return oP;
        }
    }
    return NULL;
}

// Records that ovlP's overlay, or none for NULL, starts at loc.
static void
addRange(SrcLoc loc, Overlay *ovlP)
{
OvlRange *rP;

    rP = treeAlloc(sizeof(OvlRange));
    rP->fileP = loc.fileP;
    rP->line = loc.line;
    rP->ovlP = ovlP;
    if( gRangeTailP )
    {
        gRangeTailP->nextP = rP;
    }
    else
    {
        gRangesP = rP;
    }
    gRangeTailP = rP;
}

// Returns the overlay open at loc in its file, from the last range started
// before it, or NULL for none.
static Overlay *
openAt(SrcLoc loc)
{
OvlRange *rP;
Overlay *ovlP;

    ovlP = NULL;
    for( rP = gRangesP; rP; rP = rP->nextP )
    {
        if( (rP->fileP == loc.fileP) && (rP->line < loc.line) )
        {
            ovlP = rP->ovlP;
        }
    }
    return ovlP;
}

// Reads #pragma window(name, bank, first, last), with an optional twopass last.
// ovlCheck checks the bank against -banks and the other windows, once every
// pragma is read.
static void
windowPragma(SrcLoc loc, const char *pP)
{
static const char *const usageP = "#pragma window needs (name, bank, first, last), and may end in twopass";
const char *nameP;
Window *wP;
long bank;
long first;
long last;
int twopass;

    if( !expect(&pP, '(') || !(nameP = readName(&pP)) || !expect(&pP, ',') || !readNumber(&pP, &bank) || !expect(&pP, ',')
        || !readNumber(&pP, &first) || !expect(&pP, ',') || !readNumber(&pP, &last) )
    {
        diagError(loc, "%s", usageP);
        return;
    }
    twopass = 0;
    if( expect(&pP, ',') )
    {
        pP = skipBlanks(pP);
        if( !isWord(pP, "twopass") )
        {
            diagError(loc, "%s", usageP);
            return;
        }
        twopass = 1;
        pP += 7;
    }
    if( !expect(&pP, ')') || !atEnd(pP) )
    {
        diagError(loc, "%s", usageP);
        return;
    }
    if( findWindow(nameP) )
    {
        diagError(loc, "window '%s' is declared twice", nameP);
        return;
    }
    if( (bank < 0) || (bank > 15) )
    {
        diagError(loc, "#pragma window(%s): bank %ld; banks are 0 to 15", nameP, bank);
        return;
    }
    if( (first < 0) || (last > 07777) || (first > last) || ((last - first) < 2) )
    {
        diagError(loc, "#pragma window(%s): 0%lo to 0%lo is not a window; it needs at least 3 words, from 0 to 07777 of its bank",
                  nameP, first, last);
        return;
    }
    wP = treeAlloc(sizeof(Window));
    wP->nameP = nameP;
    wP->bank = (int)bank;
    wP->first = (int)first;
    wP->last = (int)last;
    wP->twopass = twopass;
    wP->loc = loc;
    if( gWindowTailP )
    {
        gWindowTailP->nextP = wP;
    }
    else
    {
        gWindowsP = wP;
    }
    gWindowTailP = wP;
}

// Reads #pragma overlay(name, window), then am1's modes persistent and
// reloadable in either order, each at most once.
// The functions defined after it in its file are the overlay's.
// Notes:
// - Its window can be declared later, or in another file.
static void
overlayPragma(SrcLoc loc, const char *pP)
{
static const char *const usageP = "#pragma overlay needs (name, window), and may end in persistent, reloadable or both";
const char *nameP;
const char *windowP;
Overlay *oP;
int persistent;
int reloadable;

    if( !expect(&pP, '(') || !(nameP = readName(&pP)) || !expect(&pP, ',') || !(windowP = readName(&pP)) )
    {
        diagError(loc, "%s", usageP);
        return;
    }
    persistent = 0;
    reloadable = 0;
    while( expect(&pP, ',') )
    {
        pP = skipBlanks(pP);
        if( isWord(pP, "persistent") && !persistent )
        {
            persistent = 1;
            pP += 10;
        }
        else if( isWord(pP, "reloadable") && !reloadable )
        {
            reloadable = 1;
            pP += 10;
        }
        else
        {
            diagError(loc, "%s", usageP);
            return;
        }
    }
    if( !expect(&pP, ')') || !atEnd(pP) )
    {
        diagError(loc, "%s", usageP);
        return;
    }
    if( findOverlay(nameP) )
    {
        diagError(loc, "overlay '%s' is declared twice", nameP);
        return;
    }
    if( openAt((SrcLoc){ loc.fileP, (loc.line + 1) }) )
    {
        diagError(loc, "#pragma overlay(%s) inside overlay '%s': overlays do not nest; end it with #pragma endoverlay first",
                  nameP, openAt((SrcLoc){ loc.fileP, (loc.line + 1) })->nameP);
        return;
    }
    oP = treeAlloc(sizeof(Overlay));
    oP->nameP = nameP;
    oP->windowNameP = windowP;
    oP->persistent = persistent;
    oP->reloadable = reloadable;
    oP->loc = loc;
    if( gOverlayTailP )
    {
        gOverlayTailP->nextP = oP;
    }
    else
    {
        gOverlaysP = oP;
    }
    gOverlayTailP = oP;
    addRange(loc, oP);
}

// Reads #pragma endoverlay.
// Definitions after it in its file are the root's.
static void
endPragma(SrcLoc loc, const char *pP)
{
    if( expect(&pP, '(') && !expect(&pP, ')') )
    {
        diagError(loc, "#pragma endoverlay takes nothing");
        return;
    }
    if( !atEnd(pP) )
    {
        diagError(loc, "unexpected text after #pragma endoverlay");
        return;
    }
    if( !openAt((SrcLoc){ loc.fileP, (loc.line + 1) }) )
    {
        diagError(loc, "#pragma endoverlay with no overlay open");
        return;
    }
    addRange(loc, NULL);
}

// Reads #pragma drumreserve(list), the tracks the overlays cannot use, as
// am1's %%drumreserve reads them, octal tracks and ranges, 0 to 37.
// Several are joined.
static void
reservePragma(SrcLoc loc, const char *pP)
{
const char *startP;
const char *endP;
size_t len;
size_t old;
char *newP;

    if( !expect(&pP, '(') )
    {
        diagError(loc, "#pragma drumreserve needs a list of drum tracks in parentheses, as am1's %%%%drumreserve has them");
        return;
    }
    startP = skipBlanks(pP);
    for( endP = startP; ((*endP >= '0') && (*endP <= '7')) || (*endP == '-') || (*endP == ',') || (*endP == ' ') || (*endP == '\t'); endP++ )
    {
    }
    pP = endP;
    if( (endP == startP) || !expect(&pP, ')') || !atEnd(pP) )
    {
        diagError(loc, "#pragma drumreserve needs a list of drum tracks in parentheses: octal tracks and ranges, 0 to 37");
        return;
    }
    while( (endP > startP) && ((endP[-1] == ' ') || (endP[-1] == '\t')) )
    {
        endP--;
    }
    len = (size_t)(endP - startP);
    old = gReserveP?strlen(gReserveP):0;
    newP = treeAlloc(old + len + 3);
    if( gReserveP )
    {
        strcpy(newP, gReserveP);
        strcat(newP, ", ");
    }
    strncat(newP, startP, len);
    gReserveP = newP;
}

// Returns nonzero when a place of the list from firstP up to newP, not
// itself, has newP's name.
static int
dtNamedBefore(DtPlace *firstP, DtPlace *newP)
{
DtPlace *pP;

    for( pP = firstP; pP != newP; pP = pP->nextP )
    {
        if( (pP->tagP == newP->tagP) && (pP->nameP == newP->nameP) )
        {
            return 1;
        }
    }
    return 0;
}

// Returns the place a pragma already names as tagP.nameP, or nameP alone
// when tagP is NULL, else NULL.
static DtPlace *
dtFind(const char *tagP, const char *nameP)
{
DtPlace *pP;

    for( pP = gDtPlacesP; pP; pP = pP->nextP )
    {
        if( (pP->tagP == tagP) && (pP->nameP == nameP) )
        {
            return pP;
        }
    }
    return NULL;
}

// Reads #pragma drumtext's places, whose string literals are kept on the
// drum, each tag.member for a struct's char * member or the name of a
// static char * object or array, and its min(N), for check.c to resolve.
// Notes:
// - The places go on the list only when the entire pragma reads, so a
//   misspelled place is only reported.
static void
drumTextPragma(SrcLoc loc, const char *pP)
{
DtPragma *dP;
DtPlace *firstP;
DtPlace *lastP;
DtPlace *newP;
const char *tagP;
const char *nameP;
long min;
int sawMin;

    if( !expect(&pP, '(') )
    {
        diagError(loc, "#pragma drumtext needs a list of places in parentheses: tag.member, an object's name, min(N)");
        return;
    }
    dP = treeAlloc(sizeof(DtPragma));
    dP->loc = loc;
    firstP = NULL;
    lastP = NULL;
    sawMin = 0;
    for( ;; )
    {
        nameP = readName(&pP);
        if( !nameP )
        {
            diagError(loc, "#pragma drumtext needs a list of places in parentheses: tag.member, an object's name, min(N)");
            return;
        }
        if( (strcmp(nameP, "min") == 0) && (*skipBlanks(pP) == '(') )
        {
            expect(&pP, '(');
            if( !readNumber(&pP, &min) || (min <= 0) || !expect(&pP, ')') )
            {
                diagError(loc, "#pragma drumtext's min needs a positive integer constant, min(N)");
                return;
            }
            if( sawMin )
            {
                diagError(loc, "#pragma drumtext gives min twice");
                return;
            }
            sawMin = 1;
            dP->min = min;
        }
        else
        {
            tagP = NULL;
            if( *skipBlanks(pP) == '.' )
            {
                expect(&pP, '.');
                tagP = nameP;
                nameP = readName(&pP);
                if( !nameP )
                {
                    diagError(loc, "#pragma drumtext needs a member's name after '%s.'", tagP);
                    return;
                }
            }
            newP = treeAlloc(sizeof(DtPlace));
            newP->tagP = tagP;
            newP->nameP = nameP;
            newP->pragmaP = dP;
            if( lastP )
            {
                lastP->nextP = newP;
            }
            else
            {
                firstP = newP;
            }
            lastP = newP;
        }
        if( expect(&pP, ')') )
        {
            break;
        }
        if( !expect(&pP, ',') )
        {
            diagError(loc, "#pragma drumtext needs a list of places in parentheses: tag.member, an object's name, min(N)");
            return;
        }
    }
    if( !atEnd(pP) )
    {
        diagError(loc, "unexpected text after #pragma drumtext");
        return;
    }
    if( !firstP )
    {
        diagError(loc, "#pragma drumtext names no place");
        return;
    }
    // A place named twice would have two pragmas' min.
    for( newP = firstP; newP; newP = newP->nextP )
    {
        if( dtFind(newP->tagP, newP->nameP) || ((newP != firstP) && dtNamedBefore(firstP, newP)) )
        {
            if( newP->tagP )
            {
                diagError(loc, "'%s.%s' is named by two #pragma drumtext places", newP->tagP, newP->nameP);
            }
            else
            {
                diagError(loc, "'%s' is named by two #pragma drumtext places", newP->nameP);
            }
            return;
        }
    }
    if( gDtTailP )
    {
        gDtTailP->nextP = firstP;
    }
    else
    {
        gDtPlacesP = firstP;
    }
    gDtTailP = lastP;
}

// Reads #pragma resident(fn), keeping fn and its callees in the root under
// automatic overlays, or, with nested set, #pragma nested(fn), a nested entry.
// ovlCheck resolves them, once every function is known.
static void
residentPragma(SrcLoc loc, const char *pP, int nested)
{
Resident *rP;
const char *nameP;

    if( !expect(&pP, '(') || !(nameP = readName(&pP)) || !expect(&pP, ')') || !atEnd(pP) )
    {
        diagError(loc, "#pragma %s needs (function)", nested?"nested":"resident");
        return;
    }
    rP = treeAlloc(sizeof(Resident));
    rP->nameP = nameP;
    rP->loc = loc;
    if( nested )
    {
        rP->nextP = gNestedP;
        gNestedP = rP;
    }
    else
    {
        rP->nextP = gResidentsP;
        gResidentsP = rP;
    }
}

// Reads textP, a #pragma line's text after "pragma", reporting errors at
// loc.
// Returns nonzero when it is one of the overlay pragmas.
int
ovlPragma(SrcLoc loc, const char *textP)
{
const char *pP;

    pP = skipBlanks(textP);
    if( isWord(pP, "resident") )
    {
        residentPragma(loc, pP + 8, 0);
        return 1;
    }
    if( isWord(pP, "nested") )
    {
        residentPragma(loc, pP + 6, 1);
        return 1;
    }
    if( isWord(pP, "window") )
    {
        windowPragma(loc, pP + 6);
        return 1;
    }
    if( isWord(pP, "overlay") )
    {
        overlayPragma(loc, pP + 7);
        return 1;
    }
    if( isWord(pP, "endoverlay") )
    {
        endPragma(loc, pP + 10);
        return 1;
    }
    if( isWord(pP, "drumreserve") )
    {
        reservePragma(loc, pP + 11);
        return 1;
    }
    if( isWord(pP, "drumtext") )
    {
        drumTextPragma(loc, pP + 8);
        return 1;
    }
    return 0;
}

// What the rest of c1 asks.

// Returns nonzero when the program declares an overlay, which takes it to
// the placement over several banks whatever its size.
int
ovlDeclared(void)
{
    return ( gOverlaysP != NULL );
}

// Returns nonzero when an overlay holds a reachable function.
// The program then has the manager, its start-up call and the overlay table.
int
ovlUsed(void)
{
Overlay *oP;

    for( oP = gOverlaysP; oP; oP = oP->nextP )
    {
        if( oP->used )
        {
            return 1;
        }
    }
    return 0;
}

// Returns the list of windows, NULL when there is none.
Window *
ovlWindows(void)
{
    return gWindowsP;
}

// Returns the list of overlays, NULL when there is none.
Overlay *
ovlOverlays(void)
{
    return gOverlaysP;
}

// Returns the #pragma drumreserve lists, joined, or NULL.
const char *
ovlDrumReserve(void)
{
    return gReserveP;
}

// Returns the places #pragma drumtext names, NULL for none.
DtPlace *
ovlDrumTextPlaces(void)
{
    return gDtPlacesP;
}

// Returns the operands of am1's %%ovcall for a call from callerP to calleeP,
// or NULL for a plain jsp, to a callee in the root or the caller's overlay,
// or through the callee's stub.
const char *
ovlCallText(FuncInfo *callerP, FuncInfo *calleeP)
{
char *textP;
size_t size;

    if( !calleeP->ovlP || (calleeP->ovlP == callerP->ovlP) || ovlStubCallee(callerP, calleeP) )
    {
        return NULL;
    }
    size = strlen(calleeP->ovlP->nameP) + strlen(calleeP->labelP) + 4;
    textP = treeAlloc(size);
    snprintf(textP, size, "%s, %s", calleeP->ovlP->nameP, calleeP->labelP);
    return textP;
}

// Returns calleeP when a call from callerP to it goes through its stub,
// F<n>v in its window bank's root, else NULL.
// Notes:
// - That is a call from code in an overlay, a copy's included, to a nested
//   entry in another overlay.
// - Only the root can make an %%ovcall, so the stub makes it.
FuncInfo *
ovlStubCallee(FuncInfo *callerP, FuncInfo *calleeP)
{
    if( !calleeP || !calleeP->nestedEntry || !calleeP->ovlP || (calleeP->ovlP == callerP->ovlP)
        || !(callerP->ovlP || callerP->copied) )
    {
        return NULL;
    }
    return calleeP;
}

// The checks.

// The path a search found, for its message.
#define MAX_NEST_PATH 1024
static FuncInfo *gNestPathP[MAX_NEST_PATH];
static int gNestDepth = 0;
static int gNestMark = 0;
static int *gNestSeenP = NULL;

// Finds a call into any overlay from fnP, a root function, through root
// functions, and returns nonzero on finding one, the path in gNestPathP.
// gNestSeenP stops the walk visiting a callee twice, so it ends on cycles.
static int
findNest(FuncInfo *fnP)
{
CallEdge *eP;

    if( (gNestDepth >= MAX_NEST_PATH) || (gNestSeenP[fnP->number] == gNestMark) )
    {
        return 0;
    }
    gNestSeenP[fnP->number] = gNestMark;
    gNestPathP[gNestDepth] = fnP;
    gNestDepth++;
    for( eP = fnP->callsP; eP; eP = eP->nextP )
    {
        if( eP->calleeP->ovlP && eP->calleeP->nestedEntry )
        {
            // A call to a nested entry is a nested call, which the manager
            // runs on top of the one running.
            continue;
        }
        if( eP->calleeP->ovlP )
        {
            gNestPathP[gNestDepth] = eP->calleeP;
            gNestDepth++;
            return 1;
        }
        if( findNest(eP->calleeP) )
        {
            return 1;
        }
    }
    gNestDepth--;
    return 0;
}

// Returns the path in gNestPathP after fromP, as "from -> a -> b -> f".
static const char *
nestText(FuncInfo *fromP)
{
char *textP;
size_t size;
int i;

    size = strlen(fromP->nameP) + 8;
    for( i = 0; i < gNestDepth; i++ )
    {
        size += strlen(gNestPathP[i]->nameP) + 4;
    }
    textP = treeAlloc(size);
    strcpy(textP, fromP->nameP);
    for( i = 0; i < gNestDepth; i++ )
    {
        strcat(textP, " -> ");
        strcat(textP, gNestPathP[i]->nameP);
    }
    return textP;
}

// Resolves the windows, puts each function in its overlay, and refuses what
// the overlay manager cannot do.
// Errors are reported, and the driver stops on gErrorCount.
void
ovlCheck(void)
{
FuncInfo *fnP;
CallEdge *eP;
Overlay *oP;
Window *wP;
Window *xP;
FuncInfo *lastP;
Resident *rP;

    resolveResidents();
    resolveNested();
    if( !gWindowsP && !gOverlaysP )
    {
        return;
    }
    for( wP = gWindowsP; wP; wP = wP->nextP )
    {
        // A window's bank is the machine's and c1's alike, since it is
        // neither the home bank nor bank 0, the two bankNumber exchanges.
        if( wP->bank == gHomeBank )
        {
            diagError(wP->loc, "#pragma window(%s): bank %d holds the start-up code and the run-time; a window goes in %s",
                      wP->nameP, gHomeBank, (gHomeBank > 0)?"another bank from 1 up":"bank 1 or above");
        }
        else if( !bankLasting(wP->bank) )
        {
            diagError(wP->loc, "#pragma window(%s): bank %d, but %s", wP->nameP, wP->bank, bankRange(wP->bank));
        }
        for( xP = gWindowsP; xP != wP; xP = xP->nextP )
        {
            if( (xP->bank == wP->bank) && (xP->first <= wP->last) && (wP->first <= xP->last) )
            {
                diagError(wP->loc, "#pragma window(%s) overlaps window '%s' in bank %d", wP->nameP, xP->nameP, wP->bank);
            }
        }
    }
    for( oP = gOverlaysP; oP; oP = oP->nextP )
    {
        oP->windowP = findWindow(oP->windowNameP);
        if( !oP->windowP )
        {
            diagError(oP->loc, "#pragma overlay(%s): no window '%s' is declared", oP->nameP, oP->windowNameP);
        }
    }

    // Each function defined while an overlay is open is in it.
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !fnP->defP )
        {
            continue;
        }
        fnP->ovlP = openAt(fnP->defP->loc);
        if( fnP->ovlP && fnP->reachable )
        {
            fnP->ovlP->used = 1;
        }
    }

    gNestSeenP = treeAlloc((gProgram.funcCount + 2) * sizeof(int));
    memset(gNestSeenP, 0, ((gProgram.funcCount + 2) * sizeof(int)));
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !fnP->reachable || !fnP->ovlP )
        {
            continue;
        }
        if( fnP == gProgram.mainP )
        {
            diagError(fnP->defP->loc, "main cannot be in an overlay (overlay '%s'): the root must call it", fnP->ovlP->nameP);
            continue;
        }
        if( fnP->atBreak )
        {
            // A break cannot wait on the drum, nor load over the code it
            // broke into.
            diagError(fnP->defP->loc, "'%s' is reached from the break handler and cannot be in overlay '%s'",
                      fnP->nameP, fnP->ovlP->nameP);
            fnP->ovlP = NULL;
            continue;
        }
        if( fnP->sigSet )
        {
            // A handler returning into a window another overlay had
            // replaced would need it loaded again.
            diagError(fnP->defP->loc, "'%s' is reached from a signal handler and cannot be in overlay '%s'",
                      fnP->nameP, fnP->ovlP->nameP);
            fnP->ovlP = NULL;
            continue;
        }
        if( fnP->addrTaken )
        {
            diagError(fnP->addrLoc, "the address of '%s' is taken, but it is in overlay '%s': only the root's %%%%ovcall can enter an overlay",
                      fnP->nameP, fnP->ovlP->nameP);
        }
        for( eP = fnP->callsP; eP; eP = eP->nextP )
        {
            if( eP->calleeP->ovlP )
            {
                if( (eP->calleeP->ovlP != fnP->ovlP) && !eP->calleeP->nestedEntry )
                {
                    diagError(eP->loc, "'%s' in overlay '%s' calls '%s' in overlay '%s': an overlay may call only the root and its own overlay",
                              fnP->nameP, fnP->ovlP->nameP, eP->calleeP->nameP, eP->calleeP->ovlP->nameP);
                }
                continue;
            }
            // A root callee that reaches any overlay would call the manager
            // while it runs this one, which the manager halts on with
            // ovErrNest.
            gNestMark++;
            gNestDepth = 0;
            if( findNest(eP->calleeP) )
            {
                lastP = gNestPathP[gNestDepth - 1];
                diagError(eP->loc, "'%s' in overlay '%s' reaches a call into overlay '%s' through the root: %s; the overlay manager runs one overlay at a time",
                          fnP->nameP, fnP->ovlP->nameP, lastP->ovlP->nameP, nestText(fnP));
            }
        }
    }
    for( rP = gNestedP; rP; rP = rP->nextP )
    {
        for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
        {
            if( fnP->nestedEntry && fnP->reachable && !fnP->ovlP && (strcmp(fnP->nameP, rP->nameP) == 0) )
            {
                diagWarning(rP->loc, "#pragma nested(%s): '%s' is in no overlay, so the pragma does nothing for it", rP->nameP,
                            fnP->nameP);
            }
        }
    }
    markStubs();
    if( gErrorCount == 0 )
    {
        ovlLoopWarnings();
    }
}

// Marks each nested entry another overlay's code calls, which then has a
// stub, as ovlStubCallee decides.
static void
markStubs(void)
{
FuncInfo *fnP;
CallEdge *eP;

    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !placeable(fnP) )
        {
            continue;
        }
        for( eP = fnP->callsP; eP; eP = eP->nextP )
        {
            if( ovlStubCallee(fnP, eP->calleeP) )
            {
                eP->calleeP->stubbed = 1;
            }
        }
    }
}

// Gives each #pragma nested its functions, as resolveResidents does, and
// refuses one in a cycle, since a nested entry's stub has one return word
// and its overlay one copy in the window, serving one call at a time.
static void
resolveNested(void)
{
Resident *rP;
FuncInfo *fnP;
int found;

    for( rP = gNestedP; rP; rP = rP->nextP )
    {
        found = 0;
        for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
        {
            // A break level's copy, made by callgraph.c, stays resident, as
            // the break handler's.
            if( !fnP->defP || (strcmp(fnP->nameP, rP->nameP) != 0) || (fnP->atBreak && fnP->twinP) )
            {
                continue;
            }
            found = 1;
            fnP->nestedEntry = 1;
            if( fnP->reachable && fnP->recursive )
            {
                diagError(rP->loc, "#pragma nested(%s): '%s' is recursive, and a nested entry cannot be in a cycle of calls", rP->nameP,
                          fnP->nameP);
            }
        }
        if( !found )
        {
            diagError(rP->loc, "#pragma nested(%s): no function '%s' is defined", rP->nameP, rP->nameP);
        }
    }
}

// Gives each #pragma resident its functions, every one of that name,
// including a static one in each file.
static void
resolveResidents(void)
{
Resident *rP;
FuncInfo *fnP;
int found;

    for( rP = gResidentsP; rP; rP = rP->nextP )
    {
        found = 0;
        for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
        {
            if( fnP->defP && (strcmp(fnP->nameP, rP->nameP) == 0) )
            {
                fnP->keepResident = 1;
                found = 1;
            }
        }
        if( !found )
        {
            diagError(rP->loc, "#pragma resident(%s): no function '%s' is defined", rP->nameP, rP->nameP);
        }
        else if( gOverlaysP )
        {
            diagError(rP->loc, "#pragma resident(%s) is for the overlays c1 makes, and this program declares its own (#pragma overlay)",
                      rP->nameP);
        }
    }
}

// Automatic overlays.
//
// When the program declares no overlay and its code does not fit, banks.c
// asks for a partition.
// It is what stays in the root, and an overlay for each other function the
// root calls, holding what that function reaches that is not in the root.
// A function reached from two overlays stays in the root, unless it is small
// and calls only the root, when it is copied into each.
// Anything a function in an overlay reaches through the root also stays in
// the root, so no call into an overlay is ever made while one runs.
// A nested entry is the exception to both rules.
// Unless something else keeps it resident, it roots an overlay of its own,
// whoever calls it, and the calls into it while an overlay runs are nested
// calls.
// These rules keep each cycle of recursive functions intact.
// One member in the root keeps every member there, and a cycle reached from
// two overlays is never copied, since its members call one another.
// banks.c then sizes the overlays and chooses the windows.
// It splits an overlay too big for its window by setting keepResident on
// the overlay's root function and asking again.

// A function at most this many words, calling only the root, is copied into
// each overlay that reaches it rather than kept in the root.
#define COPY_WORDS 040

static int gAutoMade = 0;
static int *gSeenP = NULL;
static int gSeenMark = 0;

// Returns nonzero when c1 made the overlays, the automatic overlays.
int
ovlAutomatic(void)
{
    return gAutoMade;
}

// Returns the words fnP's code takes in an overlay, with its pool.
// Its frame is not counted, since the frame stays in the root.
static int
codeWords(FuncInfo *fnP)
{
    return ( (fnP->words - layoutFrameWords(fnP)) + fnP->poolBound );
}

// Returns nonzero for a function the partition places, one defined in C,
// reached, and with its code in the program.
// Notes:
// - A function dropped because no written code names it (inlineDrop) is not
//   placed, since its call edges are calls never written.
//   As an automatic root it would make an overlay of the header alone, which
//   ad1 refuses, and its loops would be checked though they never run.
// - A function dropped because it is inlined at every call is placed.
//   Its body is in its callers, and its edges stand for them in the loop and
//   nesting checks.
//   Nothing is inlined in a program with automatic overlays, so this occurs
//   only with declared overlays.
static int
placeable(FuncInfo *fnP)
{
    return ( fnP->defP && fnP->reachable && !(fnP->dropped && (fnP->inlinedSites == 0)) );
}

// Forgets the last partition and its windows.
// The lists then hold nothing, since a program with automatic overlays
// declares none.
void
ovlAutoReset(void)
{
FuncInfo *fnP;

    gWindowsP = NULL;
    gWindowTailP = NULL;
    gOverlaysP = NULL;
    gOverlayTailP = NULL;
    gAutoMade = 0;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        fnP->ovlP = NULL;
        fnP->resident = 0;
        fnP->copied = 0;
        fnP->autoRootP = NULL;
        fnP->autoShared = 0;
        fnP->stubbed = 0;
    }
}

// Returns nonzero when fnP is a nested entry rooting its own automatic
// overlay, which the other overlays' rules stop at.
static int
ownRoot(FuncInfo *fnP)
{
    return ( fnP->nestedEntry && placeable(fnP) && !fnP->resident );
}

// Claims fnP, and what it reaches outside the root, for the overlay rooted
// at rootP.
// A function reached from two roots is marked shared.
static void
claim(FuncInfo *fnP, FuncInfo *rootP)
{
CallEdge *eP;

    if( !placeable(fnP) || fnP->resident || (gSeenP[fnP->number] == gSeenMark) || (ownRoot(fnP) && (fnP != rootP)) )
    {
        return;
    }
    gSeenP[fnP->number] = gSeenMark;
    if( !fnP->autoRootP )
    {
        fnP->autoRootP = rootP;
    }
    else if( fnP->autoRootP != rootP )
    {
        fnP->autoShared = 1;
    }
    for( eP = fnP->callsP; eP; eP = eP->nextP )
    {
        claim(eP->calleeP, rootP);
    }
}

// Keeps in the root fnP and everything it reaches.
// Returns nonzero when that changed anything.
static int
keepAll(FuncInfo *fnP)
{
CallEdge *eP;
int changed;

    if( !placeable(fnP) || (gSeenP[fnP->number] == gSeenMark) || ownRoot(fnP) )
    {
        return 0;
    }
    gSeenP[fnP->number] = gSeenMark;
    changed = !fnP->resident;
    fnP->resident = 1;
    for( eP = fnP->callsP; eP; eP = eP->nextP )
    {
        changed |= keepAll(eP->calleeP);
    }
    return changed;
}

// Returns nonzero when fnP is called from the root, or is a nested entry,
// so it roots an overlay.
static int
isAutoRoot(FuncInfo *fnP)
{
FuncInfo *callerP;
CallEdge *eP;

    if( !placeable(fnP) || fnP->resident )
    {
        return 0;
    }
    if( ownRoot(fnP) )
    {
        return 1;
    }
    for( callerP = gProgram.funcsP; callerP; callerP = callerP->nextP )
    {
        if( !placeable(callerP) || !callerP->resident )
        {
            continue;
        }
        for( eP = callerP->callsP; eP; eP = eP->nextP )
        {
            if( eP->calleeP == fnP )
            {
                return 1;
            }
        }
    }
    return 0;
}

// Returns nonzero when fnP can be copied into each overlay reaching it.
// It must be small, called only from overlays, and calling only the root.
static int
copyable(FuncInfo *fnP)
{
CallEdge *eP;

    if( fnP->addrTaken || isAutoRoot(fnP) || (codeWords(fnP) > COPY_WORDS) )
    {
        return 0;
    }
    for( eP = fnP->callsP; eP; eP = eP->nextP )
    {
        if( placeable(eP->calleeP) && !eP->calleeP->resident )
        {
            return 0;
        }
    }
    return 1;
}

// Adds fnP to the copies oP holds, once.
static void
addCopy(Overlay *oP, FuncInfo *fnP)
{
int i;

    for( i = 0; i < oP->copyCount; i++ )
    {
        if( oP->copiesPP[i] == fnP )
        {
            return;
        }
    }
    if( oP->copyCount >= oP->copyCap )
    {
        oP->copyCap = (oP->copyCap * 2) + 8;
        oP->copiesPP = realloc(oP->copiesPP, (oP->copyCap * sizeof(FuncInfo *)));
        if( !oP->copiesPP )
        {
            diagFatal("out of memory");
        }
    }
    oP->copiesPP[oP->copyCount] = fnP;
    oP->copyCount++;
}

// Puts in oP every function its root reaches outside the root.
// Those it alone reaches become its functions, and the copied ones its
// copies.
static void
gather(FuncInfo *fnP, Overlay *oP)
{
CallEdge *eP;

    if( !placeable(fnP) || fnP->resident || (gSeenP[fnP->number] == gSeenMark) || (ownRoot(fnP) && (fnP != oP->rootP)) )
    {
        return;
    }
    gSeenP[fnP->number] = gSeenMark;
    if( fnP->copied )
    {
        addCopy(oP, fnP);
        return;
    }
    fnP->ovlP = oP;
    for( eP = fnP->callsP; eP; eP = eP->nextP )
    {
        gather(eP->calleeP, oP);
    }
}

// Returns a new automatic overlay named nameP, added after the others.
static Overlay *
newOverlay(const char *nameP)
{
Overlay *oP;

    oP = treeAlloc(sizeof(Overlay));
    oP->nameP = nameP;
    oP->automatic = 1;
    oP->used = 1;
    if( gOverlayTailP )
    {
        oP->index = gOverlayTailP->index + 1;
        gOverlayTailP->nextP = oP;
    }
    else
    {
        gOverlaysP = oP;
    }
    gOverlayTailP = oP;
    return oP;
}

// Partitions the program, whose words and poolBound are measured, sets each
// function's resident, copied and ovlP, and makes the overlays without windows.
// Returns how many overlays there are.
int
ovlPartition(void)
{
FuncInfo *fnP;
CallEdge *eP;
Overlay *oP;
int changed;
int count;

    ovlAutoReset();
    if( !gSeenP )
    {
        gSeenP = treeAlloc((gProgram.funcCount + 2) * sizeof(int));
        memset(gSeenP, 0, ((gProgram.funcCount + 2) * sizeof(int)));
    }
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( placeable(fnP) )
        {
            fnP->resident = (fnP->keepResident || (fnP == gProgram.mainP) || fnP->addrTaken);
        }
    }
    do
    {
        changed = 0;
        for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
        {
            fnP->autoRootP = NULL;
            fnP->autoShared = 0;
            fnP->copied = 0;
        }

        // Each function the root calls claims what it reaches, and so does
        // each nested entry, which can be called only from overlays.
        for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
        {
            if( ownRoot(fnP) )
            {
                gSeenMark++;
                claim(fnP, fnP);
            }
            if( !placeable(fnP) || !fnP->resident )
            {
                continue;
            }
            for( eP = fnP->callsP; eP; eP = eP->nextP )
            {
                if( placeable(eP->calleeP) && !eP->calleeP->resident )
                {
                    gSeenMark++;
                    claim(eP->calleeP, eP->calleeP);
                }
            }
        }

        // A function reached from two overlays is copied into each, or kept
        // in the root.
        for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
        {
            if( !placeable(fnP) || fnP->resident || !fnP->autoShared )
            {
                continue;
            }
            if( copyable(fnP) )
            {
                fnP->copied = 1;
            }
            else
            {
                fnP->resident = 1;
                changed = 1;
            }
        }

        // What an overlay's function reaches through the root stays there,
        // or its call into an overlay would nest in the manager.
        for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
        {
            if( !placeable(fnP) || fnP->resident )
            {
                continue;
            }
            for( eP = fnP->callsP; eP; eP = eP->nextP )
            {
                if( placeable(eP->calleeP) && eP->calleeP->resident )
                {
                    gSeenMark++;
                    changed |= keepAll(eP->calleeP);
                }
            }
        }
    } while( changed );

    // An overlay for each function the root calls, named by its label,
    // which is unique.
    count = 0;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( isAutoRoot(fnP) && !fnP->ovlP )
        {
            oP = newOverlay(fnP->labelP);
            oP->rootP = fnP;
            gSeenMark++;
            gather(fnP, oP);
            count++;
        }
    }
    markStubs();
    gAutoMade = (count > 0);
    return count;
}

// Adds an automatic window and returns it.
Window *
ovlAddWindow(const char *nameP, int bank, int first, int last)
{
Window *wP;

    wP = treeAlloc(sizeof(Window));
    wP->nameP = nameP;
    wP->bank = bank;
    wP->first = first;
    wP->last = last;
    wP->automatic = 1;
    if( gWindowTailP )
    {
        gWindowTailP->nextP = wP;
    }
    else
    {
        gWindowsP = wP;
    }
    gWindowTailP = wP;
    return wP;
}

// The loops.
//
// Each loop of a root function is kept with the overlays a pass of it can
// load, called in it directly or through root functions.
// Two of them in one window can evict each other on every pass.

typedef struct LoopSet
{
    Node *loopP;
    unsigned char *ovlsP;       // by overlay index, nonzero when it can load
    struct LoopSet *nextP;
} LoopSet;

static int gOvlCount = 0;
static unsigned char **gLoadsPP = NULL;

// Counts the overlays and indexes them.
static void
indexOverlays(void)
{
Overlay *oP;

    gOvlCount = 0;
    for( oP = gOverlaysP; oP; oP = oP->nextP )
    {
        oP->index = gOvlCount;
        gOvlCount++;
    }
}

// Returns the overlays a call to root function fnP can load, kept per
// function.
static unsigned char *
loadsOf(FuncInfo *fnP)
{
unsigned char *setP;
unsigned char *subP;
CallEdge *eP;
int i;

    if( gLoadsPP[fnP->number] )
    {
        return gLoadsPP[fnP->number];
    }
    setP = treeAlloc(gOvlCount + 1);
    memset(setP, 0, (gOvlCount + 1));
    gLoadsPP[fnP->number] = setP;
    for( eP = fnP->callsP; eP; eP = eP->nextP )
    {
        if( eP->calleeP->ovlP )
        {
            setP[eP->calleeP->ovlP->index] = 1;
        }
        else if( placeable(eP->calleeP) && !eP->calleeP->copied )
        {
            subP = loadsOf(eP->calleeP);
            for( i = 0; i < gOvlCount; i++ )
            {
                setP[i] |= subP[i];
            }
        }
    }
    return setP;
}

// Returns the loops of root functions, each with the overlays it can load.
// A loop that can load fewer than two has its loopP set to NULL.
static LoopSet *
findLoops(void)
{
LoopSet *listP;
LoopSet *lP;
FuncInfo *fnP;
CallEdge *eP;
unsigned char *subP;
int count;
int i;

    indexOverlays();
    gLoadsPP = treeAlloc((gProgram.funcCount + 2) * sizeof(unsigned char *));
    memset(gLoadsPP, 0, ((gProgram.funcCount + 2) * sizeof(unsigned char *)));
    listP = NULL;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !placeable(fnP) || fnP->ovlP || fnP->copied )
        {
            continue;
        }
        for( eP = fnP->callsP; eP; eP = eP->nextP )
        {
            if( !eP->loopP )
            {
                continue;
            }
            for( lP = listP; lP && (lP->loopP != eP->loopP); lP = lP->nextP )
            {
            }
            if( !lP )
            {
                lP = treeAlloc(sizeof(LoopSet));
                lP->loopP = eP->loopP;
                lP->ovlsP = treeAlloc(gOvlCount + 1);
                memset(lP->ovlsP, 0, (gOvlCount + 1));
                lP->nextP = listP;
                listP = lP;
            }
            if( eP->calleeP->ovlP )
            {
                lP->ovlsP[eP->calleeP->ovlP->index] = 1;
            }
            else if( eP->calleeP->defP && !eP->calleeP->copied )
            {
                subP = loadsOf(eP->calleeP);
                for( i = 0; i < gOvlCount; i++ )
                {
                    lP->ovlsP[i] |= subP[i];
                }
            }
        }
    }
    // Keep only those with two or more.
    for( lP = listP; lP; lP = lP->nextP )
    {
        count = 0;
        for( i = 0; i < gOvlCount; i++ )
        {
            count += lP->ovlsP[i];
        }
        if( count < 2 )
        {
            lP->loopP = NULL;
        }
    }
    return listP;
}

// Nested calls.
//
// While an overlay runs, its code can reach a nested entry of another
// overlay, directly or through the root, and that entry's code can reach
// another, every one of them running simultaneously.
// A call that loads an overlay into the window of one still running evicts
// it, and the return reads it again.

// What one overlay's run can load, by overlay index.
// Each entry holds the first call found loading that overlay, with its
// path.
typedef struct NestLoad
{
    CallEdge *edgeP;            // the call, NULL when it loads none
    const char *pathP;          // "f -> g -> h", from the running function
} NestLoad;

static NestLoad *gLoadP = NULL;
static int gLoadCount = 0;
static int *gWalkSeenP = NULL;
static int gWalkMark = 0;

// Returns the path in gNestPathP, then calleeP, as "f -> g -> h".
static const char *
pathText(FuncInfo *calleeP)
{
char *textP;
size_t size;
int i;

    size = strlen(calleeP->nameP) + 8;
    for( i = 0; i < gNestDepth; i++ )
    {
        size += strlen(gNestPathP[i]->nameP) + 4;
    }
    textP = treeAlloc(size);
    textP[0] = '\0';
    for( i = 0; i < gNestDepth; i++ )
    {
        strcat(textP, gNestPathP[i]->nameP);
        strcat(textP, " -> ");
    }
    strcat(textP, calleeP->nameP);
    return textP;
}

// Walks what fnP reaches while overlay runP runs, recording in gLoadP each
// other overlay loaded by a call into it from code outside it.
// The walk goes on into the overlays it loads, whose calls run while runP does.
static void
nestWalk(FuncInfo *fnP, Overlay *runP)
{
CallEdge *eP;
FuncInfo *calleeP;
Overlay *toP;

    if( !placeable(fnP) || (gWalkSeenP[fnP->number] == gWalkMark) || (gNestDepth >= MAX_NEST_PATH) )
    {
        return;
    }
    gWalkSeenP[fnP->number] = gWalkMark;
    gNestPathP[gNestDepth] = fnP;
    gNestDepth++;
    for( eP = fnP->callsP; eP; eP = eP->nextP )
    {
        calleeP = eP->calleeP;
        toP = calleeP->ovlP;
        // The message names the earliest such call in its file, of those
        // found.
        if( toP && (toP != fnP->ovlP) && (toP != runP)
            && (!gLoadP[toP->index].edgeP
                || ((gLoadP[toP->index].edgeP->loc.fileP == eP->loc.fileP) && (eP->loc.line < gLoadP[toP->index].edgeP->loc.line))) )
        {
            gLoadP[toP->index].edgeP = eP;
            gLoadP[toP->index].pathP = pathText(calleeP);
        }
        nestWalk(calleeP, runP);
    }
    gNestDepth--;
}

// Fills gLoadP for runP's run, from each of its functions and copies.
static void
walkOverlay(Overlay *runP)
{
FuncInfo *fnP;
int i;

    if( gLoadCount < (gOvlCount + 1) )
    {
        gLoadCount = gOvlCount + 1;
        gLoadP = treeAlloc(gLoadCount * sizeof(NestLoad));
    }
    memset(gLoadP, 0, (gLoadCount * sizeof(NestLoad)));
    if( !gWalkSeenP )
    {
        gWalkSeenP = treeAlloc((gProgram.funcCount + 2) * sizeof(int));
        memset(gWalkSeenP, 0, ((gProgram.funcCount + 2) * sizeof(int)));
    }
    gWalkMark++;
    gNestDepth = 0;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->ovlP == runP )
        {
            nestWalk(fnP, runP);
        }
    }
    for( i = 0; i < runP->copyCount; i++ )
    {
        nestWalk(runP->copiesPP[i], runP);
    }
}

// Returns nonzero when some overlay's run can load another.
static int
anyNestedLoad(void)
{
Overlay *oP;
int i;

    if( !gNestedP )
    {
        return 0;
    }
    indexOverlays();
    for( oP = gOverlaysP; oP; oP = oP->nextP )
    {
        walkOverlay(oP);
        for( i = 0; i < gOvlCount; i++ )
        {
            if( gLoadP[i].edgeP )
            {
                return 1;
            }
        }
    }
    return 0;
}

// Returns the most calls into overlays running simultaneously on a chain
// from fnP, counting each call into an overlay from code outside it.
// Notes:
// - The result is memoized by the call graph's components in depthP, -1
//   for one not yet known.
//   firstPP and nextPP list each component's members.
// - No cycle holds a call into an overlay.
//   A cycle in one overlay calls within it.
//   One through the root into an overlay is refused, by ovlCheck for an
//   overlay function and by resolveNested for a nested entry.
static int
chainDepth(FuncInfo *fnP, int *depthP, FuncInfo **firstPP, FuncInfo **nextPP)
{
FuncInfo *mP;
CallEdge *eP;
int best;
int d;
int c;

    c = fnP->component;
    if( (c <= 0) || (c > gProgram.funcCount) )
    {
        return 0;
    }
    if( depthP[c] >= 0 )
    {
        return depthP[c];
    }
    depthP[c] = 0;
    best = 0;
    for( mP = firstPP[c]; mP; mP = nextPP[mP->number] )
    {
        for( eP = mP->callsP; eP; eP = eP->nextP )
        {
            d = ( (eP->calleeP->ovlP && (eP->calleeP->ovlP != mP->ovlP))?1:0 );
            if( eP->calleeP->component != c )
            {
                d += chainDepth(eP->calleeP, depthP, firstPP, nextPP);
            }
            if( d > best )
            {
                best = d;
            }
        }
    }
    depthP[c] = best;
    return best;
}

// Returns the most calls into overlays that can run simultaneously, the
// manager's OV_NEST, counted from main, a call through a pointer reaching
// every address-taken function, and 1 or 0 when the overlays never nest.
// Notes:
// - The functions #pragma atstart names run before main, never with it, so
//   the deepest of their chains and main's chain is the depth.
// - The atexit functions run inside exit, which can be called that deep.
int
ovlNestDepth(void)
{
FuncInfo **firstPP;
FuncInfo **nextPP;
FuncInfo *fnP;
int *depthP;
int count;
int depth;
int d;
int c;
int i;

    if( !gOverlaysP || !gProgram.mainP )
    {
        return 0;
    }
    count = gProgram.funcCount + 2;
    depthP = treeAlloc(count * sizeof(int));
    firstPP = treeAlloc(count * sizeof(FuncInfo *));
    nextPP = treeAlloc(count * sizeof(FuncInfo *));
    memset(firstPP, 0, (count * sizeof(FuncInfo *)));
    memset(nextPP, 0, (count * sizeof(FuncInfo *)));
    for( c = 0; c < count; c++ )
    {
        depthP[c] = -1;
    }
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        c = fnP->component;
        if( fnP->reachable && (c > 0) && (c < count) && (fnP->number < count) )
        {
            nextPP[fnP->number] = firstPP[c];
            firstPP[c] = fnP;
        }
    }
    depth = chainDepth(gProgram.mainP, depthP, firstPP, nextPP);
    for( i = 0; i < gProgram.atStartCount; i++ )
    {
        d = chainDepth(gProgram.atStartPP[i], depthP, firstPP, nextPP);
        if( d > depth )
        {
            depth = d;
        }
    }
    if( gProgram.atexitP )
    {
        depth += chainDepth(gProgram.atexitP, depthP, firstPP, nextPP);
    }
    return depth;
}

// Returns nonzero when oP's code is written in c1's form alone, or its
// pragma says reloadable.
// Notes:
// - c1 does not know what an overlay's __asm words do, so an overlay
//   holding __asm is read again only when its pragma says reloadable.
// - It looks at the generated code, so it answers after generation.
static int
plainCode(Overlay *oP)
{
FuncInfo *fnP;
Insn *iP;
int i;

    if( oP->reloadable )
    {
        return 1;
    }
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->ovlP != oP )
        {
            continue;
        }
        for( iP = fnP->codeP; iP; iP = iP->nextP )
        {
            if( !iP->deleted && iP->raw )
            {
                return 0;
            }
        }
    }
    for( i = 0; i < oP->copyCount; i++ )
    {
        for( iP = oP->copiesPP[i]->codeP; iP; iP = iP->nextP )
        {
            if( !iP->deleted && iP->raw )
            {
                return 0;
            }
        }
    }
    return 1;
}

// Returns nonzero when oP is written reloadable.
// In a program whose overlays nest, every overlay c1 writes is, but one
// holding __asm only when its pragma says so.
int
ovlReloadable(Overlay *oP)
{
    return ( (ovlNestDepth() > 1) && plainCode(oP) );
}

// Returns the reason a resident nested entry is kept in the root, for its
// warning.
static const char *
keptReason(FuncInfo *fnP)
{
Resident *rP;

    if( fnP == gProgram.mainP )
    {
        return "it is main";
    }
    if( fnP->atBreak )
    {
        return "the break handler reaches it";
    }
    if( fnP->sigSet )
    {
        return "a signal handler reaches it";
    }
    if( fnP->addrTaken )
    {
        return "its address is taken";
    }
    if( fnP->pin >= 0 )
    {
        return "#pragma bank places it";
    }
    for( rP = gResidentsP; rP; rP = rP->nextP )
    {
        if( strcmp(rP->nameP, fnP->nameP) == 0 )
        {
            return "#pragma resident names it";
        }
    }
    if( fnP->keepResident == KEEP_ASM )
    {
        return "its __asm names data outside its overlay's bank";
    }
    if( fnP->keepResident == KEEP_UNIT )
    {
        return "its __asm names an am1 file's label outside its overlay's bank";
    }
    return "its overlay does not fit in a window";
}

// Returns the place of the #pragma nested that named the nested entry eP
// calls, for a warning at its line, or eP's line when none did.
static SrcLoc
nestedPragmaLoc(CallEdge *eP)
{
Resident *rP;

    for( rP = gNestedP; rP; rP = rP->nextP )
    {
        if( strcmp(rP->nameP, eP->calleeP->nameP) == 0 )
        {
            return rP->loc;
        }
    }
    return eP->loc;
}

// Gives the share warning once for each overlay toP that a nested call can
// load over overlays still running in its window.
// The warning is at the line of the pragma naming the entry called, and
// lists the running overlays.
// sharesP[toP * count + oP] is set when toP can be loaded over oP.
// Notes:
// - A warning for each call would name the same overlays once for every
//   chain, over a hundred lines for a large program.
//   ovlMapNestLoads lists each call in -map instead.
static void
shareWarnings(const char *sharesP, CallEdge **edgePP)
{
Overlay *toP;
Overlay *oP;
char *listP;
size_t size;
int n;

    for( toP = gOverlaysP; toP; toP = toP->nextP )
    {
        size = 1;
        n = 0;
        for( oP = gOverlaysP; oP; oP = oP->nextP )
        {
            if( sharesP[(toP->index * gOvlCount) + oP->index] )
            {
                size += strlen(oP->nameP) + 2;
                n++;
            }
        }
        if( n == 0 )
        {
            continue;
        }
        listP = treeAlloc(size);
        listP[0] = '\0';
        for( oP = gOverlaysP; oP; oP = oP->nextP )
        {
            if( sharesP[(toP->index * gOvlCount) + oP->index] )
            {
                if( listP[0] )
                {
                    strcat(listP, ", ");
                }
                strcat(listP, oP->nameP);
            }
        }
        diagWarning(nestedPragmaLoc(edgePP[toP->index]), "#pragma nested(%s): a call may load overlay '%s' over %d overlay%s still running in window '%s' (%s): each such call reads '%s' from the drum, and its return the running one again; -map lists the calls",
                    edgePP[toP->index]->calleeP->nameP, toP->nameP, n, (n == 1)?"":"s", toP->windowP->nameP, listP, toP->nameP);
    }
}

// Writes -map's lines for nested calls that can load an overlay over one
// still running in its window, for each running overlay, with each such
// overlay, the chain and the call's line.
void
ovlMapNestLoads(void)
{
Overlay *oP;
Overlay *toP;
int i;

    if( ovlNestDepth() < 2 )
    {
        return;
    }
    indexOverlays();
    for( oP = gOverlaysP; oP; oP = oP->nextP )
    {
        if( !oP->used || !oP->windowP )
        {
            continue;
        }
        walkOverlay(oP);
        for( toP = gOverlaysP; toP; toP = toP->nextP )
        {
            i = toP->index;
            if( gLoadP[i].edgeP && (toP->windowP == oP->windowP) )
            {
                printf("  overlay %s may be loaded over %s, running in window %s: %s, %s:%d\n", toP->nameP, oP->nameP,
                       oP->windowP->nameP, gLoadP[i].pathP, gLoadP[i].edgeP->loc.fileP, gLoadP[i].edgeP->loc.line);
            }
        }
    }
}

// Checks the placed program's nested calls, once the windows are chosen and
// the code generated.
// Notes:
// - Under automatic overlays, a nested entry kept resident is warned of,
//   since the pragma then does nothing.
// - A call that can load an overlay into the window of one still running is
//   warned of by shareWarnings, since each such call reads both from the
//   drum.
// - Such a call is refused when the running overlay is not reloadable,
//   which the manager would halt on with ovErrNest.
void
ovlNestChecks(void)
{
Resident *rP;
FuncInfo *fnP;
Overlay *oP;
Overlay *toP;
CallEdge **edgePP;
char *sharesP;
int i;

    if( gAutoMade )
    {
        for( rP = gNestedP; rP; rP = rP->nextP )
        {
            for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
            {
                if( fnP->nestedEntry && placeable(fnP) && fnP->resident && (strcmp(fnP->nameP, rP->nameP) == 0) )
                {
                    diagWarning(rP->loc, "#pragma nested(%s): '%s' stays in the root, since %s, so the pragma does nothing for it",
                                rP->nameP, fnP->nameP, keptReason(fnP));
                }
            }
        }
    }
    if( ovlNestDepth() < 2 )
    {
        return;
    }
    indexOverlays();
    sharesP = treeAlloc((gOvlCount * gOvlCount) + 1);
    memset(sharesP, 0, ((gOvlCount * gOvlCount) + 1));
    edgePP = treeAlloc((gOvlCount + 1) * sizeof(CallEdge *));
    memset(edgePP, 0, ((gOvlCount + 1) * sizeof(CallEdge *)));
    for( oP = gOverlaysP; oP; oP = oP->nextP )
    {
        if( !oP->used || !oP->windowP )
        {
            continue;
        }
        walkOverlay(oP);
        for( toP = gOverlaysP; toP; toP = toP->nextP )
        {
            i = toP->index;
            if( !gLoadP[i].edgeP || (toP->windowP != oP->windowP) )
            {
                continue;
            }
            if( plainCode(oP) )
            {
                sharesP[(i * gOvlCount) + oP->index] = 1;
                if( !edgePP[i] )
                {
                    edgePP[i] = gLoadP[i].edgeP;
                }
            }
            else if( oP->automatic )
            {
                diagError(gLoadP[i].edgeP->loc, "this call may load overlay '%s' over overlay '%s', still running in window '%s': %s; '%s' holds __asm, so c1 cannot read it again on the return",
                          toP->nameP, oP->nameP, oP->windowP->nameP, gLoadP[i].pathP, oP->nameP);
            }
            else
            {
                diagError(gLoadP[i].edgeP->loc, "this call may load overlay '%s' over overlay '%s', still running in window '%s': %s; '%s' holds __asm, so it is read again on the return only when its #pragma overlay says reloadable",
                          toP->nameP, oP->nameP, oP->windowP->nameP, gLoadP[i].pathP, oP->nameP);
            }
        }
    }
    shareWarnings(sharesP, edgePP);
}

// Returns nonzero when some loop can load two automatic overlays, or some
// overlay's run can load another, either of which a second window keeps
// apart.
int
ovlNeedTwoWindows(void)
{
LoopSet *lP;

    for( lP = findLoops(); lP; lP = lP->nextP )
    {
        if( lP->loopP )
        {
            return 1;
        }
    }
    return anyNestedLoad();
}

// Returns nonzero when oP is the overlay a nested entry roots.
static int
nestedOverlay(Overlay *oP)
{
    return ( oP->rootP && oP->rootP->nestedEntry );
}

// Puts oP in the window of the two where it clashes with fewest overlays
// already placed, the first on a tie, as it has the most room.
// Notes:
// - It clashes with those sharing a loop with it and, by loadsP, those
//   whose run can load it or its run can load.
// - loadsP is by overlay index, gOvlCount entries a row.
static void
assignOne(Overlay *oP, LoopSet *listP, const unsigned char *loadsP, Window *firstP, Window *secondP)
{
LoopSet *lP;
Overlay *xP;
int clash[2];

    clash[0] = 0;
    clash[1] = 0;
    for( lP = listP; lP; lP = lP->nextP )
    {
        if( !lP->loopP || !lP->ovlsP[oP->index] )
        {
            continue;
        }
        for( xP = gOverlaysP; xP; xP = xP->nextP )
        {
            if( (xP != oP) && xP->windowP && lP->ovlsP[xP->index] )
            {
                clash[(xP->windowP == firstP)?0:1]++;
            }
        }
    }
    for( xP = gOverlaysP; loadsP && xP; xP = xP->nextP )
    {
        if( (xP != oP) && xP->windowP
            && (loadsP[(xP->index * gOvlCount) + oP->index] || loadsP[(oP->index * gOvlCount) + xP->index]) )
        {
            clash[(xP->windowP == firstP)?0:1]++;
        }
    }
    oP->windowP = (clash[1] < clash[0])?secondP:firstP;
    oP->windowNameP = oP->windowP->nameP;
}

// Puts each automatic overlay in a window, all in firstP when secondP is
// NULL, else where it shares a loop with fewest overlays, the first on a tie.
// Notes:
// - A nested entry's overlay goes after the others, once the overlays whose
//   runs load it are placed.
// - It goes in the window holding fewest of those and of those it loads,
//   so in the other window when they all share one.
void
ovlAssignWindows(Window *firstP, Window *secondP)
{
LoopSet *listP;
Overlay *oP;
Overlay *xP;
unsigned char *loadsP;
int ready;
int left;
int i;

    listP = findLoops();
    for( oP = gOverlaysP; oP; oP = oP->nextP )
    {
        oP->windowP = NULL;
    }
    loadsP = NULL;
    if( secondP && gNestedP )
    {
        loadsP = treeAlloc((gOvlCount * gOvlCount) + 1);
        memset(loadsP, 0, ((gOvlCount * gOvlCount) + 1));
        for( oP = gOverlaysP; oP; oP = oP->nextP )
        {
            walkOverlay(oP);
            for( i = 0; i < gOvlCount; i++ )
            {
                loadsP[(oP->index * gOvlCount) + i] = (gLoadP[i].edgeP != NULL);
            }
        }
    }
    for( oP = gOverlaysP; oP; oP = oP->nextP )
    {
        if( !secondP )
        {
            oP->windowP = firstP;
            oP->windowNameP = firstP->nameP;
        }
        else if( !(loadsP && nestedOverlay(oP)) )
        {
            assignOne(oP, listP, loadsP, firstP, secondP);
        }
    }
    if( !loadsP )
    {
        return;
    }
    do
    {
        // The next placed is the first nested overlay whose loaders are all
        // placed, else the first left.
        left = 0;
        for( oP = gOverlaysP; oP; oP = oP->nextP )
        {
            left += !oP->windowP;
        }
        for( oP = gOverlaysP; oP; oP = oP->nextP )
        {
            if( oP->windowP )
            {
                continue;
            }
            ready = 1;
            for( xP = gOverlaysP; xP; xP = xP->nextP )
            {
                if( !xP->windowP && (xP != oP) && loadsP[(xP->index * gOvlCount) + oP->index] )
                {
                    ready = 0;
                }
            }
            if( ready )
            {
                break;
            }
        }
        if( !oP )
        {
            for( oP = gOverlaysP; oP && oP->windowP; oP = oP->nextP )
            {
            }
        }
        if( oP )
        {
            assignOne(oP, listP, loadsP, firstP, secondP);
        }
    } while( left > 1 );
}

// Warns of each loop that can load two overlays sharing a window, since
// every pass can then read both from the drum.
void
ovlLoopWarnings(void)
{
LoopSet *lP;
Overlay *oP;
Overlay *xP;
int done;

    for( lP = findLoops(); lP; lP = lP->nextP )
    {
        if( !lP->loopP )
        {
            continue;
        }
        done = 0;
        for( oP = gOverlaysP; oP && !done; oP = oP->nextP )
        {
            if( !lP->ovlsP[oP->index] || !oP->windowP )
            {
                continue;
            }
            for( xP = oP->nextP; xP && !done; xP = xP->nextP )
            {
                if( lP->ovlsP[xP->index] && (xP->windowP == oP->windowP) )
                {
                    diagWarning(lP->loopP->loc, "this loop may load overlays '%s' and '%s', which share window '%s': each pass may read both from the drum",
                                oP->nameP, xP->nameP, oP->windowP->nameP);
                    done = 1;
                }
            }
        }
    }
}
