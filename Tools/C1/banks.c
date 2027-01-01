// banks.c - c1's placement over several banks.
//
// A program that does not fit in bank 0 or one that asks for banks with
// #pragma bank or -spread is generated again where its code would change
// (genAgainForBanks) and placed here.
// Each entire function goes in one bank with its frame and its jump tables
// packed first-fit in call-graph order into banks 1 and up.
// Each data object and string goes in the bank of most of its users when it has room.
// A data object of SPAN_WORDS or more goes after the code from the start
// of the lowest empty banks crossing from one into the next.
// A smaller one that #pragma bank pins above bank 0 has its words held in
// its bank before the code is packed and is written after the code.
// One that an __asm names has its words held in the bank of the function the
// __asm is in as that function is placed.
// Every placement takes the lowest banks it can, a program needs only as
// many banks as it uses.
// Bank 0 keeps the start-up code, the run-time, and whatever is pinned there.
// Once a first placement has been assembled and bank 0's end measured, its
// free room takes the entire program when it fits else the functions that
// gain most by reaching the run-time directly and the data they use (fillZero).
// A function moves alone or as a group with the callers and callees that
// gain only if it is in bank 0 (fillGroup).
// A program with no room in banks 1 and up is placed with bank 0 open to what
// finds none above before overlays are made for it (bankPlaceOpen).
//
// The code is the same whatever its bank.
// A reference to a symbol in another bank, "lac g", is written
// "lac i [g:B]", one word and one pool word.
// An address used as a value, "[g]" or "law g", gets its bank, "[g:B]" or "lac [g:B]".
// A constant address in another bank, "lac 020005", is written the same way,
// "lac i [020005]" (ir.c, irConstOperand).
// A function's size is known before it is placed and its pool grows by at most one
// word for each distinct operand that names another bank's symbol or address (poolBound).
// The only exception, an indirect through a static word ("lac i c_p") is
// never generated for multiple banks (gen.c, pointerWordOf).
// jda reaches only its bank so each bank whose code reads chars has a copy of bytes.am1.
//
// The decimal conversions, fconv.am1, reference nothing outside themselves.
// In a program placed by this they are one unit in the lowest bank from 1 up
// with room after the program, as the file system's library is, and every
// reference to them carries that bank number.
// The break level's copy of them if a handler also calls them is another unit placed after main's.
//
// The drum text, the string literals #pragma drumtext keeps on the drum, is
// packed here into text overlays.
// __c1_dtfetch reads each into a half of one window, __dtw, at the top of
// the root region of the lowest bank from 1 up with room.
// The text overlays follow the code's in the overlay table's bank.
//
// The uninitialized data is zeroed and under -restartable the initialized data restored
// from tables of runs in bank 0, __zruns and __rruns, which the start-up code
// walks under C1_RUNS (crt0.am1).
//
// A program with a home bank H (#pragma homebank, -homebank) starts in H,
// and bank 0 is for the programs it loads.
// Here such a program has H and bank 0 exchanged.
// Bank 0 in this file's tables is the machine's H and H is the machine's bank 0,
// so all of the above applies.
// Every other bank is itself.
// bankNumber makes the exchange, both ways, where a pragma's bank is read
// and where a bank is written or shown.
// The machine's bank 0 gets only what #pragma bank(0) and #pragma address put there,
// so the choices of a bank ask bankMayTake.

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "am1unit.h"
#include "factor.h"
#include "frames.h"
#include "gen.h"
#include "opt.h"
#include "placed.h"
#include "sizes.h"
#include "types.h"

#define BANK_WORDS 010000
// A data object this big starts at the beginning of an empty bank and can
// run on into the next ones, so its pieces' addresses are known.
#define SPAN_WORDS 04000
#define NAME_HASH 1024
// The recursion stack's words when #pragma stack names none.
#define STACK_LEAST 0400
// Bank 0's last word for the program.
// The read-in loader starts after it.
#define ZERO_END 07751
// Placements with bank 0's room shrunk by what its tables grew, before the
// fill gives way to the first placement (bankPlace).
#define FILL_TRIES 4
// The words by which the program generated again for several banks can be
// smaller than the bank 0 generation it follows, which inlinedCannotFit
// gives away.
// The difference is a word or so from string tails known (genAgainForBanks).
// In 1,059 measured builds it was never smaller, and up to 9 words larger.
#define REGEN_MARGIN 64
// The words of code, frames, data and strings, before the passes, over
// which a program is generated for several banks at once (bankPlan).
// The largest program found to fit bank 0 was 5,533.
#define PLAN_WORDS 6144
// The same words after the passes at which bank 0 may still hold the
// program, once the space rewrites have run (bankPlanCheck).
// The largest found to fit was 3,860.
#define PLAN_ZERO 5120
// A bound on the words of a bank's copy of bytes.am1, before c1 has
// measured it.
#define BYTES_MOST 0200
// The PDP-1D's memory crosspoint serves each group of four banks to one
// requester a cycle, so a drum transfer into a window outside banks 0 to 3
// never holds up the overlay manager waiting for it in bank 0.
// An automatic window goes in another group than the start-up code's when
// one there has room.
#define GROUP_BANKS 4
// The fewest words a bank must have left for a window (autoWindows).
#define WINDOW_LEAST 3

int gBankCount = MAX_BANKS;
int gBankOption = 0;
int gBankSpread = 0;
int gHomeBank = 0;
int gBankMap = 0;
int gBankFill = 1;
int gBankFillGroups = 1;

// #pragma banks(n)'s count, 0 when no file gives one, and the first one's
// place, which the error for a different count shows.
static int gBanksPragma = 0;
static SrcLoc gBanksPragmaLoc;
// Set once the program's files are read, so a package's pragma is refused.
static int gBanksClosed = 0;
// Set when the pragma's count is the one used, so a message about the limit
// names the pragma.
static int gBanksByPragma = 0;

// -homebank's bank, and #pragma homebank's with the first one's place, each
// -1 when it is not given.
// Bank 0 given is not the same as none, since -homebank 0 overrides the
// pragma.
static int gHomeOption = -1;
static int gHomePragma = -1;
static SrcLoc gHomePragmaLoc;

// A #pragma bank.
// From its line on in its file, definitions go to bank, -1 for bank(auto).
typedef struct Pragma
{
    const char *fileP;
    int line;
    int bank;
    struct Pragma *nextP;
} Pragma;

// What a symbol of the generated am1 is, for its bank.
typedef enum NameKind
{
    NK_FUNC,
    NK_DATA,
    NK_STRING
} NameKind;

typedef struct NameEntry
{
    const char *nameP;
    NameKind kind;
    void *objP;                 // the FuncInfo, DataInfo or StrObj
    struct NameEntry *nextP;
} NameEntry;

// A string literal, as placed.
typedef struct StrObj
{
    int index;
    const char *labelP;
    int words;
    int bank;
    int users[MAX_BANKS];
} StrObj;

// A data object, as placed, users counting the references from each bank's
// code.
typedef struct DataObj
{
    DataInfo *dataP;
    int words;                  // the object's words
    int stream;                 // with its -restartable copy after it
    int users[MAX_BANKS];
    int asmBank;                // 1 + the bank of the first __asm word
                                // naming it, 0 for none
    int asmHeld;                // its words are counted there already
    int asmWalk;                // the last asmDataOf walk that met it
} DataObj;

typedef struct Bank
{
    int used;                   // words given out, pool bounds included
    int bytes;                  // it holds a copy of bytes.am1
    DataObj *spanP;             // the spanning object whose piece starts it
    int spanFrom;               // that piece's first word in its stream
    int spanWords;              // the piece's words
    int origin;                 // where its root words start
    int limit;                  // the root words it can hold, BANK_WORDS
                                // or its largest gap between its windows
    int table;                  // it holds the overlay table, %%ovtable
    int fsLib;                  // it holds the file system's library
    int fconv;                  // it holds the decimal conversions
    int fconvBreak;             // it holds their break level's copy
    int sigTable;               // it holds the signal handlers' save table
    int unit;                   // it holds the am1 files on the command line
    int stack;                  // the recursion stack's words at the top of
                                // its root region, which limit leaves out
} Bank;

static Pragma *gPragmasP = NULL;
static Pragma *gPragmaTailP = NULL;
static int gAnyPin = 0;
static NameEntry *gNames[NAME_HASH];
static FuncInfo **gFuncByNumP = NULL;
static int gFuncByNumCount = 0;
static FuncInfo **gOrderP = NULL;
static int gOrderCount = 0;
static DataObj *gObjsP = NULL;
static int gObjCount = 0;
static StrObj *gStrsP = NULL;
static int gStrCount = 0;
static Bank gBanks[MAX_BANKS];
static int gBytesWords = 0;
// The file system's library's words as am1 measured them, 0 when the
// program does not reach it.
static int gFsWords = 0;
// The decimal conversions' (fconv.am1) words as am1 measured them, 0 when
// the program does not reach them or -banks 1 keeps them in bank 0, and the
// bank the placement gives them.
static int gFcvWords = 0;
static int gFcvBank = 0;
// The bank the placement gives the break level's copy of the conversions,
// the same file renamed, so gFcvWords words, placed as main's are.
static int gFcvBreakBank = 0;
// The signal handlers' save table's words (gen.c's genWriteSigTable),
// measured in each placement, 0 when the program does not reach signal or
// -banks 1 keeps it in bank 0, and the bank the placement gives it, placed
// as the decimal conversions are.
static int gSgtWords = 0;
static int gSgtBank = 0;
// The am1 files on the command line, one unit of words as am1 measured
// them, 0 for none, and the bank the placement gives it, -1 until then.
// An __asm word names its labels bare, 12-bit addresses, so it goes in the
// bank of the first code placed that names it (placeUnitWith).
static int gUnitWords = 0;
static int gUnitBank = -1;
static int gNameErrors = 0;
// For automatic overlays, a first placement is a trial whose "no room" is
// not reported (gQuietRoom) but noted (gNoRoom), apart from any other
// failure (gOtherFail).
// Then each partition is placed with its overlays' windows chosen last
// (gAutoPhase), and an overlay split for its window asks for another
// partition (gAutoRedo).
static int gQuietRoom = 0;
// The first "no room" of the placement being made, kept in a trial and "" for
// none (roomLine).
// gTrialRoomP is the last trial's while automatic overlays are made, NULL
// otherwise, and gTrialTold is nonzero once it is shown (roomTell).
static const char *gRoomTextP = "";
static const char *gTrialRoomP = NULL;
static int gTrialTold = 0;

// #pragma stack's signals with fewer words than the saved words is
// refused once (stackSignalsCheck).
static int gStackSignalsTold = 0;
static int gNoRoom = 0;
static int gOtherFail = 0;
static int gAutoPhase = 0;
static int gAutoRedo = 0;
// Nonzero when the automatic windows are chosen in every bank by room alone,
// because a choice out of the start-up code's group had no room for them
// (autoWindows).
static int gWindowsLow = 0;
// The spanning data is placed before the code, as the retry of a program
// that does not fit with it after (place).
static int gSpanFirst = 0;
// The bank the recursion stack is in, -1 for none.
// In bank 0 it follows bank 0's words, from the label __stack (placeStack).
static int gStackIn = -1;

// One run of the heap's words, placed by placeHeap.
// A run that starts after its bank's other words starts at a label written
// there, __hb, or __hz in bank 0, whose address only am1 knows.
// Any other run starts at a number.
typedef struct HeapRun
{
    int bank;                   // the bank it starts in
    int label;                  // it starts at the bank's label
    int first;                  // else its first word's full address
    int words;                  // a sized run's words, from its start
    int end;                    // else the full address of the word after
                                // its last, -1 for a sized run
    int lastBank;               // the bank its last word is in
} HeapRun;

static HeapRun gHeapRuns[MAX_BANKS + 1];
static int gHeapRunCount = 0;

// Bank 0's free room.
// gZeroRoom is the words the fill can add to bank 0, -1 for the first
// placement, which leaves bank 0 as it is.
// The first placement's figures are gZeroBase, gZeroData and gZeroTables.
// gZeroBase is the words it gave out in bank 0, what #pragma bank(0) puts
// there, and gZeroData those of its data.
// gZeroTables is the words of the tables of runs bank 0 holds for every bank.
// gZeroHeld is the words of that data a fill placement has still to place
// there, which the fill leaves to it.
static int gZeroRoom = -1;
static int gZeroBase = 0;
static int gZeroData = 0;
static int gZeroTables = 0;
static int gZeroHeld = 0;
// How a placement opens bank 0 to what has no room above.
// OPEN_REST puts there what is left once the fill and the banks above have
// taken what they can, and OPEN_FIRST fills bank 0 before those banks.
typedef enum ZeroOpen
{
    OPEN_NOT,
    OPEN_REST,
    OPEN_FIRST
} ZeroOpen;

static ZeroOpen gZeroOpen = OPEN_NOT;
// Nonzero in the placement made only to measure bank 0 (bankPlaceMeasure).
// Each data object above bank 0 takes one word there, and so do the stack and
// the heap, so a program they leave no room for can be assembled.
// It can take every bank there is, since it is never run, and
// gMeasuredCount is the banks the program can use, 0 outside it.
static int gMeasuring = 0;
static int gMeasuredCount = 0;
// Nonzero when the last placement failed for want of room alone, unreported,
// and bank 0 can be opened to the program (bankOpenWanted).
static int gOpenWanted = 0;
int gBankOpenGuess = 0;
// By order index (gOrderP), nonzero when the fill chose the function for
// bank 0.
static char *gChosenP = NULL;

// The overlay table's words, as reserveTable reserves them, 0 without it.
static int gTableWords = 0;

// The drum text, packed by bankDrumTextPack.
// gDtTextsPP holds its distinct literals, and gDtOrderP their order, longest
// first.
// Literal i is in text overlay gDtOvlP[i], from 0, at word gDtOffP[i] after
// the overlay's header, in a window of 2 * gDtB words.
// gDtUsedP[j] is the words text overlay j holds.
// A mark is 0400000 + (overlay << gDtShift) + word.
// gDtBank is the window's bank in the placement, -1 for none, and gDtFirst
// its first word.
int gBankDtStamp = 0;
static StrLit **gDtTextsPP = NULL;
static int *gDtOrderP = NULL;
static int *gDtOvlP = NULL;
static int *gDtOffP = NULL;
static int *gDtUsedP = NULL;
static int gDtCount = 0;
static int gDtOverlays = 0;
static int gDtB = 0;
static int gDtShift = 0;
static int gDtBank = -1;
static int gDtFirst = 0;

// A reference between two functions, by their order indexes, in each one's
// list, with the instruction's weight, counted once each way.
typedef struct FillEdge
{
    int other;
    long weight;
    struct FillEdge *nextP;
} FillEdge;

// The pragmas.

// Records #pragma banks(count), read at loc, its count already checked to
// be 1 to 16.
// Notes:
// - The same count again is accepted, in any of the program's files.
//   A different count is an error at its pragma, and the message shows where
//   the first one is.
// - A package's file is refused, since a package does not know the machine it
//   will run on.
void
bankCountPragma(SrcLoc loc, int count)
{
    if( gBanksClosed )
    {
        diagError(loc, "#pragma banks(%d): only the program's own files give the machine's banks, not a package's", count);
        return;
    }
    if( gBanksPragma == 0 )
    {
        gBanksPragma = count;
        gBanksPragmaLoc = loc;
        return;
    }
    if( count == gBanksPragma )
    {
        return;
    }
    if( gBanksPragmaLoc.fileP && loc.fileP && (strcmp(gBanksPragmaLoc.fileP, loc.fileP) == 0) )
    {
        diagError(loc, "#pragma banks(%d): the banks are given already as %d, at line %d", count, gBanksPragma,
                  gBanksPragmaLoc.line);
    }
    else
    {
        diagError(loc, "#pragma banks(%d): the banks are given already as %d, at line %d of %s", count, gBanksPragma,
                  gBanksPragmaLoc.line, gBanksPragmaLoc.fileP);
    }
}

// Combines #pragma banks with -banks once the program's files are read.
// The smaller count is used.
// Notes:
// - The pragma states the machine the program was written for.
//   The command line can lower that limit but not raise it.
// - A pragma in a file read after this call is refused.
// - With the two equal, the messages name -banks, the setting given for this
//   build.
// - Calling it again changes nothing.
void
bankCountJoin(void)
{
    gBanksClosed = 1;
    if( (gBanksPragma > 0) && ((gBankOption == 0) || (gBanksPragma < gBankOption)) )
    {
        gBankCount = gBanksPragma;
        gBanksByPragma = 1;
    }
}

// Returns what sets the program's banks, for a message.
// That is "#pragma banks" when the pragma's count is used, else "-banks".
const char *
bankCountSource(void)
{
    return ( gBanksByPragma?"#pragma banks":"-banks" );
}

// Returns the setting used as it is written, "#pragma banks(n)" or
// "-banks n", for a message.
// The text is in a static buffer, overwritten by the next call.
const char *
bankCountSetting(void)
{
static char text[24];

    if( gBanksByPragma )
    {
        snprintf(text, sizeof(text), "#pragma banks(%d)", gBankCount);
    }
    else
    {
        snprintf(text, sizeof(text), "-banks %d", gBankCount);
    }
    return text;
}

// Returns nonzero once the program's files are read, when a file read after
// them is a package's or the library's.
int
bankFilesRead(void)
{
    return gBanksClosed;
}

// Records -homebank's bank, already checked to be 0 to 15.
void
bankHomeOption(int bank)
{
    gHomeOption = bank;
}

// Records #pragma homebank(bank), read at loc, its bank already checked to be
// 0 to 15.
// Notes:
// - The same bank again is accepted, and a different one is an error, as
//   #pragma banks does.
// - A package's file is refused, since the program chooses where it lives.
void
bankHomePragma(SrcLoc loc, int bank)
{
    if( gBanksClosed )
    {
        diagError(loc, "#pragma homebank(%d): only the program's own files give the home bank, not a package's", bank);
        return;
    }
    if( gHomePragma < 0 )
    {
        gHomePragma = bank;
        gHomePragmaLoc = loc;
        return;
    }
    if( bank == gHomePragma )
    {
        return;
    }
    if( gHomePragmaLoc.fileP && loc.fileP && (strcmp(gHomePragmaLoc.fileP, loc.fileP) == 0) )
    {
        diagError(loc, "#pragma homebank(%d): the home bank is given already as %d, at line %d", bank, gHomePragma,
                  gHomePragmaLoc.line);
    }
    else
    {
        diagError(loc, "#pragma homebank(%d): the home bank is given already as %d, at line %d of %s", bank, gHomePragma,
                  gHomePragmaLoc.line, gHomePragmaLoc.fileP);
    }
}

// Sets the home bank from -homebank and #pragma homebank, once
// bankCountJoin has set the program's banks.
// Returns nonzero when the bank cannot be used, reported.
// Notes:
// - The command line's bank is used when it is given, 0 included.
// - A home bank of 0 is where a program starts anyway, so it changes
//   nothing.
int
bankHomeJoin(void)
{
int bank;

    bank = ( (gHomeOption >= 0)?gHomeOption:gHomePragma );
    if( bank <= 0 )
    {
        return 0;
    }
    if( bank >= gBankCount )
    {
        if( gHomeOption >= 0 )
        {
            fprintf(stderr, "c1: -homebank %d: %s\n", bank, bankRange(bank));
        }
        else
        {
            diagError(gHomePragmaLoc, "#pragma homebank(%d): %s", bank, bankRange(bank));
        }
        return 1;
    }
    gHomeBank = bank;
    return 0;
}

// Exchanges the banks the #pragma bank lines name, once every file of the
// program is read, when there is a home bank.
// Notes:
// - A pragma naming the home bank asks for nothing in a program that fits
//   there, so with no other bank named the program is not placed over banks
//   for it.
void
bankHomeCheck(void)
{
Pragma *pP;

    if( gHomeBank == 0 )
    {
        return;
    }
    gAnyPin = 0;
    for( pP = gPragmasP; pP; pP = pP->nextP )
    {
        if( pP->bank >= 0 )
        {
            pP->bank = bankNumber(pP->bank);
            gAnyPin |= (pP->bank > 0);
        }
    }
}

// Returns nonzero when the program has the machine's bank a pragma names.
int
bankInProgram(long bank)
{
    return ( (bank >= 0) && (bank < gBankCount) );
}

// Returns nonzero when #pragma stack, heap or window can name the machine's
// bank, which the program must have.
// With a home bank it cannot be bank 0, whose words last only until the
// program loads something over them.
int
bankLasting(long bank)
{
    return ( bankInProgram(bank) && ((bank != 0) || (gHomeBank == 0)) );
}

// Returns why the program cannot use the machine's bank a pragma names, for
// a message, which is the banks it has and what sets them, or what bank 0 is
// for in a program with a home bank.
// The text is in a static buffer, overwritten by the next call.
const char *
bankRange(long bank)
{
static char text[80];

    if( (bank == 0) && (gHomeBank > 0) )
    {
        snprintf(text, sizeof(text), "bank 0 is for what the program loads (%s)", (gHomeOption >= 0)?"-homebank":"#pragma homebank");
    }
    else
    {
        snprintf(text, sizeof(text), "the program has banks 0 to %d (%s)", (gBankCount - 1), bankCountSource());
    }
    return text;
}

// Returns the machine's number for c1's bank, or c1's for the machine's,
// the home bank and bank 0 being exchanged.
int
bankNumber(int bank)
{
    if( bank == 0 )
    {
        return gHomeBank;
    }
    return ( (bank == gHomeBank)?0:bank );
}

// Returns nonzero when the placement can put words in c1's bank by itself,
// any of the program's banks above c1's bank 0 but the machine's bank 0.
// The home bank, c1's bank 0, is for the callers to choose.
int
bankMayTake(int bank)
{
    return ( (bank >= 1) && (bank < gBankCount) && (bank != gHomeBank) );
}

// Returns how many banks the placement can take besides the one the program
// starts in.
int
bankOthers(void)
{
    return ( (gBankCount - 1) - ((gHomeBank > 0)?1:0) );
}

// Returns nonzero for a program with a home bank and no other bank to take,
// whose functions, data and am1 files go in the home bank, whose room am1
// checks.
static int
bankHomeAlone(void)
{
    return ( (gHomeBank > 0) && (bankOthers() == 0) );
}

// Returns the most banks in a row the placement can take besides the one
// the program starts in.
static int
bankLongestRow(void)
{
int most;
int row;
int b;

    most = 0;
    row = 0;
    for( b = 1; b < gBankCount; b++ )
    {
        row = ( bankMayTake(b)?(row + 1):0 );
        if( row > most )
        {
            most = row;
        }
    }
    return most;
}

// Returns how many banks the placement has, the one the program starts in
// included, for a message.
static int
bankUsable(void)
{
    return ( bankOthers() + 1 );
}

// Returns those banks and what counts them, for a message, in static
// storage.
// The text is "16 banks (-banks)", or with a home bank "the 15 banks besides
// bank 0 (-banks)".
static const char *
bankUsableText(void)
{
static char text[80];

    snprintf(text, sizeof(text), "%s%d banks%s (%s)", (gHomeBank > 0)?"the ":"", bankUsable(), (gHomeBank > 0)?" besides bank 0":"",
             bankCountSource());
    return text;
}

// Returns the text of a label's full address in the home bank, or the label
// itself without one, whose 12-bit address in bank 0 is its full address.
const char *
bankHomeText(const char *labelP)
{
char *textP;
size_t size;

    if( gHomeBank == 0 )
    {
        return labelP;
    }
    size = strlen(labelP) + 8;
    textP = treeAlloc(size);
    snprintf(textP, size, "%s:%o", labelP, gHomeBank);
    return textP;
}

// Records a #pragma bank(n), or bank(auto) as -1, read at loc.
void
bankPragma(SrcLoc loc, int bank)
{
Pragma *pP;

    pP = treeAlloc(sizeof(Pragma));
    pP->fileP = loc.fileP;
    pP->line = loc.line;
    pP->bank = bank;
    if( gPragmaTailP )
    {
        gPragmaTailP->nextP = pP;
    }
    else
    {
        gPragmasP = pP;
    }
    gPragmaTailP = pP;
    if( bank >= 0 )
    {
        gAnyPin = 1;
    }
}

// Returns nonzero when the program must be placed over banks whatever its
// size: under -spread, or for a #pragma bank naming a bank, an overlay, the
// file system's library, too big for bank 0, a #pragma stack bank above 0,
// drum text, whose window is above bank 0 when there are banks, or an __asm
// placed above bank 0 that names an object or an am1 file's label.
int
bankForced(void)
{
    return ( gBankSpread || gAnyPin || ovlDeclared() || (gProgram.needDevio & RT_FSIO)
             || (gProgram.recursive && (gProgram.stackBank >= 1)) || ((gDtCount > 0) && (bankOthers() > 0))
             || placedForceBanks() );
}

// Returns the bank a definition at loc is pinned to by the last #pragma
// bank before it in its file, or -1.
static int
pinOf(SrcLoc loc)
{
Pragma *pP;
int bank;

    bank = -1;
    for( pP = gPragmasP; pP; pP = pP->nextP )
    {
        if( (pP->fileP == loc.fileP) && (pP->line < loc.line) )
        {
            bank = pP->bank;
        }
    }
    return bank;
}

// The names.

// Returns the name table's bucket for the len chars at nameP.
static unsigned
hashName(const char *nameP, size_t len)
{
unsigned h;
size_t i;

    h = 5381;
    for( i = 0; i < len; i++ )
    {
        h = ((h * 33) + (unsigned char)nameP[i]);
    }
    return ( h % NAME_HASH );
}

// Enters nameP as a symbol of the given kind standing for objP.
static void
nameAdd(const char *nameP, NameKind kind, void *objP)
{
NameEntry *eP;
unsigned h;

    h = hashName(nameP, strlen(nameP));
    eP = treeAlloc(sizeof(NameEntry));
    eP->nameP = nameP;
    eP->kind = kind;
    eP->objP = objP;
    eP->nextP = gNames[h];
    gNames[h] = eP;
}

// Returns the entry of the len chars at nameP, or NULL when none is known.
static NameEntry *
nameFind(const char *nameP, size_t len)
{
NameEntry *eP;

    for( eP = gNames[hashName(nameP, len)]; eP; eP = eP->nextP )
    {
        if( (strlen(eP->nameP) == len) && (strncmp(eP->nameP, nameP, len) == 0) )
        {
            return eP;
        }
    }
    return NULL;
}

// Returns nonzero for a run-time name each code bank has a copy of.
static int
isPerBank(const char *nameP, size_t len)
{
    return ( ((len == 5) && (strncmp(nameP, "__ldb", 5) == 0)) || ((len == 5) && (strncmp(nameP, "__stb", 5) == 0)) );
}

// Returns nonzero for a name of the decimal conversions that the program's
// code uses, an entry, c___c1_fcv<name>, or a parameter word,
// ____c1_fcv<name>_p<k>.
static int
isFcvName(const char *nameP, size_t len)
{
    return ( ((len > 10) && (strncmp(nameP, "c___c1_fcv", 10) == 0))
             || ((len > 10) && (strncmp(nameP, "____c1_fcv", 10) == 0)) );
}

// Returns nonzero for a name of the break level's copy of the conversions
// that the handler's code uses, the same names renamed by gen.c's
// renameLabels, __Bc___c1_fcv<name> or __B__c1_fcv<name>_p<k>.
static int
isFcvBreakName(const char *nameP, size_t len)
{
    return ( ((len > 13) && (strncmp(nameP, "__Bc___c1_fcv", 13) == 0))
             || ((len > 11) && (strncmp(nameP, "__B__c1_fcv", 11) == 0)) );
}

// Returns a generated name's bank, seen from code in bank cur, or -1, with a
// report, for a name banks.c does not know.
// *spanP is set for a spanning object, which no direct reference can reach.
static int
bankOfName(const char *nameP, size_t len, int cur, int *spanP)
{
NameEntry *eP;
FuncInfo *fnP;
size_t i;
int n;

    *spanP = 0;
    if( !gProgram.multiBank )
    {
        return 0;
    }
    if( isPerBank(nameP, len) )
    {
        return cur;
    }
    if( isFcvName(nameP, len) )
    {
        return gFcvBank;
    }
    if( isFcvBreakName(nameP, len) )
    {
        return gFcvBreakBank;
    }
    if( (eP = nameFind(nameP, len)) )
    {
        switch( eP->kind )
        {
        case NK_FUNC:
            fnP = eP->objP;
            return ( fnP->defP?fnP->bank:0 );
        case NK_DATA:
            *spanP = ((DataObj *)eP->objP)->dataP->span;
            return ((DataObj *)eP->objP)->dataP->bank;
        default:
            return ((StrObj *)eP->objP)->bank;
        }
    }
    // A frame word or a label of function n, F<n> and a letter.
    if( (len > 2) && (nameP[0] == 'F') && (nameP[1] >= '0') && (nameP[1] <= '9') )
    {
        n = 0;
        for( i = 1; (i < len) && (nameP[i] >= '0') && (nameP[i] <= '9'); i++ )
        {
            n = ((n * 10) + (nameP[i] - '0'));
        }
        if( (i < len) && (n < gFuncByNumCount) && (fnP = gFuncByNumP[n]) )
        {
            return fnP->bank;
        }
    }
    // The run-time's words and routines.
    if( (len > 2) && (nameP[0] == '_') && (nameP[1] == '_') )
    {
        return 0;
    }
    fprintf(stderr, "c1: internal error: no bank for the am1 name %.*s\n", (int)len, nameP);
    gNameErrors++;
    return -1;
}

// Returns nonzero when c can start an am1 name.
static int
nameStart(int c)
{
    return ( ((c >= 'a') && (c <= 'z')) || ((c >= 'A') && (c <= 'Z')) || (c == '_') );
}

// Returns nonzero when c can continue an am1 name or a number.
static int
nameChar(int c)
{
    return ( nameStart(c) || ((c >= '0') && (c <= '9')) );
}

// Calls visit on each name in an am1 expression.
// Stops and returns nonzero when visit does, else returns 0.
static int
eachName(const char *textP, int (*visit)(const char *nameP, size_t len, void *argP), void *argP)
{
const char *pP;
const char *startP;

    pP = textP;
    while( *pP )
    {
        if( nameStart(*pP) )
        {
            startP = pP;
            while( nameChar(*pP) )
            {
                pP++;
            }
            if( visit(startP, (size_t)(pP - startP), argP) )
            {
                return 1;
            }
        }
        else if( nameChar(*pP) )
        {
            // A number, its digits and any radix or shift letter.
            while( nameChar(*pP) )
            {
                pP++;
            }
        }
        else
        {
            pP++;
        }
    }
    return 0;
}

// Returns 1 for any name, so eachName stops at the first.
static int
visitAny(const char *nameP, size_t len, void *argP)
{
    return 1;
}

// Returns nonzero when the text names a symbol.
static int
hasName(const char *textP)
{
    return eachName(textP, visitAny, NULL);
}

typedef struct LocalCheck
{
    int cur;
    int bank0;                  // asking whether every name is in the
                                // machine's bank 0
} LocalCheck;

// Returns nonzero for a name that is a spanning object, or is not in the
// bank LocalCheck asks for.
static int
visitNotLocal(const char *nameP, size_t len, void *argP)
{
LocalCheck *cP;
int span;
int bank;

    cP = argP;
    bank = bankOfName(nameP, len, cP->cur, &span);
    return ( span || (cP->bank0?(bankNumber(bank) != 0):(bank != cP->cur)) );
}

// Returns nonzero when every name in the text is a direct reference from
// bank cur, in that bank and not a spanning object.
static int
allLocal(const char *textP, int cur)
{
LocalCheck check;

    check.cur = cur;
    check.bank0 = 0;
    return !eachName(textP, visitNotLocal, &check);
}

// Returns nonzero when every name in the text is in the machine's bank 0, so
// its value is its 12-bit address.
static int
allBank0(const char *textP, int cur)
{
LocalCheck check;

    check.cur = cur;
    check.bank0 = 1;
    return !eachName(textP, visitNotLocal, &check);
}

// Returns the text of an address expression as a value written in bank cur.
// Any name except one of the machine's bank 0 seen from there gets ":bank",
// so that its value is its full 16-bit address and am1 looks it up in its
// bank.
static const char *
tagged(const char *textP, int cur)
{
char *outP;
const char *pP;
const char *startP;
size_t size;
size_t n;
int bank;
int span;

    size = (strlen(textP) * 8) + 16;
    outP = treeAlloc(size);
    n = 0;
    pP = textP;
    while( *pP )
    {
        if( nameStart(*pP) )
        {
            startP = pP;
            while( nameChar(*pP) )
            {
                pP++;
            }
            bank = bankOfName(startP, (size_t)(pP - startP), cur, &span);
            if( (*pP == ':') || ((bankNumber(cur) == 0) && (bankNumber(bank) == 0)) )
            {
                n += snprintf(outP + n, size - n, "%.*s", (int)(pP - startP), startP);
            }
            else
            {
                n += snprintf(outP + n, size - n, "%.*s:%o", (int)(pP - startP), startP, bankNumber(bank));
                if( gGenHomeNoExchange && (bank == 0) && (cur > 0) )
                {
                    // The control switch -fcontrol-home-noexchange gives
                    // code in another bank the home bank's address with c1's
                    // own number for the bank, 0.
                    // am1 would refuse to look the name up there.
                    n += snprintf(outP + n, size - n, "-0%o", (gHomeBank << 12));
                }
            }
        }
        else if( nameChar(*pP) )
        {
            startP = pP;
            while( nameChar(*pP) )
            {
                pP++;
            }
            n += snprintf(outP + n, size - n, "%.*s", (int)(pP - startP), startP);
        }
        else
        {
            outP[n++] = *pP++;
            outP[n] = '\0';
        }
    }
    return outP;
}

// Rewrites an instruction as written in bank cur.
// *opPP and *argPP can change, but the word count never does.
static void
rewriteInsn(const char **opPP, const char **argPP, int cur)
{
const char *argP;
char *textP;
size_t len;

    // The program's constant addresses are the machine's.
    argP = irConstOperand(*opPP, *argPP, bankNumber(cur));
    *argPP = argP;
    if( !argP || !hasName(argP) )
    {
        return;
    }
    if( (*opPP)[0] == '\0' )
    {
        // A word of data in the code, from emitWord, is an address as a
        // value.
        *argPP = tagged(argP, cur);
        return;
    }
    if( argP[0] == '[' )
    {
        len = strlen(argP);
        textP = treeAlloc(len + 1);
        memcpy(textP, (argP + 1), (len - 2));
        textP[len - 2] = '\0';
        textP = (char *)tagged(textP, cur);
        len = strlen(textP) + 3;
        *argPP = treeAlloc(len);
        snprintf((char *)*argPP, len, "[%s]", textP);
        return;
    }
    if( (argP[0] == 'i') && (argP[1] == ' ') )
    {
        if( !allLocal(argP + 2, cur) )
        {
            fprintf(stderr, "c1: internal error: %s %s goes through a word in another bank\n", *opPP, argP);
            gNameErrors++;
        }
        return;
    }
    if( strcmp(*opPP, "law") == 0 )
    {
        if( allBank0(argP, cur) )
        {
            if( bankNumber(cur) != 0 )
            {
                *argPP = tagged(argP, cur);
            }
            return;
        }
        *opPP = "lac";
        textP = (char *)tagged(argP, cur);
        len = strlen(textP) + 3;
        *argPP = treeAlloc(len);
        snprintf((char *)*argPP, len, "[%s]", textP);
        return;
    }
    if( allLocal(argP, cur) )
    {
        return;
    }
    if( strchr(*opPP, ' ') )
    {
        fprintf(stderr, "c1: internal error: %s %s cannot reach another bank\n", *opPP, argP);
        gNameErrors++;
        return;
    }
    textP = (char *)tagged(argP, cur);
    len = strlen(textP) + 5;
    *argPP = treeAlloc(len);
    snprintf((char *)*argPP, len, "i [%s]", textP);
}

// Sizes and users.

typedef struct TextSet
{
    const char **itemsPP;
    int count;
    int cap;
} TextSet;

// Adds a text to a set unless it is there.
// Returns nonzero when added.
static int
setAdd(TextSet *sP, const char *textP)
{
int i;

    for( i = 0; i < sP->count; i++ )
    {
        if( strcmp(sP->itemsPP[i], textP) == 0 )
        {
            return 0;
        }
    }
    if( sP->count >= sP->cap )
    {
        sP->cap = (sP->cap * 2) + 16;
        sP->itemsPP = realloc(sP->itemsPP, (sP->cap * sizeof(const char *)));
        if( !sP->itemsPP )
        {
            diagFatal("out of memory");
        }
    }
    sP->itemsPP[sP->count] = textP;
    sP->count++;
    return 1;
}

typedef struct HomeCheck
{
    FuncInfo *fnP;
} HomeCheck;

// Returns nonzero for a name that is neither one of fnP's frame words and
// labels nor a per-bank one, so a reference to it can cross a bank.
static int
visitAway(const char *nameP, size_t len, void *argP)
{
char own[24];
size_t ownLen;

    if( isPerBank(nameP, len) )
    {
        return 0;
    }
    ownLen = (size_t)snprintf(own, sizeof(own), "F%d", ((HomeCheck *)argP)->fnP->number);
    if( (len > ownLen) && (strncmp(nameP, own, ownLen) == 0) && !((nameP[ownLen] >= '0') && (nameP[ownLen] <= '9')) )
    {
        return 0;
    }
    return 1;
}

// Returns nonzero for am1's %%ovcall, a call into an overlay through the
// manager.
static int
isOvlCall(Insn *iP)
{
    return ( iP->opP && (strcmp(iP->opP, "%%ovcall") == 0) );
}

// Returns the function an instruction of fnP's calls into an automatic
// overlay, or NULL for any other instruction.
// Notes:
// - The call is a plain jsp when generated, before the overlays are made,
//   and an %%ovcall when written.
// - A tail call's jmp, INSN_TAIL, is also one, written as the %%ovcall and
//   a jmp i through fnP's return word.
static FuncInfo *
autoCallee(FuncInfo *fnP, Insn *iP)
{
NameEntry *eP;
FuncInfo *calleeP;

    if( fnP->ovlP || fnP->copied || !iP->opP || !iP->argP )
    {
        return NULL;
    }
    if( (strcmp(iP->opP, "jsp") != 0) && !((iP->flags & INSN_TAIL) && (strcmp(iP->opP, "jmp") == 0)) )
    {
        return NULL;
    }
    if( !(eP = nameFind(iP->argP, strlen(iP->argP))) || (eP->kind != NK_FUNC) )
    {
        return NULL;
    }
    calleeP = eP->objP;
    return ( (calleeP->ovlP && calleeP->ovlP->automatic)?calleeP:NULL );
}

// Returns the nested entry an instruction of fnP's calls through its stub,
// or NULL.
// The call, a jsp or a tail call's jmp, is written to the stub F<n>v.
static FuncInfo *
stubCallee(FuncInfo *fnP, Insn *iP)
{
NameEntry *eP;

    if( !iP->opP || !iP->argP )
    {
        return NULL;
    }
    if( (strcmp(iP->opP, "jsp") != 0) && !((iP->flags & INSN_TAIL) && (strcmp(iP->opP, "jmp") == 0)) )
    {
        return NULL;
    }
    if( !(eP = nameFind(iP->argP, strlen(iP->argP))) || (eP->kind != NK_FUNC) )
    {
        return NULL;
    }
    return ovlStubCallee(fnP, eP->objP);
}

// Returns nonzero when writeFunc writes an instruction of fnP's as an
// overlay call of several words, am1's %%ovcall or a call into an automatic
// overlay, not a call through a nested entry's stub, which is one jsp.
static int
isLongCall(FuncInfo *fnP, Insn *iP)
{
    return ( !stubCallee(fnP, iP) && (isOvlCall(iP) || (autoCallee(fnP, iP) != NULL)) );
}

// Returns the instruction a skip at iP passes over, after any labels and
// comments, or NULL at the end of the code.
static Insn *
skippedInsn(Insn *iP)
{
    for( iP = iP->nextP; iP; iP = iP->nextP )
    {
        if( !iP->deleted && !iP->commentP && iP->opP )
        {
            return iP;
        }
    }
    return NULL;
}

// Returns nonzero when writeFunc writes skip iP of fnP's inverted, with a jmp
// over the overlay call of several words that follows it.
// prevSkips is set when the word before iP can skip it.
// Notes:
// - The jump rules make such a skip only from one they inverted, so it has
//   an inverse.
//   A skip without one stays as it is, and the call is refused.
// - A skip that a skip can pass over also stays as it is.
//   The first skip would otherwise pass into the jmp.
// - measure, and -interp's map of the code, count the jmp by the same test.
int
bankSkipRewritten(FuncInfo *fnP, Insn *iP, int prevSkips)
{
Insn *nP;

    if( gGenNoSkipRewrite || !iP->isSkip || prevSkips || !emitInvertedSkip(iP) )
    {
        return 0;
    }
    nP = skippedInsn(iP);
    return ( nP && isLongCall(fnP, nP) );
}

// Returns a new label of fnP's code.
static const char *
newCodeLabel(FuncInfo *fnP)
{
char *nameP;

    fnP->labelCount++;
    nameP = treeAlloc(32);
    snprintf(nameP, 32, "F%dL%d", fnP->number, fnP->labelCount);
    return nameP;
}

// Writes one instruction, rewritten for bank b.
static void
writeInsn(FILE *outP, const char *opP, const char *argP, int b)
{
    rewriteInsn(&opP, &argP, b);
    if( argP && (opP[0] == '\0') )
    {
        // A word of data, from emitWord.
        fprintf(outP, "    %s\n", argP);
    }
    else if( argP )
    {
        fprintf(outP, "    %s %s\n", opP, argP);
    }
    else
    {
        fprintf(outP, "    %s\n", opP);
    }
}

// Writes a function's code in the home bank, as emitWriteCode writes it in
// bank 0, each address used as a value written in full.
// An __asm line is written as it stands, as it is over several banks.
void
bankWriteHomeCode(FILE *outP, Insn *firstP)
{
Insn *iP;

    for( iP = firstP; iP; iP = iP->nextP )
    {
        if( iP->deleted )
        {
            continue;
        }
        if( iP->commentP )
        {
            fprintf(outP, "// %s\n", iP->commentP);
        }
        else if( !iP->opP )
        {
            fprintf(outP, "%s,\n", iP->labelP);
        }
        else if( iP->raw )
        {
            fprintf(outP, "    %s\n", iP->opP);
        }
        else
        {
            writeInsn(outP, iP->opP, iP->argP, 0);
        }
    }
}

// Returns the text of an initialized word as the program's bank writes it,
// an address in it in full when there is a home bank.
const char *
bankHomeWord(const char *textP)
{
    return ( (gHomeBank > 0)?tagged(textP, 0):textP );
}

// Adds each constant an __asm word writes, "[...]", to the pool set, at
// most one pool word each, fewer when am1 shares them.
static void
measureRawPool(const char *textP, TextSet *poolP)
{
const char *startP;
const char *endP;
char *itemP;
size_t len;

    for( startP = strchr(textP, '['); startP; startP = strchr(endP, '[') )
    {
        endP = strchr(startP, ']');
        endP = ( endP?(endP + 1):(startP + strlen(startP)) );
        len = (size_t)(endP - startP);
        itemP = treeAlloc(len + 1);
        memcpy(itemP, startP, len);
        itemP[len] = '\0';
        setAdd(poolP, itemP);
        if( !*endP )
        {
            break;
        }
    }
}

// Measures fnP's words of code, frame and tables, a bound on the pool words
// it can add to its bank, and in *bytesP whether it reads or writes chars.
// Returns the words and the pool bound together.
static int
measure(FuncInfo *fnP, int *bytesP)
{
TextSet pool;
HomeCheck home;
TextLine *lP;
Insn *iP;
const char *argP;
int prevSkips;
int words;
size_t len;

    pool.itemsPP = NULL;
    pool.count = 0;
    pool.cap = 0;
    home.fnP = fnP;
    words = 0;
    *bytesP = 0;
    // prevSkips follows writeFunc's, so a skip it rewrites is counted.
    prevSkips = 0;
    for( iP = fnP->codeP; iP; iP = iP->nextP )
    {
        if( iP->deleted || !iP->opP )
        {
            continue;
        }
        if( iP->raw == 2 )
        {
            prevSkips = 0;
            continue;
        }
        words++;
        if( iP->raw )
        {
            // Each [...] in an __asm word is at most one pool word.
            measureRawPool(iP->opP, &pool);
            prevSkips = 0;
            continue;
        }
        if( isOvlCall(iP) || autoCallee(fnP, iP) )
        {
            // The call is eem, jsp i [ovEnter:0] and two data words, with one
            // pool word for the manager's entry.
            // From bank 0 it is 3 words and no pool word.
            // A tail call adds its jmp i through the return word.
            words += 3;
            if( iP->flags & INSN_TAIL )
            {
                words++;
            }
            setAdd(&pool, "[ovEnter]");
            prevSkips = 0;
            continue;
        }
        if( bankSkipRewritten(fnP, iP, prevSkips) )
        {
            // writeFunc writes a jmp over the overlay call after it.
            words++;
        }
        prevSkips = iP->isSkip;
        if( (strcmp(iP->opP, "jda") == 0) && iP->argP && isPerBank(iP->argP, strlen(iP->argP)) )
        {
            *bytesP = 1;
        }
        if( !iP->argP || (iP->opP[0] == '\0') )
        {
            // A word of data takes no pool word, whatever its bank.
            continue;
        }
        if( iP->argP[0] == '[' )
        {
            setAdd(&pool, iP->argP);
        }
        else if( (strcmp(iP->opP, "law") == 0) && hasName(iP->argP) )
        {
            // Outside bank 0 even a word of its frame becomes
            // "lac [arg:B]", by rewriteInsn, one pool word.
            setAdd(&pool, iP->argP);
        }
        else if( !((iP->argP[0] == 'i') && (iP->argP[1] == ' ')) && eachName(iP->argP, visitAway, &home) )
        {
            // It can become "i [arg:B]" or "lac [arg:B]", one pool word.
            setAdd(&pool, iP->argP);
        }
        else if( (argP = irConstOperand(iP->opP, iP->argP, -1)) != iP->argP )
        {
            // A constant address becomes "i [N]" in any bank but its own.
            setAdd(&pool, argP);
        }
    }
    for( lP = fnP->tablesP; lP; lP = lP->nextP )
    {
        len = strlen(lP->textP);
        if( (len > 0) && (lP->textP[len - 1] != ',') )
        {
            words++;
        }
    }
    fnP->words = words + layoutFrameWords(fnP);
    fnP->poolBound = pool.count;
    free(pool.itemsPP);
    return ( fnP->words + fnP->poolBound );
}

// Returns nonzero when fnP reads or writes a char through __ldb or __stb.
static int
usesBytes(FuncInfo *fnP)
{
Insn *iP;

    for( iP = fnP->codeP; iP; iP = iP->nextP )
    {
        if( !iP->deleted && iP->opP && (strcmp(iP->opP, "jda") == 0) && iP->argP && isPerBank(iP->argP, strlen(iP->argP)) )
        {
            return 1;
        }
    }
    return 0;
}

// The bank whose code's uses visitUse counts.
typedef struct UseCount
{
    int bank;
} UseCount;

// Counts a use from the UseCount's bank for a data object or string named.
// Returns 0, so eachName visits every name.
static int
visitUse(const char *nameP, size_t len, void *argP)
{
NameEntry *eP;
int bank;

    bank = ((UseCount *)argP)->bank;
    if( (bank < 0) || (bank >= MAX_BANKS) || !(eP = nameFind(nameP, len)) )
    {
        return 0;
    }
    if( eP->kind == NK_DATA )
    {
        ((DataObj *)eP->objP)->users[bank]++;
    }
    else if( eP->kind == NK_STRING )
    {
        ((StrObj *)eP->objP)->users[bank]++;
    }
    return 0;
}

// Counts a use as visitUse does, for an object an __asm word names, whose
// symbol is a 12-bit address there, and gives the object the first such
// word's bank, if it has room, since writeFunc refuses it elsewhere.
static int
visitAsmUse(const char *nameP, size_t len, void *argP)
{
NameEntry *eP;
int bank;

    visitUse(nameP, len, argP);
    bank = ((UseCount *)argP)->bank;
    if( (bank >= 0) && (bank < MAX_BANKS) && (eP = nameFind(nameP, len)) && (eP->kind == NK_DATA)
        && (((DataObj *)eP->objP)->asmBank == 0) )
    {
        ((DataObj *)eP->objP)->asmBank = bank + 1;
    }
    return 0;
}

// What one function's __asm words ask of its bank.
typedef struct AsmData
{
    int walk;                   // this walk's number, for DataObj's asmWalk
    int hold;                   // the bank to hold the words in, 0 to count
    int words;                  // the words of the data in no bank yet
    int bank;                   // the bank that holds the first of the rest,
                                // 0 for none
} AsmData;

static int gAsmWalks = 0;

// Returns the words that stand for a data object above bank 0 in the
// placement made only to measure bank 0.
// Notes:
// - Bank 0's words are the same whatever this object's are.
//   One word keeps its address its own, since am1 shares equal constants.
static int
measuredStream(const DataInfo *dP)
{
    return ( (dP->initP && gGenRestartable)?2:1 );
}

// Returns nonzero when the bank of a data object an __asm word names is the
// placement's to choose.
static int
asmBankFree(const DataObj *oP)
{
    // Spanning data starts at the beginning of an empty bank, never beside
    // code.
    return ( (oP->words >= 0) && (oP->dataP->pin < 0) && !oP->dataP->inOverlayP && (oP->stream < SPAN_WORDS) );
}

// Counts in the AsmData a data object an __asm word names, once, or holds
// its words, when its bank is the placement's to choose.
// Returns 0, so eachName visits every name.
static int
visitAsmData(const char *nameP, size_t len, void *argP)
{
AsmData *aP;
NameEntry *eP;
DataObj *oP;
int words;

    aP = argP;
    if( !(eP = nameFind(nameP, len)) || (eP->kind != NK_DATA) )
    {
        return 0;
    }
    oP = eP->objP;
    if( (oP->asmWalk == aP->walk) || !asmBankFree(oP) )
    {
        return 0;
    }
    oP->asmWalk = aP->walk;
    if( oP->asmBank > 0 )
    {
        if( aP->bank == 0 )
        {
            aP->bank = oP->asmBank - 1;
        }
        return 0;
    }
    words = gMeasuring?measuredStream(oP->dataP):oP->stream;
    aP->words += words;
    if( aP->hold > 0 )
    {
        oP->asmBank = aP->hold + 1;
        oP->asmHeld = 1;
        gBanks[aP->hold].used += words;
    }
    return 0;
}

// Counts in *aP the data fnP's __asm words name, and holds in bank hold the
// words of what is in no bank yet, unless hold is 0.
static void
asmDataOf(FuncInfo *fnP, int hold, AsmData *aP)
{
Insn *iP;
AsmUse *uP;

    aP->walk = ++gAsmWalks;
    aP->hold = hold;
    aP->words = 0;
    aP->bank = 0;
    for( iP = fnP->codeP; iP; iP = iP->nextP )
    {
        for( uP = (iP->deleted?NULL:iP->usesP); uP; uP = uP->nextP )
        {
            eachName(uP->labelP, visitAsmData, aP);
        }
    }
}

// Returns nonzero when the name is a data object placed outside the bank argP
// points to, by the placement's choice.
static int
visitAsmAway(const char *nameP, size_t len, void *argP)
{
NameEntry *eP;
DataObj *oP;

    if( !(eP = nameFind(nameP, len)) || (eP->kind != NK_DATA) )
    {
        return 0;
    }
    oP = eP->objP;
    return ( asmBankFree(oP) && (oP->dataP->bank != *(int *)argP) );
}

// Returns nonzero when fnP's __asm words name data the placement put outside
// fnP's bank, which writeFunc refuses.
static int
asmDataAway(FuncInfo *fnP)
{
Insn *iP;
AsmUse *uP;

    for( iP = fnP->codeP; iP; iP = iP->nextP )
    {
        for( uP = (iP->deleted?NULL:iP->usesP); uP; uP = uP->nextP )
        {
            if( eachName(uP->labelP, visitAsmAway, &fnP->bank) )
            {
                return 1;
            }
        }
    }
    return 0;
}

// Placement.

// Puts fnP and every function it calls, not yet ordered, in gOrderP.
// Callers and callees then sit near each other, and first-fit packing tends
// to put them in one bank, where their calls are direct.
static void
orderFrom(FuncInfo *fnP)
{
CallEdge *eP;

    if( !fnP || !fnP->reachable || !fnP->defP || (fnP->order != -1) )
    {
        return;
    }
    // A function inlined at every call is not written, so it takes no
    // place, but its callees still follow its callers'.
    if( fnP->dropped )
    {
        fnP->order = -2;
    }
    else
    {
        fnP->order = gOrderCount;
        gOrderP[gOrderCount] = fnP;
        gOrderCount++;
    }
    for( eP = fnP->callsP; eP; eP = eP->nextP )
    {
        orderFrom(eP->calleeP);
    }
}

// Returns nonzero when a #pragma bank pins fnP's definition to a bank,
// where an inlined body of it would not be.
int
bankPinned(FuncInfo *fnP)
{
    // Without gAnyPin the only bank named is the home bank, for which the
    // program is not placed over banks.
    return ( gAnyPin && fnP->defP && (pinOf(fnP->defP->loc) >= 0) );
}

// Returns the bank of the first placed __asm that names the data object whose
// label is labelP, or -1 when none does.
// Its address there is 12 bits, so the object must be in the same bank.
// The machine's bank 0 beside a home bank takes data by #pragma bank(0)
// alone, so a block there pins nothing, and placedNamesCheck reports it.
static int
placedPin(const char *labelP)
{
Placed *pP;
AsmUse *uP;

    for( pP = placedList(); pP; pP = pP->nextP )
    {
        for( uP = pP->usesP; uP; uP = uP->nextP )
        {
            if( !uP->unit && (strcmp(uP->labelP, labelP) == 0) && ((pP->bank == 0) || bankMayTake(pP->bank)) )
            {
                return pP->bank;
            }
        }
    }
    return -1;
}

// Returns the text of a message as fmtP and args give it.
static const char *
roomText(const char *fmtP, va_list args)
{
va_list again;
char *textP;
int len;

    va_copy(again, args);
    len = vsnprintf(NULL, 0, fmtP, again);
    va_end(again);
    textP = treeAlloc((size_t)(len + 1));
    vsnprintf(textP, (size_t)(len + 1), fmtP, args);
    return textP;
}

// Returns nonzero when two messages are the same but for their numbers.
static int
sameReason(const char *aP, const char *bP)
{
    for( ;; )
    {
        aP += strspn(aP, "0123456789");
        bP += strspn(bP, "0123456789");
        if( *aP != *bP )
        {
            return 0;
        }
        if( *aP == '\0' )
        {
            return 1;
        }
        aP++;
        bP++;
    }
}

// Reports textP, a line that says what has no room.
// Notes:
// - While automatic overlays are made, what had no room without them is
//   shown first, once.
//   A program that declares no overlay is refused for that reason, and the
//   overlays' line alone would not give it.
// - When textP gives the same reason, it is shown alone.
static void
roomTell(const char *textP)
{
    if( gTrialRoomP && !gTrialTold && !sameReason(textP, gTrialRoomP) )
    {
        fprintf(stderr, "c1: %s\n", gTrialRoomP);
    }
    gTrialTold = 1;
    fprintf(stderr, "c1: %s\n", textP);
}

// Reports what has no room, or in a trial keeps the first such line, for
// roomTell to show if the overlays fail too.
static void
roomLine(const char *fmtP, ...)
{
const char *textP;
va_list args;

    va_start(args, fmtP);
    textP = roomText(fmtP, args);
    va_end(args);
    if( !gQuietRoom )
    {
        roomTell(textP);
    }
    else if( gRoomTextP[0] == '\0' )
    {
        gRoomTextP = textP;
    }
}

// Reports why automatic overlays cannot be made, in a trial too, since no
// other placement follows to report it.
static void
overlayLine(const char *fmtP, ...)
{
const char *textP;
va_list args;

    va_start(args, fmtP);
    textP = roomText(fmtP, args);
    va_end(args);
    roomTell(textP);
}

// Returns the words bank b still has for root words the placement puts there
// by itself, below 0 for the machine's bank 0 of a program with a home bank.
static int
roomIn(int b)
{
    if( (b > 0) && !bankMayTake(b) )
    {
        return -1;
    }
    return ( gBanks[b].limit - gBanks[b].used );
}

// Gives words of bank 0's room to a unit that found none above, in a
// placement with bank 0 open.
// Returns 0 when that placement cannot, else 1.
// A first placement, whose bank 0 is not measured yet, always can.
static int
zeroTakes(int words)
{
    if( gZeroRoom < 0 )
    {
        return 1;
    }
    if( (gZeroOpen == OPEN_NOT) || ((roomIn(0) - gZeroHeld) < words) )
    {
        return 0;
    }
    gBanks[0].used += words;
    return 1;
}

// Gives words of bank 0's room to a unit before the banks above are asked,
// in a placement that fills bank 0 first.
// Returns 0 when it does not.
static int
zeroFirst(int words)
{
    return ( (gZeroOpen == OPEN_FIRST) && zeroTakes(words) );
}

// Gives each bank its root region, the entire bank, or in a bank with
// windows or placed __asm blocks the largest run of words outside them, since
// the root's words are written in one run from its origin.
// With a home bank and a break handler, the machine's bank 0 has the break's
// words left out too.
static void
rootRegions(void)
{
Window *wP;
int breakFirst;
int breakLast;
int i;
int start;
int end;
int best;
int bestStart;
int b;
int next;
int first;
int after;

    for( b = 0; b < MAX_BANKS; b++ )
    {
        gBanks[b].origin = 0;
        gBanks[b].limit = BANK_WORDS;
    }
    for( b = 1; b < gBankCount; b++ )
    {
        best = -1;
        bestStart = 0;
        start = 0;
        while( start < BANK_WORDS )
        {
            // The gap from start to the first word of the next window or
            // placed __asm.
            end = BANK_WORDS;
            next = BANK_WORDS;
            for( wP = ovlWindows(); wP; wP = wP->nextP )
            {
                if( (wP->bank == b) && (wP->last >= start) && (wP->first < end) )
                {
                    end = (wP->first > start)?wP->first:start;
                    next = wP->last + 1;
                }
            }
            for( i = 0; (b == gHomeBank) && (i < PLACED_BREAK_RUNS); i++ )
            {
                if( placedBreakRun(i, &breakFirst, &breakLast) && (breakLast >= start) && (breakFirst < end) )
                {
                    end = (breakFirst > start)?breakFirst:start;
                    next = breakLast + 1;
                }
            }
            if( placedHole(b, start, end, &first, &after) )
            {
                end = (first > start)?first:start;
                next = after;
            }
            if( (end - start) > best )
            {
                best = end - start;
                bestStart = start;
            }
            start = (end == BANK_WORDS)?BANK_WORDS:next;
        }
        gBanks[b].origin = bestStart;
        gBanks[b].limit = best;
    }
}

// Returns nonzero when bank b has a window of a code or data overlay, the
// drum text's not counted.
static int
hasCodeWindow(int b)
{
Window *wP;

    for( wP = ovlWindows(); wP; wP = wP->nextP )
    {
        if( wP->bank == b )
        {
            return 1;
        }
    }
    return 0;
}

// Returns nonzero when bank b has a window, the drum text's included.
static int
hasWindow(int b)
{
    return ( (b == gDtBank) || hasCodeWindow(b) );
}

// Returns the words an overlay's window holds.
static int
windowWords(Window *wP)
{
    return ( wP->last - wP->first + 1 );
}

// Returns the words a function of words, reading chars when bytes is set,
// takes in bank b, with the bank's copy of bytes.am1 if it is the first to
// need it.
static int
costIn(int b, int words, int bytes)
{
    return ( words + ((bytes && !gBanks[b].bytes)?gBytesWords:0) );
}

// Places fnP in bank b, charging the bank its words.
static void
placeFunc(FuncInfo *fnP, int b, int words, int bytes)
{
    gBanks[b].used += costIn(b, words, bytes);
    if( bytes )
    {
        gBanks[b].bytes = 1;
    }
    fnP->bank = b;
}

// Places a data object of SPAN_WORDS or more at the start of as many empty
// banks as it needs, from its pinned bank, else the lowest free ones.
// Returns 0 when there are none.
static int
placeSpan(DataObj *oP)
{
DataInfo *dP;
int count;
int first;
int b;
int j;

    dP = oP->dataP;
    count = ((oP->stream + BANK_WORDS - 1) / BANK_WORDS);
    for( first = (dP->pin >= 1)?dP->pin:1; (first + count) <= gBankCount; first++ )
    {
        for( j = 0; j < count; j++ )
        {
            b = first + j;
            if( !bankMayTake(b) || (gBanks[b].used != 0) || (gBanks[b].limit != BANK_WORDS) )
            {
                break;
            }
        }
        if( j == count )
        {
            break;
        }
        if( dP->pin >= 1 )
        {
            return 0;
        }
    }
    if( (first + count) > gBankCount )
    {
        return 0;
    }
    dP->bank = first;
    dP->span = 1;
    for( j = 0; j < count; j++ )
    {
        b = first + j;
        gBanks[b].spanP = oP;
        gBanks[b].spanFrom = (j * BANK_WORDS);
        gBanks[b].spanWords = ((oP->stream - (j * BANK_WORDS)) < BANK_WORDS)?(oP->stream - (j * BANK_WORDS)):BANK_WORDS;
        gBanks[b].used = gBanks[b].spanWords;
    }
    return 1;
}

// Places the spanning data pinned to a bank, when pinned is set, else the
// rest.
// Returns nonzero on a failure, reported unless a trial's "no room".
static int
placeSpans(int pinned)
{
DataObj *oP;
int failed;
int count;
int k;

    // An object that needs more banks than 1 to N-1, or a pinned one whose
    // banks are taken, is a separate error.
    // One that finds no empty banks left is a "no room", which the retry
    // with the spanning data first and the automatic overlays can answer as
    // for a function.
    // One pinned to the machine's bank 0 beside a home bank is placed as
    // smaller data is, since the bank after it is not the program's to run
    // on into, and the break's words can take the bank's start.
    failed = 0;
    for( k = 0; k < gObjCount; k++ )
    {
        oP = &gObjsP[k];
        if( (oP->words < 0) || oP->dataP->inOverlayP || (oP->stream < SPAN_WORDS) || ((oP->dataP->pin >= 1) != pinned)
            || (pinned && !bankMayTake(oP->dataP->pin)) )
        {
            continue;
        }
        if( placeSpan(oP) )
        {
            continue;
        }
        failed = 1;
        count = ((oP->stream + BANK_WORDS - 1) / BANK_WORDS);
        if( pinned || (count > bankLongestRow()) )
        {
            fprintf(stderr, "c1: '%s' (%d words) needs %d empty banks in a row, and %s do not have them\n",
                    oP->dataP->nameP, oP->stream, count, bankUsableText());
            gOtherFail = 1;
            continue;
        }
        roomLine("the program does not fit in %s: '%s' (%d words) needs %d empty banks in a row, and none are left",
                 bankUsableText(), oP->dataP->nameP, oP->stream, count);
        gNoRoom = 1;
    }
    return failed;
}

// Returns the bank with most uses, among banks 1 and up, or 0 when none is
// used.
// Under the fill bank 0 is among them, and none used is -1.
// The uses from the machine's bank 0 beside a home bank are counted as the
// home bank's, since only a pragma puts data in bank 0.
static int
favorite(const int *usersP)
{
int best;
int most;
int uses;
int b;

    best = (gZeroRoom >= 0)?-1:0;
    most = 0;
    for( b = (gZeroRoom >= 0)?0:1; b < gBankCount; b++ )
    {
        if( (b > 0) && !bankMayTake(b) )
        {
            continue;
        }
        uses = usersP[b] + (((b == 0) && (gHomeBank > 0))?usersP[gHomeBank]:0);
        if( uses > most )
        {
            best = b;
            most = uses;
        }
    }
    return best;
}

// Returns the bank for words of data whose uses are usersP, pinned to pin,
// -1 for none, the bank of most of its uses when it has room, else the
// first with room, or -1 when none has room.
// Bank 0, when it is open, comes after the others or before them.
static int
dataBank(const int *usersP, int pin, int words)
{
int zero;
int b;
int k;

    if( pin >= 0 )
    {
        return pin;
    }
    // Under -spread, the bank after that of most uses, so the data is
    // reached from another bank.
    b = favorite(usersP);
    if( gBankSpread && (gBankCount > 2) )
    {
        b = (b % (gBankCount - 1)) + 1;
    }
    // Bank 0's room, under the fill, is what the data the first placement
    // put there leaves.
    if( (b == 0) && (gZeroRoom >= 0) && ((roomIn(0) - gZeroHeld) >= words) )
    {
        return 0;
    }
    zero = ( (gZeroOpen != OPEN_NOT) && ((roomIn(0) - gZeroHeld) >= words) );
    if( zero && (gZeroOpen == OPEN_FIRST) )
    {
        return 0;
    }
    if( (b >= 1) && (roomIn(b) >= words) )
    {
        return b;
    }
    for( k = 1; k < gBankCount; k++ )
    {
        if( roomIn(k) >= words )
        {
            return k;
        }
    }
    return ( (zero || bankHomeAlone())?0:-1 );
}

// Reports a #pragma bank naming a bank the program cannot use.
// Returns nonzero when it did.
static int
badPin(int pin, const char *nameP)
{
    if( pin < gBankCount )
    {
        return 0;
    }
    fprintf(stderr, "c1: #pragma bank(%d) for '%s': the program has banks 0 to %d (%s)\n", pin, nameP, (gBankCount - 1), bankCountSource());
    return 1;
}

// A nested entry's stub, as writeStub writes it, is dac, the 4 words of an
// %%ovcall from a bank other than the manager's, jmp i and the return word.
#define STUB_WORDS 7

// Places a function of an overlay, its code, tables and pool bound in the
// overlay, its frame in the root of the window's bank.
// Notes:
// - There the overlay's code reaches the frame directly and the frame
//   outlives the overlay's eviction.
// - That bank also takes its copy of bytes.am1 when the function reads
//   chars, since an overlay's jda __ldb finds its bank's root copy.
static void
placeOverlayFunc(FuncInfo *fnP, int bytes)
{
int frame;
int b;

    frame = layoutFrameWords(fnP);
    b = fnP->ovlP->windowP->bank;
    fnP->bank = b;
    fnP->ovlP->words += (fnP->words - frame) + fnP->poolBound;
    if( fnP->stubbed )
    {
        // Its stub goes next to its frame, with the pool word of its
        // %%ovcall.
        frame += STUB_WORDS + 1;
    }
    gBanks[b].used += costIn(b, frame, bytes);
    if( bytes )
    {
        gBanks[b].bytes = 1;
    }
}

// Starts each overlay at its two header words, and reserves the overlay
// table, a stamp word, a word a window and four an overlay, in the root of
// the highest bank with an overlay used.
// Notes:
// - The table is written after that bank's overlays, since am1 wants
//   %%ovtable after every overlay.
static void
reserveTable(void)
{
Overlay *oP;
Window *wP;
int words;
int b;

    words = 1;
    b = -1;
    gTableWords = 0;
    for( oP = ovlOverlays(); oP; oP = oP->nextP )
    {
        oP->words = 2;
        if( oP->used )
        {
            words += 4;
            if( oP->windowP->bank > b )
            {
                b = oP->windowP->bank;
            }
        }
    }
    if( b < 0 )
    {
        return;
    }
    for( wP = ovlWindows(); wP; wP = wP->nextP )
    {
        words++;
    }
    gBanks[b].table = 1;
    gBanks[b].used += words;
    gTableWords = words;
}

// Checks that each overlay used fits in its window, header included, and
// each window bank's root in its region.
// Returns nonzero, reported, when not.
static int
checkOverlays(void)
{
Overlay *oP;
int failed;
int b;

    failed = 0;
    for( oP = ovlOverlays(); oP; oP = oP->nextP )
    {
        if( oP->used && (oP->words > windowWords(oP->windowP)) )
        {
            fprintf(stderr, "c1: overlay '%s' needs %d words, its two header words included, and window '%s' holds %d\n",
                    oP->nameP, oP->words, oP->windowP->nameP, windowWords(oP->windowP));
            failed = 1;
        }
    }
    for( b = 1; b < gBankCount; b++ )
    {
        if( hasWindow(b) && (gBanks[b].used > gBanks[b].limit) )
        {
            fprintf(stderr, "c1: bank %d has %d words for root words outside its windows, and its overlays' frames and the code placed there need %d\n",
                    b, gBanks[b].limit, gBanks[b].used);
            failed = 1;
        }
    }
    return failed;
}

// Gives the file system's library its words in the lowest bank, from 1 up,
// with room in its root region, once the code, data and strings are placed.
// Returns 0 when none has room.
static int
reserveFsLib(void)
{
int b;

    for( b = 1; b < gBankCount; b++ )
    {
        if( roomIn(b) >= gFsWords )
        {
            gBanks[b].fsLib = 1;
            gBanks[b].used += gFsWords;
            return 1;
        }
    }
    return 0;
}

// Gives the decimal conversions their words in the lowest bank, from 1 up,
// whose root region has room for them once the program is placed.
// Returns 0 when it fails.
static int
reserveFconv(void)
{
FuncInfo *fnP;
int zero;
int b;

    // With no room above bank 0, a first placement keeps them in bank 0.
    // A fill placement then fails and gives way to the first, unless bank 0
    // is open to them.
    // Their functions get the bank, which their callers' jda, by gen.c's
    // jdaMergeable, and a handler's saved words, by sigRuns, read.
    gFcvBank = 0;
    zero = zeroFirst(gFcvWords);
    for( b = 1; !zero && (b < gBankCount); b++ )
    {
        if( roomIn(b) >= gFcvWords )
        {
            gBanks[b].fconv = 1;
            gBanks[b].used += gFcvWords;
            gFcvBank = b;
            break;
        }
    }
    if( (gFcvBank == 0) && !zero && !zeroTakes(gFcvWords) )
    {
        return 0;
    }
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->runtimeFileP && (strcmp(fnP->runtimeFileP, "fconv.am1") == 0) )
        {
            fnP->bank = gFcvBank;
        }
    }
    genSetFcvBank(gFcvBank);
    return 1;
}

// Gives the break level's copy of the conversions its words as reserveFconv
// gives main's, after main's, in main's bank when it has room for both.
// Returns 0 when it fails.
// Notes:
// - The handler's calls name the copy by its bank, by bankOfName, and make
//   a jda only from that bank, by gen.c's jdaMergeable.
static int
reserveFconvBreak(void)
{
int zero;
int b;

    // With no room above bank 0, a first placement keeps it in bank 0 with
    // the other break copies.
    // A fill placement then fails and gives way to the first, unless bank 0
    // is open to them.
    gFcvBreakBank = 0;
    zero = zeroFirst(gFcvWords);
    for( b = 1; !zero && (b < gBankCount); b++ )
    {
        if( roomIn(b) >= gFcvWords )
        {
            gBanks[b].fconvBreak = 1;
            gBanks[b].used += gFcvWords;
            gFcvBreakBank = b;
            break;
        }
    }
    genSetFcvBreakBank(gFcvBreakBank);
    return ( zero || (gFcvBreakBank != 0) || zeroTakes(gFcvWords) );
}

// Gives the signal handlers' save table its words as reserveFconv gives the
// conversions theirs, and bank 0's fill does not weigh it.
// Returns 0 when it fails.
static int
reserveSigTable(void)
{
int zero;
int b;

    // With no room above bank 0, a first placement keeps it in bank 0,
    // after __sgpush and __sgpop.
    // A fill placement, whose room was measured without it, then fails and
    // gives way to the first, unless bank 0 is open to it.
    gSgtBank = 0;
    zero = zeroFirst(gSgtWords);
    for( b = 1; !zero && (b < gBankCount); b++ )
    {
        if( roomIn(b) >= gSgtWords )
        {
            gBanks[b].sigTable = 1;
            gBanks[b].used += gSgtWords;
            gSgtBank = b;
            break;
        }
    }
    genSetSigTableBank(gSgtBank);
    return ( zero || (gSgtBank != 0) || zeroTakes(gSgtWords) );
}

// Returns the words a drum text's literal takes, its chars and the zero
// after them, two to a word.
static int
dtWords(StrLit *strP)
{
    return ( (strP->len + 2) / 2 );
}

// Packs the count distinct literals at textsPP, which #pragma drumtext
// keeps on the drum, into text overlays, longest first, each into the first
// overlay with room, and sets marksP[i] to literal i's mark.
// Returns nonzero, reported at locsP[i] for the literal that fails, when the
// marks cannot number the overlays.
// Notes:
// - The window holds two buffers of B words, B the longest literal's words,
//   at least 2.
//   An overlay is the window's words, its two header words included, so
//   any literal read from its start fits a buffer.
// - A mark's word field holds every word of an overlay's 2B - 2 after its
//   header, and its overlay field the rest of 17 bits.
int
bankDrumTextPack(StrLit **textsPP, int count, TaBits *marksP, SrcLoc *locsP)
{
int words;
int most;
int i;
int j;
int k;

    gDtTextsPP = textsPP;
    gDtCount = count;
    gDtOrderP = treeAlloc((size_t)(count + 1) * sizeof(int));
    gDtOvlP = treeAlloc((size_t)(count + 1) * sizeof(int));
    gDtOffP = treeAlloc((size_t)(count + 1) * sizeof(int));
    gDtUsedP = treeAlloc((size_t)(count + 1) * sizeof(int));
    gDtB = 2;
    for( i = 0; i < count; i++ )
    {
        if( dtWords(textsPP[i]) > gDtB )
        {
            gDtB = dtWords(textsPP[i]);
        }
    }
    for( gDtShift = 0; (1 << gDtShift) <= ((2 * gDtB) - 1); gDtShift++ )
    {
    }

    // Longest first, in source order on a tie.
    for( i = 0; i < count; i++ )
    {
        words = dtWords(textsPP[i]);
        for( k = i; (k > 0) && (dtWords(textsPP[gDtOrderP[k - 1]]) < words); k-- )
        {
            gDtOrderP[k] = gDtOrderP[k - 1];
        }
        gDtOrderP[k] = i;
    }

    // Each into the first overlay with room for it.
    gDtOverlays = 0;
    most = 1 << (17 - gDtShift);
    for( k = 0; k < count; k++ )
    {
        i = gDtOrderP[k];
        words = dtWords(textsPP[i]);
        for( j = 0; (j < gDtOverlays) && ((gDtUsedP[j] + words) > ((2 * gDtB) - 2)); j++ )
        {
        }
        if( j == gDtOverlays )
        {
            if( gDtOverlays == most )
            {
                diagError(locsP[i], "#pragma drumtext's strings need more than the %d text overlays of %d words their marks can number",
                          most, (2 * gDtB));
                gDtCount = 0;
                return 1;
            }
            gDtUsedP[gDtOverlays++] = 0;
        }
        gDtOvlP[i] = j;
        gDtOffP[i] = gDtUsedP[j];
        gDtUsedP[j] += words;
        marksP[i] = (TaBits)(0400000 | (j << gDtShift) | gDtOffP[i]);
    }
    return 0;
}

// Returns nonzero when the program keeps literals on the drum.
int
bankDrumText(void)
{
    return ( gDtCount > 0 );
}

// Sets *bankP, *firstP and *lastP to the drum text's window, the machine's
// bank and its first and last words there, for -size.
// Returns 0 when the program has none.
int
bankDrumTextWindow(int *bankP, int *firstP, int *lastP)
{
    if( gDtBank < 0 )
    {
        return 0;
    }
    *bankP = bankNumber(gDtBank);
    *firstP = gDtFirst;
    *lastP = gDtFirst + (2 * gDtB) - 1;
    return 1;
}

static void writeDrumText(FILE *outP);

// Returns the word after the last bank 0 has for the program, the lowest
// placed __asm above the start-up code, else the read-in loader's first word.
static int
zeroTop(void)
{
Placed *pP;

    pP = placedCeiling();
    return ( (pP && (pP->first < ZERO_END))?pP->first:ZERO_END );
}

// Places the drum text's window in bank 0, for a program gen.c keeps there
// under -banks 1.
// The window is the 2B words below the read-in loader, up to 07750, or below
// the lowest placed __asm.
// Notes:
// - The window holds no word of the tape, but am1 refuses a window that
//   reaches the loader's words, 07751 up, though a loaded program can
//   use them.
//   The tape's words, and the recursion stack and the heap in bank 0,
//   end below the window (bankZeroEnd).
// - The text overlays and the table follow bank 0's words
//   (bankWriteDrumTextZero).
void
bankDrumTextZero(void)
{
    gDtBank = -1;
    if( gDtCount > 0 )
    {
        gDtBank = 0;
        gDtFirst = zeroTop() - (2 * gDtB);
    }
}

// Returns the word after the last that bank 0's recursion stack and heap
// can take, the read-in loader's first word, or the first word of the lowest
// placed __asm or the drum text's window when that is lower.
int
bankZeroEnd(void)
{
    return ( ((gDtBank == 0) && (gDtFirst < zeroTop()))?gDtFirst:zeroTop() );
}

// Writes the drum text's window, its overlays and the overlay table after
// bank 0's words, for a program gen.c keeps in bank 0.
void
bankWriteDrumTextZero(FILE *outP)
{
    if( gDtBank != 0 )
    {
        return;
    }
    fprintf(outP, "\n// the drum text's window, below the read-in loader, holding no word of the tape\n");
    fprintf(outP, "%%%%window __dtw, 0%o, 0%o\n", gDtFirst, (gDtFirst + (2 * gDtB) - 1));
    writeDrumText(outP);
    fprintf(outP, "\n// the overlay table, which the fetch reads\n");
    sizeMark(outP, SIZE_DATA);
    fprintf(outP, "%%%%ovtable\n");
    sizeMark(outP, SIZE_TEXT);
}

// Writes the drum text's defines for __c1_dtfetch (devio.am1).
// windows and count are the %%window lines and the overlays written to the
// table before the drum text's.
static void
writeDtDefines(FILE *outP, int windows, int count)
{
    // C1_DTFIRST is the first text overlay's entry's offset in the table,
    // after the code's overlays, and C1_DTNUM its number in its header,
    // which -fcontrol-dtstamp makes the check expect wrong.
    // C1_DTWIN is the window's 16-bit address, C1_DTB the words of each of
    // its buffers, and C1_DTMASK a mark's word field.
    // A mark's overlay field is the mark shifted right by C1_DTSH1 and
    // then C1_DTSH2, when there is one, each 9 places at most.
    fprintf(outP, "#define C1_DTFIRST 0%o\n#define C1_DTNUM 0%o\n#define C1_DTWIN 0%o\n#define C1_DTB 0%o\n#define C1_DTMASK 0%o\n",
            (1 + windows + (4 * count)), (count + 1 + gBankDtStamp), ((bankNumber(gDtBank) << 12) + gDtFirst), gDtB,
            ((1 << gDtShift) - 1));
    fprintf(outP, "#define C1_DTSH1 %ds\n", (gDtShift > 9)?9:gDtShift);
    if( gDtShift > 9 )
    {
        fprintf(outP, "#define C1_DTSH2 %ds\n", (gDtShift - 9));
    }
}

// Writes the overlay table's and the drum text's defines for a program
// gen.c keeps in bank 0, whose table holds the text's window and overlays
// alone.
void
bankWriteZeroTableDefines(FILE *outP)
{
    if( gDtBank != 0 )
    {
        return;
    }
    fprintf(outP, "#define C1_OVTABLE %s\n#define C1_OVFIRST 02\n#define C1_OVCOUNT 0%o\n", bankHomeText("ovTable"), gDtOverlays);
    writeDtDefines(outP, 1, 0);
}

// Gives the drum text's window its 2B words at the top of the root region
// of the lowest bank, from 1 up, with room, and the overlay table the text
// overlays' entries and a word for the window.
// Returns 1, or 0 when no bank has room.
// Notes:
// - The table goes in the highest of the code's window banks and the
//   text's, after every overlay, as am1 requires.
//   Where the code's overlays put it below the text's bank, it moves there.
// - With no table for the code's overlays, the text brings the stamp and a
//   word for each declared window.
// - autoWindows places the table of automatic overlays later, and adds the
//   text's words then.
static int
reserveDrumText(void)
{
Window *wP;
int words;
int need;
int tb;
int b;

    gDtBank = -1;
    if( gDtCount == 0 )
    {
        return 1;
    }
    need = 2 * gDtB;
    words = 1 + (4 * gDtOverlays);
    tb = -1;
    if( !gAutoPhase )
    {
        for( b = 1; b < gBankCount; b++ )
        {
            if( gBanks[b].table )
            {
                tb = b;
            }
        }
        if( tb < 0 )
        {
            words++;
            for( wP = ovlWindows(); wP; wP = wP->nextP )
            {
                words++;
            }
        }
    }
    for( b = 1; b < gBankCount; b++ )
    {
        if( gAutoPhase || (b < tb) )
        {
            if( (roomIn(b) >= need) && (gAutoPhase || (roomIn(tb) >= words)) )
            {
                break;
            }
        }
        else if( b == tb )
        {
            if( roomIn(b) >= (need + words) )
            {
                break;
            }
        }
        else if( roomIn(b) >= (need + words + ((tb >= 0)?gTableWords:0)) )
        {
            break;
        }
    }
    if( b >= gBankCount )
    {
        return 0;
    }
    if( !gAutoPhase && (b > tb) )
    {
        if( tb >= 0 )
        {
            gBanks[tb].table = 0;
            gBanks[tb].used -= gTableWords;
            words += gTableWords;
        }
        gBanks[b].table = 1;
        gBanks[b].used += words;
    }
    else if( !gAutoPhase )
    {
        gBanks[tb].used += words;
    }
    gBanks[b].limit -= need;
    gDtFirst = gBanks[b].origin + gBanks[b].limit;
    gDtBank = b;
    return 1;
}

// Writes the drum text's overlays between %%overlay and %%endoverlay, each
// holding its literals packed two chars to a word, the high half first.
static void
writeDrumText(FILE *outP)
{
StrLit *strP;
unsigned int hi;
unsigned int lo;
int i;
int j;
int k;
int c;
int n;

    for( j = 0; j < gDtOverlays; j++ )
    {
        fprintf(outP, "\n// ---- drum text overlay %d, in window __dtw\n%%%%overlay __dt%d, __dtw\n", (j + 1), (j + 1));
        for( k = 0; k < gDtCount; k++ )
        {
            i = gDtOrderP[k];
            if( gDtOvlP[i] != j )
            {
                continue;
            }
            strP = gDtTextsPP[i];
            fprintf(outP, "// 0%o: \"", (0400000 | (j << gDtShift) | gDtOffP[i]));
            for( n = 0; (n < strP->len) && (n < 40); n++ )
            {
                c = strP->charsP[n];
                fputc(((c >= 040) && (c < 0177))?c:'.', outP);
            }
            fprintf(outP, "%s\"\n", (strP->len > 40)?"...":"");
            for( n = 0; n < (2 * dtWords(strP)); n += 2 )
            {
                hi = (n < strP->len)?(strP->charsP[n] & 0777):0;
                lo = ((n + 1) < strP->len)?(strP->charsP[n + 1] & 0777):0;
                fprintf(outP, "    0%06o\n", ((hi << 9) | lo));
            }
        }
        fprintf(outP, "%%%%endoverlay\n");
    }
}

// Returns the words the am1 unit adds to the bank fnP is placed in, all
// of them when fnP is the first function placed whose __asm names it, else
// 0.
static int
unitCostWith(FuncInfo *fnP)
{
    return ( ((gUnitWords > 0) && (gUnitBank < 0) && unitNamedBy(fnP))?gUnitWords:0 );
}

// Gives the am1 unit its words in bank b, fnP's, when fnP is the first
// function placed whose __asm names it.
static void
placeUnitWith(FuncInfo *fnP, int b)
{
    if( unitCostWith(fnP) > 0 )
    {
        gUnitBank = b;
        gBanks[b].unit = 1;
        gBanks[b].used += gUnitWords;
    }
}

// Returns nonzero when fnP's __asm words name a label of the am1 unit and the
// unit is outside fnP's bank, which writeFunc refuses.
static int
unitAway(FuncInfo *fnP)
{
    return ( (gUnitWords > 0) && (fnP->bank != bankUnitBank()) && unitNamedBy(fnP) );
}

// Holds in bank b, fnP's, the words of the data its __asm words name, so
// that nothing placed later takes the room and leaves the __asm refused.
// Notes:
// - Without room for all of it nothing is held, and writeFunc refuses what
//   then goes to another bank.
// - Bank 0 needs none held, since the fill leaves the first placement's data
//   its room there.
static void
holdAsmData(FuncInfo *fnP, int b)
{
AsmData data;

    if( b <= 0 )
    {
        return;
    }
    asmDataOf(fnP, 0, &data);
    if( (data.words > 0) && (roomIn(b) >= data.words) )
    {
        asmDataOf(fnP, b, &data);
    }
}

// Gives the am1 unit its words in the bank of the first placed __asm above
// bank 0 that names it, when it has room there, before any code is placed.
static void
placeUnitWithPlaced(void)
{
Placed *pP;
AsmUse *uP;

    for( pP = placedList(); pP && (gUnitWords > 0) && (gUnitBank < 0); pP = pP->nextP )
    {
        for( uP = pP->usesP; uP && !uP->unit; uP = uP->nextP )
        {
        }
        if( uP && (pP->bank > 0) && (roomIn(pP->bank) >= gUnitWords) )
        {
            gUnitBank = pP->bank;
            gBanks[gUnitBank].unit = 1;
            gBanks[gUnitBank].used += gUnitWords;
        }
    }
}

// Gives the am1 unit its words once the program is placed, when no function
// placed with it names it.
// Returns 0 when no bank has room.
// Notes:
// - A function in an overlay, whose bank is its window's, can name it, and
//   the unit goes there when it has room.
// - A unit no __asm names goes in the lowest bank from 1 up with room, or in
//   bank 0 when there is no other to take.
static int
reserveUnit(void)
{
int b;
int k;

    for( k = 0; k < gOrderCount; k++ )
    {
        b = gOrderP[k]->bank;
        if( (b >= 1) && unitNamedBy(gOrderP[k]) && (roomIn(b) >= gUnitWords) )
        {
            placeUnitWith(gOrderP[k], b);
            return 1;
        }
    }
    for( b = 1; b < gBankCount; b++ )
    {
        if( roomIn(b) >= gUnitWords )
        {
            gUnitBank = b;
            gBanks[b].unit = 1;
            gBanks[b].used += gUnitWords;
            return 1;
        }
    }
    if( bankHomeAlone() )
    {
        gUnitBank = 0;
        gBanks[0].unit = 1;
        gBanks[0].used += gUnitWords;
        return 1;
    }
    return 0;
}

// Returns the bank the placement gave the am1 files on the command line,
// 0 when the program is in bank 0 alone.
int
bankUnitBank(void)
{
    return ( (gUnitBank > 0)?gUnitBank:0 );
}

// Refuses, once, #pragma stack's signals with fewer words than the signal
// handlers' saved words, which the pragma says it holds.
// Notes:
// - It runs as the program is written, when the saved words are final, so
//   it covers a trial placement that is accepted as it is.
// - A placement bank 0 is opened to is written first by a silenced child, to
//   be measured, where a refusal would be taken for a lack of room.
//   The accepted one is written again, and refused then.
static void
stackSignalsCheck(void)
{
    if( gProgram.stackSignals && !gOpenWanted && !gStackSignalsTold && (gProgram.stackWords < genSigSaveWords()) )
    {
        gStackSignalsTold = 1;
        diagError(gProgram.stackLoc, "#pragma stack(%d, ..., signals): the signal handlers' saved words are %d, more than the stack's",
                  gProgram.stackWords, genSigSaveWords());
    }
}

// Returns the recursion stack's words, #pragma stack's, else STACK_LEAST,
// with, in a program with signals, the words a handler's call pushes.
static int
stackNeed(void)
{
    return genStackNeed(gProgram.stackWords?gProgram.stackWords:STACK_LEAST);
}

// Returns nonzero when the placement can take bank b and it holds nothing
// and no window, so every word is free.
static int
bankEmpty(int b)
{
    return ( bankMayTake(b) && (gBanks[b].used == 0) && (gBanks[b].stack == 0) && !hasWindow(b) && (gBanks[b].origin == 0)
             && (gBanks[b].limit == BANK_WORDS) );
}

// Returns words, those free at the end of bank b's root region, with those of
// each empty bank after b, as many banks as make need, extend mode making
// their addresses consecutive.
// *lastP is the last bank they reach, b when they cross into none.
// Notes:
// - A root region that ends below its bank's end has a window or a placed
//   __asm above it, so nothing crosses from it.
static int
crossRoom(int b, int words, int need, int *lastP)
{
int k;

    *lastP = b;
    if( (gBanks[b].origin + gBanks[b].limit) != BANK_WORDS )
    {
        return words;
    }
    for( k = (b + 1); (words < need) && (k < gBankCount) && bankEmpty(k); k++ )
    {
        words += BANK_WORDS;
        *lastP = k;
    }
    return words;
}

// Returns the words free for the recursion stack from bank b, going on
// through the empty banks after it only when #pragma stack gives its words
// and b alone has fewer than need.
// *lastP is the last bank they reach.
static int
stackRoom(int b, int need, int *lastP)
{
int words;

    *lastP = b;
    words = roomIn(b);
    if( (words < 0) || (gProgram.stackWords == 0) )
    {
        return words;
    }
    return crossRoom(b, words, need, lastP);
}

// Returns the bank a recursion stack that fits no one bank starts from, the
// first with need words when it crosses on, looked for from bank from up and
// then from bank 1, or the bank with the most when none has them.
static int
stackRunBank(int from, int need)
{
int best;
int most;
int room;
int last;
int b;
int k;

    best = from;
    most = -1;
    b = from;
    for( k = 1; (k < gBankCount) && (most < need); k++ )
    {
        room = stackRoom(b, need, &last);
        if( room > most )
        {
            most = room;
            best = b;
        }
        b = ((b + 1) < gBankCount)?(b + 1):1;
    }
    return best;
}

// Places the recursion stack, once the code, data and strings are placed,
// at the top of the root region of its bank, or from there through the empty
// banks after it.
// Returns nonzero, reported unless a trial, when there is no room.
static int
placeStack(void)
{
int need;
int last;
int size;
int room;
int words;
int b;
int k;

    // The bank is #pragma stack's, else the last bank the layout fills, or
    // the first above it with room when that has too few words.
    // When no one bank has the words #pragma stack gives, the stack crosses
    // on into empty banks.
    // A stack in bank 0 follows bank 0's words to the read-in loader.
    // Only am1 knows that room, and asserts it.
    gStackIn = -1;
    gProgram.stackFirst = -1;
    gProgram.stackSize = 0;
    if( !gProgram.recursive )
    {
        return 0;
    }
    need = gMeasuring?1:stackNeed();
    if( gProgram.stackBank >= 0 )
    {
        b = gProgram.stackBank;
    }
    else
    {
        last = 0;
        for( b = 1; b < gBankCount; b++ )
        {
            if( bankMayTake(b) && (gBanks[b].used > 0) )
            {
                last = b;
            }
        }
        b = last;
        if( (b > 0) && (roomIn(b) < need) )
        {
            for( b = last + 1; (b < gBankCount) && (roomIn(b) < need); b++ )
            {
            }
            if( b >= gBankCount )
            {
                b = last;
            }
        }
        if( (b == 0) && (gZeroRoom >= 0) )
        {
            // The fill measured bank 0's room without the stack, which
            // moves no word of the tape, so take the first bank above with
            // room.
            for( b = 1; (b < gBankCount) && (roomIn(b) < need); b++ )
            {
            }
            if( b >= gBankCount )
            {
                b = 1;
            }
        }
        if( (b > 0) && (gProgram.stackWords > 0) && (roomIn(b) < need) )
        {
            b = stackRunBank(b, need);
        }
    }
    if( b == 0 )
    {
        gStackIn = 0;
        return 0;
    }
    room = stackRoom(b, need, &last);
    if( room < need )
    {
        if( last > b )
        {
            roomLine("the recursion stack needs %d words from bank %d on, which has %d left with the empty banks after it (#pragma stack names its words and bank)",
                     need, b, room);
        }
        else
        {
            roomLine("the recursion stack needs %d words in bank %d, which has %d left (#pragma stack names its words and bank)",
                     need, b, room);
        }
        gNoRoom = 1;
        return 1;
    }
    // The stack takes every free word there, but while automatic overlays
    // are placed, or when the program has a heap, only the words it needs.
    // Their windows, placed next, and the heap, placed last, have the rest.
    size = (gAutoPhase || gProgram.needHeap)?need:room;
    // It ends at its last bank's end, so the words it needs can all lie in
    // the banks after b.
    while( size <= ((last - b) * BANK_WORDS) )
    {
        b++;
    }
    for( k = b; k <= last; k++ )
    {
        words = (k == b)?(size - ((last - b) * BANK_WORDS)):BANK_WORDS;
        gBanks[k].limit -= words;
        gBanks[k].stack = words;
    }
    gStackIn = b;
    gProgram.stackFirst = (b << 12) + gBanks[b].origin + gBanks[b].limit;
    gProgram.stackSize = size;
    return 0;
}

// Places the recursion stack in a first placement whose save table went
// above bank 0, moving the table to bank 0 when it leaves the stack no room.
// Returns nonzero, reported unless a trial, when there is no room.
// Notes:
// - The stack, which holds the words the table names, needs more of a bank
//   than the table, and c1 reports a bank 0 the table overfills.
// - It is not for a fill placement, whose room in bank 0 was measured
//   without the table.
//   There the stack's failure gives way to the first placement, as
//   reserveSigTable's does.
static int
placeStackBesideTable(void)
{
int quiet;
int noRoom;
int failed;

    quiet = gQuietRoom;
    noRoom = gNoRoom;
    gQuietRoom = 1;
    failed = placeStack();
    gQuietRoom = quiet;
    if( !failed )
    {
        return 0;
    }
    gNoRoom = noRoom;
    gRoomTextP = "";
    gBanks[gSgtBank].sigTable = 0;
    gBanks[gSgtBank].used -= gSgtWords;
    gSgtBank = 0;
    genSetSigTableBank(0);
    return placeStack();
}

// Returns the words free for the heap in bank b, from its other words to
// its root region's end, and when cross is set on through each empty bank
// after it, extend mode making their addresses consecutive.
// Notes:
// - *lastP is the last bank they reach.
//   A bank with a code or data overlay's window has none.
//   The drum text's window takes the top of its bank's root region, which
//   the bank's limit already leaves out, so the words below it are free.
// - c1's count of a bank's words is at least what am1 places, so am1 can
//   find more.
static int
heapRoom(int b, int cross, int *lastP)
{
int words;

    *lastP = b;
    if( !bankMayTake(b) || hasCodeWindow(b) )
    {
        return 0;
    }
    words = gBanks[b].limit - gBanks[b].used;
    return ( cross?crossRoom(b, words, (MAX_BANKS * BANK_WORDS), lastP):words );
}

// Adds a run of the heap starting in bank b, 1 or more, of words when sized
// is set, else every free word to the end of bank last's root region.
// b and the banks to last are the machine's numbers too, since the heap goes
// in no bank the home bank's exchange changes but bank 0 (heapAddZero).
static void
heapAdd(int b, int sized, int words, int last)
{
HeapRun *rP;

    rP = &gHeapRuns[gHeapRunCount++];
    rP->bank = b;
    rP->label = ( gBanks[b].used > 0 );
    rP->first = ((b << 12) + gBanks[b].origin);
    rP->lastBank = last;
    rP->words = sized?words:0;
    if( sized )
    {
        rP->end = rP->label?-1:(rP->first + words);
    }
    else
    {
        rP->end = (last > b)?((last + 1) << 12):(rP->first + gBanks[b].limit);
    }
}

// Adds bank 0's run of the heap after bank 0's other words, whose room only
// am1 knows, words long when sized is set, else every word to the read-in
// loader, or to the recursion stack or the drum text's window when either is
// in bank 0 (bankZeroEnd).
static void
heapAddZero(int sized, int words)
{
HeapRun *rP;

    rP = &gHeapRuns[gHeapRunCount++];
    rP->bank = 0;
    rP->label = 1;
    rP->first = 0;
    rP->lastBank = 0;
    rP->words = sized?words:0;
    rP->end = sized?-1:((bankNumber(0) << 12) + bankZeroEnd() - ((gStackIn == 0)?stackNeed():0));
}

// Returns the heap's words, #pragma heap's or the default, one above bank 0
// when only bank 0 is measured.
static int
heapNeed(void)
{
    if( gMeasuring && (gProgram.heapBank != 0) )
    {
        return 1;
    }
    return ( gProgram.heapWords?gProgram.heapWords:HEAP_WORDS );
}

// Places the heap after everything else, windows and the stack included.
// Returns nonzero, reported unless a trial, when there is no room, a "no
// room" the automatic overlays answer as the stack's.
static int
placeHeap(void)
{
int named;
int need;
int room;
int best;
int bestBank;
int last;
int b;

    // Under #pragma heap(all) it is every free run, only bank B's with
    // heap(all, B).
    // Otherwise it is one run of its words, in #pragma heap's bank, crossing
    // on into empty banks, or the first long enough from bank 1 up.
    // It goes in bank 0 only when named or when there is no other bank, as
    // under -banks 1, where am1 checks the room.
    gHeapRunCount = 0;
    if( !gProgram.needHeap )
    {
        return 0;
    }
    named = gProgram.heapBank;
    if( gProgram.heapAll )
    {
        if( named <= 0 )
        {
            heapAddZero(0, 0);
        }
        for( b = 1; b < gBankCount; b++ )
        {
            if( !bankMayTake(b) || ((named >= 0) && (b != named)) )
            {
                continue;
            }
            room = heapRoom(b, (named < 0), &last);
            if( room > 0 )
            {
                heapAdd(b, 0, 0, last);
                b = last;
            }
        }
        return 0;
    }
    need = heapNeed();
    if( (named == 0) || (bankOthers() == 0) )
    {
        heapAddZero(1, need);
        return 0;
    }
    if( named > 0 )
    {
        room = heapRoom(named, 1, &last);
        if( room >= need )
        {
            heapAdd(named, 1, need, last);
            return 0;
        }
        roomLine("the heap needs %d words in bank %d, which has %d free, %d short (#pragma heap names its words and bank)",
                 need, named, room, (need - room));
        gNoRoom = 1;
        return 1;
    }
    best = -1;
    bestBank = 1;
    for( b = 1; b < gBankCount; b++ )
    {
        if( !bankMayTake(b) )
        {
            continue;
        }
        room = heapRoom(b, 1, &last);
        if( room >= need )
        {
            heapAdd(b, 1, need, last);
            return 0;
        }
        if( room > best )
        {
            best = room;
            bestBank = b;
        }
    }
    roomLine("the heap needs %d words%s, and the most in one run is %d, in bank %d: %d short (#pragma heap names its words and bank)",
             need, gProgram.heapWords?"":" (the default)", best, bestBank, (need - best));
    gNoRoom = 1;
    return 1;
}

// Returns the run of the heap that starts in bank b, or NULL.
static HeapRun *
heapRunIn(int b)
{
int k;

    for( k = 0; k < gHeapRunCount; k++ )
    {
        if( gHeapRuns[k].bank == b )
        {
            return &gHeapRuns[k];
        }
    }
    return NULL;
}

// Places the heap of a program gen.c keeps in bank 0, banks 1 up being
// empty, and its recursion stack, if any, in bank 0.
// Returns nonzero, reported, when the heap has no room.
int
bankZeroPlace(void)
{
    memset(gBanks, 0, sizeof(gBanks));
    rootRegions();
    gStackIn = gProgram.recursive?0:-1;
    gQuietRoom = 0;
    gNoRoom = 0;
    return placeHeap();
}

// Writes the table of the heap's runs in bank 0, when the program reaches
// the heap, each run's first word and the word after its last as full
// addresses, then 0, which malloc.c reads as __c1_hruns.
void
bankWriteHeapTable(FILE *outP)
{
HeapRun *rP;
int k;

    if( !gProgram.needHeap )
    {
        return;
    }
    fprintf(outP, "\n// the heap's runs: first, after\nc___c1_hruns,\n");
    for( k = 0; k < gHeapRunCount; k++ )
    {
        rP = &gHeapRuns[k];
        if( rP->bank == 0 )
        {
            fprintf(outP, "    %s\n", bankHomeText("__hz"));
        }
        else if( rP->label )
        {
            fprintf(outP, "    __hb:%o\n", rP->bank);
        }
        else
        {
            fprintf(outP, "    0%o\n", rP->first);
        }
        if( rP->end >= 0 )
        {
            fprintf(outP, "    0%o\n", rP->end);
        }
        else if( rP->bank == 0 )
        {
            fprintf(outP, "    %s+0%o\n", bankHomeText("__hz"), rP->words);
        }
        else
        {
            fprintf(outP, "    __hb:%o+0%o\n", rP->bank, rP->words);
        }
    }
    fprintf(outP, "    0\n");
}

// Writes what follows bank 0's constants, the heap's run there, the
// recursion stack when it is there, and the check against the read-in
// loader and the drum text's window.
void
bankWriteZeroTail(FILE *outP)
{
HeapRun *rP;

    // A sized run is reserved by moving the location, so no heap word is on
    // the tape.
    // Under heap(all) the stack takes the top.
    rP = heapRunIn(0);
    if( rP )
    {
        fprintf(outP, "// the heap's run in bank %d\n__hz,\n", gHomeBank);
        if( rP->end < 0 )
        {
            fprintf(outP, "    assert . + 0%o <= 0%o, \"bank %d has no room for the heap's 0%o words (#pragma heap)\"\n",
                    rP->words, bankZeroEnd(), gHomeBank, rP->words);
            fprintf(outP, "__hz+0%o/\n", rP->words);
        }
        else if( gStackIn == 0 )
        {
            fprintf(outP, "    assert . + 0%o <= 0%o, \"bank %d has no room for the recursion stack's 0%o words (#pragma stack)\"\n",
                    stackNeed(), bankZeroEnd(), gHomeBank, stackNeed());
            fprintf(outP, "0%o/\n", (bankZeroEnd() - stackNeed()));
        }
    }
    if( gStackIn >= 0 )
    {
        stackSignalsCheck();
    }
    if( gStackIn == 0 )
    {
        // The recursion stack in bank 0 takes the words after bank 0's
        // other words, to the read-in loader or the drum text's window.
        fprintf(outP, "__stack,\n");
        fprintf(outP, "    assert . + 0%o <= 0%o, \"bank %d has no room for the recursion stack's 0%o words (#pragma stack)\"\n",
                stackNeed(), bankZeroEnd(), gHomeBank, stackNeed());
    }
    fprintf(outP, "    assert . <= 07751, \"bank %d runs into the read-in loader at 07751\"\n", gHomeBank);
    if( bankZeroEnd() < 07751 )
    {
        fprintf(outP, "    assert . <= 0%o, \"bank %d runs into %s at 0%o\"\n", bankZeroEnd(), gHomeBank,
                (gDtBank == 0)?"the drum text's window":"an __asm at a given address", bankZeroEnd());
    }
}

// Returns the words the program has in bank 0 after its tape's, for the
// recursion stack, a sized heap and the drum text's window.
int
bankZeroWords(void)
{
HeapRun *rP;
int words;

    rP = heapRunIn(0);
    words = ( (rP && (rP->end < 0))?rP->words:0 );
    words += ( (gStackIn == 0)?stackNeed():0 );
    words += ( (gDtBank == 0)?(2 * gDtB):0 );
    return words;
}

// Writes the label of the heap's run that starts after bank b's other
// words, b being 1 or more, after the bank's constants, with am1's check of
// a sized run's room.
static void
writeHeapLabel(FILE *outP, int b)
{
HeapRun *rP;
int bound;

    rP = heapRunIn(b);
    if( !rP || !rP->label )
    {
        return;
    }
    fprintf(outP, "// the heap's run\n__hb,\n");
    if( rP->end < 0 )
    {
        bound = ((rP->lastBank > b)?((rP->lastBank - b + 1) * BANK_WORDS):(gBanks[b].origin + gBanks[b].limit));
        fprintf(outP, "    assert . + 0%o <= 0%o, \"bank %d has no room for the heap's 0%o words (#pragma heap)\"\n",
                rP->words, bound, b, rP->words);
    }
}

// Writes the heap's lines of -map.
void
bankHeapMap(FILE *outP)
{
HeapRun *rP;
int k;

    if( gHeapRunCount == 0 )
    {
        return;
    }
    if( gProgram.heapAll )
    {
        fprintf(outP, "the heap, every free word:\n");
    }
    else
    {
        fprintf(outP, "the heap, %d words:\n", heapNeed());
    }
    for( k = 0; k < gHeapRunCount; k++ )
    {
        rP = &gHeapRuns[k];
        if( rP->label && (rP->end < 0) )
        {
            fprintf(outP, "  heap run: %d words after bank %d's own\n", rP->words, bankNumber(rP->bank));
        }
        else if( rP->label )
        {
            fprintf(outP, "  heap run: after bank %d's own words to 0%o\n", bankNumber(rP->bank),
                    (rP->end - 1));
        }
        else
        {
            fprintf(outP, "  heap run: 0%o to 0%o, %d words\n", rP->first, (rP->end - 1), (rP->end - rP->first));
        }
    }
}

// Warns, at #pragma heap, when #pragma heap(all)'s runs come to fewer words
// than the heap a program gets with no pragma, since heap(all) has no
// minimum and code that grows takes the words silently.
// Notes:
// - highestP[b] is bank b's highest address as am1 -S gave it, -1 for a
//   bank it did not list.
//   A run that starts at a label starts the word after it.
// - A sized heap gets its words or no room is reported, so it is not
//   checked.
void
bankHeapCheck(const int *highestP)
{
HeapRun *rP;
const char *whyP;
char whyText[24];
int start;
int total;
int k;

    if( !gProgram.needHeap || !gProgram.heapAll )
    {
        return;
    }
    total = 0;
    for( k = 0; k < gHeapRunCount; k++ )
    {
        rP = &gHeapRuns[k];
        if( !rP->label )
        {
            start = rP->first;
        }
        else if( highestP[bankNumber(rP->bank)] >= 0 )
        {
            start = ((bankNumber(rP->bank) << 12) + highestP[bankNumber(rP->bank)] + 1);
        }
        else
        {
            // For a bank with words that am1 did not list, the heap is not
            // measured, and nothing is claimed.
            return;
        }
        if( rP->end > start )
        {
            total += (rP->end - start);
        }
    }
    if( total >= HEAP_WORDS )
    {
        return;
    }
    if( gBankSpread )
    {
        whyP = ", under -spread, which makes no automatic overlays";
    }
    else if( gBankCount < MAX_BANKS )
    {
        snprintf(whyText, sizeof(whyText), " (%s)", bankCountSource());
        whyP = whyText;
    }
    else
    {
        whyP = "";
    }
    diagWarning(gProgram.heapLoc, "#pragma heap(all) leaves the heap %d words, fewer than the %d a program gets with no pragma: the program's code and data take the rest of %d bank%s%s",
                total, HEAP_WORDS, bankUsable(), (bankUsable() == 1)?"":"s", whyP);
}

// Returns the words of every run of the heap, for -size.
// Notes:
// - highestP[b] is bank b's highest address as am1 -S gave it, -1 for a
//   bank it did not list, whose run then starts at the bank's first word.
//   A run that starts at a label starts the word after that address, as
//   bankHeapCheck counts it.
int
bankHeapWords(const int *highestP)
{
HeapRun *rP;
int start;
int total;
int k;

    total = 0;
    for( k = 0; k < gHeapRunCount; k++ )
    {
        rP = &gHeapRuns[k];
        if( rP->end < 0 )
        {
            total += rP->words;
            continue;
        }
        start = ( rP->label?((bankNumber(rP->bank) << 12) + highestP[bankNumber(rP->bank)] + 1):rP->first );
        if( rP->end > start )
        {
            total += (rP->end - start);
        }
    }
    return total;
}

// Bank 0's free room.

static int inRun(int k, int b, int init);
static int hasRun(int b, int init);

// Returns nonzero when bank 0's free room can be filled, for a program over
// several banks, not under -spread, which exists to make references cross,
// nor -fno-bank0-fill, nor with overlays declared.
int
bankFillMay(void)
{
    return ( gBankFill && !gBankSpread && !ovlDeclared() && (bankOthers() > 0) );
}

// Returns nonzero when the first placement, once made, is one the fill
// takes, c1 having made no automatic overlays either.
int
bankFillWanted(void)
{
    return ( bankFillMay() && !ovlUsed() );
}

// Returns the words of the tables bank 0 holds for every bank, as writeRuns
// and bankWriteHeapTable write them.
// A placement that gives a bank a run it did not have grows them.
static int
zeroTableWords(void)
{
DataInfo *dP;
int words;
int b;
int k;

    words = 1;
    for( b = 0; b < gBankCount; b++ )
    {
        if( hasRun(b, 0) )
        {
            words += 2;
        }
        if( gGenRestartable && hasRun(b, 1) )
        {
            words += 3;
        }
    }
    for( k = 0; k < gObjCount; k++ )
    {
        dP = gObjsP[k].dataP;
        if( (gObjsP[k].words >= 0) && dP->span )
        {
            words += ( dP->initP?(gGenRestartable?3:0):2 );
        }
    }
    if( gGenRestartable )
    {
        words++;
    }
    if( gProgram.needHeap )
    {
        words += 1 + (2 * gHeapRunCount);
    }
    return words;
}

// Returns the words of data the placement put in bank 0.
static int
zeroDataWords(void)
{
int words;
int k;

    words = 0;
    for( k = 0; k < gObjCount; k++ )
    {
        if( inRun(k, 0, 0) || inRun(k, 0, 1) )
        {
            words += gObjsP[k].stream;
        }
    }
    return words;
}

// Returns nonzero when fnP holds an __asm line, whose objects must be in
// its bank, so the fill leaves it where it is.
static int
hasAsm(FuncInfo *fnP)
{
Insn *iP;

    for( iP = fnP->codeP; iP; iP = iP->nextP )
    {
        if( !iP->deleted && iP->raw )
        {
            return 1;
        }
    }
    return 0;
}

// Returns the order index of the function whose entry or frame word an
// operand's name is, else -1, with *zeroP set for a run-time word or routine
// in bank 0, and neither for data, a string or a per-bank routine.
static int
fillTarget(const char *nameP, size_t len, int *zeroP)
{
NameEntry *eP;
FuncInfo *fnP;
size_t i;
int n;

    *zeroP = 0;
    if( isPerBank(nameP, len) )
    {
        return -1;
    }
    if( isFcvName(nameP, len) || isFcvBreakName(nameP, len) )
    {
        // When they move they are above bank 0, so there is no gain.
        // The break copy moves with main's, by reserveFconvBreak.
        *zeroP = ( gFcvWords == 0 );
        return -1;
    }
    if( (eP = nameFind(nameP, len)) )
    {
        if( eP->kind == NK_FUNC )
        {
            fnP = eP->objP;
            if( !fnP->defP )
            {
                *zeroP = 1;
                return -1;
            }
            return fnP->order;
        }
        if( (eP->kind == NK_DATA) && (((DataObj *)eP->objP)->words < 0) )
        {
            *zeroP = 1;
        }
        return -1;
    }
    if( (len > 2) && (nameP[0] == 'F') && (nameP[1] >= '0') && (nameP[1] <= '9') )
    {
        n = 0;
        for( i = 1; (i < len) && (nameP[i] >= '0') && (nameP[i] <= '9'); i++ )
        {
            n = ((n * 10) + (nameP[i] - '0'));
        }
        if( (i < len) && (n < gFuncByNumCount) && (fnP = gFuncByNumP[n]) )
        {
            return fnP->order;
        }
        return -1;
    }
    if( (len > 2) && (nameP[0] == '_') && (nameP[1] == '_') )
    {
        *zeroP = 1;
    }
    return -1;
}

// One function's scan for the fill, with its order index, the weight of the
// instruction being read, and where the references go.
typedef struct FillScan
{
    int from;
    long weight;
    long *zeroP;                // by order index, the weight naming bank 0's
    FillEdge **adjPP;           // by order index, the references to and from it
} FillScan;

// Adds a reference of weight between functions from and to, in each one's
// list.
static void
fillAddEdge(FillEdge **adjPP, int from, int to, long weight)
{
FillEdge *eP;

    eP = treeAlloc(sizeof(FillEdge));
    eP->other = to;
    eP->weight = weight;
    eP->nextP = adjPP[from];
    adjPP[from] = eP;
    eP = treeAlloc(sizeof(FillEdge));
    eP->other = from;
    eP->weight = weight;
    eP->nextP = adjPP[to];
    adjPP[to] = eP;
}

// Records a name the scanned function's instruction uses, as a reference to
// bank 0's words or to another function.
// Returns 0, so eachName visits every name.
static int
visitFill(const char *nameP, size_t len, void *argP)
{
FillScan *sP;
int zero;
int to;

    sP = argP;
    to = fillTarget(nameP, len, &zero);
    if( zero )
    {
        sP->zeroP[sP->from] += sP->weight;
    }
    else if( (to >= 0) && (to != sP->from) )
    {
        fillAddEdge(sP->adjPP, sP->from, to, sP->weight);
    }
    return 0;
}

// Makes each function's edges to one other function a single edge of their
// summed weight, the first of them kept in place.
// Notes:
// - A function referenced from thousands of places, as puts is by every
//   message, would otherwise have thousands of edges, each walked at every
//   step of the fill.
// - Every use sums the weights or takes the lowest index on a tie, so the
//   merge changes no choice.
static void
fillMergeEdges(FillEdge **adjPP, int n)
{
FillEdge **firstPP;
int *stampP;
FillEdge *eP;
FillEdge *prevP;
int k;

    firstPP = malloc((size_t)(n + 1) * sizeof(FillEdge *));
    stampP = calloc((size_t)(n + 1), sizeof(int));
    if( !firstPP || !stampP )
    {
        diagFatal("out of memory");
    }
    for( k = 0; k < n; k++ )
    {
        prevP = NULL;
        for( eP = adjPP[k]; eP; eP = eP->nextP )
        {
            if( stampP[eP->other] == (k + 1) )
            {
                firstPP[eP->other]->weight += eP->weight;
                prevP->nextP = eP->nextP;
                continue;
            }
            stampP[eP->other] = k + 1;
            firstPP[eP->other] = eP;
            prevP = eP;
        }
    }
    free(firstPP);
    free(stampP);
}

// Returns function k's gain in bank 0, the weight of its references to
// bank 0's words and of those between it and a function in bank 0, less
// those between it and a function in banks 1 and up, which then cross a bank.
static long
fillGain(int k, const long *zeroP, FillEdge *const *adjPP, const char *inP)
{
FillEdge *eP;
long gain;

    gain = zeroP[k];
    for( eP = adjPP[k]; eP; eP = eP->nextP )
    {
        gain += ( inP[eP->other]?eP->weight:-eP->weight );
    }
    return gain;
}

// Returns the words bank 0 needs to keep the entire program, every
// candidate function of candP, with one copy of bytes.am1 when one reads
// chars, and every object and string the data placement can put there.
// Notes:
// - That data is the unpinned data below SPAN_WORDS outside an overlay.
// - The count can include an object that stays above with a function that
//   is no candidate, but is never too few.
static long
fillAll(const char *candP, const char *bytesP)
{
FuncInfo *fnP;
DataInfo *dP;
long words;
int bytes;
int k;

    words = 0;
    bytes = 0;
    for( k = 0; k < gOrderCount; k++ )
    {
        if( candP[k] )
        {
            fnP = gOrderP[k];
            words += (fnP->words + fnP->poolBound);
            bytes |= bytesP[k];
        }
    }
    if( bytes && !gBanks[0].bytes )
    {
        words += gBytesWords;
    }
    for( k = 0; k < gObjCount; k++ )
    {
        dP = gObjsP[k].dataP;
        if( (gObjsP[k].words >= 0) && !dP->inOverlayP && (gObjsP[k].stream < SPAN_WORDS) && (dP->pin < 0) )
        {
            words += gObjsP[k].stream;
        }
    }
    for( k = 0; k < gStrCount; k++ )
    {
        words += gStrsP[k].words;
    }
    return words;
}

// What the fill knows of the program, by order index each function's
// references, and what bank 0 holds.
typedef struct FillState
{
    int n;                      // the functions, gOrderCount
    const char *candP;          // a candidate, which can move to bank 0
    const char *bytesP;         // it reads chars, so needs bytes.am1
    const long *zeroP;          // the weight of its references to bank 0's
    FillEdge *const *adjPP;     // its references to and from other functions
    const char *inP;            // it is in bank 0
} FillState;

// A group grown by fillGroup.
typedef struct FillGroup
{
    int *membP;                 // its members, the root first
    int count;
    long gain;                  // the weight it gains in bank 0
    int cost;                   // its words in bank 0, bytes.am1's copy once
} FillGroup;

// Returns nonzero when gain a for cost ca is more per word than gain b for
// cost cb.
static int
fillBetter(long a, int ca, long b, int cb)
{
    return ( ((long long)a * cb) > ((long long)b * ca) );
}

// Grows from candidate root, not in bank 0 and fitting avail alone, the
// group of functions that gain once it is in bank 0, into *gP.
// memP is scratch of n chars, left marking bank 0 and the members.
static void
fillGroup(const FillState *sP, int root, int avail, char *memP, FillGroup *gP)
{
FillEdge *eP;
FuncInfo *fnP;
long g;
long bestG;
int bestC;
int best;
int words;
int bytes;
int cost;
int c;
int i;
int o;

    memcpy(memP, sP->inP, (size_t)sP->n);
    memP[root] = 1;
    gP->membP[0] = root;
    gP->count = 1;
    fnP = gOrderP[root];
    words = (fnP->words + fnP->poolBound);
    bytes = sP->bytesP[root];
    gP->gain = fillGain(root, sP->zeroP, sP->adjPP, sP->inP);
    gP->cost = costIn(0, words, bytes);
    // With the group counted in bank 0, a candidate joined to a member by a
    // reference either way, a caller as much as a callee, joins when its
    // gain is then above 0 and the group still fits.
    // Once the group's gain is above 0, it joins only when it does not lower
    // the group's gain per word, so a group is ranked by its useful core and
    // not padded out with weak members.
    // Each step takes the joiner of most gain per word, the lowest order
    // index on a tie.
    // A join adds exactly the joiner's gain to the group's, since its
    // references to members, direct before and after, stop counting against
    // either end.
    for( ;; )
    {
        best = -1;
        bestG = 0;
        bestC = 1;
        for( i = 0; i < gP->count; i++ )
        {
            for( eP = sP->adjPP[gP->membP[i]]; eP; eP = eP->nextP )
            {
                o = eP->other;
                if( !sP->candP[o] || memP[o] )
                {
                    continue;
                }
                g = fillGain(o, sP->zeroP, sP->adjPP, memP);
                if( g <= 0 )
                {
                    continue;
                }
                fnP = gOrderP[o];
                cost = costIn(0, (words + fnP->words + fnP->poolBound), (bytes || sP->bytesP[o]));
                if( cost > avail )
                {
                    continue;
                }
                if( (gP->gain > 0) && fillBetter(gP->gain, gP->cost, (gP->gain + g), cost) )
                {
                    continue;
                }
                c = (cost - gP->cost);
                if( c < 1 )
                {
                    c = 1;
                }
                if( (best < 0) || fillBetter(g, c, bestG, bestC) || (!fillBetter(bestG, bestC, g, c) && (o < best)) )
                {
                    best = o;
                    bestG = g;
                    bestC = c;
                }
            }
        }
        if( best < 0 )
        {
            return;
        }
        fnP = gOrderP[best];
        memP[best] = 1;
        gP->membP[gP->count++] = best;
        words += (fnP->words + fnP->poolBound);
        bytes = ( bytes || sP->bytesP[best] );
        gP->gain += bestG;
        gP->cost = costIn(0, words, bytes);
    }
}

// Fills bank 0's free room, once the pinned functions are placed, with the
// entire program when it fits, else with the functions that gain most.
// The room is what the data the first placement put in bank 0 leaves.
static void
fillZero(void)
{
FillScan scan;
FillState state;
FillGroup group;
FillGroup bestGroup;
FuncInfo *fnP;
Insn *iP;
long *zeroP;
FillEdge **adjPP;
char *inP;
char *candP;
char *bytesP;
char *memP;
long gain;
long bestGain;
int bestCost;
int cost;
int avail;
int whole;
int best;
int i;
int n;
int k;

    n = gOrderCount;
    zeroP = treeAlloc((size_t)(n + 1) * sizeof(long));
    adjPP = treeAlloc((size_t)(n + 1) * sizeof(FillEdge *));
    inP = treeAlloc((size_t)(n + 1));
    candP = treeAlloc((size_t)(n + 1));
    bytesP = treeAlloc((size_t)(n + 1));
    memP = treeAlloc((size_t)(n + 1));
    group.membP = treeAlloc((size_t)(n + 1) * sizeof(int));
    bestGroup.membP = treeAlloc((size_t)(n + 1) * sizeof(int));
    state.n = n;
    state.candP = candP;
    state.bytesP = bytesP;
    state.zeroP = zeroP;
    state.adjPP = adjPP;
    state.inP = inP;
    scan.zeroP = zeroP;
    scan.adjPP = adjPP;
    for( k = 0; k < n; k++ )
    {
        fnP = gOrderP[k];
        inP[k] = ( fnP->pin == 0 );
        bytesP[k] = (char)usesBytes(fnP);
        candP[k] = ( (fnP->pin < 0) && !fnP->ovlP && !fnP->copied && !hasAsm(fnP)
                     && ((fnP->words + fnP->poolBound + (bytesP[k]?gBytesWords:0)) <= BANK_WORDS) );
        scan.from = k;
        for( iP = fnP->codeP; iP; iP = iP->nextP )
        {
            // A data word, from emitWord, costs nothing in another bank.
            if( iP->deleted || !iP->opP || iP->raw || (iP->opP[0] == '\0') || !iP->argP )
            {
                continue;
            }
            scan.weight = (iP->weight > 0)?iP->weight:1;
            eachName(iP->argP, visitFill, &scan);
        }
    }
    fillMergeEdges(adjPP, n);
    avail = roomIn(0) - gZeroHeld;
    // What a pragma puts in the machine's bank 0 beside a home bank stays
    // there, and keeps nothing else out of the home bank.
    whole = 1;
    for( k = 0; k < n; k++ )
    {
        whole &= ( candP[k] || inP[k] || ((gHomeBank > 0) && (gOrderP[k]->pin == gHomeBank)) );
    }
    if( whole && (fillAll(candP, bytesP) <= avail) )
    {
        // The entire program fits next to the run-time, so it stays in bank
        // 0, and only the spanning data goes above.
        // Every function moves but those pinned to bank 0, c1's or the
        // machine's, so none is pinned above, in an overlay or holding an
        // __asm line.
        for( k = 0; k < n; k++ )
        {
            if( candP[k] )
            {
                fnP = gOrderP[k];
                placeFunc(fnP, 0, (fnP->words + fnP->poolBound), bytesP[k]);
                gChosenP[k] = 1;
            }
        }
        return;
    }
    // Otherwise, while there is room, the function of greatest gain per
    // word of cost that fits and gains more than 0 goes in bank 0, and the
    // gains its move changes with it.
    // A function pinned, in an overlay or holding an __asm line stays where
    // it is.
    // The rest pack from bank 1 after, by place.
    // A caller whose hot calls go to callees above gains nothing alone, nor
    // does such a callee, though the two would gain together.
    // Each round every candidate is therefore also weighed as the root of its
    // group, by fillGroup.
    // A group of two or more moves as a unit when it gains more per word than
    // the best function alone, else that function moves alone.
    // Where bank 0 must hold all it can, the functions that lose least go
    // after those that gain.
    for( ;; )
    {
        best = -1;
        bestGain = 0;
        bestCost = 1;
        for( k = 0; k < n; k++ )
        {
            if( !candP[k] || inP[k] )
            {
                continue;
            }
            fnP = gOrderP[k];
            cost = costIn(0, (fnP->words + fnP->poolBound), bytesP[k]);
            if( cost > avail )
            {
                continue;
            }
            gain = fillGain(k, zeroP, adjPP, inP);
            if( (gain <= 0) && (gZeroOpen != OPEN_FIRST) )
            {
                continue;
            }
            if( (best < 0) || (((long long)gain * bestCost) > ((long long)bestGain * cost)) )
            {
                best = k;
                bestGain = gain;
                bestCost = cost;
            }
        }
        // The groups are weighed after every function alone, so one must
        // beat the best of those outright to be chosen.
        bestGroup.count = 0;
        for( k = 0; gBankFillGroups && (k < n); k++ )
        {
            if( !candP[k] || inP[k] )
            {
                continue;
            }
            fnP = gOrderP[k];
            if( costIn(0, (fnP->words + fnP->poolBound), bytesP[k]) > avail )
            {
                continue;
            }
            fillGroup(&state, k, avail, memP, &group);
            if( (group.count < 2) || (group.gain <= 0) )
            {
                continue;
            }
            if( (best < 0) || fillBetter(group.gain, group.cost, bestGain, bestCost) )
            {
                best = k;
                bestGain = group.gain;
                bestCost = group.cost;
                bestGroup.count = group.count;
                memcpy(bestGroup.membP, group.membP, (size_t)group.count * sizeof(int));
            }
        }
        if( best < 0 )
        {
            break;
        }
        if( bestGroup.count == 0 )
        {
            bestGroup.membP[0] = best;
            bestGroup.count = 1;
        }
        for( i = 0; i < bestGroup.count; i++ )
        {
            k = bestGroup.membP[i];
            fnP = gOrderP[k];
            placeFunc(fnP, 0, (fnP->words + fnP->poolBound), bytesP[k]);
            inP[k] = 1;
            gChosenP[k] = 1;
        }
        avail = roomIn(0) - gZeroHeld;
    }
}

// One data object's rank for the order its bank's room is given out in.
typedef struct DataRank
{
    int k;                      // its index in gObjsP, the declaration order
    int fixed;                  // pinned or bound to an __asm's bank
    int uses;                   // its uses from its favorite bank
    int words;
} DataRank;

// Orders data ranks for qsort, the fixed first, in declaration order, then
// most uses per word first, ties in declaration order.
static int
byDataRank(const void *aP, const void *bP)
{
const DataRank *xP;
const DataRank *yP;
long long lhs;
long long rhs;

    xP = aP;
    yP = bP;
    if( xP->fixed != yP->fixed )
    {
        return ( yP->fixed - xP->fixed );
    }
    if( !xP->fixed )
    {
        lhs = ((long long)xP->uses * yP->words);
        rhs = ((long long)yP->uses * xP->words);
        if( lhs != rhs )
        {
            return ( (lhs > rhs)?-1:1 );
        }
    }
    return ( xP->k - yP->k );
}

// Returns the order the data objects take their banks' room in, as indexes
// into gObjsP, declaration order unless bank 0 is being filled.
static int *
dataOrder(void)
{
DataRank *rP;
int *orderP;
int fav;
int k;

    // Under the fill, the room it frees in a bank would go to whichever
    // object is declared first, a large one pushing smaller, busier ones to
    // another bank.
    // The objects most used in their favorite bank per word therefore come
    // first.
    // A pinned or __asm-bound object's bank is not a choice, so those come
    // before any other and keep their room.
    orderP = treeAlloc((size_t)(gObjCount + 1) * sizeof(int));
    if( gZeroRoom < 0 )
    {
        for( k = 0; k < gObjCount; k++ )
        {
            orderP[k] = k;
        }
        return orderP;
    }
    rP = treeAlloc((size_t)(gObjCount + 1) * sizeof(DataRank));
    for( k = 0; k < gObjCount; k++ )
    {
        rP[k].k = k;
        rP[k].fixed = ( (gObjsP[k].words >= 0) && ((gObjsP[k].dataP->pin >= 0) || (gObjsP[k].asmBank > 0)) );
        fav = favorite(gObjsP[k].users);
        rP[k].uses = (fav >= 0)?gObjsP[k].users[fav]:0;
        rP[k].words = gObjsP[k].stream;
    }
    qsort(rP, (size_t)gObjCount, sizeof(DataRank), byDataRank);
    for( k = 0; k < gObjCount; k++ )
    {
        orderP[k] = rP[k].k;
    }
    return orderP;
}

static int autoWindows(void);

// Gathers, measures and places everything, once.
// Returns nonzero on an error, reported unless a quiet "no room".
static int
placeOnce(void)
{
FuncInfo *fnP;
DataInfo *dP;
UseCount use;
AsmData asmData;
TextLine *lP;
Insn *iP;
AsmUse *uP;
int *dataOrderP;
int bytes;
int words;
int need;
int failed;
int count;
int next;
int i;
int b;
int k;

    failed = 0;
    gNoRoom = 0;
    gRoomTextP = "";
    gOtherFail = 0;
    gAutoRedo = 0;
    memset(gBanks, 0, sizeof(gBanks));
    memset(gNames, 0, sizeof(gNames));
    // The conversions' break copy is in bank 0 until reserveFconvBreak
    // places it, as gBanks' cleared flag says.
    gFcvBreakBank = 0;
    genSetFcvBreakBank(0);
    gUnitBank = -1;
    gDtBank = -1;
    // The save table's words come from the code this placement places.
    // A generation without inlining, by bankPlace, keeps functions a handler
    // reaches that inlining dropped, each a run more.
    gSgtWords = ( (bankOthers() > 0)?genSigTableWords():0 );
    rootRegions();
    if( gZeroRoom >= 0 )
    {
        // Bank 0 as the first placement left it, and its free room.
        gBanks[0].limit = gZeroBase + gZeroRoom;
        gZeroHeld = gZeroData;
    }
    if( !gAutoPhase )
    {
        reserveTable();
    }
    placeUnitWithPlaced();

    // The functions, numbered for F<n> names, in call-graph order.
    count = 0;
    gFuncByNumCount = 0;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        count++;
        if( fnP->number >= gFuncByNumCount )
        {
            gFuncByNumCount = fnP->number + 1;
        }
        fnP->order = -1;
        fnP->bank = 0;
        nameAdd(fnP->labelP, NK_FUNC, fnP);
    }
    gFuncByNumP = treeAlloc((gFuncByNumCount + 1) * sizeof(FuncInfo *));
    memset(gFuncByNumP, 0, ((gFuncByNumCount + 1) * sizeof(FuncInfo *)));
    gOrderP = treeAlloc((count + 1) * sizeof(FuncInfo *));
    gChosenP = treeAlloc((size_t)(count + 1));
    gOrderCount = 0;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->defP )
        {
            gFuncByNumP[fnP->number] = fnP;
        }
    }
    orderFrom(gProgram.mainP);
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        orderFrom(fnP);
    }

    // The data objects and strings, as names before anything is measured.
    gObjCount = 0;
    for( dP = gProgram.dataP; dP; dP = dP->nextP )
    {
        gObjCount++;
    }
    for( dP = layoutStatics(); dP; dP = dP->nextP )
    {
        gObjCount++;
    }
    gObjsP = treeAlloc((gObjCount + 1) * sizeof(DataObj));
    memset(gObjsP, 0, ((gObjCount + 1) * sizeof(DataObj)));
    k = 0;
    for( i = 0; i < 2; i++ )
    {
        for( dP = (i == 0)?gProgram.dataP:layoutStatics(); dP; dP = dP->nextP )
        {
            if( dP->runtimeFileP )
            {
                // The run-time's, in bank 0, marked by words -1.
                dP->bank = 0;
                gObjsP[k].dataP = dP;
                gObjsP[k].words = -1;
                nameAdd(dP->labelP, NK_DATA, &gObjsP[k]);
                k++;
                continue;
            }
            if( !layoutDataReady(dP) )
            {
                continue;
            }
            gObjsP[k].dataP = dP;
            gObjsP[k].words = layoutWords(dP->symP->typeP);
            gObjsP[k].stream = gObjsP[k].words * ((dP->initP && gGenRestartable)?2:1);
            // It is pinned where it is defined.
            // A static local's one declaration is its definition.
            // One a placed __asm names goes in that block's bank.
            dP->pin = pinOf(dP->symP->defLoc.fileP?dP->symP->defLoc:dP->symP->loc);
            if( dP->pin < 0 )
            {
                dP->pin = placedPin(dP->labelP);
            }
            dP->bank = -1;
            dP->span = 0;
            nameAdd(dP->labelP, NK_DATA, &gObjsP[k]);
            if( badPin(dP->pin, dP->nameP) )
            {
                failed = 1;
                gOtherFail = 1;
            }
            k++;
        }
    }
    gObjCount = k;

    // A persistent overlay keeps its functions' static locals in itself,
    // written back with it, so they are neither root words nor in the
    // start-up code's runs.
    for( k = 0; k < gObjCount; k++ )
    {
        dP = gObjsP[k].dataP;
        if( (gObjsP[k].words >= 0) && dP->ownerP && dP->ownerP->ovlP && dP->ownerP->ovlP->persistent )
        {
            dP->inOverlayP = dP->ownerP->ovlP;
            dP->bank = dP->inOverlayP->windowP->bank;
            dP->inOverlayP->words += gObjsP[k].words;
        }
    }
    gStrCount = layoutStringCount();
    gStrsP = treeAlloc((gStrCount + 1) * sizeof(StrObj));
    memset(gStrsP, 0, ((gStrCount + 1) * sizeof(StrObj)));
    for( i = 0; i < gStrCount; i++ )
    {
        gStrsP[i].index = i;
        layoutStringInfo(i, &gStrsP[i].labelP, &gStrsP[i].words);
        gStrsP[i].bank = -1;
        nameAdd(gStrsP[i].labelP, NK_STRING, &gStrsP[i]);
    }
    if( failed || (gErrorCount > 0) )
    {
        return 1;
    }

    // Spanning data pinned to a bank goes before code can take its banks.
    // All of it goes first under -spread, since the round robin leaves no
    // bank empty, and in a program that place finds does not fit with it
    // after the code.
    // When bank 0 is measured, no data spans, and none pinned above takes its
    // words before the code.
    if( !gMeasuring )
    {
        failed |= placeSpans(1);
    }
    if( (gBankSpread || gSpanFirst) && !gMeasuring )
    {
        failed |= placeSpans(0);
    }

    // The words of the rest of the data pinned to a bank above 0, such as
    // curses340's pool in bank 1, are held there before code can take them.
    // The data is still written after the code, by the data's pass below.
    for( k = 0; k < gObjCount; k++ )
    {
        dP = gObjsP[k].dataP;
        if( !gMeasuring && (gObjsP[k].words >= 0) && !dP->span && !dP->inOverlayP && (dP->pin >= 1) )
        {
            gBanks[dP->pin].used += gObjsP[k].stream;
        }
    }

    // The functions, pinned ones first, then the rest in order.
    for( k = 0; k < gOrderCount; k++ )
    {
        fnP = gOrderP[k];
        fnP->pin = pinOf(fnP->defP->loc);
        if( (gHomeBank > 0) && (fnP->pin < 0) && progIsHandler(fnP) )
        {
            // The break handler stays with the run-time's __brk in the home
            // bank.
            fnP->pin = 0;
        }
        words = measure(fnP, &bytes);
        if( (words + (bytes?gBytesWords:0)) > BANK_WORDS )
        {
            fprintf(stderr, "c1: function '%s' needs %d words, more than a bank holds (%d)\n", fnP->nameP, (words + (bytes?gBytesWords:0)), BANK_WORDS);
            failed = 1;
            gOtherFail = 1;
            continue;
        }
        if( fnP->copied || (fnP->ovlP && fnP->ovlP->automatic) )
        {
            // autoWindows places it with its overlay's window.
            continue;
        }
        if( fnP->ovlP )
        {
            if( fnP->pin >= 0 )
            {
                fprintf(stderr, "c1: function '%s' is in overlay '%s', whose window decides its bank; #pragma bank(%d) cannot place it\n",
                        fnP->nameP, fnP->ovlP->nameP, bankNumber(fnP->pin));
                failed = 1;
                continue;
            }
            placeOverlayFunc(fnP, bytes);
            holdAsmData(fnP, fnP->bank);
            continue;
        }
        if( fnP->pin >= 0 )
        {
            if( badPin(fnP->pin, fnP->nameP) )
            {
                failed = 1;
                gOtherFail = 1;
                continue;
            }
            placeFunc(fnP, fnP->pin, words, bytes);
            if( (fnP->pin == 0) || bankMayTake(fnP->pin) )
            {
                placeUnitWith(fnP, fnP->pin);
            }
            if( (fnP->pin > 0) && (gBanks[fnP->pin].used > gBanks[fnP->pin].limit) )
            {
                fprintf(stderr, "c1: bank %d cannot hold what #pragma bank puts in it: function '%s' brings it to %d words\n",
                        bankNumber(fnP->pin), fnP->nameP, gBanks[fnP->pin].used);
                failed = 1;
                gOtherFail = 1;
            }
            holdAsmData(fnP, fnP->pin);
        }
    }
    if( (gZeroRoom >= 0) && !gAutoPhase && !failed )
    {
        fillZero();
    }
    next = 0;
    for( k = 0; k < gOrderCount; k++ )
    {
        fnP = gOrderP[k];
        if( (fnP->pin >= 0) || fnP->ovlP || fnP->copied || gChosenP[k] )
        {
            continue;
        }
        words = fnP->words + fnP->poolBound;
        bytes = usesBytes(fnP);
        if( (words + (bytes?gBytesWords:0)) > BANK_WORDS )
        {
            // It is reported above as bigger than a bank.
            // "No room" would hide why.
            continue;
        }
        // The data its __asm names must be in its bank, so the two take
        // room together, unless no bank could hold both.
        asmDataOf(fnP, 0, &asmData);
        if( (words + (bytes?gBytesWords:0) + asmData.words) > BANK_WORDS )
        {
            asmData.words = 0;
        }
        need = unitCostWith(fnP) + asmData.words;
        // A bank that already holds some of that data, or the am1 unit it
        // names, comes first, since the __asm is refused in any other.
        b = asmData.bank;
        if( (b <= 0) && (gUnitBank > 0) && unitNamedBy(fnP) )
        {
            b = gUnitBank;
        }
        if( (b <= 0) || (roomIn(b) < (costIn(b, words, bytes) + need)) )
        {
            b = -1;
        }
        for( i = 0; (b < 0) && (i < (gBankCount - 1)); i++ )
        {
            // -spread deals the functions out round the banks.
            b = gBankSpread?(((next + i) % (gBankCount - 1)) + 1):(i + 1);
            if( roomIn(b) < (costIn(b, words, bytes) + need) )
            {
                b = -1;
            }
        }
        if( bankHomeAlone() )
        {
            b = 0;
        }
        if( (b < 0) && (gZeroOpen != OPEN_NOT) && !hasAsm(fnP) && ((roomIn(0) - gZeroHeld) >= costIn(0, words, bytes)) )
        {
            b = 0;
        }
        if( b < 0 )
        {
            if( asmData.words > 0 )
            {
                roomLine("the program does not fit in %s: function '%s' (%d words, and %d of data its __asm names) has no room",
                         bankUsableText(), fnP->nameP, words, asmData.words);
            }
            else
            {
                roomLine("the program does not fit in %s: function '%s' (%d words) has no room",
                         bankUsableText(), fnP->nameP, words);
            }
            failed = 1;
            gNoRoom = 1;
            continue;
        }
        placeFunc(fnP, b, words, bytes);
        placeUnitWith(fnP, b);
        holdAsmData(fnP, b);
        next = b;
    }

    // The rest of the spanning data after the code, in the lowest empty
    // banks, so the code stays low and contiguous.
    if( !gBankSpread && !gSpanFirst && !gMeasuring )
    {
        failed |= placeSpans(0);
    }
    if( !gAutoPhase && checkOverlays() )
    {
        failed = 1;
        gOtherFail = 1;
    }
    if( failed )
    {
        return 1;
    }

    // Who uses what, once the code has its banks.
    for( k = 0; k < gOrderCount; k++ )
    {
        fnP = gOrderP[k];
        use.bank = fnP->bank;
        for( iP = fnP->codeP; iP; iP = iP->nextP )
        {
            if( !iP->deleted && iP->argP )
            {
                eachName(iP->argP, visitUse, &use);
            }
            for( uP = (iP->deleted?NULL:iP->usesP); uP; uP = uP->nextP )
            {
                // An __asm word's objects want the code's bank.
                eachName(uP->labelP, visitAsmUse, &use);
            }
        }
        for( lP = fnP->tablesP; lP; lP = lP->nextP )
        {
            eachName(lP->textP, visitUse, &use);
        }
    }

    // The rest of the data, then the strings, which data can name.
    dataOrderP = dataOrder();
    for( i = 0; i < gObjCount; i++ )
    {
        k = dataOrderP[i];
        dP = gObjsP[k].dataP;
        if( (gObjsP[k].words < 0) || dP->span || dP->inOverlayP )
        {
            continue;
        }
        if( gMeasuring && (dP->pin != 0) && (gObjsP[k].asmBank != 1) )
        {
            gObjsP[k].words = 1;
            gObjsP[k].stream = measuredStream(dP);
        }
        if( gObjsP[k].asmHeld )
        {
            b = gObjsP[k].asmBank - 1;
        }
        else if( (dP->pin < 0) && (gObjsP[k].asmBank > 0) && (roomIn(gObjsP[k].asmBank - 1) >= gObjsP[k].stream) )
        {
            // It goes with the code of the __asm that names it, as
            // visitAsmUse noted.
            b = gObjsP[k].asmBank - 1;
            if( b == 0 )
            {
                gZeroHeld -= gObjsP[k].stream;
            }
        }
        else
        {
            b = dataBank(gObjsP[k].users, dP->pin, gObjsP[k].stream);
            if( (b == 0) && (dP->pin == 0) )
            {
                gZeroHeld -= gObjsP[k].stream;
            }
        }
        if( b < 0 )
        {
            roomLine("the program does not fit in %s: '%s' (%d words) has no room",
                     bankUsableText(), dP->nameP, gObjsP[k].stream);
            failed = 1;
            gNoRoom = 1;
            continue;
        }
        dP->bank = b;
        if( ((dP->pin < 1) || gMeasuring) && !gObjsP[k].asmHeld )
        {
            // Data pinned above bank 0 was counted before the code, and an
            // __asm's with its function.
            gBanks[b].used += gObjsP[k].stream;
        }
        if( (b > 0) && (gBanks[b].used > gBanks[b].limit) )
        {
            fprintf(stderr, "c1: bank %d cannot hold what #pragma bank puts in it: '%s' brings it to %d words\n",
                    bankNumber(b), dP->nameP, gBanks[b].used);
            failed = 1;
            gOtherFail = 1;
        }
    }
    for( k = 0; k < gObjCount; k++ )
    {
        dP = gObjsP[k].dataP;
        if( (gObjsP[k].words < 0) || !dP->initP )
        {
            continue;
        }
        use.bank = dP->bank;
        for( i = 0; i < gObjsP[k].words; i++ )
        {
            eachName(layoutDataWord(dP, i), visitUse, &use);
        }
    }
    for( k = 0; k < gStrCount; k++ )
    {
        if( gStrsP[k].words == 0 )
        {
            // Another literal's tail is held in its root's words, and the
            // code names the root.
            continue;
        }
        b = dataBank(gStrsP[k].users, -1, gStrsP[k].words);
        if( b < 0 )
        {
            roomLine("the program does not fit in %s: a string of %d words has no room",
                     bankUsableText(), gStrsP[k].words);
            failed = 1;
            gNoRoom = 1;
            continue;
        }
        gStrsP[k].bank = b;
        gBanks[b].used += gStrsP[k].words;
    }

    // The am1 unit, when no function placed above took it with it.
    if( !failed && (gUnitWords > 0) && (gUnitBank < 0) && !reserveUnit() )
    {
        roomLine("the am1 file%s %s (%d words) %s no room in %s",
                 (unitCount() > 1)?"s":"", unitNames(), gUnitWords, (unitCount() > 1)?"have":"has", bankUsableText());
        failed = 1;
        gNoRoom = 1;
    }
    // The file system's library, in the lowest bank with room after the
    // program.
    // Without room, the program does not fit, which the automatic overlays
    // can answer as for a function.
    if( !failed && (gFsWords > 0) && !reserveFsLib() )
    {
        roomLine("the file system's library (%d words, for #pragma device(fs)) has no room in %s",
                 gFsWords, bankUsableText());
        failed = 1;
        gNoRoom = 1;
    }
    // The decimal conversions likewise.
    if( !failed && (gFcvWords > 0) && !reserveFconv() )
    {
        failed = 1;
        gNoRoom = 1;
    }
    // Their break level's copy likewise, when the program makes one.
    if( !failed && (gFcvWords > 0) && (gProgram.breakCopies & BRK_FCONV) && !reserveFconvBreak() )
    {
        failed = 1;
        gNoRoom = 1;
    }
    // The signal handlers' save table likewise.
    if( !failed && (gSgtWords > 0) && !reserveSigTable() )
    {
        failed = 1;
        gNoRoom = 1;
    }
    // The drum text's window is reserved before the stack and the automatic
    // windows, which take the top of a root region after it.
    if( !failed && !reserveDrumText() )
    {
        roomLine("the drum text's window (%d words, for #pragma drumtext) has no room in %s",
                 (2 * gDtB), bankUsableText());
        failed = 1;
        gNoRoom = 1;
    }
    if( !failed && (gSgtBank != 0) && (gZeroRoom < 0) )
    {
        failed = placeStackBesideTable();
    }
    else if( !failed && placeStack() )
    {
        failed = 1;
    }
    if( gAutoPhase && !failed )
    {
        failed = autoWindows();
    }
    if( !failed && placeHeap() )
    {
        failed = 1;
    }
    return failed;
}

// Returns nonzero when the program has spanning data no pragma pins to a
// bank.
static int
anyFreeSpan(void)
{
int k;

    for( k = 0; k < gObjCount; k++ )
    {
        if( (gObjsP[k].words >= 0) && !gObjsP[k].dataP->inOverlayP && (gObjsP[k].stream >= SPAN_WORDS)
            && (gObjsP[k].dataP->pin < 1) )
        {
            return 1;
        }
    }
    return 0;
}

// Places everything, the spanning data after the code.
// Returns nonzero on an error, reported unless the caller's trial is quiet.
static int
place(void)
{
int quiet;
int failed;

    // The first try is quiet.
    // When the program does not fit that way, the spanning data goes first,
    // in the lowest empty banks, so the code can follow it in its last
    // bank's tail.
    // An example is -banks 2, an array of 3000 words and the code in bank 1.
    // Else the same placement runs again to report what has no room.
    gSpanFirst = 0;
    if( gBankSpread )
    {
        return placeOnce();
    }
    quiet = gQuietRoom;
    gQuietRoom = 1;
    failed = placeOnce();
    gQuietRoom = quiet;
    if( failed && gNoRoom && !gOtherFail && !gAutoRedo )
    {
        gSpanFirst = anyFreeSpan();
        failed = placeOnce();
        gSpanFirst = 0;
    }
    return failed;
}

// Returns the largest window's words.
static int
largestWindow(void)
{
Window *wP;
int most;

    most = 0;
    for( wP = ovlWindows(); wP; wP = wP->nextP )
    {
        if( windowWords(wP) > most )
        {
            most = windowWords(wP);
        }
    }
    return most;
}

// Returns the bank from 1 up the placement can take, other than skip and
// with no spanning data, with the most room, the lowest on a tie, or -1 for
// none.
// With away set, a bank must be outside the crosspoint group of the bank the
// program starts in, with at least WINDOW_LEAST words of room.
static int
windowBank(int skip, int away)
{
int best;
int b;

    best = -1;
    for( b = 1; b < gBankCount; b++ )
    {
        if( !bankMayTake(b) || (b == skip) || gBanks[b].spanP )
        {
            continue;
        }
        if( away && (((b / GROUP_BANKS) == (gHomeBank / GROUP_BANKS)) || (roomIn(b) < WINDOW_LEAST)) )
        {
            continue;
        }
        if( (best < 0) || (roomIn(b) > roomIn(best)) )
        {
            best = b;
        }
    }
    return best;
}

// Chooses the windows of a partition's overlays once its root is placed, a
// partition being the root and its overlays.
// Returns nonzero on an error, reported, or when the program is to be
// partitioned again (gAutoRedo).
static int
autoWindows(void)
{
Window *windowsP[2];
FuncInfo *fnP;
Overlay *oP;
int bank[2];
int count;
int words;
int mixed;
int high;
int i;
int b;
int k;

    // The first window goes in the bank with the most room left, a second
    // in the bank with the next most when a loop can load two overlays,
    // each looked for outside the start-up code's crosspoint group first, in
    // banks 4 and up without a home bank, so the drum's transfers keep out of
    // that group, even where a bank in it has more.
    // Each overlay's functions' frames, and its copies' frames, go in its
    // window bank's root, the overlay table after them in the higher window
    // bank, and each window takes the rest of its bank.
    // An overlay too big for its window is split, its root function kept
    // resident and gAutoRedo set.
    // When a bank out of the group turns out to have no room for its window's root
    // or for an overlay that cannot be split, the choice is made again in
    // every bank by room alone.
    count = ovlNeedTwoWindows()?2:1;
    bank[0] = -1;
    bank[1] = -1;
    high = 0;
    for( i = 0; i < count; i++ )
    {
        if( !gWindowsLow )
        {
            bank[i] = windowBank(bank[0], 1);
            high |= (bank[i] >= 0);
        }
        if( bank[i] < 0 )
        {
            bank[i] = windowBank(bank[0], 0);
        }
    }
    if( (count == 2) && (bank[1] < 0) )
    {
        count = 1;
    }
    if( bank[0] < 0 )
    {
        overlayLine("the program does not fit in %s: no bank has room for an overlay window", bankUsableText());
        return 1;
    }
    windowsP[0] = ovlAddWindow("auto1", bank[0], 0, (BANK_WORDS - 1));
    windowsP[1] = (count == 2)?ovlAddWindow("auto2", bank[1], 0, (BANK_WORDS - 1)):NULL;
    ovlAssignWindows(windowsP[0], windowsP[1]);

    // Each overlay's functions have their code in the overlay and their
    // frames in the root.
    for( oP = ovlOverlays(); oP; oP = oP->nextP )
    {
        oP->words = 2;
    }
    for( k = 0; k < gOrderCount; k++ )
    {
        fnP = gOrderP[k];
        if( fnP->ovlP )
        {
            placeOverlayFunc(fnP, usesBytes(fnP));
        }
    }

    // A copy has its code in each overlay holding it, and its one frame in
    // the root of their windows' bank.
    // Copies in windows of two banks would need two frames, so such a
    // function is kept resident instead.
    for( k = 0; k < gOrderCount; k++ )
    {
        fnP = gOrderP[k];
        if( !fnP->copied )
        {
            continue;
        }
        b = -1;
        mixed = 0;
        for( oP = ovlOverlays(); oP; oP = oP->nextP )
        {
            for( i = 0; i < oP->copyCount; i++ )
            {
                if( oP->copiesPP[i] == fnP )
                {
                    mixed |= ((b >= 0) && (b != oP->windowP->bank));
                    b = oP->windowP->bank;
                    oP->words += (fnP->words - layoutFrameWords(fnP)) + fnP->poolBound;
                }
            }
        }
        if( mixed )
        {
            fnP->keepResident = 1;
            gAutoRedo = 1;
            continue;
        }
        placeFunc(fnP, b, layoutFrameWords(fnP), usesBytes(fnP));
    }
    if( gAutoRedo )
    {
        return 1;
    }

    // The table is a stamp word, a word for each window and four for each
    // overlay, written after the last overlay.
    b = (bank[0] > bank[1])?bank[0]:bank[1];
    words = 1 + count;
    for( oP = ovlOverlays(); oP; oP = oP->nextP )
    {
        words += 4;
    }
    // The drum text's window and overlays add to the table, which goes in
    // the drum text's bank when that bank is higher.
    if( gDtBank >= 0 )
    {
        words += 1 + (4 * gDtOverlays);
        b = (gDtBank > b)?gDtBank:b;
    }
    gBanks[b].table = 1;
    gBanks[b].used += words;
    if( (b == gDtBank) && (b != bank[0]) && (b != bank[1]) && (gBanks[b].used > gBanks[b].limit) )
    {
        overlayLine("the program does not fit in %s: bank %d has no room for the overlay table",
                    bankUsableText(), b);
        return 1;
    }

    // Each window takes the rest of its bank, after its root.
    for( i = 0; i < count; i++ )
    {
        b = bank[i];
        if( gBanks[b].used > (gBanks[b].limit - WINDOW_LEAST) )
        {
            if( high )
            {
                gWindowsLow = 1;
                gAutoRedo = 1;
                return 1;
            }
            overlayLine("the program does not fit in %s: bank %d has no room left for an overlay window",
                        bankUsableText(), b);
            return 1;
        }
        windowsP[i]->first = gBanks[b].origin + gBanks[b].used;
        // It ends below the recursion stack when the stack is at this bank's
        // top.
        windowsP[i]->last = gBanks[b].origin + gBanks[b].limit - 1;
        gBanks[b].limit = gBanks[b].used;
    }

    // An overlay too big for its window is split at its root's callees.
    for( oP = ovlOverlays(); oP; oP = oP->nextP )
    {
        if( oP->words <= windowWords(oP->windowP) )
        {
            continue;
        }
        fnP = oP->rootP;
        words = (fnP->words - layoutFrameWords(fnP)) + fnP->poolBound + 2;
        if( words > largestWindow() )
        {
            if( high )
            {
                gWindowsLow = 1;
                gAutoRedo = 1;
                return 1;
            }
            overlayLine("function '%s' needs %d words in an overlay, its two header words included, and the largest window holds %d",
                        fnP->nameP, words, largestWindow());
            gOtherFail = 1;
            return 1;
        }
        fnP->keepResident = 1;
        gAutoRedo = 1;
    }
    if( gAutoRedo )
    {
        return 1;
    }

    // The data and the am1 unit have their banks before the windows do, so
    // what an overlay's __asm names can be outside its window's bank.
    // Such a function is kept resident, and the next round places it with
    // what it names.
    // It is judged only once every overlay fits its window, since a split
    // can move the windows.
    for( k = 0; k < gOrderCount; k++ )
    {
        fnP = gOrderP[k];
        if( !fnP->ovlP && !fnP->copied )
        {
            continue;
        }
        if( asmDataAway(fnP) )
        {
            fnP->keepResident = KEEP_ASM;
            gAutoRedo = 1;
        }
        else if( unitAway(fnP) )
        {
            fnP->keepResident = KEEP_UNIT;
            gAutoRedo = 1;
        }
    }
    return gAutoRedo;
}

// Places the program with automatic overlays, after a trial placement found
// no room.
// Returns nonzero on an error, reported.
static int
autoPlace(void)
{
FuncInfo *fnP;
Overlay *oP;
Window *wP;
int failed;
int round;
int overlays;
int windows;
int *keepP;
int low;
int k;

    gWindowsLow = 0;
    // A function #pragma bank pins stays in the root.
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->defP && fnP->reachable && (fnP->order >= 0) && (fnP->pin >= 0) )
        {
            fnP->keepResident = 1;
        }
    }
    // keepP records which functions are kept resident before any split.
    // A choice of windows made again in every bank starts from it, as the
    // first round did.
    k = 0;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        k++;
    }
    keepP = treeAlloc((size_t)(k + 1) * sizeof(int));
    k = 0;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        keepP[k++] = fnP->keepResident;
    }
    // Partition and place, and again while autoWindows asks for it, each
    // time keeping one more function resident at least.
    for( round = 0; round <= (gProgram.funcCount + 1); round++ )
    {
        if( ovlPartition() == 0 )
        {
            break;
        }
        low = gWindowsLow;
        gAutoPhase = 1;
        failed = place();
        gAutoPhase = 0;
        if( gAutoRedo && gWindowsLow && !low )
        {
            // The placement starts over once at most, with the round count
            // reset.
            round = -1;
            k = 0;
            for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
            {
                fnP->keepResident = keepP[k++];
            }
        }
        if( gAutoRedo )
        {
            continue;
        }
        if( !failed )
        {
            overlays = 0;
            windows = 0;
            // This goes to stderr, so a build that started needing the drum
            // is noticed.
            for( oP = ovlOverlays(); oP; oP = oP->nextP )
            {
                overlays++;
            }
            for( wP = ovlWindows(); wP; wP = wP->nextP )
            {
                windows++;
            }
            fprintf(stderr, "c1: the program does not fit in %s, so c1 made %d overlays in %d window%s, read from the drum when called (-map lists them)\n",
                    bankUsableText(), overlays, windows, (windows == 1)?"":"s");
            ovlLoopWarnings();
        }
        else
        {
            // A round that fails can stop before its windows are chosen,
            // its overlays made and used but in no window.
            // A failed build makes no overlays.
            ovlAutoReset();
        }
        return failed;
    }

    // Nothing is left to put in an overlay, so say what has no room.
    ovlAutoReset();
    return place();
}

// Writing.

// Writes fnP's code, rewritten for its bank, then its frame and its jump
// tables, leaving out the frame of a function in an overlay, which is a
// root word.
static void
writeFunc(FILE *outP, FuncInfo *fnP)
{
const char *opP;
const char *argP;
TextLine *lP;
FuncInfo *calleeP;
Insn *iP;
AsmUse *uP;
char *stubP;
const char *afterP;
int prevSkips;

    fprintf(outP, "\n// %s%s\n", fnP->nameP, fnP->copied?", a copy in this overlay":"");
    prevSkips = 0;
    afterP = NULL;
    for( iP = fnP->codeP; iP; iP = iP->nextP )
    {
        if( iP->deleted )
        {
            continue;
        }
        if( iP->commentP )
        {
            fprintf(outP, "// %s\n", iP->commentP);
            continue;
        }
        if( !iP->opP )
        {
            fprintf(outP, "%s,\n", iP->labelP);
            continue;
        }
        if( iP->raw )
        {
            // An __asm line goes out as it stands, since its objects'
            // symbols are 12-bit addresses, right only in the code's bank.
            for( uP = iP->usesP; uP; uP = uP->nextP )
            {
                if( uP->unit )
                {
                    if( fnP->bank != bankUnitBank() )
                    {
                        diagError(uP->loc, "__asm in '%s' names '%s', which is in the am1 file's bank %d, not the code's bank %d: #pragma bank can put them together",
                                  fnP->nameP, uP->nameP, bankNumber(bankUnitBank()), bankNumber(fnP->bank));
                    }
                }
                else if( !allLocal(uP->labelP, fnP->bank) )
                {
                    diagError(uP->loc, "__asm in '%s' names '%s', which is not in the code's bank %d: #pragma bank can put them together",
                              fnP->nameP, uP->nameP, bankNumber(fnP->bank));
                }
            }
            fprintf(outP, "    %s\n", iP->opP);
            prevSkips = 0;
            continue;
        }
        if( (calleeP = stubCallee(fnP, iP)) )
        {
            // A call into another overlay's nested entry goes through the
            // entry's stub.
            // A tail call's jmp hands the stub this function's return.
            opP = iP->opP;
            stubP = treeAlloc(32);
            snprintf(stubP, 32, "F%dv", calleeP->number);
            argP = stubP;
            rewriteInsn(&opP, &argP, fnP->bank);
            fprintf(outP, "    %s %s\n", opP, argP);
            prevSkips = 0;
            continue;
        }
        calleeP = autoCallee(fnP, iP);
        if( isOvlCall(iP) || calleeP )
        {
            // The call is several words, so a skip before it would skip only
            // its eem.
            // A skip before it was already written inverted, with a jmp over
            // it, unless bankSkipRewritten found it has no inverse or follows
            // a skip itself.
            // The jump rules make neither.
            // -fcontrol-no-skip-rewrite writes the skip as it stands, for a
            // control build that is never run.
            if( prevSkips && !gGenNoSkipRewrite )
            {
                fprintf(stderr, "c1: internal error: a skip before the overlay call %s in '%s'\n", iP->argP, fnP->nameP);
                gNameErrors++;
            }
            if( calleeP )
            {
                fprintf(outP, "    %%%%ovcall %s, %s\n", calleeP->ovlP->nameP, calleeP->labelP);
                if( iP->flags & INSN_TAIL )
                {
                    // The tail call made a call again, so this is its return.
                    fprintf(outP, "    jmp i F%dr\n", fnP->number);
                }
            }
            else
            {
                fprintf(outP, "    %s %s\n", iP->opP, iP->argP);
            }
            if( afterP )
            {
                fprintf(outP, "%s,\n", afterP);
                afterP = NULL;
            }
            prevSkips = 0;
            continue;
        }
        if( bankSkipRewritten(fnP, iP, prevSkips) )
        {
            // The jump rules made this skip from an inverted skip and a jmp
            // over a call of one jsp.
            // The overlay call is several words, so the skip goes out as the
            // inverted skip and the jmp again.
            afterP = newCodeLabel(fnP);
            writeInsn(outP, emitInvertedSkip(iP), iP->argP, fnP->bank);
            fprintf(outP, "    jmp %s\n", afterP);
            prevSkips = 0;
            continue;
        }
        prevSkips = iP->isSkip;
        writeInsn(outP, iP->opP, iP->argP, fnP->bank);
    }
    if( !fnP->ovlP && !fnP->copied && !framesInArea(fnP) )
    {
        layoutWriteFrame(outP, fnP);
    }
    for( lP = fnP->tablesP; lP; lP = lP->nextP )
    {
        fprintf(outP, "%s\n", lP->textP);
    }
}

// Writes words [from, from + count) of a data object's stream in bank b,
// the object and then, under -restartable, its copy, its label at word 0.
static void
writeStream(FILE *outP, DataObj *oP, int from, int count, int b)
{
DataInfo *dP;
int p;

    dP = oP->dataP;
    if( from == 0 )
    {
        layoutWriteDataLabel(outP, dP);
    }
    else
    {
        fprintf(outP, "// %s, from its word 0%o\n", dP->nameP, from);
    }
    if( !dP->initP )
    {
        fprintf(outP, "    table 0%o\n", count);
        return;
    }
    for( p = from; p < (from + count); p++ )
    {
        fprintf(outP, "    %s\n", tagged(layoutDataWord(dP, (p < oP->words)?p:(p - oP->words)), b));
    }
}

// Returns nonzero when data object k is of bank b's run of initialized
// data, when init is set, or of uninitialized data.
static int
inRun(int k, int b, int init)
{
DataInfo *dP;

    dP = gObjsP[k].dataP;
    return ( (gObjsP[k].words >= 0) && !dP->span && !dP->inOverlayP && (dP->bank == b) && ((dP->initP != NULL) == init) );
}

// Writes the overlays whose windows are in bank b, each its functions' code
// and jump tables, and a persistent one its static locals, between
// %%overlay and %%endoverlay.
static void
writeOverlays(FILE *outP, int b)
{
Overlay *oP;
FuncInfo *fnP;
int k;

    // Every function is exported, so the root's %%ovcall can name it.
    for( oP = ovlOverlays(); oP; oP = oP->nextP )
    {
        if( !oP->used || (oP->windowP->bank != b) )
        {
            continue;
        }
        // In a program whose overlays nest, a call can evict one still
        // running, and the manager reads it again on the return.
        fprintf(outP, "\n// ---- overlay %s, in window %s\n%%%%overlay %s, %s%s%s\n", oP->nameP, oP->windowP->nameP, oP->nameP,
                oP->windowP->nameP, oP->persistent?", persistent":"", (ovlReloadable(oP) && !gGenNoReload)?", reloadable":"");
        for( k = 0; k < gOrderCount; k++ )
        {
            fnP = gOrderP[k];
            if( fnP->ovlP == oP )
            {
                fprintf(outP, "    export %s\n", fnP->labelP);
            }
        }
        for( k = 0; k < gOrderCount; k++ )
        {
            if( gOrderP[k]->ovlP == oP )
            {
                writeFunc(outP, gOrderP[k]);
            }
        }
        // Copies have labels local to the overlay, so each overlay can have
        // them.
        for( k = 0; k < oP->copyCount; k++ )
        {
            writeFunc(outP, oP->copiesPP[k]);
        }
        for( k = 0; k < gObjCount; k++ )
        {
            if( (gObjsP[k].words >= 0) && (gObjsP[k].dataP->inOverlayP == oP) )
            {
                writeStream(outP, &gObjsP[k], 0, gObjsP[k].words, b);
            }
        }
        fprintf(outP, "%%%%endoverlay\n");
    }
}

// Writes the stub of nested entry fnP in its window bank's root, through
// which another overlay's code calls it, since only the root has %%ovcall.
// Notes:
// - The caller has stored the arguments in the entry's frame, and enters by
//   jsp with its return in AC.
//   The entry's result comes back in AC.
// - One return word serves, since no nested entry is in a cycle, so none is
//   called again before it returns.
static void
writeStub(FILE *outP, FuncInfo *fnP)
{
    fprintf(outP, "\n// the stub of %s, for calls from other overlays\nF%dv,\n    dac F%dw\n", fnP->nameP, fnP->number, fnP->number);
    fprintf(outP, "    %%%%ovcall %s, %s\n    jmp i F%dw\nF%dw, 0\n", fnP->ovlP->nameP, fnP->labelP, fnP->number, fnP->number);
}

// Writes bank b's %%window lines, before anything is placed in it.
static void
writeWindows(FILE *outP, int b)
{
Window *wP;

    for( wP = ovlWindows(); wP; wP = wP->nextP )
    {
        if( wP->bank == b )
        {
            fprintf(outP, "%%%%window %s, 0%o, 0%o%s\n", wP->nameP, wP->first, wP->last, wP->twopass?", twopass":"");
        }
    }
    if( b == gDtBank )
    {
        fprintf(outP, "%%%%window __dtw, 0%o, 0%o\n", gDtFirst, (gDtFirst + (2 * gDtB) - 1));
    }
}

// Writes bank b's contents, the piece of a spanning object that starts it,
// its copy of bytes.am1, its functions, its data and its strings.
// -size counts the initialized data and its copies in data, the rest in bss.
// Returns nonzero when a run-time file cannot be read.
static int
writeBank(FILE *outP, int b, const char *runtimeDirP)
{
int failed;
int any;
int k;

    failed = 0;
    if( gBanks[b].spanP )
    {
        sizeMark(outP, gBanks[b].spanP->dataP->initP?SIZE_DATA:SIZE_BSS);
        writeStream(outP, gBanks[b].spanP, gBanks[b].spanFrom, gBanks[b].spanWords, b);
        sizeMark(outP, SIZE_TEXT);
    }
    if( gBanks[b].fsLib )
    {
        fprintf(outP, "\n// the file system's library, called by devio.am1's __c1_fscall\n");
        devFsLibrary(outP);
    }
    if( gBanks[b].fconv )
    {
        failed |= genPasteRuntime(outP, runtimeDirP, "fconv.am1");
    }
    if( gBanks[b].fconvBreak )
    {
        failed |= genPasteFcvBreakCopy(outP, runtimeDirP);
    }
    if( gBanks[b].sigTable )
    {
        genWriteSigTable(outP, b);
    }
    if( gBanks[b].unit )
    {
        unitWriteText(outP);
    }
    if( gBanks[b].bytes )
    {
        failed |= genPasteRuntime(outP, runtimeDirP, "bytes.am1");
    }
    for( k = 0; k < gOrderCount; k++ )
    {
        if( gOrderP[k]->bank != b )
        {
            continue;
        }
        if( gOrderP[k]->ovlP )
        {
            if( !framesInArea(gOrderP[k]) )
            {
                fprintf(outP, "\n// the frame of %s, in overlay %s\n", gOrderP[k]->nameP, gOrderP[k]->ovlP->nameP);
                layoutWriteFrame(outP, gOrderP[k]);
            }
            if( gOrderP[k]->stubbed )
            {
                writeStub(outP, gOrderP[k]);
            }
            continue;
        }
        if( gOrderP[k]->copied )
        {
            fprintf(outP, "\n// the frame of %s, copied into the overlays using it\n", gOrderP[k]->nameP);
            layoutWriteFrame(outP, gOrderP[k]);
            continue;
        }
        writeFunc(outP, gOrderP[k]);
    }
    // The bank's frames, when they share one area, as frames.c arranges.
    framesWriteArea(outP, b);

    // Initialized data, its -restartable copies, then the rest, each run's
    // ends labeled for the start-up code's tables.
    any = 0;
    sizeMark(outP, SIZE_DATA);
    for( k = 0; k < gObjCount; k++ )
    {
        if( inRun(k, b, 1) )
        {
            if( !any )
            {
                fprintf(outP, "// initialized data: its values come from the tape\n__id,\n");
                any = 1;
            }
            writeStream(outP, &gObjsP[k], 0, gObjsP[k].words, b);
        }
    }
    if( any )
    {
        fprintf(outP, "__eid,\n");
        if( gGenRestartable )
        {
            fprintf(outP, "// -restartable: the initialized data's first values, copied back at start\n__ic,\n");
            for( k = 0; k < gObjCount; k++ )
            {
                if( inRun(k, b, 1) )
                {
                    writeStream(outP, &gObjsP[k], gObjsP[k].words, gObjsP[k].words, b);
                }
            }
        }
    }
    any = 0;
    sizeMark(outP, SIZE_BSS);
    for( k = 0; k < gObjCount; k++ )
    {
        if( inRun(k, b, 0) )
        {
            if( !any )
            {
                fprintf(outP, "// uninitialized data: the start-up code zeroes __bs to __ebs\n__bs,\n");
                any = 1;
            }
            writeStream(outP, &gObjsP[k], 0, gObjsP[k].words, b);
        }
    }
    if( any )
    {
        fprintf(outP, "__ebs,\n");
    }
    sizeMark(outP, SIZE_TEXT);
    for( k = 0; k < gStrCount; k++ )
    {
        if( gStrsP[k].bank == b )
        {
            layoutWriteString(outP, gStrsP[k].index);
        }
    }
    return failed;
}

// Returns nonzero when bank b has a run of initialized data, when init is
// set, or of uninitialized data.
static int
hasRun(int b, int init)
{
int k;

    for( k = 0; k < gObjCount; k++ )
    {
        if( inRun(k, b, init) )
        {
            return 1;
        }
    }
    return 0;
}

// Returns the words of bank b's run of initialized data, when init is set,
// or of uninitialized data, its objects written one after another.
static int
runWords(int b, int init)
{
int words;
int k;

    words = 0;
    for( k = 0; k < gObjCount; k++ )
    {
        if( inRun(k, b, init) )
        {
            words += gObjsP[k].words;
        }
    }
    return words;
}

// Writes the start-up code's tables of runs in bank 0, __zruns and, under
// -restartable, __rruns.
// Each ends in 0, which no run starts at.
static void
writeRuns(FILE *outP)
{
DataInfo *dP;
int b;
int k;

    // __zruns holds each uninitialized run's first word and the word after
    // it.
    // The word after is the first word plus the run's length, not __ebs:b.
    // A run that ends at its bank's end puts __ebs at offset 0 of the next
    // bank, and :b then reads it as offset 0 of bank b, an end the start-up
    // code never reaches.
    // __rruns' __eid:b cannot end its bank, since the run's copy follows it.
    fprintf(outP, "\n// the runs of data the start-up code zeroes: first, after\n__zruns,\n");
    for( b = 0; b < gBankCount; b++ )
    {
        if( hasRun(b, 0) )
        {
            fprintf(outP, "    __bs:%o\n    __bs:%o+0%o\n", bankNumber(b), bankNumber(b), runWords(b, 0));
        }
    }
    for( k = 0; k < gObjCount; k++ )
    {
        dP = gObjsP[k].dataP;
        if( (gObjsP[k].words >= 0) && dP->span && !dP->initP )
        {
            fprintf(outP, "    %s:%o\n    %s:%o+0%o\n", dP->labelP, dP->bank, dP->labelP, dP->bank, gObjsP[k].words);
        }
    }
    fprintf(outP, "    0\n");
    if( !gGenRestartable )
    {
        return;
    }
    // __rruns holds each initialized run's copy, first word and the word
    // after.
    fprintf(outP, "// the runs of data the start-up code restores: copy, first, after\n__rruns,\n");
    for( b = 0; b < gBankCount; b++ )
    {
        if( hasRun(b, 1) )
        {
            fprintf(outP, "    __ic:%o\n    __id:%o\n    __eid:%o\n", bankNumber(b), bankNumber(b), bankNumber(b));
        }
    }
    for( k = 0; k < gObjCount; k++ )
    {
        dP = gObjsP[k].dataP;
        if( (gObjsP[k].words >= 0) && dP->span && dP->initP )
        {
            fprintf(outP, "    %s:%o+0%o\n    %s:%o\n    %s:%o+0%o\n", dP->labelP, dP->bank, gObjsP[k].words,
                    dP->labelP, dP->bank, dP->labelP, dP->bank, gObjsP[k].words);
        }
    }
    fprintf(outP, "    0\n");
}

// Returns nonzero when bank b holds anything of the program's.
static int
bankUsed(int b)
{
    return ( (gBanks[b].used > 0) || gBanks[b].bytes || hasWindow(b) || (gBanks[b].stack > 0) );
}

// Returns nonzero when fnP's code calls into overlay oP.
static int
callsOverlay(FuncInfo *fnP, Overlay *oP)
{
FuncInfo *calleeP;
Insn *iP;
size_t len;

    len = strlen(oP->nameP);
    for( iP = fnP->codeP; iP; iP = iP->nextP )
    {
        if( iP->deleted )
        {
            continue;
        }
        if( isOvlCall(iP) && (strncmp(iP->argP, oP->nameP, len) == 0) && (iP->argP[len] == ',') )
        {
            return 1;
        }
        if( (calleeP = autoCallee(fnP, iP)) && (calleeP->ovlP == oP) )
        {
            return 1;
        }
        if( (calleeP = stubCallee(fnP, iP)) && (calleeP->ovlP == oP) )
        {
            return 1;
        }
    }
    return 0;
}

// Writes the -map lines for the windows and the overlays, each overlay's
// window, its words against the window's, its functions, and the functions
// whose calls can load it.
static void
writeOverlayMap(void)
{
Window *wP;
Overlay *oP;
FuncInfo *fnP;
int depth;
int n;
int k;

    // The drum tracks are am1's, reported by the driver.
    for( wP = ovlWindows(); wP; wP = wP->nextP )
    {
        printf("window %s: bank %d, 0%o to 0%o, %d words\n", wP->nameP, wP->bank, wP->first, wP->last, windowWords(wP));
    }
    // The manager's words are crt0.am1's, in the run-time section.
    if( (depth = ovlNestDepth()) > 1 )
    {
        printf("nested calls: up to %d calls into overlays at once, the manager assembled with OV_NEST %d, 2 words a level\n", depth,
               depth);
        for( k = 0; k < gOrderCount; k++ )
        {
            fnP = gOrderP[k];
            if( fnP->nestedEntry && fnP->ovlP )
            {
                printf("  nested entry %s: overlay %s", fnP->nameP, fnP->ovlP->nameP);
                if( fnP->stubbed )
                {
                    printf(", its stub F%dv in bank %d, %d words, for calls from other overlays", fnP->number, fnP->bank, STUB_WORDS);
                }
                printf("\n");
            }
        }
        ovlMapNestLoads();
    }
    for( oP = ovlOverlays(); oP; oP = oP->nextP )
    {
        if( !oP->used )
        {
            continue;
        }
        printf("overlay %s: window %s in bank %d, %d of %d words, %s%s\n", oP->nameP, oP->windowP->nameP, oP->windowP->bank,
               oP->words, windowWords(oP->windowP), oP->persistent?"persistent":"read-only",
               (ovlReloadable(oP) && !gGenNoReload)?", reloadable":"");
        n = 0;
        for( k = 0; k < gOrderCount; k++ )
        {
            if( gOrderP[k]->ovlP == oP )
            {
                printf("%s %s", (n == 0)?"  functions:":"", gOrderP[k]->nameP);
                n++;
            }
        }
        if( n > 0 )
        {
            printf("\n");
        }
        for( k = 0; k < oP->copyCount; k++ )
        {
            printf("%s %s", (k == 0)?"  copies:":"", oP->copiesPP[k]->nameP);
        }
        if( oP->copyCount > 0 )
        {
            printf("\n");
        }
        n = 0;
        for( k = 0; k < gObjCount; k++ )
        {
            if( (gObjsP[k].words >= 0) && (gObjsP[k].dataP->inOverlayP == oP) )
            {
                printf("%s %s", (n == 0)?"  data:":"", gObjsP[k].dataP->nameP);
                n++;
            }
        }
        if( n > 0 )
        {
            printf("\n");
        }
        n = 0;
        for( k = 0; k < gOrderCount; k++ )
        {
            if( (gOrderP[k]->ovlP != oP) && callsOverlay(gOrderP[k], oP) )
            {
                printf("%s %s", (n == 0)?"  loaded by calls from:":"", gOrderP[k]->nameP);
                n++;
            }
        }
        if( n > 0 )
        {
            printf("\n");
        }
    }
}

// Returns the words of the drum text's literals, headers left out.
static int
dtTotalWords(void)
{
int words;
int j;

    words = 0;
    for( j = 0; j < gDtOverlays; j++ )
    {
        words += gDtUsedP[j];
    }
    return words;
}

// Reports each #pragma drumtext place on stdout, for -map.
// Each line gives the literals stored at the place that stay on the drum
// and those min(N) keeps in core, counted at each store, and their words.
static void
writeDrumTextMap(void)
{
DtPlace *pP;

    if( gDtBank < 0 )
    {
        return;
    }
    printf("drum text, by #pragma drumtext's places:\n");
    for( pP = ovlDrumTextPlaces(); pP; pP = pP->nextP )
    {
        printf("  %s%s%s: %d on the drum, %d words; %d in core, %d words\n", pP->tagP?pP->tagP:"", pP->tagP?".":"",
               pP->nameP, pP->drumCount, pP->drumWords, pP->coreCount, pP->coreWords);
    }
}

// Reports the drum text of a program gen.c keeps in bank 0 on stdout, for
// -map, giving its window, its overlays and its places.
void
bankDrumTextZeroMap(void)
{
    if( gDtBank != 0 )
    {
        return;
    }
    printf("  the drum text's window: 0%o to 0%o, %d words, holding no word of the tape\n", ((gHomeBank << 12) + gDtFirst),
           ((gHomeBank << 12) + gDtFirst + (2 * gDtB) - 1), (2 * gDtB));
    printf("  the drum text's overlays: %d, %d strings in %d words\n", gDtOverlays, gDtCount, dtTotalWords());
    printf("  the overlay table\n");
    writeDrumTextMap();
}

// Reports each bank's contents on stdout, for -map.
// bank0Words is the words am1 placed in bank 0, or the home bank, or below 0
// when not measured, and then that bank gets no count.
static void
writeMap(int bank0Words)
{
int number;
int b;
int k;
int n;

    // The words given out include constant pool bounds, so they are at
    // least what am1 will use.
    // Bank 0 holds the run-time, so its count is am1's.
    // The words of an __asm at an address are in its bank's count.
    printf("c1 bank map, in words given out (pool bounds included):\n");
    for( number = 0; number < gBankCount; number++ )
    {
        b = bankNumber(number);
        if( (b > 0) && !bankUsed(b) && (placedWords(b) == 0) )
        {
            continue;
        }
        if( (b == 0) && (bank0Words >= 0) )
        {
            printf("bank %d: %d of %d words\n", number, bank0Words, BANK_WORDS);
        }
        else if( b == 0 )
        {
            printf("bank %d: start-up code and run-time\n", number);
        }
        else
        {
            printf("bank %d: %d of %d words\n", number, (gBanks[b].used + placedWords(b)), BANK_WORDS);
        }
        n = 0;
        for( k = 0; k < gOrderCount; k++ )
        {
            if( (gOrderP[k]->bank == b) && !gOrderP[k]->ovlP && !gOrderP[k]->copied )
            {
                printf("%s %s", (n == 0)?"  functions:":"", gOrderP[k]->nameP);
                n++;
            }
        }
        if( n > 0 )
        {
            printf("\n");
        }
        n = 0;
        for( k = 0; k < gObjCount; k++ )
        {
            if( (gObjsP[k].words >= 0) && (gObjsP[k].dataP->bank == b) && !gObjsP[k].dataP->inOverlayP )
            {
                printf("%s %s%s", (n == 0)?"  data:":"", gObjsP[k].dataP->nameP, gObjsP[k].dataP->span?" (spans banks)":"");
                n++;
            }
        }
        if( n > 0 )
        {
            printf("\n");
        }
        n = 0;
        for( k = 0; k < gStrCount; k++ )
        {
            if( gStrsP[k].bank == b )
            {
                n++;
            }
        }
        if( n > 0 )
        {
            printf("  strings: %d\n", n);
        }
        if( gBanks[b].spanP && (gBanks[b].spanFrom > 0) )
        {
            printf("  continued: %s\n", gBanks[b].spanP->dataP->nameP);
        }
        n = 0;
        for( k = 0; k < gOrderCount; k++ )
        {
            if( (gOrderP[k]->bank == b) && (gOrderP[k]->ovlP || gOrderP[k]->copied) )
            {
                printf("%s %s", (n == 0)?"  frames of overlay functions:":"", gOrderP[k]->nameP);
                n++;
            }
        }
        if( n > 0 )
        {
            printf("\n");
        }
        if( b == gDtBank )
        {
            printf("  the drum text's window: 0%o to 0%o, %d words\n", ((b << 12) + gDtFirst),
                   ((b << 12) + gDtFirst + (2 * gDtB) - 1), (2 * gDtB));
        }
        if( gBanks[b].table && (gDtBank >= 0) )
        {
            printf("  the drum text's overlays: %d, %d strings in %d words\n", gDtOverlays, gDtCount, dtTotalWords());
        }
        if( gBanks[b].table )
        {
            printf("  the overlay table\n");
        }
        if( gBanks[b].unit )
        {
            printf("  the am1 file%s %s: %d words\n", (unitCount() > 1)?"s":"", unitNames(), gUnitWords);
        }
        if( gBanks[b].fsLib )
        {
            printf("  the file system's library: %d words\n", gFsWords);
        }
        if( gBanks[b].fconv )
        {
            printf("  the decimal conversions, fconv.am1: %d words\n", gFcvWords);
        }
        // Their break copy is in bank 0 when no bank above had room.
        if( gBanks[b].fconvBreak
            || ((b == 0) && (gFcvBreakBank == 0) && (gFcvWords > 0) && (gProgram.breakCopies & BRK_FCONV)) )
        {
            printf("  the decimal conversions' break copy, fconv.am1: %d words\n", gFcvWords);
        }
        // The save table is in bank 0 when no bank above had room.
        if( gBanks[b].sigTable || ((b == 0) && (gSgtBank == 0) && (genSigTableWords() > 0)) )
        {
            printf("  the signal handlers' save table: %d words\n", genSigTableWords());
        }
        if( gStackIn == b )
        {
            if( b == 0 )
            {
                printf("  the recursion stack: from __stack to 0%o, at least %d words\n",
                       ((number << 12) + bankZeroEnd() - 1), stackNeed());
            }
            else
            {
                printf("  the recursion stack: 0%o to 0%o, %d words\n", gProgram.stackFirst,
                       (gProgram.stackFirst + gProgram.stackSize - 1), gProgram.stackSize);
            }
        }
        else if( gBanks[b].stack > 0 )
        {
            printf("  continued: the recursion stack\n");
        }
        framesMapLine(stdout, b);
    }
    placedMap(stdout);
    bankHeapMap(stdout);
    writeOverlayMap();
    writeDrumTextMap();
}

// Writes where the overlays' entries are in am1's table, for the drum
// driver, which refuses their tracks.
static void
writeTableDefines(FILE *outP)
{
Overlay *oP;
Window *wP;
int windows;
int count;
int b;

    // C1_OVTABLE is the table's full address.
    // C1_OVFIRST is the first entry's offset, after the stamp and a word for
    // each %%window written.
    // C1_OVCOUNT is the entries, an %%overlay written for each overlay used.
    // They are counted as writeWindows and writeOverlays write them.
    windows = 0;
    for( wP = ovlWindows(); wP; wP = wP->nextP )
    {
        if( (wP->bank > 0) && (wP->bank < gBankCount) && bankUsed(wP->bank) )
        {
            windows++;
        }
    }
    count = 0;
    for( oP = ovlOverlays(); oP; oP = oP->nextP )
    {
        if( oP->used )
        {
            count++;
        }
    }
    if( gDtBank >= 0 )
    {
        windows++;
    }
    for( b = 1; b < gBankCount; b++ )
    {
        if( gBanks[b].table )
        {
            fprintf(outP, "#define C1_OVTABLE ovTable:%o\n#define C1_OVFIRST 0%o\n#define C1_OVCOUNT 0%o\n", bankNumber(b),
                    (1 + windows), (count + ((gDtBank >= 0)?gDtOverlays:0)));
        }
    }
    if( gDtBank >= 0 )
    {
        writeDtDefines(outP, windows, count);
    }
}

// Reports each bank's contents on stdout, for -map, for a placement written
// while the map was held back.
void
bankMap(int bank0Words)
{
    // The driver holds the map until the written program is measured, bank
    // 0's words among the measures.
    writeMap(bank0Words);
}

// Returns the words bank 0 must keep free besides its tape's, for the
// recursion stack and a sized heap that their pragmas put there.
static int
zeroReserve(void)
{
int words;

    // These take no word of the tape, so am1's measure of bank 0's end
    // leaves them out.
    words = 0;
    if( gProgram.recursive && (gProgram.stackBank == 0) )
    {
        words += stackNeed();
    }
    if( gProgram.needHeap && !gProgram.heapAll && (gProgram.heapBank == 0) )
    {
        words += heapNeed();
    }
    return words;
}

// Places the program, quietly, with room words of bank 0 to fill beyond what
// the placement its room was measured on put there.
// Returns nonzero when it does not fit.
static int
placeShare(int room)
{
int failed;
int excess;
int share;
int tries;

    // The words the fill adds to bank 0 and the growth of bank 0's tables of
    // runs, from a bank given a run it did not have, must fit the room.
    // A placement where they do not is made again with the fill's share less
    // the excess.
    // One that does not fit, or still exceeds the room after FILL_TRIES,
    // gives way to the caller's other placement.
    failed = 1;
    excess = 1;
    share = room;
    gQuietRoom = 1;
    for( tries = 0; (tries < FILL_TRIES) && (share > 0); tries++ )
    {
        gZeroRoom = share;
        failed = place();
        if( failed )
        {
            break;
        }
        excess = (gBanks[0].used - gZeroBase) + (zeroTableWords() - gZeroTables) - room;
        if( excess <= 0 )
        {
            break;
        }
        share -= excess;
    }
    gQuietRoom = 0;
    gZeroRoom = -1;
    return ( failed || (excess > 0) );
}

// Places the program with bank 0's free room filled, room words beyond what
// the first placement put there.
// Returns nonzero on an error, reported.
static int
placeFilled(int room)
{
    return ( placeShare(room)?place():0 );
}

// The state one placement leaves for the next, besides the banks, which
// decides a function's words before the units have their banks.
typedef struct UnitBanks
{
    int fcv;                    // the decimal conversions' bank
    int fcvBreak;               // their break copy's
    int sigTable;               // the signal handlers' save table's
} UnitBanks;

static UnitBanks gTrialUnits;

// Puts the units that take a bank by themselves in none yet.
static void
unitBanksClear(void)
{
    gFcvBank = 0;
    genSetFcvBank(0);
    gFcvBreakBank = 0;
    genSetFcvBreakBank(0);
    gSgtBank = 0;
    genSetSigTableBank(0);
}

// Keeps the units' banks as the failed trial left them.
static void
unitBanksKeep(void)
{
    gTrialUnits.fcv = gFcvBank;
    gTrialUnits.fcvBreak = gFcvBreakBank;
    gTrialUnits.sigTable = gSgtBank;
}

// Puts the units' banks back as unitBanksKeep found them, so the overlays
// are made as if no other placement had been tried.
static void
unitBanksRestore(void)
{
FuncInfo *fnP;

    gFcvBank = gTrialUnits.fcv;
    gFcvBreakBank = gTrialUnits.fcvBreak;
    gSgtBank = gTrialUnits.sigTable;
    genSetFcvBank(gFcvBank);
    genSetFcvBreakBank(gFcvBreakBank);
    genSetSigTableBank(gSgtBank);
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->runtimeFileP && (strcmp(fnP->runtimeFileP, "fconv.am1") == 0) )
        {
            fnP->bank = gFcvBank;
        }
    }
}

// Returns nonzero when the words the failed placement counted are no more
// than every bank holds, bank 0 included, so opening it could make them fit.
static int
openCould(void)
{
long total;
int k;

    total = (long)gFsWords + gFcvWords + gSgtWords + gUnitWords + (2 * gDtB);
    if( gProgram.recursive )
    {
        total += stackNeed();
    }
    if( gProgram.needHeap && !gProgram.heapAll )
    {
        total += heapNeed();
    }
    for( k = 0; k < gOrderCount; k++ )
    {
        total += (gOrderP[k]->words + gOrderP[k]->poolBound);
    }
    for( k = 0; k < gObjCount; k++ )
    {
        total += ( (gObjsP[k].words >= 0)?gObjsP[k].stream:0 );
    }
    for( k = 0; k < gStrCount; k++ )
    {
        total += gStrsP[k].words;
    }
    return ( total <= ((long)(bankOthers() + 1) * BANK_WORDS) );
}

// What bankPlan decided before the passes ran.
typedef struct Plan
{
    int made;                   // the code is for several banks by its words
    int off;                    // the plan was wrong, so none is made again
    int inlineLater;            // generated without inlining first, to be
                                // generated inlined when that fits
} Plan;

static Plan gPlan;

// Counts in *totalP the words of code, frames, data and strings the first
// placement over several banks puts in banks 1 to N-1, on the code before
// its passes when early.
// Returns nonzero when that placement could fail for want of room alone.
static int
roomAlone(int early, long *totalP)
{
FuncInfo *fnP;
DataInfo *dP;
const char *labelP;
long total;
int bytes;
int words;
int i;

    // The first placement puts every function, data object and string
    // pinned nowhere in banks 1 to N-1, bank 0 taking them only under the
    // fill, so more words than those banks hold cannot fit.
    // It could fail for another reason with a pin, a declared overlay, a
    // function near a bank's size or a spanning object longer than banks 1
    // to N-1.
    // A placed __asm pins what it names.
    if( ovlDeclared() || (bankOthers() == 0) || (gErrorCount > 0) || placedNames() )
    {
        return 0;
    }
    total = 0;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !fnP->reachable || !fnP->defP || fnP->dropped )
        {
            continue;
        }
        if( fnP->ovlP || fnP->copied || (pinOf(fnP->defP->loc) >= 0) )
        {
            return 0;
        }
        words = measure(fnP, &bytes);
        if( (words + (bytes?(early?BYTES_MOST:gBytesWords):0) + REGEN_MARGIN) > BANK_WORDS )
        {
            return 0;
        }
        total += fnP->words;
    }
    for( i = 0; i < 2; i++ )
    {
        for( dP = (i == 0)?gProgram.dataP:layoutStatics(); dP; dP = dP->nextP )
        {
            // Before the passes the data's words are not made yet, and
            // making them would report what they cannot hold too early.
            if( dP->runtimeFileP || !dP->reachable || (!early && !layoutDataReady(dP)) || !layoutSupported(dP->symP->typeP) )
            {
                continue;
            }
            if( (dP->ownerP && dP->ownerP->ovlP) || (pinOf(dP->symP->defLoc.fileP?dP->symP->defLoc:dP->symP->loc) >= 0) )
            {
                return 0;
            }
            words = layoutWords(dP->symP->typeP) * ((dP->initP && gGenRestartable)?2:1);
            if( (words >= SPAN_WORDS) && (((words + BANK_WORDS - 1) / BANK_WORDS) > bankLongestRow()) )
            {
                return 0;
            }
            total += words;
        }
    }
    for( i = 0; i < layoutStringCount(); i++ )
    {
        layoutStringInfo(i, &labelP, &words);
        total += words;
    }
    *totalP = total + unitWords();
    return 1;
}

// Returns nonzero when the bank 0 generation's inlined code proves the first
// placement over banks would fail for want of room alone, so the program is
// generated for banks without inlining right away, not after that failure.
static int
inlinedCannotFit(void)
{
long total;

    return ( inlineMade() && roomAlone(0, &total)
             && ((total - REGEN_MARGIN) > ((long)bankOthers() * BANK_WORDS)) );
}

// Decides, on the code genAll has generated and not yet run the passes on,
// whether the program is too big for bank 0, so that no generation is made
// for bank 0 alone, and whether inlining waits.
// Returns nonzero when the program is to be generated for several banks.
// Notes:
// - A program over three quarters of the room of banks 1 to N-1 is
//   generated without inlining first, which costs far less, since inlining
//   makes a few functions very large.
//   When that does not fit, the program needs overlays, which take no
//   inlining, and an inlined generation is never made (bankPlace).
int
bankPlan(void)
{
long total;

    if( gProgram.multiBank || gPlan.off || !roomAlone(1, &total) || (total <= PLAN_WORDS) )
    {
        return 0;
    }
    gPlan.made = 1;
    if( inlineCan() && (total > (((long)bankOthers() * BANK_WORDS * 3) / 4)) )
    {
        gPlan.inlineLater = 1;
        inlineAllow(0);
    }
    return 1;
}

// Generates the program again for bank 0 when the passes left so little of
// a program bankPlan found too big that bank 0 may hold it.
// Returns nonzero on any error, reported.
int
bankPlanCheck(void)
{
long total;

    if( !gPlan.made || bankForced() || !roomAlone(0, &total) || (total > PLAN_ZERO) )
    {
        return 0;
    }
    gPlan.made = 0;
    gPlan.off = 1;
    gPlan.inlineLater = 0;
    inlineAllow(1);
    return genAgainForZero();
}

// Keeps what a placement with bank 0's room filled starts from, from the
// placement bank 0 is measured on.
static void
zeroBaseSet(void)
{
    gZeroBase = gBanks[0].used;
    gZeroData = zeroDataWords();
    gZeroTables = zeroTableWords();
}

// Ends a placement that failed or not, by its checks and what the fill
// starts from.
// Returns nonzero on any error, reported.
static int
placeEnd(int failed)
{
    if( failed )
    {
        return 1;
    }
    // The nested calls are checked on the windows chosen.
    if( ovlUsed() )
    {
        ovlNestChecks();
        if( gErrorCount > 0 )
        {
            return 1;
        }
    }
    zeroBaseSet();
    return 0;
}

// Places the program, what has no room kept for a later report when more is
// left to try.
// Returns nonzero when it does not fit, or on an error, reported.
static int
placeTrial(int more)
{
int failed;

    // A program that declares no overlay always has more to try, the
    // overlays c1 makes.
    gQuietRoom = ( !ovlDeclared() || more );
    failed = place();
    gQuietRoom = 0;
    return failed;
}

// Returns nonzero when the placement just made failed for want of room
// alone.
static int
roomFailed(void)
{
    return ( gNoRoom && !gOtherFail && (gErrorCount == 0) && (gNameErrors == 0) );
}

// Places the program as it is generated, and again without inlining when
// only that fits.
// Returns 1 when it does not fit, or -1 when it cannot be generated.
static int
placeInlining(void)
{
int failed;

    failed = placeTrial(inlineMade() || optFloatMade());
    if( !failed && gPlan.inlineLater )
    {
        // It fits without inlining, so it is generated inlined after all.
        inlineAllow(1);
        if( genAgainForBanks() )
        {
            return -1;
        }
        failed = placeTrial(inlineMade() || optFloatMade());
    }
    gPlan.inlineLater = 0;
    if( failed && roomFailed() && inlineMade() )
    {
        inlineAllow(0);
        if( genAgainForBanks() )
        {
            return -1;
        }
        failed = placeTrial(optFloatMade());
    }
    return ( failed?1:0 );
}

// Generates the program again without the inline loads and stores of
// doubles, which cost three times the words of the calls, and places it.
// Returns what placeInlining does.
static int
placeNoFloatInline(void)
{
    // Inlining may fit without them, so it is tried again, the cheaper
    // generation without it first.
    optFloatAllow(0);
    gPlan.inlineLater = inlineCan();
    inlineAllow(0);
    unitBanksClear();
    if( genAgainForBanks() )
    {
        return -1;
    }
    return placeInlining();
}

// Goes on from a placement over several banks, failed being what
// placeInlining returned for it.
// opened is set when it did not fit with bank 0 opened to it either.
// Returns nonzero on any error, reported, or when bankOpenWanted is then set.
static int
placeGoOn(int failed, int opened)
{
    // A program with no room is given bank 0's first, which costs no time.
    // Then it gives up the inline loads and stores of doubles, and is given
    // bank 0's room again.
    // Overlays are last, since each is read from the drum.
    // With no other bank to take, as under -banks 1, there is no bank 0 to
    // open and no window for an overlay, and the trial's "no room" is
    // reported.
    while( (failed > 0) && (opened || roomFailed()) )
    {
        if( !opened && !ovlDeclared() && (bankOthers() > 0) )
        {
            gTrialRoomP = gRoomTextP;
            gTrialTold = 0;
            if( bankFillMay() && openCould() )
            {
                unitBanksKeep();
                gOpenWanted = 1;
                return 1;
            }
        }
        if( !optFloatMade() )
        {
            if( !ovlDeclared() && (bankOthers() > 0) )
            {
                return placeEnd(autoPlace());
            }
            break;
        }
        failed = placeNoFloatInline();
        opened = 0;
    }
    if( failed < 0 )
    {
        return 1;
    }
    if( failed && gNoRoom && (gRoomTextP[0] != '\0') && (ovlDeclared() || (bankOthers() == 0)) )
    {
        // The last placement was a trial, so this reports its "no room".
        failed = place();
    }
    return placeEnd(failed);
}

// Places the program over several banks, for bankWrite.
// Returns nonzero on any error, reported, or when bankOpenWanted is then set,
// for the caller to go on by bank 0's room.
int
bankPlace(int bytesWords, int fsWords, int fcvWords, int zeroHighest)
{
    // bytesWords is the size of a copy of bytes.am1 with its constants.
    // fsWords is that of the file system's library with its constants, 0
    // when the program does not reach it.
    // fcvWords is that of the decimal conversions, 0 when the program does
    // not reach them.
    // zeroHighest is -1 for the first placement, which generates the
    // program again for several banks, or keeps the code the caller kept
    // unwritten when it is the same, by genAgainForBanks.
    // Else it is bank 0's highest address as am1 assembled the first
    // placement, whose free room bankFillWanted asked to fill.
    // The fill works on the code that placement was made on, which the
    // caller kept unwritten, since bankWrite's passes change it.
    if( gBankSpread && (bankOthers() == 0) )
    {
        if( gHomeBank > 0 )
        {
            fprintf(stderr, "c1: -spread needs a bank besides the home bank %d and bank 0 (%s)\n", gHomeBank, bankCountSource());
        }
        else
        {
            fprintf(stderr, "c1: -spread needs at least 2 banks (%s)\n", bankCountSource());
        }
        return 1;
    }
    gBytesWords = bytesWords;
    gUnitWords = unitWords();
    // A program its inlined code cannot fit is generated for banks without
    // inlining right away, as the retry below would after a failed placement.
    if( (zeroHighest < 0) && inlinedCannotFit() )
    {
        inlineAllow(0);
    }
    if( (zeroHighest < 0) && genAgainForBanks() )
    {
        return 1;
    }
    gFsWords = fsWords;
    // With no other bank to take, as under -banks 1, they stay in bank 0, as
    // for a program that fits.
    gFcvWords = ( (bankOthers() > 0)?fcvWords:0 );
    unitBanksClear();
    gNameErrors = 0;
    gZeroRoom = -1;
    gOpenWanted = 0;
    if( zeroHighest >= 0 )
    {
        // The code is the first placement's, inlining as it was left, so
        // that placement still fits and is the fallback.
        return placeFilled(zeroTop() - (zeroHighest + 1) - zeroReserve());
    }
    // A program declaring no overlay can get overlays c1 makes when it does
    // not fit, so the first placement is then a trial.
    // So is a placement of inlined code.
    // When it does not fit, the program is generated again without
    // inlining, before c1 makes overlays, whose functions an inlined body
    // would copy, and before what has no room is reported.
    return placeGoOn(placeInlining(), 0);
}

// Returns nonzero when the last placement failed for want of room alone, so
// that bank 0 is to be measured and opened to the program.
int
bankOpenWanted(void)
{
    return gOpenWanted;
}

// Places the program so that its bank 0 can be measured, the words above it
// left out where they are only room.
// Returns nonzero when even that does not fit, not reported.
// Notes:
// - The placement is written as it is, so its banks are the program's until
//   bankPlaceOpen or bankOpenEnd.
int
bankPlaceMeasure(void)
{
int failed;

    gMeasuredCount = gBankCount;
    gBankCount = MAX_BANKS;
    gMeasuring = 1;
    gQuietRoom = 1;
    failed = place();
    gQuietRoom = 0;
    gMeasuring = 0;
    if( !failed )
    {
        zeroBaseSet();
    }
    return failed;
}

// Gives the program its banks again after bankPlaceMeasure.
static void
measureEnd(void)
{
    if( gMeasuredCount > 0 )
    {
        gBankCount = gMeasuredCount;
        gMeasuredCount = 0;
    }
}

// Places the program with bank 0 open to what has no room above it.
// highest is bank 0's highest address as am1 assembled bankPlaceMeasure's
// placement.
// Returns nonzero when it does not fit, not reported.
int
bankPlaceOpen(int highest)
{
int failed;
int room;

    measureEnd();
    // The fill's choice for speed is tried first, and only when that leaves
    // something without room does bank 0 take all it can.
    room = zeroTop() - (highest + 1) - zeroReserve() + gBankOpenGuess;
    gZeroOpen = OPEN_REST;
    failed = placeShare(room);
    if( failed )
    {
        gZeroOpen = OPEN_FIRST;
        failed = placeShare(room);
    }
    gZeroOpen = OPEN_NOT;
    return failed;
}

// Returns nonzero when bank 0 holds the program bankPlaceOpen placed, highest
// being its highest address there as am1 assembled it, -1 when it did not.
int
bankOpenHolds(int highest)
{
    return ( (highest >= 0) && ((highest + 1 + zeroReserve()) <= zeroTop()) );
}

// Ends the opening of bank 0, accepting the placement made with it when held
// is set, else going on without it (placeGoOn).
// Returns nonzero on any error, reported.
int
bankOpenEnd(int held)
{
    measureEnd();
    gOpenWanted = 0;
    if( held )
    {
        return ( gErrorCount > 0 );
    }
    unitBanksRestore();
    return placeGoOn(1, 1);
}

// Reports each name in a placed __asm that is not in the block's bank, once
// the program is placed.
static void
placedNamesCheck(void)
{
Placed *pP;
AsmUse *uP;

    for( pP = placedList(); pP; pP = pP->nextP )
    {
        for( uP = pP->usesP; uP; uP = uP->nextP )
        {
            if( uP->unit && (pP->bank != bankUnitBank()) )
            {
                diagError(uP->loc, "the __asm at 0%o names '%s', which is in the am1 file's bank %d, not the block's bank %d",
                          placedAddress(pP, pP->first), uP->nameP, bankNumber(bankUnitBank()), bankNumber(pP->bank));
            }
            else if( !uP->unit && !allLocal(uP->labelP, pP->bank) )
            {
                diagError(uP->loc, "the __asm at 0%o names '%s', which is not in the block's bank %d", placedAddress(pP, pP->first),
                          uP->nameP, bankNumber(pP->bank));
            }
        }
    }
}

// Runs the passes on the placed program, then writes it as one am1 file,
// bank 0's start-up code, run-time and tables of runs, then each bank used.
// Returns nonzero on any error, reported.
int
bankWrite(FILE *outP, const char *titleP, const char *runtimeDirP)
{
FuncInfo *mainP;
int failed;
int depth;
int top;
int b;

    // Each bank's frames share one area, placed on each frame's size, so the
    // area only leaves words free.
    // A first parameter's slot can then move to its jda entry, which moves
    // no word between banks and makes no call longer, since a call from
    // another bank enters after the word, jsp i [c_f:B+01].
    framesShare(gBankCount, 0);
    genParkLate();
    genJdaEntries();
    // The space rewrites run on the finished code.
    // A function only loses words, so its placement still holds.
    factorProgram();

    genWriteHeader(outP, titleP);
    fprintf(outP, "#define C1_RUNS\n");
    if( ovlUsed() )
    {
        fprintf(outP, "#define C1_OVERLAYS\n");
        // The manager is built with nesting, as deep as calls into overlays
        // can run simultaneously, only when they can nest.
        if( (depth = ovlNestDepth()) > 1 )
        {
            fprintf(outP, "#define OV_NEST 0%o\n", depth);
        }
    }
    if( ovlUsed() || bankDrumText() )
    {
        writeTableDefines(outP);
    }
    if( ovlDrumReserve() )
    {
        fprintf(outP, "%%%%drumreserve %s\n", ovlDrumReserve());
    }
    mainP = gProgram.mainP;
    if( mainP && (mainP->bank != 0) )
    {
        fprintf(outP, "#define C1_FARMAIN\n#define C1_MAIN %s:%o\n", mainP->labelP, bankNumber(mainP->bank));
    }
    genWriteBreakVector(outP);
    if( gHomeBank > 0 )
    {
        fprintf(outP, "bank %o\n", gHomeBank);
    }
    fprintf(outP, "100/\n");
    failed = genPasteRuntime(outP, runtimeDirP, "crt0.am1");
    failed |= genPasteBank0Runtime(outP, runtimeDirP);
    if( gProgram.needBlock )
    {
        failed |= genPasteRuntime(outP, runtimeDirP, "block.am1");
    }
    genWriteAtStart(outP);
    genWritePtrEntries(outP);
    failed |= writeBank(outP, 0, runtimeDirP);
    writeRuns(outP);
    bankWriteHeapTable(outP);
    fprintf(outP, "    constants\n");
    bankWriteZeroTail(outP);
    for( b = 1; b < gBankCount; b++ )
    {
        if( !bankUsed(b) )
        {
            continue;
        }
        // am1 reads the bank number in octal, as every number.
        fprintf(outP, "\n// ---- bank %d\nbank %o\n", bankNumber(b), bankNumber(b));
        if( !hasWindow(b) )
        {
            // Placed __asm blocks can leave the bank's largest part above 0.
            top = gBanks[b].origin + gBanks[b].limit;
            fprintf(outP, (gBanks[b].origin > 0)?"0%o/\n":"%o/\n", gBanks[b].origin);
            failed |= writeBank(outP, b, runtimeDirP);
            fprintf(outP, "    constants\n");
            writeHeapLabel(outP, b);
            if( gBanks[b].stack > 0 )
            {
                fprintf(outP, "    assert . <= 0%o, \"bank %d runs into the recursion stack\"\n", top, b);
            }
            else if( top < BANK_WORDS )
            {
                fprintf(outP, "    assert . <= 0%o, \"bank %d runs into %s\"\n", top, bankNumber(b),
                        ((b == gHomeBank) && gProgram.handlerP && (top == PLACED_BRIDGE_FIRST))?"the break's words at 07751"
                                                                                               :"an __asm at a given address");
            }
            else
            {
                fprintf(outP, "    assert . <= 010000, \"bank %d is full\"\n", bankNumber(b));
            }
            continue;
        }
        // The root's words go in their region, then the overlays, which am1
        // assembles in their windows and returns from to where the root
        // stopped.
        // The table follows the last overlay.
        writeWindows(outP, b);
        fprintf(outP, "0%o/\n", gBanks[b].origin);
        failed |= writeBank(outP, b, runtimeDirP);
        fprintf(outP, "    constants\n");
        writeOverlays(outP, b);
        if( gBanks[b].table )
        {
            writeDrumText(outP);
            // -size counts the table in data.
            fprintf(outP, "\n// the overlay table, which the manager reads\n");
            sizeMark(outP, SIZE_DATA);
            fprintf(outP, "%%%%ovtable\n");
            sizeMark(outP, SIZE_TEXT);
        }
        // Only the drum text's bank can hold a run of the heap here
        // (heapRoom).
        writeHeapLabel(outP, b);
        fprintf(outP, "    assert . <= 0%o, \"bank %d's root runs into a window\"\n", (gBanks[b].origin + gBanks[b].limit), b);
    }
    placedNamesCheck();
    placedWrite(outP);
    fprintf(outP, "\nbank %o\nstart %s\n", gHomeBank, bankHomeText("__start"));
    if( gBankMap )
    {
        writeMap(-1);
    }
    return ( failed || (gNameErrors > 0) || (gErrorCount > 0) );
}
