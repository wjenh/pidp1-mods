// callgraph.c -  the entire program, linked, and its call graph.
// Each checked file is added as it is read.
// progLink then joins the externals across files by name, follows every
// call from main to find what the program reaches, and finds the call
// graph's strongly connected components.
// A function in a component holding a cycle is recursive and a call from
// one function of a component to another saves the callee's frame on the stack.
// A function or variable the program names but no file defines can come
// from the run-time library, some in am1 using the C calling convention.
// Anything else is an undefined reference.
// The library's C files are also units, entered after the program units, and a
// definition of one yields to one of the program's of the same name,
// an archive member the program does not need is never linked.
//
// A function whose address is taken named other than as the function of a
// call is reached at that point and gets the entry a call through a pointer uses.
// A call through a pointer reaches every such function of a compatible
// type, so once the entire program has been walked each one becomes an edge
// to each of them and recursion through a pointer is found as any other is.
//
// The library's __c1_closeall is a second root when the program can open a
// descriptor since the start-up code calls it at every end.
// So is its __c1_atexitrun when the program calls atexit, since the start-up
// code calls it at main's return and at exit.
//
// Each break handler (#pragma interrupt) is a root as well, walked last, at break level.
// A function main also reaches gets a copy for the break level, a separate
// FuncInfo with a separate frame, so the handler can call it while main is inside it.
// twinP joins the two.
// A function only the handler reaches is a break-level copy itself.
// The break level cannot reach the library's devices, call through a pointer,
// take a function's address, share a library function's words with main, or reach a cycle.
// Each refusal names the path from the handler.

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "gen.h"
#include "opt.h"
#include "placed.h"

#define MAX_PATH_DEPTH 1024

// A run-time library function, with its C name, parameter count, the am1
// source in the run-time directory that defines it, and the RT_ section of
// that source it is in, 0 for one always assembled.
typedef struct RuntimeFunc
{
    const char *nameP;
    int paramCount;
    const char *fileP;
    int section;
} RuntimeFunc;

// A run-time library variable.
typedef struct RuntimeData
{
    const char *nameP;
    const char *fileP;
} RuntimeData;

typedef struct Unit
{
    Node *itemsP;
    int fileIndex;
    int isLibrary;              // one of the library's files, or a
                                // package's
    const char *packageP;       // the package's name, or NULL
    struct Unit *nextP;
} Unit;

Program gProgram;

static const RuntimeFunc gRuntimeFuncs[] =
{
    { "putchar", 1, "console.am1", 0 },
    { "__c1_getc", 0, "console.am1", 0 },
    { "console_punch", 0, "console.am1", 0 },
    { "console_tty", 0, "console.am1", 0 },
    { "console_which", 0, "console.am1", 0 },
    { "console_write", 2, "console.am1", 0 },
    { "__c1_conrun", 2, "console.am1", 0 },
    { "console_dcs", 0, "dcs.am1", 0 },
    { "console_auto", 0, "dcs.am1", 0 },
    { "console_ready", 0, "dcs.am1", 0 },
    { "console_getc", 0, "dcs.am1", 0 },
    { "exit", 1, "crt0.am1", 0 },
    { "abort", 0, "fault.am1", 0 },
    // raise's halves in am1, the dispatch and fault 8.
    { "__c1_sigraise", 1, "signal.am1", 0 },
    { "__c1_sigdie", 2, "fault.am1", RT_SIGDIE },
    // The alarm's test, its time left, its setting and its reading.
    { "__c1_alwait", 0, "signal.am1", RT_ALARM },
    { "__c1_alleft", 0, "signal.am1", RT_ALARM },
    { "__c1_alset", 4, "signal.am1", RT_ALARM },
    { "__c1_alget", 1, "signal.am1", RT_ALARM },
    // <setjmp.h>'s two.
    // setjmp's macro calls __setjmp.
    { "__setjmp", 1, "setjmp.am1", 0 },
    { "longjmp", 2, "setjmp.am1", 0 },
    // -heapcheck's fault 7, which Lib/malloc.c calls.
    { "__c1_heapfault", 1, "fault.am1", RT_HEAPFAULT },
    // The drivers' halves in am1.
    { "__c1_ttyput", 1, "devio.am1", RT_TTYIO },
    { "__c1_ttyget", 0, "devio.am1", RT_TTYIO },
    { "__c1_ttyrdy", 0, "devio.am1", RT_TTYIO },
    { "__c1_ttyopen", 0, "devio.am1", RT_TTYIO },
    { "__c1_ptpput", 1, "devio.am1", RT_PTPIO },
    { "__c1_ptrget", 1, "devio.am1", RT_PTRIO },
    { "__c1_dcsrst", 0, "devio.am1", RT_DCSIO },
    { "__c1_dcsset", 3, "devio.am1", RT_DCSIO },
    { "__c1_dcsmod", 2, "devio.am1", RT_DCSIO },
    { "__c1_dcsscb", 1, "devio.am1", RT_DCSIO },
    { "__c1_dcsstat", 1, "devio.am1", RT_DCSIO },
    { "__c1_dcsrd", 1, "devio.am1", RT_DCSIO },
    { "__c1_dcswr", 2, "devio.am1", RT_DCSIO },
    { "__c1_dcs0open", 0, "dcs.am1", RT_DCS0IO },
    { "__c1_dcs0st", 0, "dcs.am1", RT_DCS0IO },
    { "__c1_dcs0set", 1, "dcs.am1", RT_DCS0IO },
    { "__c1_dcs0held", 0, "dcs.am1", RT_DCS0IO },
    { "__c1_drio", 5, "devio.am1", RT_DRUMIO },
    { "__c1_ovcount", 0, "devio.am1", RT_DRUMIO },
    { "__c1_ovtrack", 1, "devio.am1", RT_DRUMIO },
    // #pragma drumtext's fetch, which reads the drum through __c1_drio.
    { "__c1_dtfetch", 1, "devio.am1", (RT_DRUMIO | RT_DRUMTEXT) },
    { "__c1_mtio", 5, "devio.am1", RT_MTIO },
    { "__c1_mtmount", 2, "devio.am1", RT_MTIO },
    { "__c1_fscall", 2, "devio.am1", RT_FSIO },
    { "__c1_dkio", 4, "devio.am1", RT_DISKIO },
    // The displays, linked when reached, with no pragma.
    { "pen_aperture", 1, "display.am1", RT_PENAP },
    { "t340_start", 1, "display.am1", RT_T340 },
    { "t340_stop", 0, "display.am1", RT_T340 },
    { "t340_resume", 0, "display.am1", RT_T340 },
    { "t340_clear", 0, "display.am1", RT_T340 },
    { "t340_flags", 0, "display.am1", RT_T340 },
    { "t340_wait", 0, "display.am1", RT_T340 },
    { "t340_where", 0, "display.am1", RT_T340 },
    { "t340_pen", 2, "display.am1", RT_T340 },
    { "t33_format", 1, "display.am1", RT_T33 },
    { "t33_at", 3, "display.am1", RT_T33 },
    { "t33_space", 0, "display.am1", RT_T33 },
    { "t33_glyph", 2, "display.am1", RT_T33 },
    { "t33_putc", 1, "display.am1", RT_T33TAB },
    { "t33_puts", 1, "display.am1", RT_T33TAB },
    // <pdp1/fiodec.h>'s raw typewriter output.
    { "__c1_tyocode", 1, "console.am1", RT_FIOCODE },
    // The decimal conversions strtod and printf call, fconv.am1, pasted
    // with float.am1, so their section is an FL_ one, not an RT_ one.
    { "__c1_fcvbeg", 0, "fconv.am1", (FL_CONV | FL_CVRD) },
    { "__c1_fcvdig", 2, "fconv.am1", (FL_CONV | FL_CVRD) },
    { "__c1_fcvend", 2, "fconv.am1", (FL_CONV | FL_CVRD) },
    { "__c1_fcvrnd", 3, "fconv.am1", (FL_CONV | FL_CVWR) },
    { "__c1_fcvsig", 0, "fconv.am1", (FL_CONV | FL_CVWR) },
    { "__c1_fcvnxt", 0, "fconv.am1", (FL_CONV | FL_CVWR) },
    { NULL, 0, NULL, 0 }
};

// A call to one of these from the program's code, with no #pragma device,
// is warned of, since only the console's names can then open.
static const char *const gOpenNames[] =
{
    "open", "fopen", "freopen", NULL
};

// The library's calls that use the console whichever way they are compiled,
// each with the name the program wrote.
// The console's own entries, console.am1's and dcs.am1's, and the calls that
// end in one, such as fiodec_puts, are found by following the calls.
// termios.c's are found by their file.
static const struct
{
    const char *nameP;
    const char *shownP;
} gConsoleNames[] =
{
    { "printf", "printf" },
    { "vprintf", "vprintf" },
    { "__pf_con", "printf" },           // a split printf's first call
    { "puts", "puts" },
    { "putchar", "putchar" },
    { "__c1_sputchar", "putchar" },     // putchar in a program naming freopen
    { "getchar", "getchar" },
    { "gets", "gets" },
    { "scanf", "scanf" },
    { "vscanf", "vscanf" },
    { "console_intr", "console_intr" },
    { NULL, NULL }
};

// These have nothing to open, so with no #pragma device there is no file
// system for them and they always fail.
// A call to one is warned of with a separate message.
static const char *const gNoFsNames[] =
{
    "remove", "rename", "tmpfile", "tmpnam", NULL
};

// Data the C library names that c1 writes or the run-time holds, the
// "file" saying which.
static const RuntimeData gRuntimeData[] =
{
    // The heap's runs, which c1 writes when this is reached.
    { "__c1_hruns", "heap" },
    { NULL, NULL }
};

static Unit *gUnitsP = NULL;
static Unit *gUnitTailP = NULL;
static FuncInfo *gFuncTailP = NULL;
static DataInfo *gDataTailP = NULL;
static FuncInfo *gPathP[MAX_PATH_DEPTH];
static int gPathDepth = 0;
// The outermost loop of the function being walked that holds the node being
// walked, or NULL.
// Two overlays called in one loop can evict each other on every pass.
static Node *gLoopP = NULL;

// The break handlers #pragma interrupt names.
// The table has room for one on each channel and one named with no channel,
// so it cannot overflow.
typedef struct Handler
{
    const char *nameP;
    int channel;                // -1 for none given
    SrcLoc loc;                 // the pragma's
} Handler;
static Handler gHandlers[SBS_CHANNELS + 1];
static int gHandlerCount = 0;
// Nonzero once #pragma sbs16 is read, and where the first one is.
static int gSbs16 = 0;
static SrcLoc gSbs16Loc;
// Nonzero while the walk from a handler is under way, so what it reaches
// is at break level.
// gBreakPathPP holds the functions from the handler to the one being
// walked, for the refusals' messages.
static int gBreakWalk = 0;
static FuncInfo *gBreakPathPP[MAX_PATH_DEPTH];
static int gBreakDepth = 0;
// Where each function on the path was called, the handler's at its
// pragma.
// gBreakCallLoc is the call about to be followed.
// A refusal inside the library is reported at the program's call into it,
// once.
static SrcLoc gBreakCallLocs[MAX_PATH_DEPTH];
static SrcLoc gBreakCallLoc;
static FuncInfo *gBreakRefusedP = NULL;

// The call being followed from the program's own files, its place and the
// name called, for a console's use refused under #pragma console(none).
// gOwnNameP is NULL while a root the start-up code calls is walked.
// gConsoleRefused is set once one is reported, since the first is enough.
static SrcLoc gOwnLoc;
static const char *gOwnNameP = NULL;
static int gConsoleRefused = 0;

// #pragma stack(words[, bank][, signals]) and where it is.
// gStackWords is 0 for none.
static long gStackWords = 0;
static long gStackBank = -1;
static int gStackSignals = 0;
static SrcLoc gStackLoc;

// #pragma heap(words or all[, bank]) and where it is.
// gHeapNamed is 0 for none.
static int gHeapNamed = 0;
static long gHeapWords = 0;
static int gHeapAll = 0;
static long gHeapBank = -1;
static SrcLoc gHeapLoc;

static void heapLink(void);

// Returns the bank a #pragma stack or heap names as banks.c keeps it, by
// bankNumber.
// -1, for none named, is itself.
static int
bankNamed(long bank)
{
    return ( (bank < 0)?-1:bankNumber((int)bank) );
}

// #pragma args or args("prompt") and where it is.
// gArgsPromptP is the prompt's string literal as written, quotes and
// escapes included, NULL for the bare form, which prompts with the
// program's name.
static int gArgsNamed = 0;
static char *gArgsPromptP = NULL;
static SrcLoc gArgsLoc;

// The pairs #pragma env("NAME", "value") gives, in the order read.
// Each holds its decoded strings and, for messages, its name's literal as
// written.
typedef struct EnvPair
{
    unsigned short *nameP;
    int nameLen;
    unsigned short *valueP;
    int valueLen;
    char *writtenP;
    SrcLoc loc;
    struct EnvPair *nextP;
} EnvPair;

static EnvPair *gEnvP = NULL;
static EnvPair *gEnvTailP = NULL;

// The pairs c1's -env options give, in the order given, each name once.
// writtenP and loc are not used.
static EnvPair *gEnvOptP = NULL;
static EnvPair *gEnvOptTailP = NULL;

// Set once the program's files are read.
// A package's #pragma env would come after the library's define is made,
// so it is refused.
static int gEnvClosed = 0;

// The names #pragma atstart gives, in the order given, each with the
// pragma's place.
// fileIndex is the file holding the pragma.
// It is 0 while that file is checked, until progAddPackageUnit adds the
// file.
// linkAtStart puts the functions it finds in gProgram.atStartPP, and the
// AtStart naming each at the same index of gAtStartNamesPP.
typedef struct AtStart
{
    const char *nameP;
    SrcLoc loc;
    int fileIndex;
    struct AtStart *nextP;
} AtStart;

static AtStart *gAtStartP = NULL;
static AtStart *gAtStartTailP = NULL;
static AtStart **gAtStartNamesPP = NULL;

static void linkAtStart(void);

// Tarjan's search for the components, with the functions visited and not
// yet given a component, and the count of visits and of components.
static FuncInfo **gSccStackPP = NULL;
static int gSccDepth = 0;
static int gSccVisits = 0;
static int gSccCount = 0;

// The run-time sources and the library's files whose state is a device's
// or a stream's, one set of words shared with main.
// The break level cannot reach them.
static const char *const gDeviceFiles[] =
{
    "console.am1", "dcs.am1", "devio.am1", "stdio.c", "stream.c", "fd.c", "termios.c", NULL
};

// The library's file of the heap, whose free list main can be changing
// when a break comes.
// The break level cannot reach any of it, whether or not main does.
static const char *const gHeapFiles[] =
{
    "malloc.c", NULL
};

// The library's file of <signal.h>, which the break level cannot reach.
static const char *const gSignalFiles[] =
{
    "signal.c", NULL
};

// The run-time sources whose every entry can raise a signal a handler
// takes.
// They are the console's, which raise SIGINT, SIGHUP and SIGALRM at a wait,
// the drivers', and fault.am1's, through abort.
static const char *const gRaiseFiles[] =
{
    "console.am1", "dcs.am1", "devio.am1", "fault.am1", NULL
};

// signal.am1's entries that raise one.
// They are the raise itself, which raise and a console ^C call, and the
// alarm's wait.
static const char *const gRaiseEntries[] =
{
    "__c1_sigraise", "__c1_alwait", NULL
};

// The signal numbers the program's calls of signal name, a bit each, and
// whether one names a number not known at compile time, for the stack's
// need.
static unsigned long gSigNumbers = 0;
static int gSigAnyNumber = 0;

// The walk from the signal handlers, with the functions from a handler to
// the one being walked and where each was called, for the refusals'
// messages.
// A refusal inside the library is reported at the program's call into it,
// once.
static FuncInfo *gSigPathPP[MAX_PATH_DEPTH];
static SrcLoc gSigCallLocs[MAX_PATH_DEPTH];
static int gSigDepth = 0;
static FuncInfo *gSigRefusedP = NULL;

// Keeps a checked file for linking, with isLibrary set for the library's
// files, which are added after the program's.
void
progAddUnit(Node *unitP, int fileIndex, int isLibrary)
{
    progAddPackageUnit(unitP, fileIndex, (isLibrary?"":NULL));
}

// Keeps a checked file for linking, the program's when packageP is NULL,
// the library's when it is "", else a file of the package packageP.
// A package's file is added after the program's and before the library's.
// Notes:
// - A package's file is like the library's in that the program's
//   definitions replace its own and only what is reached is emitted.
// - It is like the program's in that what it uses decides what the library
//   compiles.
void
progAddPackageUnit(Node *unitP, int fileIndex, const char *packageP)
{
Unit *uP;
AtStart *aP;

    // The #pragma atstart names read while this file was checked belong to
    // this file.
    for( aP = gAtStartP; aP; aP = aP->nextP )
    {
        if( aP->fileIndex == 0 )
        {
            aP->fileIndex = fileIndex;
        }
    }
    placedInFile(fileIndex);
    uP = treeAlloc(sizeof(Unit));
    uP->itemsP = unitP;
    uP->fileIndex = fileIndex;
    uP->isLibrary = ( packageP != NULL );
    uP->packageP = ( (packageP && packageP[0])?packageP:NULL );
    if( gUnitTailP )
    {
        gUnitTailP->nextP = uP;
    }
    else
    {
        gUnitsP = uP;
    }
    gUnitTailP = uP;
}

// Returns nonzero for a variable of static duration with linkage, one at
// file scope or one declared extern in a block.
int
progIsStatic(Symbol *symP)
{
    return ( (symP->kind == SYM_VAR) && ((symP->scopeLevel == FILE_SCOPE) || (symP->storage == SC_EXTERN)) );
}

// Returns the am1 label of a function, or of a variable with linkage, named
// in the file fileIndex, c_name for external linkage, cs<file>_name for
// internal, so no two files' statics meet and no name meets an am1 keyword.
const char *
progSymLabel(Symbol *symP, int fileIndex)
{
char *labelP;
size_t size;

    size = strlen(symP->nameP) + 32;
    labelP = treeAlloc(size);
    if( symP->linkage == LINK_INTERNAL )
    {
        snprintf(labelP, size, "cs%d_%s", fileIndex, symP->nameP);
    }
    else
    {
        snprintf(labelP, size, "c_%s", symP->nameP);
    }
    return labelP;
}

// Returns the am1 label of the function a call in the file fileIndex
// reaches, the file's inline definition, ci<file>_name, when it has one,
// else progSymLabel's, as C99 6.7.4p7 lets a call use either.
// Notes:
// - The function's address, in any file, is the external definition's, so
//   it is the same everywhere.
static const char *
callLabel(Symbol *symP, int fileIndex)
{
char *labelP;
size_t size;

    if( !symP->inlineDef )
    {
        return progSymLabel(symP, fileIndex);
    }
    size = strlen(symP->nameP) + 32;
    labelP = treeAlloc(size);
    snprintf(labelP, size, "ci%d_%s", fileIndex, symP->nameP);
    return labelP;
}

static FuncInfo *findFunc(const char *labelP);

// Returns the function with this label, or NULL, for pfsplit.c, which names
// the library's __pf_ entries.
FuncInfo *
progFuncByLabel(const char *labelP)
{
    return findFunc(labelP);
}

// Visits the items of each of the program's files, not the library's.
void
progEachOwnUnit(void (*visitP)(Node *itemsP))
{
Unit *uP;

    for( uP = gUnitsP; uP; uP = uP->nextP )
    {
        if( !uP->isLibrary )
        {
            visitP(uP->itemsP);
        }
    }
}

// Visits the items of each of the packages' files, once they are compiled.
void
progEachPackageUnit(void (*visitP)(Node *itemsP))
{
Unit *uP;

    for( uP = gUnitsP; uP; uP = uP->nextP )
    {
        if( uP->isLibrary && uP->packageP )
        {
            visitP(uP->itemsP);
        }
    }
}

// Returns nonzero when printf.c's function format, in the library file
// fileIndex, is reached.
static int
formatReached(int fileIndex)
{
FuncInfo *fnP;

    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( (fnP->fileIndex == fileIndex) && (strcmp(fnP->nameP, "format") == 0) && fnP->reachable )
        {
            return 1;
        }
    }
    return 0;
}

// Returns the FNV-1a hash of a text, for the hashed lookups below.
unsigned
progTextHash(const char *textP)
{
unsigned h;

    h = 2166136261u;
    while( *textP )
    {
        h = (h ^ (unsigned char)*textP++) * 16777619u;
    }
    return h;
}

// progFuncInC's open-addressed index from each label to the first function
// in the program's list with it that is not a run-time function in am1,
// made again at the first lookup after newFunc adds a function.
static FuncInfo **gInCPP = NULL;
static unsigned gInCCap = 0;
static int gInCReady = 0;

// Returns the first function in the program's list whose entry label is
// labelP and that is not a run-time function in am1, or NULL.
FuncInfo *
progFuncInC(const char *labelP)
{
FuncInfo *fnP;
FuncInfo *otherP;
unsigned count;
unsigned mask;
unsigned i;

    if( !gInCReady )
    {
        gInCReady = 1;
        count = 0;
        for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
        {
            count++;
        }
        free(gInCPP);
        for( gInCCap = 16; gInCCap < (count * 2); gInCCap *= 2 )
        {
        }
        gInCPP = calloc(gInCCap, sizeof(FuncInfo *));
        if( !gInCPP )
        {
            diagFatal("out of memory");
        }
        mask = gInCCap - 1;
        for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
        {
            if( !fnP->labelP || fnP->runtimeFileP )
            {
                continue;
            }
            // The first with a label is kept, as a walk of the list finds it.
            for( i = (progTextHash(fnP->labelP) & mask); (otherP = gInCPP[i]); i = ((i + 1) & mask) )
            {
                if( strcmp(otherP->labelP, fnP->labelP) == 0 )
                {
                    break;
                }
            }
            if( !otherP )
            {
                gInCPP[i] = fnP;
            }
        }
    }
    mask = gInCCap - 1;
    for( i = (progTextHash(labelP) & mask); (fnP = gInCPP[i]); i = ((i + 1) & mask) )
    {
        if( strcmp(fnP->labelP, labelP) == 0 )
        {
            return fnP;
        }
    }
    return NULL;
}

// The first record of each label in the program's function list, and in
// its data list, open addressed, for findFunc and findData.
// The lists only grow at their ends, so the first kept is the one a walk
// finds.
typedef struct LabelMap
{
    const char **keysPP;
    void **itemsPP;
    unsigned cap;               // a power of two, or 0 with none
    unsigned count;
} LabelMap;

static LabelMap gFuncLabels;
static LabelMap gDataLabels;

// Returns the slot labelP holds in a map with room, or the empty one it
// would take.
static unsigned
labelSlot(const LabelMap *mP, const char *labelP)
{
unsigned mask;
unsigned i;

    mask = mP->cap - 1;
    for( i = (progTextHash(labelP) & mask); mP->keysPP[i]; i = ((i + 1) & mask) )
    {
        if( strcmp(mP->keysPP[i], labelP) == 0 )
        {
            break;
        }
    }
    return i;
}

// Returns the first record added with labelP, or NULL.
static void *
labelGet(const LabelMap *mP, const char *labelP)
{
unsigned i;

    if( mP->cap == 0 )
    {
        return NULL;
    }
    i = labelSlot(mP, labelP);
    return ( mP->keysPP[i]?mP->itemsPP[i]:NULL );
}

// Adds a record under labelP unless one is there already.
// The map grows at half full.
static void
labelAdd(LabelMap *mP, const char *labelP, void *itemP)
{
const char **oldKeysPP;
void **oldItemsPP;
unsigned oldCap;
unsigned i;
unsigned k;

    if( !labelP )
    {
        return;
    }
    if( ((mP->count + 1) * 2) > mP->cap )
    {
        oldKeysPP = mP->keysPP;
        oldItemsPP = mP->itemsPP;
        oldCap = mP->cap;
        mP->cap = ( (mP->cap > 0)?(mP->cap * 2):256 );
        mP->keysPP = calloc(mP->cap, sizeof(const char *));
        mP->itemsPP = calloc(mP->cap, sizeof(void *));
        if( !mP->keysPP || !mP->itemsPP )
        {
            diagFatal("out of memory");
        }
        for( k = 0; k < oldCap; k++ )
        {
            if( oldKeysPP[k] )
            {
                i = labelSlot(mP, oldKeysPP[k]);
                mP->keysPP[i] = oldKeysPP[k];
                mP->itemsPP[i] = oldItemsPP[k];
            }
        }
        free(oldKeysPP);
        free(oldItemsPP);
    }
    i = labelSlot(mP, labelP);
    if( !mP->keysPP[i] )
    {
        mP->keysPP[i] = labelP;
        mP->itemsPP[i] = itemP;
        mP->count++;
    }
}

// Returns a new function record, appended to the program's.
static FuncInfo *
newFunc(const char *nameP, const char *labelP)
{
FuncInfo *fnP;

    gInCReady = 0;
    fnP = treeAlloc(sizeof(FuncInfo));
    fnP->nameP = nameP;
    fnP->labelP = labelP;
    labelAdd(&gFuncLabels, labelP, fnP);
    if( gFuncTailP )
    {
        gFuncTailP->nextP = fnP;
    }
    else
    {
        gProgram.funcsP = fnP;
    }
    gFuncTailP = fnP;
    return fnP;
}

// Returns a new data record, appended to the program's.
static DataInfo *
newData(const char *nameP, const char *labelP)
{
DataInfo *dP;

    dP = treeAlloc(sizeof(DataInfo));
    dP->nameP = nameP;
    dP->labelP = labelP;
    labelAdd(&gDataLabels, labelP, dP);
    if( gDataTailP )
    {
        gDataTailP->nextP = dP;
    }
    else
    {
        gProgram.dataP = dP;
    }
    gDataTailP = dP;
    return dP;
}

// Returns the first function in the program's list with this label, or
// NULL.
static FuncInfo *
findFunc(const char *labelP)
{
    return labelGet(&gFuncLabels, labelP);
}

// Returns the data word with this label, or NULL.
static DataInfo *
findData(const char *labelP)
{
    return labelGet(&gDataLabels, labelP);
}

// Notes what linking the run-time file fileP, with its section section,
// brings in.
static void
needRuntime(const char *fileP, int section)
{
    if( (strcmp(fileP, "float.am1") == 0) || (strcmp(fileP, "fconv.am1") == 0) )
    {
        // The package itself, with the section, since the conversions'
        // callers compute in doubles.
        gProgram.needFloat |= (FL_BASE | section);
        return;
    }
    if( strcmp(fileP, "heap") == 0 )
    {
        // The table of the heap's runs, which c1 writes.
        gProgram.needHeap = 1;
        return;
    }
    if( strcmp(fileP, "console.am1") == 0 )
    {
        gProgram.needConsole = 1;
    }
    else if( strcmp(fileP, "dcs.am1") == 0 )
    {
        // dcs.am1 is the console's DCS2 half and needs the rest of it.
        gProgram.needConsole = 1;
        gProgram.needDcs = 1;
    }
    else if( strcmp(fileP, "crt0.am1") == 0 )
    {
        gProgram.needExit = 1;
    }
    else if( strcmp(fileP, "fault.am1") == 0 )
    {
        // C names three entries of fault.am1.
        // They are -heapcheck's __c1_heapfault, code 7, and raise's
        // __c1_sigdie, codes 6 and 8, whose sections are no driver's, and
        // abort, code 6.
        gProgram.needFault = 1;
        if( section & RT_HEAPFAULT )
        {
            gProgram.needHeapFault = 1;
            return;
        }
        if( section & RT_SIGDIE )
        {
            gProgram.needSigDie = 1;
            return;
        }
        gProgram.needAbort = 1;
    }
    else if( strcmp(fileP, "signal.am1") == 0 )
    {
        gProgram.needSigRaise = 1;
        if( section & RT_ALARM )
        {
            gProgram.needAlarm = 1;
        }
        return;
    }
    else if( strcmp(fileP, "setjmp.am1") == 0 )
    {
        gProgram.needSetjmp = 1;
        return;
    }
    if( section & RT_TTYIO )
    {
        // The typewriter's entries borrow the console's.
        gProgram.needConsole = 1;
    }
    if( section & RT_DCS0IO )
    {
        // Line 0 from C shares the channels' reset and their reading.
        section |= RT_DCSIO;
    }
    if( section & RT_T33TAB )
    {
        // t33_putc and t33_puts end through the Type 33's pen read and
        // share its return word.
        section |= RT_T33;
    }
    gProgram.needDevio |= section;
}

// Returns nonzero when the file fileIndex is one of the library's or a
// package's.
static int
isLibraryFile(int fileIndex)
{
Unit *uP;

    for( uP = gUnitsP; uP; uP = uP->nextP )
    {
        if( uP->fileIndex == fileIndex )
        {
            return uP->isLibrary;
        }
    }
    return 0;
}

// Returns nonzero when the file fileIndex is one of the library's or a
// package's, for -map's run-time section in rtmap.c.
int
progIsLibraryFile(int fileIndex)
{
    return isLibraryFile(fileIndex);
}

// Returns the name of the package whose file fileIndex is, or NULL when it
// is the program's or the library's.
const char *
progPackageOf(int fileIndex)
{
Unit *uP;

    for( uP = gUnitsP; uP; uP = uP->nextP )
    {
        if( uP->fileIndex == fileIndex )
        {
            return uP->packageP;
        }
    }
    return NULL;
}

// Returns nonzero when the file fileIndex is the C library's, not a
// package's.
static int
isCLibraryFile(int fileIndex)
{
    return ( isLibraryFile(fileIndex) && !progPackageOf(fileIndex) );
}

// Returns nonzero when nameP is one of namesPP.
static int
nameIn(const char *nameP, const char *const *namesPP)
{
int i;

    for( i = 0; namesPP[i]; i++ )
    {
        if( strcmp(namesPP[i], nameP) == 0 )
        {
            return 1;
        }
    }
    return 0;
}

// Returns nonzero when a subtree names an external function among namesPP.
static int
treeNames(Node *nP, const char *const *namesPP)
{
    for( ; nP; nP = nP->nextP )
    {
        if( (nP->kind == N_IDENT) && nP->symP && (nP->symP->kind == SYM_FUNC)
            && (nP->symP->linkage != LINK_INTERNAL) && nameIn(nP->symP->nameP, namesPP) )
        {
            return 1;
        }
        if( treeNames(nP->aP, namesPP) || treeNames(nP->bP, namesPP) || treeNames(nP->cP, namesPP)
            || treeNames(nP->dP, namesPP) )
        {
            return 1;
        }
    }
    return 0;
}

// Returns nonzero when the program's files and its packages', those added
// so far, call or take the address of an external function among namesPP.
// Declarations alone do not count.
int
progNamesAny(const char *const *namesPP)
{
Unit *uP;

    for( uP = gUnitsP; uP; uP = uP->nextP )
    {
        if( (!uP->isLibrary || uP->packageP) && treeNames(uP->itemsP, namesPP) )
        {
            return 1;
        }
    }
    return 0;
}

// Returns nonzero when the program's own files, not its packages', name an
// external function among namesPP, as progNamesAny counts a name.
// The console's settings beyond what the curses set are compiled only then.
int
progOwnNamesAny(const char *const *namesPP)
{
Unit *uP;

    for( uP = gUnitsP; uP; uP = uP->nextP )
    {
        if( !uP->isLibrary && treeNames(uP->itemsP, namesPP) )
        {
            return 1;
        }
    }
    return 0;
}

// Returns nonzero for long and unsigned long.
static int
isLongType(Type *typeP)
{
    typeP = typeUnqualified(typeP);
    return ( (typeP->kind == TY_LONG) || (typeP->kind == TY_ULONG) );
}

// Returns nonzero for float, double and long double.
static int
isFloatingType(Type *typeP)
{
    return typeIsFloating(typeUnqualified(typeP));
}

// Returns nonzero when a subtree holds a value of a type isKind accepts, or
// declares a variable of one.
// Notes:
// - A typedef or a function's declaration does not count, so a header's
//   off_t or ftell costs a program nothing.
static int
treeHasType(Node *nP, int (*isKind)(Type *typeP))
{
Type *typeP;

    for( ; nP; nP = nP->nextP )
    {
        typeP = NULL;
        if( nP->kind == N_DECL )
        {
            if( nP->symP && (nP->symP->kind == SYM_VAR) )
            {
                typeP = nP->symP->typeP;
            }
        }
        else if( (nP->kind != N_FUNCDEF) && (nP->kind != N_TAGDEF) )
        {
            typeP = nP->typeP;
        }
        if( typeP && isKind(typeP) )
        {
            return 1;
        }
        if( treeHasType(nP->aP, isKind) || treeHasType(nP->bP, isKind) || treeHasType(nP->cP, isKind)
            || treeHasType(nP->dP, isKind) )
        {
            return 1;
        }
    }
    return 0;
}

// Returns nonzero when the program's files, or its packages', have a value
// or variable of a type isKind accepts.
static int
progUsesType(int (*isKind)(Type *typeP))
{
Unit *uP;

    for( uP = gUnitsP; uP; uP = uP->nextP )
    {
        if( (!uP->isLibrary || uP->packageP) && treeHasType(uP->itemsP, isKind) )
        {
            return 1;
        }
    }
    return 0;
}

// Returns nonzero when the program's files use a long.
// The library's long conversions, printf's %ld and the rest, are compiled
// under __C1_LONG only then, so a program without one does not carry them.
int
progUsesLong(void)
{
    return progUsesType(isLongType);
}

// Returns nonzero when the program's files use a floating type.
// The library's floating conversions, printf's %e %f %g, are compiled under
// __C1_FLOAT only then, as the long ones are.
int
progUsesFloat(void)
{
    return progUsesType(isFloatingType);
}

// Returns the number of parameters a function definition declares.
static int
countParams(Node *defP)
{
Param *pP;
int count;

    count = 0;
    for( pP = defP->typeP->paramsP; pP; pP = pP->nextP )
    {
        count++;
    }
    return count;
}

// Enters one file's definitions, functions with bodies and variables
// defined at file scope, with or without an initializer.
// A library file's definition of a name the program defines is passed over.
static void
enterUnit(Unit *uP)
{
Node *nP;
Symbol *symP;
const char *labelP;
FuncInfo *fnP;
DataInfo *dP;

    for( nP = uP->itemsP; nP; nP = nP->nextP )
    {
        if( nP->kind == N_FUNCDEF )
        {
            symP = nP->symP;
            labelP = callLabel(symP, uP->fileIndex);
            fnP = findFunc(labelP);
            // Two packages defining one name are an error, as two of the
            // program's files would be.
            if( fnP && uP->packageP && progPackageOf(fnP->fileIndex) )
            {
                diagError(nP->loc, "multiple definition of '%s', in packages %s and %s", symP->nameP,
                          progPackageOf(fnP->fileIndex), uP->packageP);
                continue;
            }
            if( fnP && uP->isLibrary )
            {
                continue;
            }
            if( fnP )
            {
                diagError(nP->loc, "multiple definition of '%s'", symP->nameP);
                continue;
            }
            fnP = newFunc(symP->nameP, labelP);
            gProgram.funcCount++;
            fnP->number = gProgram.funcCount;
            fnP->defP = nP;
            fnP->fileIndex = uP->fileIndex;
            fnP->paramCount = countParams(nP);
            fnP->typeP = nP->typeP;
        }
        else if( (nP->kind == N_DECL) && (nP->symP->kind == SYM_VAR) )
        {
            symP = nP->symP;
            if( (symP->storage == SC_EXTERN) && !nP->aP )
            {
                continue;
            }
            labelP = progSymLabel(symP, uP->fileIndex);
            dP = findData(labelP);
            if( dP && uP->packageP && nP->aP && dP->initP && progPackageOf(dP->fileIndex) )
            {
                diagError(nP->loc, "multiple definition of '%s', in packages %s and %s", symP->nameP,
                          progPackageOf(dP->fileIndex), uP->packageP);
                continue;
            }
            // A record this file made itself is not the program's.
            // A header's extern declaration is entered as a definition once
            // the file defines the name, and symP->storage is then the
            // definition's.
            // It must not cost that definition its initializer, as with
            // stdout, stderr and ESCDELAY.
            if( dP && uP->isLibrary && (dP->fileIndex != uP->fileIndex) )
            {
                continue;
            }
            if( !dP )
            {
                dP = newData(symP->nameP, labelP);
                dP->symP = symP;
                dP->fileIndex = uP->fileIndex;
            }
            if( nP->aP )
            {
                if( dP->initP )
                {
                    // nP->loc is the symbol's first declaration in this
                    // file, and defLoc is the initialized one.
                    diagError(symP->defLoc.fileP?symP->defLoc:nP->loc, "multiple definition of '%s'", symP->nameP);
                    continue;
                }
                dP->initP = nP->aP;
                dP->symP = symP;
                dP->fileIndex = uP->fileIndex;
            }
        }
    }
}

// Returns the identifier of the function a call's function expression names
// directly, or NULL when the call goes through a pointer's value.
// f, &f, *f and (*&f) all name f.
static Node *
directIdent(Node *fP)
{
    for( ;; )
    {
        if( (fP->kind == N_CONV) && (fP->op == CV_FUNC2PTR) )
        {
            if( fP->aP->kind == N_IDENT )
            {
                return fP->aP;
            }
            if( fP->aP->kind != N_DEREF )
            {
                return NULL;
            }
            fP = fP->aP->aP;
        }
        else if( (fP->kind == N_ADDR) && (fP->aP->kind == N_IDENT) && (fP->aP->symP->kind == SYM_FUNC) )
        {
            return fP->aP;
        }
        else
        {
            return NULL;
        }
    }
}

// Returns nonzero when the call is the built-in __va_start(), which
// <stdarg.h>'s va_start uses, which yields the calling function's hidden
// parameter, the address of its variable arguments, and calls nothing.
int
progIsVaStart(Node *callP)
{
Node *iP;

    iP = directIdent(callP->aP);
    if( !iP )
    {
        return 0;
    }
    return ( (iP->symP->linkage != LINK_INTERNAL) && (strcmp(iP->symP->nameP, "__va_start") == 0) );
}

// Returns nonzero when the call is the built-in __c1_caller(), which
// Lib/malloc.c uses under -heapcheck.
// It yields the calling function's return word and calls nothing.
// Notes:
// - inline.c never inlines a function that uses it, so the word is that
//   function's return word, the return address of the call that entered it.
int
progIsCaller(Node *callP)
{
Node *iP;

    iP = directIdent(callP->aP);
    if( !iP )
    {
        return 0;
    }
    return ( (iP->symP->linkage != LINK_INTERNAL) && (strcmp(iP->symP->nameP, "__c1_caller") == 0) );
}

// Returns nonzero when the call is <setjmp.h>'s __setjmp(env), setjmp's
// macro, which calls setjmp.am1's routine, which returns a second time from
// each longjmp to its env.
int
progIsSetjmp(Node *callP)
{
Node *iP;

    iP = directIdent(callP->aP);
    if( !iP )
    {
        return 0;
    }
    return ( (iP->symP->linkage != LINK_INTERNAL) && (strcmp(iP->symP->nameP, "__setjmp") == 0) );
}

// Returns nonzero when the call is one of the built-ins written as a call
// that calls nothing, __va_start() and __c1_caller().
int
progIsBuiltinCall(Node *callP)
{
    return ( progIsVaStart(callP) || progIsCaller(callP) );
}

// Returns nonzero when the call goes through a function pointer's value.
int
progIsPtrCall(Node *callP)
{
    return ( directIdent(callP->aP) == NULL );
}

// Returns the function type a call calls.
Type *
progCallType(Node *callP)
{
    return typeUnqualified(callP->aP->typeP)->baseP;
}

// Returns nonzero when a call through a pointer of function type callTypeP
// can reach fnP, whose address is taken and whose type is compatible.
int
progPtrTarget(FuncInfo *fnP, Type *callTypeP)
{
    return ( fnP->addrTaken && fnP->reachable && fnP->typeP && typeCompatible(typeUnqualified(callTypeP), typeUnqualified(fnP->typeP)) );
}

// Returns the words of __args a call of the function type with count
// arguments fills, a struct result's address first, then each parameter,
// or each argument without a prototype, then a variable-argument block's.
int
progArgSlots(Type *fnTypeP, int count)
{
int slots;

    slots = typeIsStructOrUnion(fnTypeP->baseP)?1:0;
    slots += fnTypeP->isPrototype?fnTypeP->paramCount:count;
    if( fnTypeP->isPrototype && fnTypeP->isVariadic )
    {
        slots++;
    }
    return slots;
}

// Returns the label of the entry a call through a pointer enters fnP by,
// F<n>i for a function in C, __<name>_i for a run-time one in am1, which
// genWritePtrEntries writes.
const char *
progEntryLabel(FuncInfo *fnP)
{
char *labelP;
size_t size;

    size = strlen(fnP->nameP) + 32;
    labelP = treeAlloc(size);
    if( fnP->runtimeFileP )
    {
        snprintf(labelP, size, "__%s_i", fnP->nameP);
    }
    else
    {
        snprintf(labelP, size, "F%di", fnP->number);
    }
    return labelP;
}

// Returns nonzero when a call to calleeP passes variable arguments, because
// the callee's definition, or for a run-time function the type the call
// sees, ends in "...".
// Notes:
// - A function defined without "..." gets no hidden parameter, so a
//   declaration elsewhere that adds "..." cannot give it one.
int
progIsVariadicCall(FuncInfo *calleeP, Node *callP)
{
    if( calleeP->defP )
    {
        return calleeP->defP->typeP->isVariadic;
    }
    return callP->aP->typeP->baseP->isVariadic;
}

// Returns the program's definition or run-time function a function name of
// file fileIndex denotes, recorded when first named, or NULL for an
// undefined one, reported at loc when report is set.
// Notes:
// - isCall says the name is a call's, which can reach the file's inline
//   definition.
static FuncInfo *
funcOf(Symbol *symP, int fileIndex, SrcLoc loc, int report, int isCall)
{
const char *labelP;
FuncInfo *fnP;
int i;

    labelP = isCall?callLabel(symP, fileIndex):progSymLabel(symP, fileIndex);
    fnP = findFunc(labelP);
    if( fnP )
    {
        return fnP;
    }
    if( symP->linkage != LINK_INTERNAL )
    {
        for( i = 0; gRuntimeFuncs[i].nameP; i++ )
        {
            if( strcmp(gRuntimeFuncs[i].nameP, symP->nameP) == 0 )
            {
                fnP = newFunc(symP->nameP, labelP);
                fnP->paramCount = gRuntimeFuncs[i].paramCount;
                fnP->runtimeFileP = gRuntimeFuncs[i].fileP;
                fnP->typeP = symP->typeP;
                needRuntime(fnP->runtimeFileP, gRuntimeFuncs[i].section);
                return fnP;
            }
        }
    }
    if( report )
    {
        diagError(loc, "undefined reference to '%s'", symP->nameP);
    }
    return NULL;
}

// Returns the program's definition or run-time function a call names
// directly, or NULL for a call through a pointer, an undefined function,
// which is reported, or a built-in call, __va_start() or __c1_caller().
FuncInfo *
progCallee(Node *callP, int fileIndex)
{
Node *iP;

    iP = directIdent(callP->aP);
    if( !iP || progIsBuiltinCall(callP) )
    {
        return NULL;
    }
    return funcOf(iP->symP, fileIndex, callP->loc, 1, 1);
}

// Returns the label of the pointer entry of the function a name of file
// fileIndex denotes, for an address constant, or NULL when it is undefined.
const char *
progEntryOf(Symbol *symP, int fileIndex)
{
FuncInfo *fnP;
SrcLoc noLoc;

    noLoc.fileP = NULL;
    noLoc.line = 0;
    fnP = funcOf(symP, fileIndex, noLoc, 0, 0);
    return fnP?progEntryLabel(fnP):NULL;
}

// Returns the data word a variable with linkage names, a run-time one
// included, or NULL for an undefined one, reported once.
static DataInfo *
dataOf(Symbol *symP, int fileIndex, SrcLoc loc)
{
const char *labelP;
DataInfo *dP;
int i;

    labelP = progSymLabel(symP, fileIndex);
    dP = findData(labelP);
    if( dP )
    {
        return dP;
    }
    dP = newData(symP->nameP, labelP);
    dP->symP = symP;
    dP->fileIndex = fileIndex;
    if( symP->linkage != LINK_INTERNAL )
    {
        for( i = 0; gRuntimeData[i].nameP; i++ )
        {
            if( strcmp(gRuntimeData[i].nameP, symP->nameP) == 0 )
            {
                dP->runtimeFileP = gRuntimeData[i].fileP;
                needRuntime(dP->runtimeFileP, 0);
                return dP;
            }
        }
    }
    diagError(loc, "undefined reference to '%s'", symP->nameP);
    // Marked as defined by the run-time so the error is not repeated and
    // nothing tries to emit it.
    dP->runtimeFileP = "";
    return NULL;
}

// Returns the data object a variable with linkage names, or NULL, with
// nothing reported, when there is none.
DataInfo *
progDataOf(Symbol *symP, int fileIndex)
{
    return findData(progSymLabel(symP, fileIndex));
}

static void reach(FuncInfo *fnP);
static void reachData(DataInfo *dP, int fileIndex, SrcLoc loc);

// The break level.

// Returns the path through the first count functions of pathPP, then
// lastP's name when it is not NULL, as "tick -> report -> printf".
static const char *
pathText(FuncInfo *const *pathPP, int count, const char *lastP)
{
char *textP;
size_t size;
int i;

    size = 16 + (lastP?strlen(lastP):0);
    for( i = 0; i < count; i++ )
    {
        size += strlen(pathPP[i]->nameP) + 4;
    }
    textP = treeAlloc(size);
    for( i = 0; i < count; i++ )
    {
        if( i > 0 )
        {
            strcat(textP, " -> ");
        }
        strcat(textP, pathPP[i]->nameP);
    }
    if( lastP )
    {
        if( count > 0 )
        {
            strcat(textP, " -> ");
        }
        strcat(textP, lastP);
    }
    return textP;
}

// Returns the path from the break handler through its first count
// functions, then lastP's name when it is not NULL.
static const char *
breakPath(int count, const char *lastP)
{
    return pathText(gBreakPathPP, count, lastP);
}

// Reports a refusal of the break level at loc in the function being walked.
// fmtP is "... '%s' ...: %s", given whatP and the path from the handler,
// with lastP's name after it when not NULL.
static void
breakRefuse(SrcLoc loc, const char *fmtP, const char *whatP, const char *lastP)
{
const char *calledP;
int k;

    // Inside the library it is reported once, at the program's call into the
    // library, naming the library function called and the path to it.
    // A split printf's entry is named as the function the program called,
    // as pfsplit.c records it.
    for( k = 0; k < gBreakDepth; k++ )
    {
        if( gBreakPathPP[k]->defP && isLibraryFile(gBreakPathPP[k]->fileIndex) )
        {
            break;
        }
    }
    if( k < gBreakDepth )
    {
        if( gBreakPathPP[k] == gBreakRefusedP )
        {
            return;
        }
        gBreakRefusedP = gBreakPathPP[k];
        calledP = NULL;
        if( !strncmp(gBreakPathPP[k]->nameP, "__pf_", 5) )
        {
            calledP = pfSplitCallName(gBreakCallLocs[k]);
        }
        if( calledP )
        {
            diagError(gBreakCallLocs[k], fmtP, calledP, breakPath(k, calledP));
        }
        else
        {
            diagError(gBreakCallLocs[k], fmtP, gBreakPathPP[k]->nameP, breakPath((k + 1), NULL));
        }
        return;
    }
    diagError(loc, fmtP, whatP, breakPath(gBreakDepth, lastP));
}

// Returns the last part of a path.
static const char *
baseName(const char *pathP)
{
const char *slashP;

    slashP = strrchr(pathP, '/');
    return ( slashP?(slashP + 1):pathP );
}

// Returns nonzero when fnP uses a device's or a stream's state, as a
// run-time function of the console, DCS2 or the drivers, or a library
// function of the streams and descriptors.
static int
usesDevices(FuncInfo *fnP)
{
    if( fnP->runtimeFileP )
    {
        return nameIn(fnP->runtimeFileP, gDeviceFiles);
    }
    return ( fnP->defP && isCLibraryFile(fnP->fileIndex) && fnP->defP->loc.fileP
             && nameIn(baseName(fnP->defP->loc.fileP), gDeviceFiles) );
}

// Returns nonzero when fnP is a library function of the heap's.
static int
usesHeap(FuncInfo *fnP)
{
    return ( !fnP->runtimeFileP && fnP->defP && isCLibraryFile(fnP->fileIndex) && fnP->defP->loc.fileP
             && nameIn(baseName(fnP->defP->loc.fileP), gHeapFiles) );
}

// Returns nonzero when fnP is a library function of <signal.h>'s, or one
// of signal.am1's entries, the alarm's among them, whose words main's waits
// share.
static int
usesSignals(FuncInfo *fnP)
{
    if( fnP->runtimeFileP )
    {
        return ( strcmp(fnP->runtimeFileP, "signal.am1") == 0 );
    }
    return ( !fnP->runtimeFileP && fnP->defP && isCLibraryFile(fnP->fileIndex) && fnP->defP->loc.fileP
             && nameIn(baseName(fnP->defP->loc.fileP), gSignalFiles) );
}

// Returns the function a call from the break level reaches, fnP itself
// when main does not reach it, else its break-level copy, made on first use.
// Notes:
// - A run-time function in am1 is never copied here, since genBreakRename
//   renames the words of a run-time source both levels use.
static FuncInfo *
breakVersion(FuncInfo *fnP)
{
FuncInfo *cP;
char *labelP;
size_t size;

    if( fnP->runtimeFileP || fnP->breakP )
    {
        return ( fnP->breakP?fnP->breakP:fnP );
    }
    // gGenShareBreak, a fault made on purpose to test c1, shares main's
    // version, frame and all.
    if( gGenShareBreak && fnP->reachable )
    {
        return fnP;
    }
    if( !fnP->reachable )
    {
        fnP->atBreak = 1;
        fnP->breakP = fnP;
        fnP->keepResident = 1;
        return fnP;
    }
    // B goes before the label, since no C name's label, c_ or cs<n>_, nor
    // the run-time's __ begins with it.
    size = strlen(fnP->labelP) + 2;
    labelP = treeAlloc(size);
    snprintf(labelP, size, "B%s", fnP->labelP);
    cP = newFunc(fnP->nameP, labelP);
    gProgram.funcCount++;
    cP->number = gProgram.funcCount;
    cP->defP = fnP->defP;
    cP->fileIndex = fnP->fileIndex;
    cP->paramCount = fnP->paramCount;
    cP->typeP = fnP->typeP;
    cP->atBreak = 1;
    cP->keepResident = 1;
    cP->breakP = cP;
    cP->twinP = fnP;
    fnP->twinP = cP;
    fnP->breakP = cP;
    return cP;
}

// Returns the name to report for a call of fnP, made in the file fileIndex,
// that uses the console, or NULL when it is not known to use it.
// Notes:
// - A program's or a package's own function of one of the names is not the
//   library's.
// - The names count only in the program's and the packages' files.
//   In the library only a call of the run-time's console does, since
//   vsnprintf calls __pf_con to clear the counts alone.
static const char *
consoleName(FuncInfo *fnP, int fileIndex)
{
int i;

    if( fnP->runtimeFileP )
    {
        if( (strcmp(fnP->runtimeFileP, "console.am1") == 0) || (strcmp(fnP->runtimeFileP, "dcs.am1") == 0) )
        {
            return fnP->nameP;
        }
        return NULL;
    }
    if( !fnP->defP || !isCLibraryFile(fnP->fileIndex) || isCLibraryFile(fileIndex) )
    {
        return NULL;
    }
    for( i = 0; gConsoleNames[i].nameP; i++ )
    {
        if( strcmp(gConsoleNames[i].nameP, fnP->nameP) == 0 )
        {
            return gConsoleNames[i].shownP;
        }
    }
    if( fnP->defP->loc.fileP && (strcmp(baseName(fnP->defP->loc.fileP), "termios.c") == 0) )
    {
        return fnP->nameP;
    }
    return NULL;
}

// Notes a call or an address of calleeP in the file fileIndex at loc, under
// #pragma console(none), and refuses the first that uses the console.
// Notes:
// - One in a package or the library is reported at the program's own call
//   that led there.
static void
noteConsoleUse(FuncInfo *calleeP, int fileIndex, SrcLoc loc)
{
static const char saysText[] = "#pragma console(none) says the program has none";
const char *usedP;

    if( !devNoConsole() || gConsoleRefused )
    {
        return;
    }
    usedP = consoleName(calleeP, fileIndex);
    if( !isLibraryFile(fileIndex) )
    {
        gOwnLoc = loc;
        gOwnNameP = ( usedP?usedP:calleeP->nameP );
    }
    if( !usedP )
    {
        return;
    }
    gConsoleRefused = 1;
    if( !gOwnNameP )
    {
        diagError(loc, "'%s' uses the console, and %s", usedP, saysText);
    }
    else if( progPackageOf(fileIndex) )
    {
        diagError(gOwnLoc, "'%s' reaches '%s', which uses the console, and %s", gOwnNameP, usedP, saysText);
    }
    else
    {
        diagError(gOwnLoc, "'%s' uses the console, and %s", gOwnNameP, saysText);
    }
}

// Takes the address of a function named other than as a call's function,
// so it gets its pointer entry, and it is reached.
static void
takeAddress(Symbol *symP, int fileIndex, SrcLoc loc)
{
FuncInfo *fnP;

    fnP = funcOf(symP, fileIndex, loc, 1, 0);
    if( fnP && gBreakWalk )
    {
        // Its value would be main's copy's entry, and main can already have
        // been walked without it.
        breakRefuse(loc, "the break handler cannot reach '%s', which takes a function's address: %s",
                    gBreakPathPP[gBreakDepth - 1]->nameP, NULL);
        return;
    }
    if( fnP )
    {
        if( !fnP->addrTaken )
        {
            fnP->addrLoc = loc;
        }
        fnP->addrTaken = 1;
        noteConsoleUse(fnP, fileIndex, loc);
        reach(fnP);
    }
}

// Walks a data initializer of file fileIndex.
// Every variable with linkage it names, an address constant's, is reached,
// and every function it names has its address taken.
static void
walkInit(int fileIndex, Node *nP)
{
    for( ; nP; nP = nP->nextP )
    {
        if( (nP->kind == N_IDENT) && progIsStatic(nP->symP) )
        {
            reachData(dataOf(nP->symP, fileIndex, nP->loc), fileIndex, nP->loc);
        }
        else if( (nP->kind == N_IDENT) && (nP->symP->kind == SYM_FUNC) )
        {
            takeAddress(nP->symP, fileIndex, nP->loc);
        }
        walkInit(fileIndex, nP->aP);
        walkInit(fileIndex, nP->bP);
        walkInit(fileIndex, nP->cP);
        walkInit(fileIndex, nP->dP);
    }
}

// Marks a data object reached, and what its initializer names.
static void
reachData(DataInfo *dP, int fileIndex, SrcLoc loc)
{
    if( dP && gBreakWalk && dP->reachable && !dP->breakOnly && !dP->runtimeFileP && isLibraryFile(dP->fileIndex) )
    {
        // A library function's words, such as printf's count and rand's
        // state, are one set, and a break inside main's use would change
        // them under it.
        char *fmtP;
        size_t size;

        size = strlen(dP->nameP) + 128;
        fmtP = treeAlloc(size);
        snprintf(fmtP, size, "the break handler cannot reach '%%s', which uses the library's '%s', as main does: %%s",
                 dP->nameP);
        breakRefuse(loc, fmtP, gBreakPathPP[gBreakDepth - 1]->nameP, NULL);
        return;
    }
    if( !dP || dP->reachable )
    {
        return;
    }
    dP->reachable = 1;
    dP->breakOnly = gBreakWalk;
    if( dP->initP )
    {
        walkInit(dP->fileIndex?dP->fileIndex:fileIndex, dP->initP);
    }
}

// Adds a call edge from fnP to calleeP, at loc.
static void
addEdge(FuncInfo *fnP, FuncInfo *calleeP, SrcLoc loc)
{
CallEdge *eP;

    eP = treeAlloc(sizeof(CallEdge));
    eP->calleeP = calleeP;
    eP->loc = loc;
    eP->loopP = gLoopP;
    eP->nextP = fnP->callsP;
    fnP->callsP = eP;
}

// Notes the signal number a call of signal names in its first argument,
// argP, as its bit when it is a constant, else as any number.
static void
noteSignalNumber(Node *argP)
{
    while( argP && ((argP->kind == N_CONV) || (argP->kind == N_CAST)) )
    {
        argP = argP->aP;
    }
    if( argP && (argP->kind == N_CONST) && !argP->nameP && (argP->bits < (8 * sizeof(gSigNumbers))) )
    {
        gSigNumbers |= ( 1UL << argP->bits );
    }
    else
    {
        gSigAnyNumber = 1;
    }
}

// Reports the break operation nP when the program's pragmas do not allow it.
static void
checkSbs(Node *nP)
{
static const char *const namesPP[] = { "sbs_on", "sbs_off", "sbs_clear", "sbs_request_on", "sbs_enable", "sbs_disable" };
const char *nameP;
int channel;
int i;

    nameP = namesPP[SBS_KIND(nP->op)];
    channel = SBS_CHANNEL(nP->op);
    if( SBS_KIND(nP->op) == SBS_ON )
    {
        if( gHandlerCount == 0 )
        {
            diagError(nP->loc, "sbs_on() with no break handler: name one with #pragma interrupt");
        }
        return;
    }
    if( (channel >= 0) && !gSbs16 )
    {
        diagError(nP->loc, "%s(%d): a channel is for the sixteen-channel break system: add #pragma sbs16", nameP, channel);
        return;
    }
    // sbs_request() asks on channel 0 under sbs16.
    if( gSbs16 && (channel < 0) && (SBS_KIND(nP->op) == SBS_REQUEST) )
    {
        nameP = "sbs_request";
        channel = 0;
    }
    if( channel < 0 )
    {
        return;
    }
    for( i = 0; i < gHandlerCount; i++ )
    {
        if( gHandlers[i].channel == channel )
        {
            return;
        }
    }
    diagError(nP->loc, "%s(): channel %d has no break handler: name one with #pragma interrupt(f, %d)", nameP, channel, channel);
}

// Walks a subtree of fnP's body, making each direct call an edge that
// reaches its callee and keeping each call through a pointer for ptrEdges.
// Notes:
// - Each variable with linkage it names is reached, and each function it
//   names other than as a call's function has its address taken.
static void
walk(FuncInfo *fnP, Node *nP)
{
FuncInfo *calleeP;
PtrCall *pP;

    for( ; nP; nP = nP->nextP )
    {
        if( !gLoopP && ((nP->kind == N_WHILE) || (nP->kind == N_DO) || (nP->kind == N_FOR)) )
        {
            // A for's first clause runs once, before the loop.
            if( nP->kind == N_FOR )
            {
                walk(fnP, nP->aP);
            }
            gLoopP = nP;
            if( nP->kind != N_FOR )
            {
                walk(fnP, nP->aP);
            }
            walk(fnP, nP->bP);
            walk(fnP, nP->cP);
            walk(fnP, nP->dP);
            gLoopP = NULL;
            continue;
        }
        // A function with a break-level copy is walked twice, and reported
        // once.
        if( (nP->kind == N_SBS) && !(gBreakWalk && fnP->twinP) )
        {
            checkSbs(nP);
        }
        if( (nP->kind == N_SBS) && (SBS_KIND(nP->op) == SBS_DISABLE) )
        {
            gProgram.sbsDisables = 1;
        }
        if( (nP->kind == N_SBS) && gBreakWalk && (SBS_KIND(nP->op) == SBS_OFF) )
        {
            gProgram.breakOff = 1;
        }
        if( (nP->kind == N_SBS) && gBreakWalk && (SBS_KIND(nP->op) == SBS_CLEAR) )
        {
            // cbs also ends the hold on the handler's channel, so another
            // break on it would write over the words this one returns by.
            breakRefuse(nP->loc, "the break handler cannot reach '%s', which calls sbs_clear(): %s",
                        fnP->nameP, NULL);
        }
        if( (nP->kind == N_CALL) && gBreakWalk )
        {
            if( progIsPtrCall(nP) )
            {
                breakRefuse(nP->loc, "the break handler cannot reach '%s', which calls through a function pointer: %s",
                            fnP->nameP, NULL);
                walk(fnP, nP->aP);
            }
            else if( (calleeP = progCallee(nP, fnP->fileIndex)) )
            {
                if( usesDevices(calleeP) )
                {
                    breakRefuse(nP->loc, "the break handler cannot reach '%s', which uses the library's devices: %s",
                                calleeP->nameP, calleeP->nameP);
                }
                else if( usesHeap(calleeP) )
                {
                    breakRefuse(nP->loc, "the break handler cannot reach '%s', which uses the heap: %s",
                                calleeP->nameP, calleeP->nameP);
                }
                else if( usesSignals(calleeP) )
                {
                    breakRefuse(nP->loc, "the break handler cannot reach '%s', which uses signals: %s",
                                calleeP->nameP, calleeP->nameP);
                }
                else if( progIsSetjmp(nP) )
                {
                    // Its jmp_buf would be the break level's, which no
                    // longjmp can reach.
                    breakRefuse(nP->loc, "the break handler cannot reach '%s': %s", "setjmp", "setjmp");
                }
                else
                {
                    calleeP = breakVersion(calleeP);
                    addEdge(fnP, calleeP, nP->loc);
                    gBreakCallLoc = nP->loc;
                    reach(calleeP);
                }
            }
            walk(fnP, nP->bP);
            continue;
        }
        if( nP->kind == N_CALL )
        {
            if( progIsPtrCall(nP) )
            {
                pP = treeAlloc(sizeof(PtrCall));
                pP->typeP = progCallType(nP);
                pP->loc = nP->loc;
                pP->loopP = gLoopP;
                pP->fnExprP = nP->aP;
                pP->nextP = fnP->ptrCallsP;
                fnP->ptrCallsP = pP;
                walk(fnP, nP->aP);
            }
            else if( (calleeP = progCallee(nP, fnP->fileIndex)) )
            {
                if( !devAny() && !isLibraryFile(fnP->fileIndex) )
                {
                    if( nameIn(calleeP->nameP, gOpenNames) )
                    {
                        diagWarning(nP->loc, ( devNoConsole()?"'%s' with no #pragma device and no console: no name can open, so it always fails":"'%s' with no #pragma device: only the console's own names can open" ),
                                    calleeP->nameP);
                    }
                    else if( nameIn(calleeP->nameP, gNoFsNames) )
                    {
                        diagWarning(nP->loc, "'%s' with no #pragma device: no file system, so it always fails",
                                    calleeP->nameP);
                    }
                }
                if( usesSignals(calleeP) && (strcmp(calleeP->nameP, "signal") == 0) )
                {
                    noteSignalNumber(nP->bP);
                }
                addEdge(fnP, calleeP, nP->loc);
                noteConsoleUse(calleeP, fnP->fileIndex, nP->loc);
                reach(calleeP);
            }
            // A function named as the call's function is not taken.
            walk(fnP, nP->bP);
            continue;
        }
        if( (nP->kind == N_IDENT) && progIsStatic(nP->symP) )
        {
            reachData(dataOf(nP->symP, fnP->fileIndex, nP->loc), fnP->fileIndex, nP->loc);
        }
        else if( (nP->kind == N_IDENT) && (nP->symP->kind == SYM_FUNC) )
        {
            takeAddress(nP->symP, fnP->fileIndex, nP->loc);
        }
        walk(fnP, nP->aP);
        walk(fnP, nP->bP);
        walk(fnP, nP->cP);
        walk(fnP, nP->dP);
    }
}

// Marks a function reached, and everything it calls and names.
static void
reach(FuncInfo *fnP)
{
Node *loopP;
SrcLoc ownLoc;
const char *ownNameP;

    if( fnP->reachable )
    {
        return;
    }
    fnP->reachable = 1;
    if( fnP->defP )
    {
        if( gBreakWalk )
        {
            if( gBreakDepth >= MAX_PATH_DEPTH )
            {
                diagFatal("calls nested too deeply");
            }
            gBreakPathPP[gBreakDepth] = fnP;
            gBreakCallLocs[gBreakDepth] = gBreakCallLoc;
            gBreakDepth++;
        }
        // Its loops are not those of the caller being walked, and the
        // program's call that led here is the caller's again after it.
        loopP = gLoopP;
        ownLoc = gOwnLoc;
        ownNameP = gOwnNameP;
        gLoopP = NULL;
        walk(fnP, fnP->defP->aP);
        gLoopP = loopP;
        gOwnLoc = ownLoc;
        gOwnNameP = ownNameP;
        if( gBreakWalk )
        {
            gBreakDepth--;
        }
    }
}

// Refuses each cycle a depth-first walk from the break handler finds,
// naming the path from the handler to the call that closes the cycle.
// There is one stack, and a break can come while main is using it.
static void
checkBreakCycles(FuncInfo *fnP)
{
CallEdge *eP;
char *textP;
size_t size;
int i;

    if( fnP->checked )
    {
        return;
    }
    if( gPathDepth >= MAX_PATH_DEPTH )
    {
        diagFatal("calls nested too deeply");
    }
    fnP->visiting = 1;
    gPathP[gPathDepth] = fnP;
    gPathDepth++;
    // The edges are in reverse order, which does not matter here.
    for( eP = fnP->callsP; eP; eP = eP->nextP )
    {
        if( eP->calleeP->visiting )
        {
            size = 16 + strlen(eP->calleeP->nameP);
            for( i = 0; i < gPathDepth; i++ )
            {
                size += strlen(gPathP[i]->nameP) + 4;
            }
            textP = treeAlloc(size);
            for( i = 0; i < gPathDepth; i++ )
            {
                strcat(textP, gPathP[i]->nameP);
                strcat(textP, " -> ");
            }
            strcat(textP, eP->calleeP->nameP);
            diagError(eP->loc, "the break handler cannot reach '%s', which is recursive: %s", eP->calleeP->nameP, textP);
        }
        else
        {
            checkBreakCycles(eP->calleeP);
        }
    }
    gPathDepth--;
    fnP->visiting = 0;
    fnP->checked = 1;
}

// Finds the strongly connected components of the call graph from fnP by
// Tarjan's search, giving each function its component.
// One in a component of two or more, or calling itself, is recursive.
static void
findComponent(FuncInfo *fnP)
{
CallEdge *eP;
FuncInfo *cP;
FuncInfo *memberP;
int size;
int selfCall;

    gSccVisits++;
    fnP->sccIndex = gSccVisits;
    fnP->sccLow = gSccVisits;
    gSccStackPP[gSccDepth] = fnP;
    gSccDepth++;
    fnP->sccOnStack = 1;
    selfCall = 0;
    for( eP = fnP->callsP; eP; eP = eP->nextP )
    {
        cP = eP->calleeP;
        if( cP == fnP )
        {
            selfCall = 1;
        }
        if( !cP->sccIndex )
        {
            findComponent(cP);
            if( cP->sccLow < fnP->sccLow )
            {
                fnP->sccLow = cP->sccLow;
            }
        }
        else if( cP->sccOnStack && (cP->sccIndex < fnP->sccLow) )
        {
            fnP->sccLow = cP->sccIndex;
        }
    }
    if( fnP->sccLow != fnP->sccIndex )
    {
        return;
    }
    // fnP roots a component, of it and every function above it on the
    // stack.
    gSccCount++;
    size = 0;
    do
    {
        gSccDepth--;
        memberP = gSccStackPP[gSccDepth];
        memberP->sccOnStack = 0;
        memberP->component = gSccCount;
        size++;
    } while( memberP != fnP );
    if( (size > 1) || selfCall )
    {
        for( memberP = gProgram.funcsP; memberP; memberP = memberP->nextP )
        {
            if( memberP->component == gSccCount )
            {
                memberP->recursive = 1;
            }
        }
    }
}

// Finds every reached function's component.
static void
findComponents(void)
{
FuncInfo *fnP;

    gSccStackPP = treeAlloc((gProgram.funcCount + 2) * sizeof(FuncInfo *));
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->reachable && !fnP->sccIndex )
        {
            findComponent(fnP);
        }
    }
}

// Returns nonzero when a call from callerP to calleeP is within a cycle,
// the two in one component that holds one.
// The callee can then be active, so its frame is saved around the call.
int
progSameCycle(FuncInfo *callerP, FuncInfo *calleeP)
{
    return ( callerP->recursive && (callerP->component == calleeP->component) );
}

// The write summaries.

int gProgSummaries = 1;
int gProgSummaryOwnOnly = 0;

// The run-time functions in am1 that write none of the program's words and
// none of their parameter words, each read in its source.
// They are console.am1's putchar, its console_ functions and __c1_tyocode.
// putchar's holds with what it calls, dcs.am1's __dcsput, __dcsrdy and
// __dcsdrop, and devio.am1's __c1_dcsrst.
// Any other run-time function can write any run-time word and any word a
// pointer reaches.
static const char *const gRuntimeOwnOnly[] =
{
    "putchar", "console_punch", "console_tty", "console_which",
    "__c1_tyocode", "__c1_dcsrst", NULL
};

// The functions by their entry labels, for progSummaryOf.
#define SUM_BUCKETS 1024
static FuncInfo *gByLabelPP[SUM_BUCKETS];
static FuncInfo **gByLabelNextPP = NULL;
static int gByLabelReady = 0;

// Returns the bucket of gByLabelPP for an entry label.
static unsigned
labelHash(const char *textP)
{
unsigned h;

    h = 5381u;
    while( *textP )
    {
        h = (h * 33u) ^ (unsigned char)*textP;
        textP++;
    }
    return ( h % SUM_BUCKETS );
}

// Returns the function whose entry label is labelP, or NULL.
static FuncInfo *
funcByLabel(const char *labelP)
{
FuncInfo *fnP;
unsigned h;
int i;

    if( !gByLabelReady )
    {
        gByLabelReady = 1;
        gByLabelNextPP = treeAlloc((size_t)(gProgram.funcCount + 2) * sizeof(FuncInfo *));
        i = 0;
        for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
        {
            fnP->sumIndex = i;
            if( fnP->labelP && (i <= gProgram.funcCount) )
            {
                h = labelHash(fnP->labelP);
                gByLabelNextPP[i] = gByLabelPP[h];
                gByLabelPP[h] = fnP;
            }
            i++;
        }
    }
    for( fnP = gByLabelPP[labelHash(labelP)]; fnP; fnP = gByLabelNextPP[fnP->sumIndex] )
    {
        if( strcmp(fnP->labelP, labelP) == 0 )
        {
            return fnP;
        }
    }
    return NULL;
}

// Empties a summary.
static void
sumClear(WriteSummary *sP)
{
    memset(sP, 0, sizeof(WriteSummary));
}

// Returns nonzero when the summary names baseP itself.
static int
sumHasName(const WriteSummary *sP, const char *baseP)
{
unsigned mask;
unsigned i;

    if( sP->hashCap == 0 )
    {
        return 0;
    }
    mask = (unsigned)sP->hashCap - 1;
    for( i = (progTextHash(baseP) & mask); sP->hashPP[i]; i = ((i + 1) & mask) )
    {
        if( strcmp(sP->hashPP[i], baseP) == 0 )
        {
            return 1;
        }
    }
    return 0;
}

// Puts nameP, not yet there, in the hash set, which has a free entry.
static void
sumHashPut(WriteSummary *sP, const char *nameP)
{
unsigned mask;
unsigned i;

    mask = (unsigned)sP->hashCap - 1;
    for( i = (progTextHash(nameP) & mask); sP->hashPP[i]; i = ((i + 1) & mask) )
    {
    }
    sP->hashPP[i] = nameP;
}

// Adds baseP to the summary's names, unless it is there already.
static void
sumAddName(WriteSummary *sP, const char *baseP)
{
int n;
int i;

    if( sumHasName(sP, baseP) )
    {
        return;
    }
    if( sP->nameCount >= sP->nameCap )
    {
        sP->nameCap = (sP->nameCap * 2) + 8;
        sP->namesPP = realloc(sP->namesPP, (size_t)sP->nameCap * sizeof(const char *));
        if( !sP->namesPP )
        {
            diagFatal("out of memory");
        }
    }
    sP->namesPP[sP->nameCount] = baseP;
    sP->nameCount++;
    // The set is kept at most half full, so a probe ends soon.
    // When it grows, it is filled again from the list, which already holds
    // baseP.
    if( (sP->nameCount * 2) > sP->hashCap )
    {
        free((void *)sP->hashPP);
        sP->hashCap = ( (sP->hashCap == 0)?16:(sP->hashCap * 2) );
        sP->hashPP = calloc((size_t)sP->hashCap, sizeof(const char *));
        if( !sP->hashPP )
        {
            diagFatal("out of memory");
        }
        for( i = 0; i < sP->nameCount; i++ )
        {
            sumHashPut(sP, sP->namesPP[i]);
        }
    }
    else
    {
        sumHashPut(sP, baseP);
    }
    // A frame's claim, read once here rather than at every lookup.
    if( strchr(baseP, '*') && (sscanf(baseP, "F%d*", &n) == 1) )
    {
        if( sP->frameCount >= sP->frameCap )
        {
            sP->frameCap = (sP->frameCap * 2) + 4;
            sP->framesP = realloc(sP->framesP, (size_t)sP->frameCap * sizeof(int));
            if( !sP->framesP )
            {
                diagFatal("out of memory");
            }
        }
        sP->framesP[sP->frameCount++] = n;
    }
}

// Returns nonzero when keptPP, a list of run-time words, holds baseP.
static int
sumKept(const char *const *keptPP, int count, const char *baseP)
{
int i;

    for( i = 0; i < count; i++ )
    {
        if( strcmp(keptPP[i], baseP) == 0 )
        {
            return 1;
        }
    }
    return 0;
}

// Adds what fromP can write to toP.
// When both write run-time words, every run-time word but those both keep
// is written, and when one alone does, every one but those it keeps.
static void
sumUnion(WriteSummary *toP, const WriteSummary *fromP)
{
const char **keptPP;
int count;
int i;

    toP->all |= fromP->all;
    toP->pointer |= fromP->pointer;
    if( fromP->runtimeAll )
    {
        if( !toP->runtimeAll )
        {
            toP->runtimeAll = 1;
            toP->keptPP = fromP->keptPP;
            toP->keptCount = fromP->keptCount;
        }
        else
        {
            keptPP = treeAlloc((size_t)(toP->keptCount + 1) * sizeof(const char *));
            count = 0;
            for( i = 0; i < toP->keptCount; i++ )
            {
                if( sumKept(fromP->keptPP, fromP->keptCount, toP->keptPP[i]) )
                {
                    keptPP[count++] = toP->keptPP[i];
                }
            }
            toP->keptPP = keptPP;
            toP->keptCount = count;
        }
    }
    for( i = 0; i < fromP->nameCount; i++ )
    {
        sumAddName(toP, fromP->namesPP[i]);
    }
}

// Returns nonzero when the word baseP names the frame of function fn,
// F<fn> followed by its part, a lower-case letter such as r, p, a, t or z.
static int
frameOf(const char *baseP, int fn)
{
char text[32];
size_t len;

    snprintf(text, sizeof(text), "F%d", fn);
    len = strlen(text);
    return ( (strncmp(baseP, text, len) == 0) && (baseP[len] >= 'a') && (baseP[len] <= 'z') );
}

// Returns nonzero when the summary can write the word whose base is baseP,
// a run-time word when runtime is set.
// A name "F<n>*", a pop's restore, stands for every word of frame n.
// Notes:
// - The caller applies the claim pointer, to the words a pointer can reach.
int
progSummaryWrites(const WriteSummary *sP, const char *baseP, int runtime)
{
int i;

    if( sP->all )
    {
        return 1;
    }
    if( runtime && sP->runtimeAll && !sumKept(sP->keptPP, sP->keptCount, baseP) )
    {
        return 1;
    }
    if( sumHasName(sP, baseP) )
    {
        return 1;
    }
    for( i = 0; i < sP->frameCount; i++ )
    {
        if( frameOf(baseP, sP->framesP[i]) )
        {
            return 1;
        }
    }
    return 0;
}

// Sets the summary of a run-time function in am1.
// Notes:
// - For one gRuntimeOwnOnly lists, it is the function's words, its
//   parameters kept, and for any other, every run-time word and every word
//   a pointer reaches.
static void
runtimeSummary(FuncInfo *fnP)
{
WriteSummary *sP;
int k;

    sP = &fnP->summary;
    sumClear(sP);
    sP->runtimeAll = 1;
    sP->ready = 1;
    // __c1_fscall's disk layer calls C, __c1_dkfsblock, so its writes are
    // not the run-time's alone.
    if( gProgram.dkfsP && (strcmp(fnP->nameP, "__c1_fscall") == 0) )
    {
        sP->all = 1;
        return;
    }
    for( k = 0; gRuntimeOwnOnly[k]; k++ )
    {
        if( strcmp(gRuntimeOwnOnly[k], fnP->nameP) == 0 )
        {
            break;
        }
    }
    if( !gRuntimeOwnOnly[k] )
    {
        sP->pointer = 1;
        return;
    }
    sP->keptPP = treeAlloc((size_t)(fnP->paramCount + 1) * sizeof(const char *));
    for( k = 1; k <= fnP->paramCount; k++ )
    {
        sP->keptPP[sP->keptCount++] = layoutParam(fnP, k);
    }
}

// Forgets every summary before a generation's passes, so none is used
// before its function's code is final.
// A run-time function's summary is set again.
void
progSummariesReset(void)
{
FuncInfo *fnP;

    memset(gByLabelPP, 0, sizeof(gByLabelPP));
    gByLabelReady = 0;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->runtimeFileP && !fnP->defP )
        {
            runtimeSummary(fnP);
        }
        else
        {
            sumClear(&fnP->summary);
            sumClear(&fnP->ownWrites);
        }
    }
}

// Adds what a call of the am1 run-time routine baseP, one with no C name,
// writes, for the byte loader __ldb its words, for any other every run-time
// word and every word a pointer reaches.
// Notes:
// - The stack's routines are left to the caller to model.
static void
routineWrites(WriteSummary *sP, const char *baseP)
{
    sP->runtimeAll = 1;
    sP->keptCount = 0;
    if( strcmp(baseP, "__ldb") != 0 )
    {
        sP->pointer = 1;
    }
}

// Returns the next instruction after iP that is not a comment or a label,
// or NULL.
static Insn *
nextWord(Insn *iP)
{
    for( iP = iP->nextP; iP; iP = iP->nextP )
    {
        if( !iP->commentP && iP->opP && !iP->deleted )
        {
            return iP;
        }
    }
    return NULL;
}

// Records what fnP's final code itself writes, leaving its calls of C and
// run-time functions, also those through a pointer, to their summaries.
void
progSummaryOwn(FuncInfo *fnP)
{
WriteSummary *sP;
Insn *iP;
Insn *dataP;
const Operand *oP;
const FrameSlot *wP;
const FrameSlot *xP;
char *starP;
int count;
int i;
int j;

    sP = &fnP->ownWrites;
    sumClear(sP);
    if( fnP->ovlP )
    {
        // The overlay manager's words, at every call of it.
        sP->runtimeAll = 1;
    }
    for( iP = fnP->codeP; iP; iP = iP->nextP )
    {
        if( iP->commentP || !iP->opP || iP->deleted || (iP->opP[0] == '\0') )
        {
            continue;
        }
        oP = iP->operandP;
        if( iP->raw || !iP->infoP || (oP && (oP->kind == OPND_OPAQUE)) || (iP->infoP->writes & LOC_ALL) )
        {
            sP->all = 1;
            continue;
        }
        if( (iP->infoP->flags & OPF_CALL) || (iP->flags & INSN_TAIL) )
        {
            if( (iP->infoP->flags & OPF_INDIRECT) || (oP && oP->indirect) )
            {
                continue;
            }
            if( !oP || !oP->baseP )
            {
                // %%ovcall writes the manager's words.
                // Its callee is an edge.
                sP->runtimeAll = 1;
                continue;
            }
            if( oP->kind == OPND_ENTRY )
            {
                if( !funcByLabel(oP->baseP) )
                {
                    sP->all = 1;
                }
                continue;
            }
            if( (strcmp(oP->baseP, "__push") == 0) )
            {
                continue;
            }
            if( (strcmp(oP->baseP, "__pop") == 0) || (strcmp(oP->baseP, "__popx") == 0) )
            {
                // It restores the frame its first data word names.
                // __popx's count comes before that word.
                dataP = nextWord(iP);
                if( dataP && (strcmp(oP->baseP, "__popx") == 0) )
                {
                    dataP = nextWord(dataP);
                }
                if( !dataP || (dataP->opP[0] != '\0') || !dataP->operandP || (dataP->operandP->fn < 0) )
                {
                    sP->all = 1;
                    continue;
                }
                starP = treeAlloc(32);
                snprintf(starP, 32, "F%d*", dataP->operandP->fn);
                sumAddName(sP, starP);
                continue;
            }
            routineWrites(sP, oP->baseP);
            continue;
        }
        if( !(iP->infoP->writes & LOC_MEM) || !oP )
        {
            continue;
        }
        if( !(iP->infoP->flags & OPF_INDIRECT) && oP->indirect )
        {
            sP->pointer = 1;
            continue;
        }
        if( (oP->kind == OPND_FRAME) || (oP->kind == OPND_STATIC) || (oP->kind == OPND_RUNTIME) )
        {
            if( oP->baseP )
            {
                sumAddName(sP, oP->baseP);
            }
            else
            {
                sP->all = 1;
            }
        }
        else if( oP->kind == OPND_ABS )
        {
            sP->pointer = 1;
        }
        else
        {
            sP->all = 1;
        }
    }
    // A word of fnP's frame written stands for every word frames.c gives
    // its slot, so a parameter a dead automatic shares is also written.
    if( fnP->frameSlots > 0 )
    {
        count = sP->nameCount;
        for( i = 0; i < count; i++ )
        {
            if( !frameOf(sP->namesPP[i], fnP->number) )
            {
                continue;
            }
            for( j = 0; j < fnP->slotCount; j++ )
            {
                wP = &fnP->slotsP[j];
                if( strcmp(wP->labelP, sP->namesPP[i]) != 0 )
                {
                    continue;
                }
                for( xP = fnP->slotsP; xP < fnP->slotsP + fnP->slotCount; xP++ )
                {
                    if( (xP->slot < wP->slot + wP->width) && (wP->slot < xP->slot + xP->width) )
                    {
                        sumAddName(sP, xP->labelP);
                    }
                }
            }
        }
    }
}

// Gives the count members of a component in membersPP one summary, what
// each member's code writes and what every call out of the component can
// write.
// Notes:
// - A call within the cycle is never narrowed by it, since progSummaryOf
//   finds it not ready while the members' passes run.
void
progSummaryJoin(FuncInfo **membersPP, int count)
{
WriteSummary sum;
CallEdge *eP;
FuncInfo *calleeP;
int m;
int k;

    sumClear(&sum);
    for( m = 0; m < count; m++ )
    {
        sumUnion(&sum, &membersPP[m]->ownWrites);
    }
    for( m = 0; (m < count) && !gProgSummaryOwnOnly; m++ )
    {
        for( eP = membersPP[m]->callsP; eP; eP = eP->nextP )
        {
            calleeP = eP->calleeP;
            for( k = 0; (k < count) && (membersPP[k] != calleeP); k++ )
            {
            }
            if( k < count )
            {
                continue;
            }
            if( !calleeP->summary.ready )
            {
                // The summary is not made, so the order did not put this
                // callee first.
                diagFatal("internal error: no write summary for '%s', called by '%s'", calleeP->nameP, membersPP[m]->nameP);
            }
            sumUnion(&sum, &calleeP->summary);
        }
    }
    sum.ready = 1;
    for( m = 0; m < count; m++ )
    {
        membersPP[m]->summary = sum;
    }
}

// Returns the summary of the function or run-time function whose entry
// label is labelP, when it is made, or NULL when there is none to narrow a
// call by.
const WriteSummary *
progSummaryOf(const char *labelP)
{
FuncInfo *fnP;

    fnP = funcByLabel(labelP);
    if( !fnP || !fnP->summary.ready )
    {
        return NULL;
    }
    return &fnP->summary;
}

// Compares two names for qsort.
static int
nameOrder(const void *aP, const void *bP)
{
    return strcmp(*(const char *const *)aP, *(const char *const *)bP);
}

// Writes -dump-ir's summary lines, one a function in the list's order,
// saying what a call of it can write.
void
progSummaryDumpWrite(FILE *outP)
{
FuncInfo *fnP;
const WriteSummary *sP;
const char **namesPP;
int i;

    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !fnP->reachable || !fnP->defP || !fnP->summary.ready )
        {
            continue;
        }
        sP = &fnP->summary;
        fprintf(outP, "summary %s:", fnP->labelP);
        if( sP->all )
        {
            fprintf(outP, " all\n");
            continue;
        }
        if( sP->pointer )
        {
            fprintf(outP, " pointer");
        }
        if( sP->runtimeAll )
        {
            fprintf(outP, " run-time");
            if( sP->keptCount > 0 )
            {
                namesPP = treeAlloc((size_t)sP->keptCount * sizeof(const char *));
                memcpy(namesPP, sP->keptPP, (size_t)sP->keptCount * sizeof(const char *));
                qsort(namesPP, (size_t)sP->keptCount, sizeof(const char *), nameOrder);
                fprintf(outP, " but");
                for( i = 0; i < sP->keptCount; i++ )
                {
                    fprintf(outP, " %s", namesPP[i]);
                }
                fprintf(outP, " ;");
            }
        }
        if( sP->nameCount > 0 )
        {
            namesPP = treeAlloc((size_t)sP->nameCount * sizeof(const char *));
            memcpy(namesPP, sP->namesPP, (size_t)sP->nameCount * sizeof(const char *));
            qsort(namesPP, (size_t)sP->nameCount, sizeof(const char *), nameOrder);
            for( i = 0; i < sP->nameCount; i++ )
            {
                fprintf(outP, " %s", namesPP[i]);
            }
        }
        if( !sP->pointer && !sP->runtimeAll && (sP->nameCount == 0) )
        {
            fprintf(outP, " none");
        }
        fprintf(outP, "\n");
    }
}

// The constant parameters and results.
//
// gen.c notes each direct call of a function and what it stores in each
// parameter as it generates the callers, all before any function's passes
// run.
// The passes then run callees first, so a callee is optimized knowing a
// parameter every call stores one constant's bits in.
// Its callers, optimized after it, know which parameter words it never
// reads, so their stores die, and the bits it leaves in AC at every return.
// These are bits, never values, so a -0 stays -0.

int gProgConstParamAny = 0;

// The functions by their frame numbers, for progWordUnread.
static FuncInfo **gByNumberPP = NULL;
static int gByNumberCount = 0;

// Forgets the calls seen, before gen.c generates the functions, which it
// does again for several banks.
void
progCallsReset(void)
{
FuncInfo *fnP;

    gByNumberPP = NULL;
    gByNumberCount = 0;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        fnP->callSites = 0;
        fnP->paramSeenP = NULL;
        fnP->resultKnown = 0;
        fnP->resultBits = 0;
    }
}

// Counts a direct call of calleeP.
void
progNoteCall(FuncInfo *calleeP)
{
    calleeP->callSites++;
}

// Notes that a direct call stores in parameter k, counted from 1, a
// one-word constant's bits, when isConst is set, or anything else.
void
progNoteArg(FuncInfo *calleeP, int k, int isConst, unsigned long bits)
{
ParamSeen *pP;

    if( (k < 1) || (k > calleeP->paramCount) )
    {
        return;
    }
    if( !calleeP->paramSeenP )
    {
        calleeP->paramSeenP = treeAlloc((size_t)(calleeP->paramCount + 1) * sizeof(ParamSeen));
        memset(calleeP->paramSeenP, 0, (size_t)(calleeP->paramCount + 1) * sizeof(ParamSeen));
    }
    pP = &calleeP->paramSeenP[k];
    pP->sites++;
    bits &= 0777777UL;
    if( !isConst )
    {
        pP->varies = 1;
    }
    else if( !pP->constSeen )
    {
        pP->constSeen = 1;
        pP->bits = bits;
    }
    else if( pP->bits != bits )
    {
        pP->varies = 1;
    }
}

// Returns nonzero when the calls of fnP gen.c generated are all the calls
// it has, none through a pointer, the overlay manager, a cycle's push and
// pop, the run-time, as main and a break handler are, or variable arguments.
static int
callsAllSeen(const FuncInfo *fnP)
{
    if( !gProgSummaries || (gGenOpt == OPT_O0) || !fnP->defP || fnP->runtimeFileP )
    {
        return 0;
    }
    if( fnP->addrTaken || fnP->recursive || fnP->ovlP || progIsHandler(fnP) || (strcmp(fnP->nameP, "main") == 0) )
    {
        return 0;
    }
    return ( !fnP->defP->typeP->isVariadic && (fnP->callSites > 0) );
}

// Marks the parameters every call stores one constant in, before fnP's
// passes.
// Notes:
// - Under -fcontrol-const-param-any, a fault made on purpose to test c1,
//   one call's constant is enough.
void
progConstDecide(FuncInfo *fnP)
{
ParamSeen *pP;
int k;

    for( k = 1; fnP->paramSeenP && (k <= fnP->paramCount); k++ )
    {
        pP = &fnP->paramSeenP[k];
        pP->known = 0;
        pP->unread = 0;
        if( !callsAllSeen(fnP) || !pP->constSeen )
        {
            continue;
        }
        if( gProgConstParamAny || (!pP->varies && (pP->sites == fnP->callSites)) )
        {
            pP->known = 1;
        }
    }
}

// Returns nonzero when parameter k of the function labeled labelP is known
// from its entry, its bits then in *bitsP.
int
progParamBits(const char *labelP, int k, unsigned long *bitsP)
{
FuncInfo *fnP;

    fnP = funcByLabel(labelP);
    if( !fnP || !fnP->paramSeenP || (k < 1) || (k > fnP->paramCount) || !fnP->paramSeenP[k].known )
    {
        return 0;
    }
    *bitsP = fnP->paramSeenP[k].bits;
    return 1;
}

// Returns nonzero when an operand's text names the word nameP, the name
// not part of a longer one, as F3p1 is of F3p12.
static int
textNames(const char *textP, const char *nameP)
{
const char *atP;
size_t len;

    len = strlen(nameP);
    for( atP = strstr(textP, nameP); atP; atP = strstr(atP + 1, nameP) )
    {
        if( ((atP == textP) || (!isalnum((unsigned char)atP[-1]) && (atP[-1] != '_')))
            && !isalnum((unsigned char)atP[len]) && (atP[len] != '_') )
        {
            return 1;
        }
    }
    return 0;
}

// Marks the known parameters fnP's code never names, after its passes,
// and the bits AC holds at every return when one constant load comes
// before each, in its block, with no write of AC or skip between.
void
progConstDone(FuncInfo *fnP)
{
ParamSeen *pP;
const Operand *oP;
Insn *iP;
const char *nameP;
int anyText;
int known;
int prevSkips;
int returns;
int same;
unsigned long bits;
unsigned long first;
long count;
int k;

    fnP->resultKnown = 0;
    if( !gProgSummaries || (gGenOpt == OPT_O0) || !fnP->defP || fnP->recursive || fnP->ovlP )
    {
        return;
    }
    // Counted here, the passes having set the function's counts.
    count = 0;
    for( k = 1; fnP->paramSeenP && (k <= fnP->paramCount); k++ )
    {
        count += fnP->paramSeenP[k].known;
    }
    optCountsSet(fnP->labelP, OPT_CONST_PARAM, count);
    // An __asm line or an opaque operand can name any parameter.
    anyText = 0;
    for( iP = fnP->codeP; iP; iP = iP->nextP )
    {
        if( !iP->deleted && (iP->raw || (iP->operandP && (iP->operandP->kind == OPND_OPAQUE))) )
        {
            anyText = 1;
        }
    }
    for( k = 1; fnP->paramSeenP && (k <= fnP->paramCount); k++ )
    {
        pP = &fnP->paramSeenP[k];
        if( !pP->known || anyText )
        {
            continue;
        }
        nameP = layoutParamWord(fnP, k);
        pP->unread = 1;
        for( iP = fnP->codeP; iP && pP->unread; iP = iP->nextP )
        {
            if( !iP->deleted && iP->argP && textNames(iP->argP, nameP) )
            {
                pP->unread = 0;
            }
        }
    }
    // The result.
    // A label joins paths, so it forgets AC.
    known = 0;
    bits = 0;
    first = 0;
    returns = 0;
    same = 1;
    prevSkips = 0;
    for( iP = fnP->codeP; iP && same; iP = iP->nextP )
    {
        if( iP->deleted || iP->commentP )
        {
            continue;
        }
        if( iP->labelP )
        {
            known = 0;
        }
        if( !iP->opP || iP->raw || !iP->infoP )
        {
            known = ( known && !iP->raw );
            prevSkips = 0;
            continue;
        }
        oP = iP->operandP;
        if( (iP->infoP->flags & OPF_JUMP) && oP && ((iP->infoP->flags & OPF_INDIRECT) || oP->indirect) && (oP->kind == OPND_FRAME) && (oP->fn == fnP->number) && (oP->part == 'r') )
        {
            if( !known || prevSkips )
            {
                same = 0;
            }
            else if( (returns++ == 0) )
            {
                first = bits;
            }
            else if( first != bits )
            {
                same = 0;
            }
        }
        else if( iP->flags & INSN_TAIL )
        {
            same = 0;
        }
        else if( iP->infoP->writes & (LOC_AC | LOC_ALL) )
        {
            known = 0;
            if( !prevSkips && (strcmp(iP->infoP->nameP, "cla") == 0) )
            {
                known = 1;
                bits = 0;
            }
            else if( !prevSkips && oP && (strcmp(iP->infoP->nameP, "law") == 0) && (oP->kind == OPND_IMM) )
            {
                known = 1;
                bits = ( oP->bits & 0777777UL );
            }
            else if( !prevSkips && oP && (strcmp(iP->infoP->nameP, "lac") == 0) && (oP->kind == OPND_CONST) && !oP->indirect )
            {
                known = 1;
                bits = ( oP->bits & 0777777UL );
            }
        }
        prevSkips = ( (iP->infoP->flags & OPF_SKIP) != 0 );
    }
    if( same && (returns > 0) )
    {
        fnP->resultKnown = 1;
        fnP->resultBits = first;
    }
}

// Returns nonzero when every return of the function labeled labelP leaves
// one constant's bits in AC, the bits then in *bitsP.
int
progResultBits(const char *labelP, unsigned long *bitsP)
{
FuncInfo *fnP;

    fnP = funcByLabel(labelP);
    if( !fnP || !fnP->resultKnown )
    {
        return 0;
    }
    *bitsP = fnP->resultBits;
    return 1;
}

// Returns nonzero when baseP is a parameter word F<n>p<k> whose function is
// known to hold a constant in it from its entry and never names it.
// No code reads the word, so a caller's store of it is dead.
int
progWordUnread(const char *baseP)
{
FuncInfo *fnP;
const char *cP;
int number;
int k;

    if( !gProgSummaries || (gGenOpt == OPT_O0) || (baseP[0] != 'F') || !isdigit((unsigned char)baseP[1]) )
    {
        return 0;
    }
    number = 0;
    for( cP = baseP + 1; isdigit((unsigned char)*cP); cP++ )
    {
        number = (number * 10) + (*cP - '0');
    }
    if( (*cP != 'p') || !isdigit((unsigned char)cP[1]) )
    {
        return 0;
    }
    k = 0;
    for( cP++; isdigit((unsigned char)*cP); cP++ )
    {
        k = (k * 10) + (*cP - '0');
    }
    // The label can carry the parameter's C name.
    if( !layoutNameTail(cP) )
    {
        return 0;
    }
    if( !gByNumberPP )
    {
        gByNumberCount = gProgram.funcCount + 2;
        gByNumberPP = treeAlloc((size_t)gByNumberCount * sizeof(FuncInfo *));
        memset(gByNumberPP, 0, (size_t)gByNumberCount * sizeof(FuncInfo *));
        for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
        {
            if( fnP->defP && (fnP->number >= 0) && (fnP->number < gByNumberCount) )
            {
                gByNumberPP[fnP->number] = fnP;
            }
        }
    }
    if( (number >= gByNumberCount) || !(fnP = gByNumberPP[number]) )
    {
        return 0;
    }
    return ( fnP->paramSeenP && (k >= 1) && (k <= fnP->paramCount) && fnP->paramSeenP[k].unread );
}

// Returns the frame variable, an automatic or a parameter, an lvalue names
// through its members, or NULL.
static Symbol *
frameVar(Node *nP)
{
    while( nP->kind == N_MEMBER )
    {
        nP = nP->aP;
    }
    if( nP->kind == N_COMPLIT )
    {
        // Its unnamed object, a block of the frame in a function.
        nP = nP->bP;
    }
    if( (nP->kind != N_IDENT) || !nP->symP || (nP->symP->kind != SYM_VAR) || progIsStatic(nP->symP)
        || (nP->symP->storage == SC_STATIC) )
    {
        return NULL;
    }
    return nP->symP;
}

// A fault made on purpose to test c1.
// No variable moves to an activation block, so the active calls of a
// recursive function share the frame word of one whose address is taken.
int gProgSharedActivation = 0;

// The variables of the recursive function being walked that move to its
// activation block, in the order met.
static Symbol **gMovedPP = NULL;
static int gMovedCount = 0;
static int gMovedCap = 0;

// Moves symP, once, to fnP's activation block, its words following those
// already there.
static void
moveToBlock(FuncInfo *fnP, Symbol *symP)
{
    if( symP->blockWord > 0 )
    {
        return;
    }
    if( gMovedCount >= gMovedCap )
    {
        gMovedCap = (gMovedCap * 2) + 8;
        gMovedPP = realloc(gMovedPP, (gMovedCap * sizeof(Symbol *)));
        if( !gMovedPP )
        {
            diagFatal("out of memory");
        }
    }
    gMovedPP[gMovedCount] = symP;
    gMovedCount++;
    symP->blockWord = fnP->blockWords + 1;
    fnP->blockWords += layoutWords(symP->typeP);
}

// Returns nonzero for an array's decay to a pointer.
static int
isDecay(Node *nP)
{
    return ( ((nP->kind == N_CONV) || (nP->kind == N_CAST)) && (nP->op == CV_DECAY) );
}

// Returns the array a subscript in place reads, a[i], or *(a + i) with a
// decaying, either way round, or NULL when nP is not one.
static Node *
subscriptArray(Node *nP)
{
Node *sumP;

    if( (nP->kind != N_DEREF) || !(sumP = nP->aP) )
    {
        return NULL;
    }
    if( isDecay(sumP) )
    {
        return sumP->aP;
    }
    if( ((sumP->kind == N_ADD) || (sumP->kind == N_SUB)) && sumP->aP && sumP->bP )
    {
        if( isDecay(sumP->aP) )
        {
            return sumP->aP->aP;
        }
        if( isDecay(sumP->bP) )
        {
            return sumP->bP->aP;
        }
    }
    return NULL;
}

// Returns the frame variable whose address the operand of a & or a decay
// gives, through members and subscripts in place, as in &a[i], &s.v[2].m or
// a row a[i] decaying, or NULL when it is no frame variable.
static Symbol *
addressedVar(Node *nP)
{
Node *arrayP;

    for( ;; )
    {
        if( nP->kind == N_MEMBER )
        {
            nP = nP->aP;
        }
        else if( (arrayP = subscriptArray(nP)) )
        {
            nP = arrayP;
        }
        else
        {
            return frameVar(nP);
        }
    }
}

// Walks a subtree of recursive fnP for the address of one of its frame
// variables, &x or an array decaying anywhere but in its subscript, a[i],
// a word read in place, and moves the variable to its activation block.
static void
walkAddresses(FuncInfo *fnP, Node *nP)
{
Node *arrayP;
Symbol *symP;

    for( ; nP; nP = nP->nextP )
    {
        if( (arrayP = subscriptArray(nP)) )
        {
            // The array's subtree and the index, not the decay.
            if( isDecay(nP->aP) )
            {
                walkAddresses(fnP, arrayP);
            }
            else
            {
                walkAddresses(fnP, isDecay(nP->aP->aP)?nP->aP->aP->aP:nP->aP->aP);
                walkAddresses(fnP, isDecay(nP->aP->bP)?nP->aP->bP->aP:nP->aP->bP);
            }
            continue;
        }
        if( ((nP->kind == N_ADDR) || isDecay(nP)) && nP->aP && (symP = addressedVar(nP->aP)) )
        {
            moveToBlock(fnP, symP);
        }
        walkAddresses(fnP, nP->aP);
        walkAddresses(fnP, nP->bP);
        walkAddresses(fnP, nP->cP);
        walkAddresses(fnP, nP->dP);
    }
}

// Returns the object of moved variable symP in fnP's activation block, as
// an lvalue of typeP, *(T *)(base + k), the base an int * and so a word
// address.
Node *
progBlockRef(FuncInfo *fnP, Symbol *symP, Type *typeP, SrcLoc loc)
{
Node *baseP;
Node *sumP;
Node *convP;
Node *oneP;
Node *nP;
Type *pointerP;
Type *plainP;

    baseP = treeNew(N_IDENT, loc);
    baseP->symP = fnP->blockBaseP;
    baseP->typeP = fnP->blockBaseP->typeP;
    baseP->isLvalue = 1;
    sumP = baseP;
    if( symP->blockWord > 1 )
    {
        sumP = treeNew(N_ADD, loc);
        sumP->aP = baseP;
        sumP->bP = treeConst(loc, typeBasic(TY_INT), (TaBits)(symP->blockWord - 1));
        sumP->typeP = baseP->typeP;
    }
    pointerP = typePointer(typeP);
    convP = treeNew(N_CONV, loc);
    convP->op = ( typeIsByteAddressed(pointerP)?CV_WORD2BYTE:CV_PTR );
    convP->typeP = pointerP;
    convP->aP = sumP;
    // A T reached by byte address has the word's byte address, and a lone
    // char or _Bool, which holds its value in its word's low half, the one
    // after it.
    plainP = typeUnqualified(typeP);
    if( (plainP->kind != TY_ARRAY) && typeIsByte(plainP) )
    {
        oneP = treeNew(N_ADD, loc);
        oneP->aP = convP;
        oneP->bP = treeConst(loc, typeBasic(TY_INT), 1);
        oneP->typeP = pointerP;
        convP = oneP;
    }
    nP = treeNew(N_DEREF, loc);
    nP->aP = convP;
    nP->typeP = typeP;
    nP->isLvalue = 1;
    return nP;
}

// Rewrites each use of a variable of fnP moved to its block as its object
// there.
// An __asm naming one is refused, since it has no am1 symbol.
static void
rewriteMoved(FuncInfo *fnP, Node *nP)
{
Node *refP;
Node *iP;

    for( ; nP; nP = nP->nextP )
    {
        if( nP->kind == N_ASM )
        {
            for( iP = nP->aP; iP; iP = iP->nextP )
            {
                if( (iP->kind == N_IDENT) && iP->symP && (iP->symP->blockWord > 0) )
                {
                    diagError(nP->loc, "__asm cannot name '%s': its address is taken in recursive '%s', so each call has its own",
                              iP->symP->nameP, fnP->nameP);
                }
            }
            continue;
        }
        if( (nP->kind == N_IDENT) && nP->symP && (nP->symP->kind == SYM_VAR) && (nP->symP->blockWord > 0) )
        {
            refP = progBlockRef(fnP, nP->symP, nP->typeP, nP->loc);
            nP->kind = N_DEREF;
            nP->aP = refP->aP;
            nP->symP = NULL;
            nP->isLvalue = 1;
            continue;
        }
        rewriteMoved(fnP, nP->aP);
        rewriteMoved(fnP, nP->bP);
        rewriteMoved(fnP, nP->cP);
        rewriteMoved(fnP, nP->dP);
    }
}

// Returns the statement copying moved parameter symP of fnP, which its
// caller stores in its parameter word, into its object in the block.
static Node *
paramCopy(FuncInfo *fnP, Symbol *symP, SrcLoc loc)
{
Type *typeP;
Node *identP;
Node *assignP;
Node *stmtP;

    typeP = typeUnqualified(symP->typeP);
    identP = treeNew(N_IDENT, loc);
    identP->symP = symP;
    identP->typeP = typeP;
    identP->isLvalue = 1;
    assignP = treeNew(N_ASSIGN, loc);
    assignP->typeP = typeP;
    assignP->aP = progBlockRef(fnP, symP, typeP, loc);
    assignP->bP = identP;
    stmtP = treeNew(N_EXPRSTMT, loc);
    stmtP->aP = assignP;
    return stmtP;
}

// Moves each recursive function's variables whose address is taken to an
// activation block on the recursion stack, reserved at each entry.
// A moved parameter is copied there first.
// Notes:
// - Every active call of the function shares its frame's words, so a
//   pointer an outer call hands down would name the inner call's word.
//   The inner call's write through it would be undone when the outer call's
//   frame is restored.
// - The moved variables' uses are rewritten through the block's base, a
//   hidden automatic.
// - A static or global is not in the frame and stays.
static void
moveFrameAddresses(void)
{
FuncInfo *fnP;
Node *bodyP;
Node *firstP;
Node *lastP;
Node *stmtP;
Symbol *baseP;
int i;

    if( gProgSharedActivation )
    {
        return;
    }
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !fnP->recursive || !fnP->defP || fnP->atBreak || fnP->blockBaseP )
        {
            continue;
        }
        gMovedCount = 0;
        walkAddresses(fnP, fnP->defP->aP);
        if( fnP->blockWords == 0 )
        {
            continue;
        }
        baseP = symNew("__block", SYM_VAR, typePointer(typeBasic(TY_INT)), fnP->defP->loc);
        baseP->storage = SC_AUTO;
        baseP->scopeLevel = 1;
        baseP->used = 1;
        fnP->blockBaseP = baseP;
        bodyP = fnP->defP->aP;
        rewriteMoved(fnP, bodyP);
        firstP = NULL;
        lastP = NULL;
        for( i = 0; i < gMovedCount; i++ )
        {
            if( !gMovedPP[i]->isParam )
            {
                continue;
            }
            stmtP = paramCopy(fnP, gMovedPP[i], fnP->defP->loc);
            if( lastP )
            {
                lastP->nextP = stmtP;
            }
            else
            {
                firstP = stmtP;
            }
            lastP = stmtP;
        }
        if( firstP )
        {
            lastP->nextP = bodyP->aP;
            bodyP->aP = firstP;
        }
    }
}

// Makes each call through a pointer an edge to every function it can reach,
// once the entire program has been walked and every address taken is known.
// Those functions are already reached.
static void
ptrEdges(void)
{
FuncInfo *fnP;
FuncInfo *targetP;
PtrCall *pP;

    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !fnP->reachable )
        {
            continue;
        }
        for( pP = fnP->ptrCallsP; pP; pP = pP->nextP )
        {
            for( targetP = gProgram.funcsP; targetP; targetP = targetP->nextP )
            {
                if( progPtrTarget(targetP, pP->typeP) )
                {
                    gLoopP = pP->loopP;
                    addEdge(fnP, targetP, pP->loc);
                    gLoopP = NULL;
                }
            }
        }
    }
}

// Makes every call of the run-time routine runP also an edge to the C
// function calledP, which runP calls inside its call.
// Notes:
// - devio.am1's __c1_fscall is one, whose disk layer calls __c1_dkfsblock.
// - The edge tells frame sharing that calledP's words and what it reaches
//   are live within each caller's call of runP, and gives the recursion
//   check and the callers' summaries the call.
static void
hiddenEdges(FuncInfo *runP, FuncInfo *calledP)
{
FuncInfo *fnP;
CallEdge *eP;

    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !fnP->reachable )
        {
            continue;
        }
        // The new edges go in front of the list, before the walk's start.
        for( eP = fnP->callsP; eP; eP = eP->nextP )
        {
            if( eP->calleeP == runP )
            {
                gLoopP = eP->loopP;
                addEdge(fnP, calledP, eP->loc);
                gLoopP = NULL;
            }
        }
    }
}

// Returns nonzero when c can be part of a C name.
static int
nameChar(int c)
{
    return ( ((c >= 'a') && (c <= 'z')) || ((c >= 'A') && (c <= 'Z')) || ((c >= '0') && (c <= '9')) || (c == '_') );
}

// Returns textP past its blanks.
static const char *
skipSpace(const char *textP)
{
    while( (*textP == ' ') || (*textP == '\t') )
    {
        textP++;
    }
    return textP;
}

// Finds the function hP's #pragma interrupt names, an external function of
// that name, else a static one in the pragma's file, checks its type, and
// walks from it at break level, keeping it in the root.
// Returns its break-level copy, or NULL when it is refused.
static FuncInfo *
linkHandler(const Handler *hP)
{
FuncInfo *fnP;
FuncInfo *foundP;
Type *typeP;

    if( gSbs16 && (hP->channel < 0) )
    {
        diagError(hP->loc, "#pragma interrupt(%s) names no channel: under #pragma sbs16 it is #pragma interrupt(%s, n), n 0 to 15",
                  hP->nameP, hP->nameP);
        return NULL;
    }
    if( !gSbs16 && (hP->channel >= 0) )
    {
        diagError(hP->loc, "#pragma interrupt(%s, %d): a channel is for the sixteen-channel break system: add #pragma sbs16",
                  hP->nameP, hP->channel);
        return NULL;
    }
    foundP = NULL;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !fnP->defP || isLibraryFile(fnP->fileIndex) || (strcmp(fnP->nameP, hP->nameP) != 0) )
        {
            continue;
        }
        if( (strncmp(fnP->labelP, "c_", 2) == 0)
            || (!foundP && fnP->defP->loc.fileP && hP->loc.fileP && (strcmp(fnP->defP->loc.fileP, hP->loc.fileP) == 0)) )
        {
            foundP = fnP;
        }
    }
    if( !foundP )
    {
        diagError(hP->loc, "#pragma interrupt(%s): no function '%s' is defined", hP->nameP, hP->nameP);
        return NULL;
    }
    typeP = foundP->defP->typeP;
    if( !typeIsVoid(typeP->baseP) || (foundP->paramCount != 0) || typeP->isVariadic )
    {
        diagError(foundP->defP->loc, "the break handler '%s' must be 'void %s(void)'", hP->nameP, hP->nameP);
        return NULL;
    }
    gBreakWalk = 1;
    gBreakCallLoc = hP->loc;
    fnP = breakVersion(foundP);
    reach(fnP);
    gBreakWalk = 0;
    return fnP;
}

// Links every break handler, and sets handlerP to the lowest channel's.
// Notes:
// - All handlers are one break level, so a function two of them reach has one
//   break-level copy.
static void
linkHandlers(void)
{
FuncInfo *fnP;
int i;

    for( i = 0; i < gHandlerCount; i++ )
    {
        fnP = linkHandler(&gHandlers[i]);
        if( gSbs16 && fnP )
        {
            gProgram.channelsPP[gHandlers[i].channel] = fnP;
        }
        else if( fnP )
        {
            gProgram.handlerP = fnP;
        }
    }
    for( i = 0; !gProgram.handlerP && (i < SBS_CHANNELS); i++ )
    {
        gProgram.handlerP = gProgram.channelsPP[i];
    }
}

// Returns nonzero when fnP is a break handler's break-level copy, 0 for any
// other function and for NULL.
int
progIsHandler(const FuncInfo *fnP)
{
int i;

    if( !fnP )
    {
        return 0;
    }
    for( i = 0; i < SBS_CHANNELS; i++ )
    {
        if( gProgram.channelsPP[i] == fnP )
        {
            return 1;
        }
    }
    return ( gProgram.handlerP == fnP );
}

// Warns of #pragma sbs16 in a program with no break handler, where it
// changes nothing.
void
progSbs16Check(void)
{
    if( gSbs16 && (gHandlerCount == 0) )
    {
        diagWarning(gSbs16Loc, "#pragma sbs16, but no #pragma interrupt names a break handler: it has no effect");
    }
}

// The signal handlers.

// Reports a refusal of a signal handler at loc in the function being
// walked, as breakRefuse does at break level, with fmtP and its arguments
// the same.
// Notes:
// - Inside the library it is reported once, at the program's call into it.
static void
sigRefuse(SrcLoc loc, const char *fmtP, const char *whatP, const char *lastP)
{
int k;

    for( k = 0; k < gSigDepth; k++ )
    {
        if( gSigPathPP[k]->defP && isLibraryFile(gSigPathPP[k]->fileIndex) )
        {
            break;
        }
    }
    if( k < gSigDepth )
    {
        if( gSigPathPP[k] == gSigRefusedP )
        {
            return;
        }
        gSigRefusedP = gSigPathPP[k];
        diagError(gSigCallLocs[k], fmtP, gSigPathPP[k]->nameP, pathText(gSigPathPP, (k + 1), NULL));
        return;
    }
    diagError(loc, fmtP, whatP, pathText(gSigPathPP, gSigDepth, lastP));
}

static void sigReachPtr(FuncInfo *fnP, PtrCall *pP);

// Walks from a signal handler, entered at callLoc, marking every function
// it can reach sigSet, its frame pushed around the handler's call by gen.c's
// __sgpush, and keeping it in the root.
static void
sigReach(FuncInfo *fnP, SrcLoc callLoc)
{
CallEdge *eP;
PtrCall *pP;

    if( fnP->sigSet )
    {
        return;
    }
    fnP->sigSet = 1;
    fnP->keepResident = 1;
    if( !fnP->defP )
    {
        return;
    }
    if( gSigDepth >= MAX_PATH_DEPTH )
    {
        diagFatal("calls nested too deeply");
    }
    gSigPathPP[gSigDepth] = fnP;
    gSigCallLocs[gSigDepth] = callLoc;
    gSigDepth++;
    // A call through a pointer reaches the functions it can call.
    // A call of raise is refused, with the path.
    // overlays.c refuses a function in an overlay.
    for( pP = fnP->ptrCallsP; pP; pP = pP->nextP )
    {
        sigReachPtr(fnP, pP);
    }
    for( eP = fnP->callsP; eP; eP = eP->nextP )
    {
        if( usesSignals(eP->calleeP) && (strcmp(eP->calleeP->nameP, "raise") == 0) )
        {
            sigRefuse(eP->loc, "a signal handler cannot reach '%s', which calls raise: %s", fnP->nameP, "raise");
        }
        else
        {
            sigReach(eP->calleeP, eP->loc);
        }
    }
    gSigDepth--;
}

// Returns the file-scope array or pointer named by nP, through an array's
// decay and any qualifier's conversion, or NULL when nP is anything else.
static Node *
tableIdent(Node *nP)
{
    while( nP && ((isDecay(nP)) || ((nP->kind == N_CONV) && (nP->op == CV_NONE))) )
    {
        nP = nP->aP;
    }
    if( !nP || (nP->kind != N_IDENT) || !nP->symP || (nP->symP->scopeLevel != 0) )
    {
        return NULL;
    }
    return nP;
}

// Returns nonzero when the object symP declares holds pointers no store can
// change, a const pointer or an array of them.
static int
holdsConstPointers(Symbol *symP)
{
Type *typeP;

    typeP = symP->typeP;
    if( typeP && (typeP->kind == TY_ARRAY) )
    {
        typeP = typeP->baseP;
    }
    return ( typeP && (typeP->kind == TY_POINTER) && ((typeP->quals & Q_CONST) != 0) );
}

// Returns the DataInfo of the object a call through a pointer reads its
// pointer from, when the pointer is the object or one element of it and
// the object is const, of static storage, with an initializer, else NULL.
// Notes:
// - Such an object's pointers are always those its initializer names.
static DataInfo *
constTableOf(Node *fP, int fileIndex)
{
Node *identP;
DataInfo *dP;

    // For (*p)() and p() alike, it goes back through the function's
    // conversion to a pointer, any explicit *, and a qualifier's conversion,
    // to the pointer's value.
    while( fP && (((fP->kind == N_CONV) && ((fP->op == CV_FUNC2PTR) || (fP->op == CV_NONE)))
                  || ((fP->kind == N_DEREF) && fP->typeP && (typeUnqualified(fP->typeP)->kind == TY_FUNCTION))) )
    {
        fP = fP->aP;
    }
    if( !fP )
    {
        return NULL;
    }
    // The pointer itself, or t[i], which is *(t + i) with t decaying.
    identP = NULL;
    if( fP->kind == N_IDENT )
    {
        identP = tableIdent(fP);
    }
    else if( (fP->kind == N_DEREF) && fP->aP && (fP->aP->kind == N_ADD) )
    {
        identP = tableIdent(fP->aP->aP);
        if( !identP )
        {
            identP = tableIdent(fP->aP->bP);
        }
        if( identP && (identP->symP->typeP->kind != TY_ARRAY) )
        {
            identP = NULL;
        }
    }
    if( !identP || !holdsConstPointers(identP->symP) )
    {
        return NULL;
    }
    dP = findData(progSymLabel(identP->symP, fileIndex));
    if( !dP || !dP->initP || !dP->symP || !holdsConstPointers(dP->symP) )
    {
        return NULL;
    }
    return dP;
}

// Walks from a signal handler into every function an initializer names,
// each as a callee of the call through a pointer at callLoc.
static void
sigReachInit(Node *nP, int fileIndex, SrcLoc callLoc)
{
FuncInfo *calleeP;

    for( ; nP; nP = nP->nextP )
    {
        if( (nP->kind == N_IDENT) && nP->symP && nP->symP->typeP && (nP->symP->typeP->kind == TY_FUNCTION) )
        {
            if( (calleeP = findFunc(progSymLabel(nP->symP, fileIndex))) )
            {
                sigReach(calleeP, callLoc);
            }
            continue;
        }
        sigReachInit(nP->aP, fileIndex, callLoc);
        sigReachInit(nP->bP, fileIndex, callLoc);
        sigReachInit(nP->cP, fileIndex, callLoc);
        sigReachInit(nP->dP, fileIndex, callLoc);
    }
}

// Walks from a signal handler into what fnP's call through a pointer pP
// can call.
// Notes:
// - That is the functions in the initializer of the const object its
//   pointer is read from, else every function whose address is taken and
//   whose type matches the call's, as ptrEdges takes for main's walk.
static void
sigReachPtr(FuncInfo *fnP, PtrCall *pP)
{
DataInfo *dP;
FuncInfo *targetP;

    if( (dP = constTableOf(pP->fnExprP, fnP->fileIndex)) )
    {
        sigReachInit(dP->initP, dP->fileIndex, pP->loc);
        return;
    }
    for( targetP = gProgram.funcsP; targetP; targetP = targetP->nextP )
    {
        if( progPtrTarget(targetP, pP->typeP) )
        {
            sigReach(targetP, pP->loc);
        }
    }
}

// Links signal.am1's dispatch for a program that reaches the library's
// signal, and finds every function a handler can reach.
// Notes:
// - A handler is any function whose address is taken with signal's second
//   parameter's type, as for any call through a pointer.
static void
linkSignals(FuncInfo *signalP)
{
Type *handlerTypeP;
FuncInfo *fnP;
Param *pP;

    gProgram.needSignal = 1;
    gProgram.needSigRaise = 1;
    pP = signalP->typeP?signalP->typeP->paramsP:NULL;
    if( !pP || !pP->nextP )
    {
        return;
    }
    handlerTypeP = typeUnqualified(pP->nextP->typeP)->baseP;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !fnP->atBreak && progPtrTarget(fnP, handlerTypeP) )
        {
            gSigDepth = 0;
            sigReach(fnP, fnP->addrLoc);
        }
    }
}

// <signal.h>'s SIGFPE, which the division and the floating package raise
// in any code, not only at a call.
#define SIGFPE_NUMBER 8

// Returns nonzero when fnP, or a function it can reach, is an entry that
// can raise a signal a handler takes, a run-time entry of gRaiseFiles'
// sources or one of gRaiseEntries.
// Notes:
// - The library's C functions are walked as the program's are, so its
//   raise reaches __c1_sigraise, and signal, which raises nothing, does not
//   count.
// - seenP marks the C functions walked, which reach none when their walk
//   ended.
// - A run-time function has no number and calls nothing.
static int
reachesRaise(FuncInfo *fnP, char *seenP)
{
CallEdge *eP;

    if( fnP->runtimeFileP
        && (nameIn(fnP->runtimeFileP, gRaiseFiles) || nameIn(fnP->nameP, gRaiseEntries)) )
    {
        return 1;
    }
    if( !fnP->defP || seenP[fnP->number] )
    {
        return 0;
    }
    seenP[fnP->number] = 1;
    for( eP = fnP->callsP; eP; eP = eP->nextP )
    {
        if( reachesRaise(eP->calleeP, seenP) )
        {
            return 1;
        }
    }
    return 0;
}

// Returns nonzero when no handler can run while a recursive call is
// active, so a handler's saved words go on an empty recursion stack.
// Notes:
// - That holds when no recursive function reaches an entry that raises a
//   signal, no handler reaches a recursive function, and every call of
//   signal names its number by a constant, none of them SIGFPE.
// - Only a recursive call's frames and activation blocks are on the stack.
static int
sigApartFromRecursion(void)
{
FuncInfo *fnP;
char *seenP;

    fnP = findFunc("c_signal");
    if( gSigAnyNumber || (fnP && fnP->addrTaken) || (gSigNumbers & (1UL << SIGFPE_NUMBER)) )
    {
        return 0;
    }
    seenP = treeAlloc(gProgram.funcCount + 2);
    memset(seenP, 0, (gProgram.funcCount + 2));
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !fnP->recursive || fnP->atBreak || !fnP->reachable )
        {
            continue;
        }
        if( fnP->sigSet || reachesRaise(fnP, seenP) )
        {
            return 0;
        }
    }
    return 1;
}

// Functions that never return.

int gProgNoReturn = 1;
int gProgNoReturnAll = 0;
int gProgJumpsAway = 0;

// The labels of the functions that never return, for ir.c, which ends a
// call's block there with no successor.
// The first gNoReturnLabels hold when longjmp is taken as returning, and all
// gNoReturnAllLabels when it is not.
// gNoReturnCallerP is the function whose body is being walked.
static const char **gNoReturnLabelsPP = NULL;
static int gNoReturnLabels = 0;
static int gNoReturnAllLabels = 0;
static FuncInfo *gNoReturnCallerP = NULL;

// Returns the name a direct call calls, the expression statement's value,
// or NULL for anything else, such as a call through a pointer or a built-in.
static Node *
directCallIdent(Node *eP)
{
Node *iP;

    while( eP && ((eP->kind == N_CONV) || (eP->kind == N_CAST)) )
    {
        eP = eP->aP;
    }
    if( !eP || (eP->kind != N_CALL) || progIsBuiltinCall(eP) || !(iP = directIdent(eP->aP)) || !iP->symP )
    {
        return NULL;
    }
    return iP;
}

// Returns nonzero when the expression statement's value is a direct call
// of exit, _Exit or abort.
static int
exitCall(Node *eP)
{
Node *iP;
const char *nameP;

    if( !(iP = directCallIdent(eP)) || (iP->symP->linkage == LINK_INTERNAL) )
    {
        return 0;
    }
    nameP = iP->symP->nameP;
    return ( (strcmp(nameP, "exit") == 0) || (strcmp(nameP, "_Exit") == 0) || (strcmp(nameP, "abort") == 0) );
}

// Returns nonzero when the expression statement's value is a direct call
// of exit, _Exit, abort or a function found never to return.
// Notes:
// - A call through a pointer is taken as returning.
// - So is longjmp, whose way back is setjmp's, until findNoReturn has marked
//   it with jumpsAway.
static int
noReturnCall(Node *eP)
{
Node *iP;
FuncInfo *fnP;

    if( exitCall(eP) )
    {
        return 1;
    }
    if( !(iP = directCallIdent(eP)) )
    {
        return 0;
    }
    fnP = funcOf(iP->symP, gNoReturnCallerP->fileIndex, eP->loc, 0, 1);
    return ( fnP && (fnP->noReturn || fnP->jumpsAway) );
}

// Returns nonzero when the statement holds a return, reached or not.
// nP is one statement, and its nextP is not followed.
static int
stmtHasReturn(Node *nP)
{
Node *itemP;

    if( !nP )
    {
        return 0;
    }
    switch( nP->kind )
    {
    case N_RETURN:
        return 1;
    case N_COMPOUND:
        for( itemP = nP->aP; itemP; itemP = itemP->nextP )
        {
            if( stmtHasReturn(itemP) )
            {
                return 1;
            }
        }
        return 0;
    case N_IF:
        return ( stmtHasReturn(nP->bP) || stmtHasReturn(nP->cP) );
    case N_WHILE:
    case N_DO:
    case N_SWITCH:
        return stmtHasReturn(nP->bP);
    case N_FOR:
        return stmtHasReturn(nP->dP);
    case N_CASE:
    case N_DEFAULT:
    case N_LABEL:
        return stmtHasReturn(nP->aP);
    default:
        return 0;
    }
}

// Returns nonzero when the statement holds, on any path, an expression
// statement that is a direct call of exit, _Exit or abort, for
// -fcontrol-noreturn-all.
// Notes:
// - A call of a function so marked is not one, or every caller of one
//   would be marked in turn.
static int
stmtHasNoReturnCall(Node *nP)
{
Node *itemP;

    if( !nP )
    {
        return 0;
    }
    switch( nP->kind )
    {
    case N_EXPRSTMT:
        return exitCall(nP->aP);
    case N_COMPOUND:
        for( itemP = nP->aP; itemP; itemP = itemP->nextP )
        {
            if( stmtHasNoReturnCall(itemP) )
            {
                return 1;
            }
        }
        return 0;
    case N_IF:
        return ( stmtHasNoReturnCall(nP->bP) || stmtHasNoReturnCall(nP->cP) );
    case N_WHILE:
    case N_DO:
    case N_SWITCH:
        return stmtHasNoReturnCall(nP->bP);
    case N_FOR:
        return stmtHasNoReturnCall(nP->dP);
    case N_CASE:
    case N_DEFAULT:
    case N_LABEL:
        return stmtHasNoReturnCall(nP->aP);
    default:
        return 0;
    }
}

// Adds a label to those of the functions that never return.
static void
noReturnLabelAdd(const char *labelP)
{
    gNoReturnLabelsPP = realloc(gNoReturnLabelsPP, (size_t)(gNoReturnAllLabels + 1) * sizeof(const char *));
    if( !gNoReturnLabelsPP )
    {
        diagFatal("out of memory");
    }
    gNoReturnLabelsPP[gNoReturnAllLabels++] = labelP;
}

// Marks each function whose body holds no return and cannot complete, given
// the functions marked already.
// It sets jumpsAway when jumps is set, else noReturn.
static void
noReturnRounds(int jumps)
{
FuncInfo *fnP;
Node *bodyP;
int changed;
int mark;

    // checkStmtCompletes takes a call of a marked function as not
    // completing.
    // Rounds go on until nothing more is marked, so a function calling one
    // marked later is also marked.
    // Two that call only each other are marked by neither, a function that
    // can return being the safe answer.
    do
    {
        changed = 0;
        for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
        {
            if( fnP->noReturn || fnP->jumpsAway || !fnP->defP || !fnP->reachable )
            {
                continue;
            }
            gNoReturnCallerP = fnP;
            bodyP = fnP->defP->aP;
            mark = ( !stmtHasReturn(bodyP) && !checkStmtCompletes(bodyP, noReturnCall) );
            if( gProgNoReturnAll && !progIsLibraryFile(fnP->fileIndex) && stmtHasNoReturnCall(bodyP) )
            {
                mark = 1;
            }
            if( mark && jumps )
            {
                fnP->jumpsAway = 1;
                changed = 1;
            }
            else if( mark )
            {
                fnP->noReturn = 1;
                // It is counted under a name no function's label is, since
                // each generation's counts would overwrite a label's.
                optCountsAdd("noreturn", OPT_NORETURN_FUNCS, 1);
                changed = 1;
            }
        }
    } while( changed );
    gNoReturnCallerP = NULL;
}

// Marks the functions that never return, from the run-time's exit and abort,
// and then those that never return once longjmp is taken as one of them.
static void
findNoReturn(void)
{
FuncInfo *fnP;
FuncInfo *jumpP;

    // Not at -O0, whose code is the code before the optimizer.
    if( !gProgNoReturn || (gGenOpt == OPT_O0) )
    {
        return;
    }
    jumpP = NULL;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->defP || !fnP->runtimeFileP )
        {
            continue;
        }
        if( (strcmp(fnP->nameP, "exit") == 0) || (strcmp(fnP->nameP, "abort") == 0) )
        {
            fnP->noReturn = 1;
        }
        else if( (strcmp(fnP->nameP, "longjmp") == 0) && fnP->reachable )
        {
            jumpP = fnP;
        }
    }
    noReturnRounds(0);
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->noReturn )
        {
            noReturnLabelAdd(fnP->labelP);
        }
    }
    gNoReturnLabels = gNoReturnAllLabels;
    if( !jumpP )
    {
        return;
    }
    // The optimizer's list is complete, so these marks reach only the
    // labels after it.
    jumpP->jumpsAway = 1;
    noReturnRounds(1);
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->jumpsAway )
        {
            noReturnLabelAdd(fnP->labelP);
        }
    }
}

// Returns nonzero when the function at labelP never returns, so the code
// after a direct call of it is not reached from the call.
// gProgJumpsAway says whether longjmp counts.
int
progNoReturnLabel(const char *labelP)
{
int count;
int i;

    count = ( gProgJumpsAway?gNoReturnAllLabels:gNoReturnLabels );
    for( i = 0; i < count; i++ )
    {
        if( strcmp(gNoReturnLabelsPP[i], labelP) == 0 )
        {
            return 1;
        }
    }
    return 0;
}

// Reaches each object an __asm outside a function names, at main's level.
// The block is always in the program, though nothing in C names it.
static void
linkPlaced(void)
{
Placed *pP;
Node *nP;

    for( pP = placedList(); pP; pP = pP->nextP )
    {
        for( nP = pP->nodeP->aP; nP; nP = nP->nextP )
        {
            reachData(dataOf(nP->symP, pP->fileIndex, nP->loc), pP->fileIndex, nP->loc);
        }
    }
}

// Joins the files into one program, from main.
void
progLink(void)
{
Unit *uP;
FuncInfo *fnP;
SrcLoc noLoc;

    for( uP = gUnitsP; uP; uP = uP->nextP )
    {
        enterUnit(uP);
    }
    gProgram.mainP = findFunc("c_main");
    if( !gProgram.mainP )
    {
        noLoc.fileP = NULL;
        noLoc.line = 0;
        diagError(noLoc, "undefined reference to 'main'");
        return;
    }
    // A program that names freopen has its putchar calls write stdout,
    // before anything is reached.
    // Any other is left alone, since its library has no __c1_sputchar.
    pfRedirectPutchar();
    // pfsplit.c splits the printf calls before anything is reached, so a
    // program none of whose calls keeps a format never reaches format.
    if( gPfSplit )
    {
        pfSplitRewrite();
    }
    // A rotate by a count not constant calls Lib/rotate.c's routine for its
    // width, also in the library's files, whose six bodies are such
    // rotates.
    for( uP = gUnitsP; uP; uP = uP->nextP )
    {
        genRotateCalls(uP->itemsP);
    }
    reach(gProgram.mainP);
    gOwnNameP = NULL;
    // A main given its command line is called by the library's
    // __c1_argsmain, which the start-up code calls in its place, so it
    // stays in the root.
    // main.c compiles it only for such a program.
    if( (fnP = findFunc("c___c1_argsmain")) && fnP->defP )
    {
        gProgram.argsP = fnP;
        gProgram.argsP->keepResident = 1;
        reach(gProgram.argsP);
    }
    if( gPfSplit && (fnP = findFunc("c_printf")) )
    {
        optCountsAdd("printf", OPT_PRINTF_ENGINE_DROPPED, !formatReached(fnP->fileIndex));
    }
    // A program that calls atexit runs the functions registered at main's
    // return and at exit.
    // The start-up code calls the library's __c1_atexitrun, which therefore
    // stays in the root.
    // Each function is reached already, where its address was taken.
    if( (fnP = findFunc("c_atexit")) && fnP->reachable && (gProgram.atexitP = findFunc("c___c1_atexitrun")) )
    {
        gProgram.atexitP->keepResident = 1;
        reach(gProgram.atexitP);
    }
    // A program that reaches clock has the BBN counter and the Chrono-Log
    // taken at its start.
    // The start-up code calls the library's __c1_clockstart before main, so
    // it stays in the root.
    if( (fnP = findFunc("c_clock")) && fnP->reachable && (gProgram.clockP = findFunc("c___c1_clockstart")) )
    {
        gProgram.clockP->keepResident = 1;
        reach(gProgram.clockP);
    }
    // A program that can open a descriptor closes every one at each of its
    // ends.
    // The start-up code and __fault call the library's __c1_closeall, which
    // therefore stays in the root.
    if( (fnP = findFunc("c___c1_open")) && fnP->reachable && (gProgram.closeP = findFunc("c___c1_closeall")) )
    {
        gProgram.closeP->keepResident = 1;
        reach(gProgram.closeP);
    }
    // In a program naming disk and fs, the library defines __c1_dkfsblock,
    // which devio.am1's disk layer calls inside __c1_fscall, a call no C
    // names.
    // Each call of __c1_fscall is also an edge to it, and it stays in the
    // root, since an overlay's copy would be on the drum.
    if( (fnP = findFunc("c___c1_fscall")) && fnP->reachable && (gProgram.dkfsP = findFunc("c___c1_dkfsblock")) )
    {
        gProgram.dkfsP->keepResident = 1;
        reach(gProgram.dkfsP);
        hiddenEdges(fnP, gProgram.dkfsP);
    }
    // The start-up code calls the functions #pragma atstart names before
    // main, so they stay in the root.
    // They run at main's level, so they are linked before the handler, as
    // main is.
    linkAtStart();
    linkPlaced();
    // The handlers last, once everything main reaches is known, so a
    // function both reach is known to need its break-level copy.
    gProgram.sbs16 = gSbs16;
    linkHandlers();
    ptrEdges();
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( progIsHandler(fnP) )
        {
            checkBreakCycles(fnP);
        }
    }
    // The signal handlers come once every call edge is known, also a
    // pointer's.
    if( (fnP = findFunc("c_signal")) && fnP->reachable && usesSignals(fnP) )
    {
        linkSignals(fnP);
    }
    // A longjmp at break level stops with setjmp.am1's fault 9.
    if( gProgram.handlerP && (fnP = findFunc("c_longjmp")) && fnP->reachable )
    {
        gProgram.needFault = 1;
    }
    findComponents();
    findNoReturn();
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->recursive && !fnP->atBreak )
        {
            gProgram.recursive = 1;
        }
    }
    gProgram.sigStackApart = ( gProgram.needSignal && sigApartFromRecursion() );
    // A handler's words are pushed on the recursion stack.
    if( gProgram.needSignal )
    {
        gProgram.recursive = 1;
    }
    moveFrameAddresses();
    gProgram.stackWords = (int)gStackWords;
    gProgram.stackBank = bankNamed(gStackBank);
    gProgram.stackSignals = gStackSignals;
    gProgram.stackLoc = gStackLoc;
    gProgram.stackFirst = -1;
    gProgram.stackSize = 0;
    if( gStackWords && !gProgram.recursive )
    {
        diagWarning(gStackLoc, "#pragma stack, but no function is recursive: the stack is unused");
    }
    if( gProgram.recursive && (gStackBank >= 0) && !bankLasting(gStackBank) )
    {
        diagError(gStackLoc, "#pragma stack(%ld, %ld): %s", gStackWords, gStackBank, bankRange(gStackBank));
    }
    // Under -stackcheck an overflow stops the program through stack.am1's
    // call of __fault, code 2.
    if( gProgram.recursive && gGenStackCheck )
    {
        gProgram.needFault = 1;
    }
    heapLink();
}

// Returns nonzero when pP starts the word signals, not a longer name.
static int
isSignalsWord(const char *pP)
{
    return ( (strncmp(pP, "signals", 7) == 0) && !isalnum((unsigned char)pP[7]) && (pP[7] != '_') );
}

// Reads #pragma stack(words) or stack(words, bank), either followed by
// ", signals", its text after "stack", errors reported at loc.
// Notes:
// - It gives the stack's least size, and the bank whose top free words it
//   takes, going on into the empty banks after it when they are too few.
// - signals states those words also hold the signal handlers' saved words,
//   so they are not added.
// - Whether it fits, and the bank against -banks, is known only once the
//   program is placed.
static void
stackPragma(SrcLoc loc, const char *pP)
{
static const char needText[] = "#pragma stack needs (words) or (words, bank), either followed by \", signals\"";
char *endP;
long words;
long bank;
int signals;

    pP = skipSpace(pP);
    if( *pP != '(' )
    {
        diagError(loc, needText);
        return;
    }
    pP = skipSpace(pP + 1);
    if( !((*pP >= '0') && (*pP <= '9')) )
    {
        diagError(loc, needText);
        return;
    }
    // Written as C writes a number, 0 for octal, 0x for hex.
    words = strtol(pP, &endP, 0);
    pP = skipSpace(endP);
    bank = -1;
    signals = 0;
    if( *pP == ',' )
    {
        pP = skipSpace(pP + 1);
        if( isSignalsWord(pP) )
        {
            signals = 1;
            pP = skipSpace(pP + 7);
        }
        else if( !((*pP >= '0') && (*pP <= '9')) )
        {
            diagError(loc, "%s: the bank is a number, 0 to 15", needText);
            return;
        }
        else
        {
            bank = strtol(pP, &endP, 0);
            pP = skipSpace(endP);
        }
    }
    if( !signals && (*pP == ',') )
    {
        pP = skipSpace(pP + 1);
        if( !isSignalsWord(pP) )
        {
            diagError(loc, needText);
            return;
        }
        signals = 1;
        pP = skipSpace(pP + 7);
    }
    if( (*pP != ')') || ((*(pP = skipSpace(pP + 1)) != '\n') && (*pP != '\0')) )
    {
        diagError(loc, needText);
        return;
    }
    // Bank 0 is never part of a stack of more than one bank.
    if( (words < 1) || (words > ((MAX_BANKS - 1) << 12)) )
    {
        diagError(loc, "#pragma stack(%ld): a stack is 1 to %d words", words, ((MAX_BANKS - 1) << 12));
        return;
    }
    if( bank > 15 )
    {
        diagError(loc, "#pragma stack(%ld, %ld): banks are 0 to 15", words, bank);
        return;
    }
    if( gStackWords )
    {
        diagError(loc, "a second #pragma stack: the program's stack is named at line %d", gStackLoc.line);
        return;
    }
    gStackWords = words;
    gStackBank = bank;
    gStackSignals = signals;
    gStackLoc = loc;
}

// Reads #pragma heap(words), heap(all), heap(words, bank) or heap(all,
// bank), its text after "heap", errors reported at loc.
// Whether it fits is known only once banks.c places the program.
static void
heapPragma(SrcLoc loc, const char *pP)
{
static const char needText[] = "#pragma heap needs (words), (all), (words, bank) or (all, bank)";
char *endP;
long words;
long bank;
int all;

    pP = skipSpace(pP);
    if( *pP != '(' )
    {
        diagError(loc, needText);
        return;
    }
    pP = skipSpace(pP + 1);
    words = 0;
    all = 0;
    if( (strncmp(pP, "all", 3) == 0) && !nameChar(pP[3]) )
    {
        all = 1;
        pP = skipSpace(pP + 3);
    }
    else if( (*pP >= '0') && (*pP <= '9') )
    {
        // Written as C writes a number, 0 for octal, 0x for hex.
        words = strtol(pP, &endP, 0);
        pP = skipSpace(endP);
    }
    else
    {
        diagError(loc, needText);
        return;
    }
    bank = -1;
    if( *pP == ',' )
    {
        pP = skipSpace(pP + 1);
        if( !((*pP >= '0') && (*pP <= '9')) )
        {
            diagError(loc, "%s: the bank is a number, 0 to 15", needText);
            return;
        }
        bank = strtol(pP, &endP, 0);
        pP = skipSpace(endP);
    }
    if( (*pP != ')') || ((*(pP = skipSpace(pP + 1)) != '\n') && (*pP != '\0')) )
    {
        diagError(loc, needText);
        return;
    }
    // A block is a header word and at least one more.
    // 15 banks is the most any heap can have in addition to bank 0.
    if( !all && ((words < 2) || (words > 0170000)) )
    {
        diagError(loc, "#pragma heap(%ld): a heap is 2 to 61440 words", words);
        return;
    }
    if( bank > 15 )
    {
        if( all )
        {
            diagError(loc, "#pragma heap(all, %ld): banks are 0 to 15", bank);
        }
        else
        {
            diagError(loc, "#pragma heap(%ld, %ld): banks are 0 to 15", words, bank);
        }
        return;
    }
    if( gHeapNamed )
    {
        diagError(loc, "a second #pragma heap: the program's heap is named at line %d", gHeapLoc.line);
        return;
    }
    gHeapNamed = 1;
    gHeapWords = words;
    gHeapAll = all;
    gHeapBank = bank;
    gHeapLoc = loc;
}

// Keeps the heap's pragma for placement, once the program is linked.
// It is warned of when the program does not reach the heap, and refused
// for a bank -banks does not give or one with an overlay window.
static void
heapLink(void)
{
Window *wP;
char what[32];

    gProgram.heapWords = (int)gHeapWords;
    gProgram.heapAll = gHeapAll;
    gProgram.heapBank = bankNamed(gHeapBank);
    gProgram.heapLoc = gHeapLoc;
    if( !gHeapNamed )
    {
        return;
    }
    if( !gProgram.needHeap )
    {
        diagWarning(gHeapLoc, "#pragma heap, but the program does not reach malloc: no heap is set aside");
        return;
    }
    if( gHeapBank < 0 )
    {
        return;
    }
    if( gHeapAll )
    {
        snprintf(what, sizeof(what), "all, %ld", gHeapBank);
    }
    else
    {
        snprintf(what, sizeof(what), "%ld, %ld", gHeapWords, gHeapBank);
    }
    if( !bankLasting(gHeapBank) )
    {
        diagError(gHeapLoc, "#pragma heap(%s): %s", what, bankRange(gHeapBank));
        return;
    }
    for( wP = ovlWindows(); wP; wP = wP->nextP )
    {
        if( wP->bank == gHeapBank )
        {
            diagError(gHeapLoc, "#pragma heap(%s): bank %ld holds the overlay window '%s'", what, gHeapBank, wP->nameP);
            return;
        }
    }
}

// Reads #pragma args or args("prompt"), its text after "args", errors
// reported at loc.
// Notes:
// - The prompt is kept as written, for main.c's compile of the library to
//   read, so it must be one literal whose escapes the C lexer reads.
static void
argsPragma(SrcLoc loc, const char *pP)
{
static const char needText[] = "#pragma args needs nothing or (\"prompt\")";
const char *startP;
size_t len;

    pP = skipSpace(pP);
    startP = NULL;
    len = 0;
    if( *pP == '(' )
    {
        pP = skipSpace(pP + 1);
        if( *pP != '"' )
        {
            diagError(loc, needText);
            return;
        }
        startP = pP;
        pP++;
        while( (*pP != '"') && (*pP != '\0') && (*pP != '\n') )
        {
            if( (*pP == '\\') && (pP[1] != '\0') && (pP[1] != '\n') )
            {
                pP++;
            }
            pP++;
        }
        if( *pP != '"' )
        {
            diagError(loc, needText);
            return;
        }
        pP++;
        len = (size_t)(pP - startP);
        pP = skipSpace(pP);
        if( *pP != ')' )
        {
            diagError(loc, needText);
            return;
        }
        pP = skipSpace(pP + 1);
    }
    if( (*pP != '\n') && (*pP != '\0') )
    {
        diagError(loc, needText);
        return;
    }
    if( gArgsNamed )
    {
        diagError(loc, "a second #pragma args: the program's command line is named at line %d", gArgsLoc.line);
        return;
    }
    gArgsNamed = 1;
    gArgsLoc = loc;
    if( startP )
    {
        gArgsPromptP = treeAlloc(len + 1);
        memcpy(gArgsPromptP, startP, len);
        gArgsPromptP[len] = '\0';
    }
}

// Returns nonzero when the program names #pragma args, with its prompt's
// literal in *promptPP, NULL for the bare form, and its place in *locP.
int
progArgsPragma(const char **promptPP, SrcLoc *locP)
{
    *promptPP = gArgsPromptP;
    *locP = gArgsLoc;
    return gArgsNamed;
}

// Returns the pair of the list eP whose name is the nameLen chars at nameP,
// or NULL.
static EnvPair *
envFind(EnvPair *eP, const unsigned short *nameP, int nameLen)
{
    for( ; eP; eP = eP->nextP )
    {
        if( (eP->nameLen == nameLen) && (memcmp(eP->nameP, nameP, ((size_t)nameLen * sizeof(unsigned short))) == 0) )
        {
            return eP;
        }
    }
    return NULL;
}

// Returns a copy of the len chars at textP, each widened as a pragma's
// decoded chars are.
static unsigned short *
envWiden(const char *textP, int len)
{
unsigned short *charsP;
int i;

    charsP = treeAlloc(((size_t)len + 1) * sizeof(unsigned short));
    for( i = 0; i < len; i++ )
    {
        charsP[i] = (unsigned char)textP[i];
    }
    return charsP;
}

// Keeps the pair a -env option gives, textP being NAME=value, for
// progEnvInit.
// Returns 0 when textP has no '=' or no name before it, else 1.
// Notes:
// - The name ends at the first '=', and the value is taken as it is.
// - A name given again takes the later value.
int
progEnvOption(const char *textP)
{
const char *equalP;
const char *valueP;
unsigned short *nameP;
EnvPair *eP;
int nameLen;

    equalP = strchr(textP, '=');
    if( !equalP || (equalP == textP) )
    {
        return 0;
    }
    nameLen = (int)(equalP - textP);
    nameP = envWiden(textP, nameLen);
    eP = envFind(gEnvOptP, nameP, nameLen);
    if( !eP )
    {
        eP = treeAlloc(sizeof(EnvPair));
        memset(eP, 0, sizeof(EnvPair));
        eP->nameP = nameP;
        eP->nameLen = nameLen;
        if( gEnvOptTailP )
        {
            gEnvOptTailP->nextP = eP;
        }
        else
        {
            gEnvOptP = eP;
        }
        gEnvOptTailP = eP;
    }
    valueP = (equalP + 1);
    eP->valueLen = (int)strlen(valueP);
    eP->valueP = envWiden(valueP, eP->valueLen);
    return 1;
}

// Reads #pragma env("NAME", "value") from pP, its text after "env", and
// keeps the pair for progEnvInit, reporting errors at loc.
// Notes:
// - Each string is one literal, decoded as C reads it.
//   A second literal next to it is not joined.
// - A name given already, in this file or an earlier one, is refused at
//   this pragma, even with the same value.
// - A name holding a NUL is refused, since getenv could never find it.
static void
envPragma(SrcLoc loc, const char *pP)
{
static const char needText[] = "#pragma env needs (\"NAME\", \"value\")";
const char *nameStartP;
unsigned short *nameP;
unsigned short *valueP;
char *writtenP;
EnvPair *eP;
size_t room;
size_t len;
int nameLen;
int valueLen;
int i;

    pP = skipSpace(pP);
    if( *pP != '(' )
    {
        diagError(loc, needText);
        return;
    }
    pP = skipSpace(pP + 1);
    if( *pP != '"' )
    {
        diagError(loc, needText);
        return;
    }
    // No literal decodes to more chars than the line has left.
    room = (strlen(pP) + 1);
    nameStartP = pP;
    nameP = treeAlloc(room * sizeof(unsigned short));
    nameLen = lexPragmaLiteral(pP, nameP, &pP);
    if( nameLen < 0 )
    {
        diagError(loc, needText);
        return;
    }
    len = (size_t)(pP - nameStartP);
    writtenP = treeAlloc(len + 1);
    memcpy(writtenP, nameStartP, len);
    writtenP[len] = '\0';
    pP = skipSpace(pP);
    if( *pP != ',' )
    {
        diagError(loc, needText);
        return;
    }
    pP = skipSpace(pP + 1);
    if( *pP != '"' )
    {
        diagError(loc, needText);
        return;
    }
    valueP = treeAlloc(room * sizeof(unsigned short));
    valueLen = lexPragmaLiteral(pP, valueP, &pP);
    if( valueLen < 0 )
    {
        diagError(loc, needText);
        return;
    }
    pP = skipSpace(pP);
    if( *pP != ')' )
    {
        diagError(loc, needText);
        return;
    }
    pP = skipSpace(pP + 1);
    if( (*pP != '\n') && (*pP != '\0') )
    {
        diagError(loc, needText);
        return;
    }
    if( gEnvClosed )
    {
        diagError(loc, "#pragma env(%s): only the program's own files give getenv's values, not a package's", writtenP);
        return;
    }
    if( nameLen == 0 )
    {
        diagError(loc, "#pragma env(%s): the name is empty", writtenP);
        return;
    }
    for( i = 0; i < nameLen; i++ )
    {
        if( nameP[i] == '=' )
        {
            diagError(loc, "#pragma env(%s): the name holds '=', which ends a name in the environment", writtenP);
            return;
        }
        if( nameP[i] == 0 )
        {
            diagError(loc, "#pragma env(%s): the name holds a NUL, so getenv could never find it", writtenP);
            return;
        }
    }
    eP = envFind(gEnvP, nameP, nameLen);
    if( eP )
    {
        if( eP->loc.fileP && loc.fileP && (strcmp(eP->loc.fileP, loc.fileP) == 0) )
        {
            diagError(loc, "#pragma env(%s): the name is given already, at line %d", writtenP, eP->loc.line);
        }
        else
        {
            diagError(loc, "#pragma env(%s): the name is given already, at line %d of %s", writtenP, eP->loc.line,
                      eP->loc.fileP);
        }
        return;
    }
    eP = treeAlloc(sizeof(EnvPair));
    eP->nameP = nameP;
    eP->nameLen = nameLen;
    eP->valueP = valueP;
    eP->valueLen = valueLen;
    eP->writtenP = writtenP;
    eP->loc = loc;
    eP->nextP = NULL;
    if( gEnvTailP )
    {
        gEnvTailP->nextP = eP;
    }
    else
    {
        gEnvP = eP;
    }
    gEnvTailP = eP;
}

// Writes the len chars at charsP to tP as a C string literal.
// Returns the address just past what it wrote.
// Notes:
// - A char other than a printing one, a quote or a backslash is written as
//   a three-digit octal escape, which no digit after it can extend.
static char *
envLiteral(char *tP, const unsigned short *charsP, int len)
{
int i;

    *tP = '"';
    tP++;
    for( i = 0; i < len; i++ )
    {
        if( (charsP[i] >= ' ') && (charsP[i] <= '~') && (charsP[i] != '"') && (charsP[i] != '\\') )
        {
            *tP = (char)charsP[i];
            tP++;
        }
        else
        {
            tP += sprintf(tP, "\\%03o", (unsigned)(charsP[i] & 0777));
        }
    }
    *tP = '"';
    tP++;
    return tP;
}

// Closes #pragma env to the files read after the program's files.
// A package's pragma would come after the library's define is made.
void
progEnvClose(void)
{
    gEnvClosed = 1;
}

// Writes a pair to tP as its name's literal, a comma, its value's literal
// and a comma.
// Returns the address just past what it wrote.
static char *
envPairText(char *tP, const EnvPair *eP)
{
    tP = envLiteral(tP, eP->nameP, eP->nameLen);
    *tP = ',';
    tP++;
    tP = envLiteral(tP, eP->valueP, eP->valueLen);
    *tP = ',';
    tP++;
    return tP;
}

// Returns the most chars envPairText writes for the pairs of the list eP.
static size_t
envRoom(const EnvPair *eP)
{
size_t size;

    // A char takes four chars at most, as an escape, and each literal adds
    // two quotes and a comma.
    size = 0;
    for( ; eP; eP = eP->nextP )
    {
        size += ((4 * (size_t)(eP->nameLen + eP->valueLen)) + 6);
    }
    return size;
}

// Returns the initializer for c1.c's define of __C1_ENV, the table of the
// names and values #pragma env and -env give, each name then its value as a
// C string literal, separated by commas, or NULL when the program is given
// none.
// Notes:
// - The literals hold the chars the pragmas' literals decoded to, so the
//   library's compile warns of no escape a second time.
// - A pragma's pair is left out when an option gives its name, so a name is
//   in the table once.
char *
progEnvInit(void)
{
EnvPair *eP;
char *textP;
char *tP;

    if( !gEnvP && !gEnvOptP )
    {
        return NULL;
    }
    textP = treeAlloc(envRoom(gEnvP) + envRoom(gEnvOptP) + 1);
    tP = textP;
    for( eP = gEnvP; eP; eP = eP->nextP )
    {
        if( !envFind(gEnvOptP, eP->nameP, eP->nameLen) )
        {
            tP = envPairText(tP, eP);
        }
    }
    for( eP = gEnvOptP; eP; eP = eP->nextP )
    {
        tP = envPairText(tP, eP);
    }
    // The last pair's comma is dropped, since the table's own follows.
    tP[-1] = '\0';
    return textP;
}

// Warns when the linked program does not reach getenv, so the values given
// are never read, once at the first #pragma env and once, with no line, for
// -env.
void
progEnvCheck(void)
{
SrcLoc noLoc;
FuncInfo *fnP;

    if( !gEnvP && !gEnvOptP )
    {
        return;
    }
    fnP = findFunc("c_getenv");
    if( fnP && fnP->reachable )
    {
        return;
    }
    if( gEnvP )
    {
        diagWarning(gEnvP->loc, "#pragma env, but the program does not reach getenv: its values are not read");
    }
    if( gEnvOptP )
    {
        noLoc.fileP = NULL;
        noLoc.line = 0;
        diagWarning(noLoc, "-env, but the program does not reach getenv: its values are not read");
    }
}

// Returns nonzero when a file of the program, or with packages set a file of
// a package, defines the external function nameP.
static int
definesFunc(const char *nameP, int packages)
{
Unit *uP;
Node *nP;

    for( uP = gUnitsP; uP; uP = uP->nextP )
    {
        if( packages?(uP->packageP == NULL):uP->isLibrary )
        {
            continue;
        }
        for( nP = uP->itemsP; nP; nP = nP->nextP )
        {
            if( (nP->kind == N_FUNCDEF) && (nP->symP->linkage != LINK_INTERNAL) && (strcmp(nP->symP->nameP, nameP) == 0) )
            {
                return 1;
            }
        }
    }
    return 0;
}

// Returns nonzero when the program reads its command line and has no getenv
// of its own, so getenv may have to read the line's settings.
int
progEnvLineMay(void)
{
    return ( gArgsNamed && !definesFunc("getenv", 0) );
}

// Returns nonzero when the settings on the program's command line are read,
// so the library takes them out of main's words.
// It is asked once the packages are compiled.
// Notes:
// - A package's getenv reads them only when it names the library's
//   __c1_argsenv, as the BSD layer's does.
int
progEnvLine(void)
{
static const char *const getenvNames[] = { "getenv", NULL };
static const char *const searchNames[] = { "__c1_argsenv", NULL };

    if( !progEnvLineMay() || !progNamesAny(getenvNames) )
    {
        return 0;
    }
    return ( !definesFunc("getenv", 1) || progNamesAny(searchNames) );
}

// Reads #pragma atstart(f[, g ...]) from pP, its text after "atstart", and
// keeps each name in order for linkAtStart, reporting errors at loc.
// Notes:
// - A malformed pragma keeps none of its names.
static void
atStartPragma(SrcLoc loc, const char *pP)
{
static const char needText[] = "#pragma atstart needs (function[, function ...])";
const char *startP;
AtStart *firstP;
AtStart *lastP;
AtStart *aP;
char *nameP;
size_t len;

    pP = skipSpace(pP);
    if( *pP != '(' )
    {
        diagError(loc, needText);
        return;
    }
    // The names go on a separate list, joined to the program's list only
    // once the entire pragma is read.
    firstP = NULL;
    lastP = NULL;
    do
    {
        pP = skipSpace(pP + 1);
        startP = pP;
        while( nameChar(*pP) )
        {
            pP++;
        }
        if( (pP == startP) || ((*startP >= '0') && (*startP <= '9')) )
        {
            diagError(loc, needText);
            return;
        }
        len = (size_t)(pP - startP);
        nameP = treeAlloc(len + 1);
        memcpy(nameP, startP, len);
        nameP[len] = '\0';
        aP = treeAlloc(sizeof(AtStart));
        aP->nameP = nameP;
        aP->loc = loc;
        aP->fileIndex = 0;
        aP->nextP = NULL;
        if( lastP )
        {
            lastP->nextP = aP;
        }
        else
        {
            firstP = aP;
        }
        lastP = aP;
        pP = skipSpace(pP);
    } while( *pP == ',' );
    if( *pP != ')' )
    {
        diagError(loc, needText);
        return;
    }
    pP = skipSpace(pP + 1);
    if( (*pP != '\n') && (*pP != '\0') )
    {
        diagError(loc, needText);
        return;
    }
    if( gAtStartTailP )
    {
        gAtStartTailP->nextP = firstP;
    }
    else
    {
        gAtStartP = firstP;
    }
    gAtStartTailP = lastP;
}

// Returns nonzero when fileIndex is one of c1's library files, zero for a
// file of the program or of a package.
static int
isOwnLibraryFile(int fileIndex)
{
Unit *uP;

    for( uP = gUnitsP; uP; uP = uP->nextP )
    {
        if( uP->fileIndex == fileIndex )
        {
            return ( uP->isLibrary && !uP->packageP );
        }
    }
    return 0;
}

// Returns the function aP names, or NULL when there is none.
// The pragma file's static function comes first, else the external one
// defined in the program's files or a package's.
static FuncInfo *
atStartFunc(const AtStart *aP)
{
FuncInfo *fnP;
char *labelP;
size_t size;

    size = (strlen(aP->nameP) + 32);
    labelP = treeAlloc(size);
    snprintf(labelP, size, "cs%d_%s", aP->fileIndex, aP->nameP);
    fnP = findFunc(labelP);
    if( fnP && fnP->defP )
    {
        return fnP;
    }
    snprintf(labelP, size, "c_%s", aP->nameP);
    fnP = findFunc(labelP);
    if( fnP && fnP->defP && !isOwnLibraryFile(fnP->fileIndex) )
    {
        return fnP;
    }
    return NULL;
}

// Finds the functions #pragma atstart names, in order, and makes each a
// resident root for the start-up code to call before main.
// Refuses an unknown name, main, a function with parameters and a repeat.
static void
linkAtStart(void)
{
AtStart *aP;
FuncInfo *fnP;
Type *typeP;
int count;
int i;

    count = 0;
    for( aP = gAtStartP; aP; aP = aP->nextP )
    {
        count++;
    }
    gProgram.atStartPP = treeAlloc((size_t)count * sizeof(FuncInfo *));
    gAtStartNamesPP = treeAlloc((size_t)count * sizeof(AtStart *));
    gProgram.atStartCount = 0;
    for( aP = gAtStartP; aP; aP = aP->nextP )
    {
        fnP = atStartFunc(aP);
        if( !fnP )
        {
            diagError(aP->loc, "#pragma atstart(%s): no function '%s' is defined", aP->nameP, aP->nameP);
            continue;
        }
        if( fnP == gProgram.mainP )
        {
            diagError(aP->loc, "#pragma atstart(main): the start-up code calls main itself, after the functions the pragma names");
            continue;
        }
        typeP = fnP->defP->typeP;
        if( (fnP->paramCount != 0) || typeP->isVariadic )
        {
            diagError(aP->loc, "#pragma atstart(%s): '%s' takes parameters, and the start-up code calls it with none",
                      aP->nameP, aP->nameP);
            continue;
        }
        for( i = 0; i < gProgram.atStartCount; i++ )
        {
            if( gProgram.atStartPP[i] == fnP )
            {
                break;
            }
        }
        if( i < gProgram.atStartCount )
        {
            if( gAtStartNamesPP[i]->loc.fileP && aP->loc.fileP && (strcmp(gAtStartNamesPP[i]->loc.fileP, aP->loc.fileP) == 0) )
            {
                diagError(aP->loc, "#pragma atstart(%s): '%s' is named already, at line %d", aP->nameP, aP->nameP,
                          gAtStartNamesPP[i]->loc.line);
            }
            else
            {
                diagError(aP->loc, "#pragma atstart(%s): '%s' is named already, at line %d of %s", aP->nameP, aP->nameP,
                          gAtStartNamesPP[i]->loc.line, gAtStartNamesPP[i]->loc.fileP);
            }
            continue;
        }
        gAtStartNamesPP[gProgram.atStartCount] = aP;
        gProgram.atStartPP[gProgram.atStartCount++] = fnP;
        fnP->keepResident = 1;
        reach(fnP);
    }
}

// Refuses each #pragma atstart function that is in an overlay or named by
// #pragma nested, since the start-up code calls it in the root.
// Runs after ovlCheck has given the functions their overlays.
void
progAtStartCheck(void)
{
FuncInfo *fnP;
int i;

    for( i = 0; i < gProgram.atStartCount; i++ )
    {
        fnP = gProgram.atStartPP[i];
        if( fnP->nestedEntry )
        {
            diagError(gAtStartNamesPP[i]->loc, "#pragma atstart(%s): '%s' is named by #pragma nested, but the start-up code calls it in the root",
                      gAtStartNamesPP[i]->nameP, fnP->nameP);
        }
        else if( fnP->ovlP )
        {
            diagError(gAtStartNamesPP[i]->loc, "#pragma atstart(%s): '%s' is in overlay '%s', but the start-up code calls it in the root",
                      gAtStartNamesPP[i]->nameP, fnP->nameP, fnP->ovlP->nameP);
        }
    }
}

// Returns nonzero when fnP is a function #pragma atstart names, which the
// start-up code calls.
int
progIsAtStart(const FuncInfo *fnP)
{
int i;

    for( i = 0; i < gProgram.atStartCount; i++ )
    {
        if( gProgram.atStartPP[i] == fnP )
        {
            return 1;
        }
    }
    return 0;
}

// Reads #pragma sbs16, pP its text after "sbs16", reporting errors at loc.
// The program can name it more than once.
static void
sbs16Pragma(SrcLoc loc, const char *pP)
{
    pP = skipSpace(pP);
    if( (*pP != '\n') && (*pP != '\0') )
    {
        diagError(loc, "#pragma sbs16 takes nothing");
        return;
    }
    if( !gSbs16 )
    {
        gSbs16 = 1;
        gSbs16Loc = loc;
    }
}

// Reads #pragma interrupt(f) or interrupt(f, n) from pP, its text after
// "interrupt", and keeps the handler for linkHandlers, reporting errors at
// loc.
// Notes:
// - Whether it must have a channel is known only once every file is read,
//   since #pragma sbs16 can come later.
static void
interruptPragma(SrcLoc loc, const char *pP)
{
static const char needText[] = "#pragma interrupt needs (function) or, under #pragma sbs16, (function, channel)";
const char *startP;
const char *nameP;
char *endP;
long channel;
int i;

    pP = skipSpace(pP);
    if( *pP != '(' )
    {
        diagError(loc, needText);
        return;
    }
    pP = skipSpace(pP + 1);
    startP = pP;
    while( nameChar(*pP) )
    {
        pP++;
    }
    if( (pP == startP) || ((*startP >= '0') && (*startP <= '9')) )
    {
        diagError(loc, needText);
        return;
    }
    nameP = symIntern(startP, (int)(pP - startP));
    channel = -1;
    pP = skipSpace(pP);
    if( *pP == ',' )
    {
        pP = skipSpace(pP + 1);
        if( !((*pP >= '0') && (*pP <= '9')) )
        {
            diagError(loc, "%s: the channel is a number, 0 to 15", needText);
            return;
        }
        // Written as C writes a number, 0 for octal, 0x for hex.
        channel = strtol(pP, &endP, 0);
        pP = skipSpace(endP);
    }
    if( (*pP != ')') || ((*(pP = skipSpace(pP + 1)) != '\n') && (*pP != '\0')) )
    {
        diagError(loc, needText);
        return;
    }
    if( channel >= SBS_CHANNELS )
    {
        diagError(loc, "#pragma interrupt(%s, %ld): channels are 0 to 15", nameP, channel);
        return;
    }
    for( i = 0; i < gHandlerCount; i++ )
    {
        if( gHandlers[i].channel != channel )
        {
            continue;
        }
        if( channel < 0 )
        {
            diagError(loc, "a second #pragma interrupt: the program's break handler is '%s', named at line %d",
                      gHandlers[i].nameP, gHandlers[i].loc.line);
        }
        else
        {
            diagError(loc, "a second #pragma interrupt for channel %ld: its break handler is '%s', named at line %d",
                      channel, gHandlers[i].nameP, gHandlers[i].loc.line);
        }
        return;
    }
    gHandlers[gHandlerCount].nameP = nameP;
    gHandlers[gHandlerCount].channel = (int)channel;
    gHandlers[gHandlerCount].loc = loc;
    gHandlerCount++;
}

// Reads textP, a #pragma line's text after "pragma", errors reported at
// loc, and returns nonzero when it is #pragma interrupt(...), sbs16,
// stack(...), heap(...), args, atstart(...) or env(...), else 0.
int
progPragma(SrcLoc loc, const char *textP)
{
const char *pP;

    pP = textP;
    while( (*pP == ' ') || (*pP == '\t') )
    {
        pP++;
    }
    if( (strncmp(pP, "args", 4) == 0) && !nameChar(pP[4]) )
    {
        argsPragma(loc, (pP + 4));
        return 1;
    }
    if( (strncmp(pP, "atstart", 7) == 0) && !nameChar(pP[7]) )
    {
        atStartPragma(loc, (pP + 7));
        return 1;
    }
    if( (strncmp(pP, "env", 3) == 0) && !nameChar(pP[3]) )
    {
        envPragma(loc, (pP + 3));
        return 1;
    }
    if( (strncmp(pP, "stack", 5) == 0) && !nameChar(pP[5]) )
    {
        stackPragma(loc, (pP + 5));
        return 1;
    }
    if( (strncmp(pP, "heap", 4) == 0) && !nameChar(pP[4]) )
    {
        heapPragma(loc, (pP + 4));
        return 1;
    }
    if( (strncmp(pP, "sbs16", 5) == 0) && !nameChar(pP[5]) )
    {
        sbs16Pragma(loc, (pP + 5));
        return 1;
    }
    if( (strncmp(pP, "interrupt", 9) == 0) && !nameChar(pP[9]) )
    {
        interruptPragma(loc, (pP + 9));
        return 1;
    }
    return 0;
}

// Returns nonzero when the program names a break handler.
int
progHasHandler(void)
{
    return ( gHandlerCount > 0 );
}

// Returns the function a call in callerP's body names directly, as
// progCallee gives it, but the break-level copy when callerP is at break
// level, or NULL as progCallee does.
FuncInfo *
progCalleeAt(Node *callP, FuncInfo *callerP)
{
FuncInfo *fnP;

    fnP = progCallee(callP, callerP->fileIndex);
    if( fnP && callerP->atBreak && fnP->breakP )
    {
        return fnP->breakP;
    }
    return fnP;
}
