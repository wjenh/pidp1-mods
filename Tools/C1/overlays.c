// overlays.c - c1's drum overlays.
// It reads the pragmas that declare windows and overlays, puts each function
// in its overlay, and checks the overlay manager's rules on the call graph,
// so that what the manager would halt on (ovErrNest) is refused at compile
// time instead.
// It also makes the automatic overlays when a program declares none.
//
// An overlay's code runs in its window, read from the drum by the manager
// (Am1Includes/DRUM/overlay.ac) when the root calls it by am1's %%ovcall.
// Only one overlay is ever in a call chain.
// An overlay function may call the root and its overlay, and nothing it
// reaches through the root may call into any overlay, its own included,
// since the manager is then already running one.
// banks.c places the overlays and writes them.

#include <stdlib.h>
#include <string.h>

#include "gen.h"

// Where an overlay starts or ends in a file.
// From line on, definitions are in ovlP's overlay, or in none for NULL
// (#pragma endoverlay).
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

static void resolveResidents(void);

// Reading the pragmas.

static const char *skipBlanks(const char *pP)
{
    while( (*pP == ' ') || (*pP == '\t') )
    {
        pP++;
    }
    return pP;
}

// Nonzero when the line has nothing left but blanks.
static int atEnd(const char *pP)
{
    pP = skipBlanks(pP);
    return ( (*pP == '\n') || (*pP == '\0') );
}

// Nonzero when textP starts with the word, not followed by a name char.
static int isWord(const char *textP, const char *wordP)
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

// Read a name at *pPP into an interned string, moving past it; NULL when
// there is none.
static const char *readName(const char **pPP)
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

// Read a number written as C writes it (0 for octal, 0x for hex) at *pPP,
// moving past it.
// Returns nonzero when there is one.
static int readNumber(const char **pPP, long *valueP)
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

// Expect the character c at *pPP, moving past it.
static int expect(const char **pPP, char c)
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

static Window *findWindow(const char *nameP)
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

static Overlay *findOverlay(const char *nameP)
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

static void addRange(SrcLoc loc, Overlay *ovlP)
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

// The overlay open at loc in its file, from the last range started before
// it; NULL for none.
static Overlay *openAt(SrcLoc loc)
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

// #pragma window(name, bank, first, last) or (name, bank, first, last,
// twopass).
// ovlCheck checks the bank against -banks and the other windows, once every
// pragma is read.
static void windowPragma(SrcLoc loc, const char *pP)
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

// #pragma overlay(name, window) or (name, window, persistent).
// The functions defined after it in its file are the overlay's.
// Its window may be declared later, or in another file.
static void overlayPragma(SrcLoc loc, const char *pP)
{
    static const char *const usageP = "#pragma overlay needs (name, window), and may end in persistent";
    const char *nameP;
    const char *windowP;
    Overlay *oP;
    int persistent;

    if( !expect(&pP, '(') || !(nameP = readName(&pP)) || !expect(&pP, ',') || !(windowP = readName(&pP)) )
    {
        diagError(loc, "%s", usageP);
        return;
    }
    persistent = 0;
    if( expect(&pP, ',') )
    {
        pP = skipBlanks(pP);
        if( !isWord(pP, "persistent") )
        {
            diagError(loc, "%s", usageP);
            return;
        }
        persistent = 1;
        pP += 10;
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

// #pragma endoverlay.
// Definitions after it in its file are the root's.
static void endPragma(SrcLoc loc, const char *pP)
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

// #pragma drumreserve(list), the tracks the overlays may not use, as am1's
// %%drumreserve reads them (octal tracks and ranges, 0 to 37).
// Several are joined.
static void reservePragma(SrcLoc loc, const char *pP)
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

// #pragma resident(fn), which keeps fn and what it calls in the root under
// automatic overlays.
// ovlCheck resolves it, once every function is known.
static void residentPragma(SrcLoc loc, const char *pP)
{
    Resident *rP;
    const char *nameP;

    if( !expect(&pP, '(') || !(nameP = readName(&pP)) || !expect(&pP, ')') || !atEnd(pP) )
    {
        diagError(loc, "#pragma resident needs (function)");
        return;
    }
    rP = treeAlloc(sizeof(Resident));
    rP->nameP = nameP;
    rP->loc = loc;
    rP->nextP = gResidentsP;
    gResidentsP = rP;
}

// Read textP, a #pragma line's text after "pragma", reporting errors at loc.
// Returns nonzero when it is one of the overlay pragmas.
int ovlPragma(SrcLoc loc, const char *textP)
{
    const char *pP;

    pP = skipBlanks(textP);
    if( isWord(pP, "resident") )
    {
        residentPragma(loc, pP + 8);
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
    return 0;
}

// What the rest of c1 asks.

// Nonzero when the program declares an overlay, which takes it to the
// placement over several banks whatever its size.
int ovlDeclared(void)
{
    return ( gOverlaysP != NULL );
}

// Nonzero when an overlay holds a reachable function.
// The program then has the manager, its start-up call and the overlay table.
int ovlUsed(void)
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

Window *ovlWindows(void)
{
    return gWindowsP;
}

Overlay *ovlOverlays(void)
{
    return gOverlaysP;
}

// The #pragma drumreserve lists, joined, or NULL.
const char *ovlDrumReserve(void)
{
    return gReserveP;
}

// The operands of am1's %%ovcall for a call from callerP to calleeP.
// NULL when the call is a plain jsp, as it is when the callee is in the root
// or in the caller's overlay.
const char *ovlCallText(FuncInfo *callerP, FuncInfo *calleeP)
{
    char *textP;
    size_t size;

    if( !calleeP->ovlP || (calleeP->ovlP == callerP->ovlP) )
    {
        return NULL;
    }
    size = strlen(calleeP->ovlP->nameP) + strlen(calleeP->labelP) + 4;
    textP = treeAlloc(size);
    snprintf(textP, size, "%s, %s", calleeP->ovlP->nameP, calleeP->labelP);
    return textP;
}

// The checks.

// The path a search found, for its message.
#define MAX_NEST_PATH 1024
static FuncInfo *gNestPathP[MAX_NEST_PATH];
static int gNestDepth = 0;
static int gNestMark = 0;
static int *gNestSeenP = NULL;

// From fnP, a root function, find a call into any overlay through root
// functions.
// Returns nonzero on finding one, with gNestPathP holding the path to the
// overlay's function.
// gNestSeenP keeps the walk from visiting a callee twice, so it ends on the
// call graph's cycles (recursion) too.
static int findNest(FuncInfo *fnP)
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

// The path in gNestPathP after fromP, as "from -> a -> b -> f".
static const char *nestText(FuncInfo *fromP)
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

// Resolve the windows, put each function in its overlay, and refuse what
// the overlay manager cannot do.
// Errors are reported; the driver stops on gErrorCount.
void ovlCheck(void)
{
    FuncInfo *fnP;
    CallEdge *eP;
    Overlay *oP;
    Window *wP;
    Window *xP;
    FuncInfo *lastP;

    resolveResidents();
    if( !gWindowsP && !gOverlaysP )
    {
        return;
    }
    for( wP = gWindowsP; wP; wP = wP->nextP )
    {
        if( wP->bank == 0 )
        {
            diagError(wP->loc, "#pragma window(%s): bank 0 holds the start-up code and the run-time; a window goes in bank 1 or above",
                      wP->nameP);
        }
        else if( wP->bank >= gBankCount )
        {
            diagError(wP->loc, "#pragma window(%s): bank %d, but the program has banks 0 to %d (-banks)", wP->nameP, wP->bank,
                      (gBankCount - 1));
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
                if( eP->calleeP->ovlP != fnP->ovlP )
                {
                    diagError(eP->loc, "'%s' in overlay '%s' calls '%s' in overlay '%s': an overlay may call only the root and its own overlay",
                              fnP->nameP, fnP->ovlP->nameP, eP->calleeP->nameP, eP->calleeP->ovlP->nameP);
                }
                continue;
            }
            // A root callee that reaches any overlay would call the manager
            // while it runs this one, which it halts on (ovErrNest).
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
    if( gErrorCount == 0 )
    {
        ovlLoopWarnings();
    }
}

// Give each #pragma resident its functions, every one of that name,
// including a static one in each file.
static void resolveResidents(void)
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
// Anything a function in an overlay reaches through the root stays in the
// root too, so no call into an overlay is ever made while one runs.
// These rules keep each cycle of recursive functions whole.
// One member in the root keeps every member there, and a cycle reached from
// two overlays is never copied, since its members call one another.
// banks.c then sizes the overlays, chooses the windows, and splits an
// overlay too big for its window by keeping its root function resident
// (keepResident) and asking again.

// A function at most this many words, calling only the root, is copied into
// each overlay that reaches it rather than kept in the root.
#define COPY_WORDS 040

static int gAutoMade = 0;
static int *gSeenP = NULL;
static int gSeenMark = 0;

// Nonzero when c1 made the overlays (automatic overlays).
int ovlAutomatic(void)
{
    return gAutoMade;
}

// The words fnP's code takes in an overlay, with its pool.
// Its frame is not counted, since the frame stays in the root.
static int codeWords(FuncInfo *fnP)
{
    return ( (fnP->words - layoutFrameWords(fnP)) + fnP->poolBound );
}

// Nonzero for a function the partition places, one defined in C and reached.
static int placeable(FuncInfo *fnP)
{
    return ( fnP->defP && fnP->reachable );
}

// Forget the last partition and its windows.
// The lists then hold nothing, since a program with automatic overlays
// declares none.
void ovlAutoReset(void)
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
    }
}

// Claim fnP, and what it reaches outside the root, for the overlay rooted
// at rootP.
// A function reached from two roots is marked shared.
static void claim(FuncInfo *fnP, FuncInfo *rootP)
{
    CallEdge *eP;

    if( !placeable(fnP) || fnP->resident || (gSeenP[fnP->number] == gSeenMark) )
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

// Keep in the root fnP and everything it reaches.
// Returns nonzero when that changed anything.
static int keepAll(FuncInfo *fnP)
{
    CallEdge *eP;
    int changed;

    if( !placeable(fnP) || (gSeenP[fnP->number] == gSeenMark) )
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

// Nonzero when fnP is called from the root, so it roots an overlay.
static int isAutoRoot(FuncInfo *fnP)
{
    FuncInfo *callerP;
    CallEdge *eP;

    if( !placeable(fnP) || fnP->resident )
    {
        return 0;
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

// Nonzero when fnP may be copied into each overlay reaching it.
// It must be small, called only from overlays, and calling only the root.
static int copyable(FuncInfo *fnP)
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

// Add fnP to the copies oP holds, once.
static void addCopy(Overlay *oP, FuncInfo *fnP)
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

// Put in oP every function its root reaches outside the root.
// Those it alone reaches become its functions, and the copied ones its
// copies.
static void gather(FuncInfo *fnP, Overlay *oP)
{
    CallEdge *eP;

    if( !placeable(fnP) || fnP->resident || (gSeenP[fnP->number] == gSeenMark) )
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

static Overlay *newOverlay(const char *nameP)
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

// Partition the program, its functions measured (words and poolBound).
// Sets each function's resident, copied and ovlP, and makes the overlays,
// their windows not yet chosen.
// Returns how many overlays there are.
int ovlPartition(void)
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

        // Each function the root calls claims what it reaches.
        for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
        {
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

        // One reached from two overlays is copied into each, or kept.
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
    gAutoMade = (count > 0);
    return count;
}

Window *ovlAddWindow(const char *nameP, int bank, int first, int last)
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
// Each loop of a root function is kept with the overlays a pass of it may
// load, called in it directly or through root functions.
// Two of them in one window may evict each other on every pass.

typedef struct LoopSet
{
    Node *loopP;
    unsigned char *ovlsP;       // by overlay index, nonzero when it may load
    struct LoopSet *nextP;
} LoopSet;

static int gOvlCount = 0;
static unsigned char **gLoadsPP = NULL;

// Count the overlays and index them.
static void indexOverlays(void)
{
    Overlay *oP;

    gOvlCount = 0;
    for( oP = gOverlaysP; oP; oP = oP->nextP )
    {
        oP->index = gOvlCount;
        gOvlCount++;
    }
}

// The overlays a call to root function fnP may load, kept per function.
static unsigned char *loadsOf(FuncInfo *fnP)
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
        else if( eP->calleeP->defP && !eP->calleeP->copied )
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

// The loops of root functions that may load two overlays or more.
static LoopSet *findLoops(void)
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

// Nonzero when some loop may load two automatic overlays, which a second
// window keeps apart.
int ovlNeedTwoWindows(void)
{
    LoopSet *lP;

    for( lP = findLoops(); lP; lP = lP->nextP )
    {
        if( lP->loopP )
        {
            return 1;
        }
    }
    return 0;
}

// Put each automatic overlay in a window, all in firstP when secondP is
// NULL.
// Otherwise each goes where it shares a loop with the fewest overlays
// already there, the first window on a tie, as it has the most room.
void ovlAssignWindows(Window *firstP, Window *secondP)
{
    LoopSet *listP;
    LoopSet *lP;
    Overlay *oP;
    Overlay *xP;
    int clash[2];
    int w;

    listP = findLoops();
    for( oP = gOverlaysP; oP; oP = oP->nextP )
    {
        oP->windowP = NULL;
    }
    for( oP = gOverlaysP; oP; oP = oP->nextP )
    {
        oP->windowNameP = firstP->nameP;
        oP->windowP = firstP;
        if( !secondP )
        {
            continue;
        }
        clash[0] = 0;
        clash[1] = 0;
        for( lP = listP; lP; lP = lP->nextP )
        {
            if( !lP->loopP || !lP->ovlsP[oP->index] )
            {
                continue;
            }
            for( xP = gOverlaysP; xP != oP; xP = xP->nextP )
            {
                if( lP->ovlsP[xP->index] )
                {
                    clash[(xP->windowP == firstP)?0:1]++;
                }
            }
        }
        w = (clash[1] < clash[0])?1:0;
        oP->windowP = w?secondP:firstP;
        oP->windowNameP = oP->windowP->nameP;
    }
}

// Warn of each loop that may load two overlays sharing a window, since every
// pass may then read both from the drum.
void ovlLoopWarnings(void)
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
