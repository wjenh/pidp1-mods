// gen.h - c1's back end, the whole program as the code generator sees it.
// The driver hands every checked file to progAddUnit.
// callgraph.c then joins the externals across files, builds the call graph
// from main, and finds which functions are recursive.
// negzero.c finds which values may be -0.
// layout.c names every frame word, data word and string.
// gen.c writes each reachable function's code through emit.c.
// genProgram puts the one am1 file together.
//
// Everything runs with extend mode on.
// A program that fits is written in bank 0 alone, every am1 symbol a plain
// bank-0 label.
// One that does not is generated again for several banks, and banks.c
// places it and gives each symbol its bank as the text is written.

#ifndef GEN_H
#define GEN_H

#include <stdio.h>

#include "emit.h"
#include "symbols.h"
#include "tree.h"

// A node gen.c makes for a value already in a memory word, such as the old
// value of a compound assignment's target.
// nameP is the am1 operand that reads it ("F1t2", "i F1t3").
// op is nonzero when it may be -0.
#define GN_OPERAND ((NodeKind)(N_INITLIST + 1))

// A node gen.c makes for a compound literal's initialization in a
// function (lowerComplits).
// symP is the literal's unnamed object, aP its checked initializer.
// The node has type void and leaves nothing in AC.
#define GN_INIT ((NodeKind)(N_INITLIST + 2))

// FuncInfo's keepResident when banks.c keeps the function in the root for the
// data its __asm names, or for the am1 file's label it names.
#define KEEP_ASM 2
#define KEEP_UNIT 3

typedef struct FuncInfo FuncInfo;
typedef struct DataInfo DataInfo;
typedef struct CallEdge CallEdge;
typedef struct PtrCall PtrCall;
typedef struct Window Window;
typedef struct Overlay Overlay;

// A window of core that overlays take turns in (#pragma window, am1's
// %%window), in one bank from first to last inclusive.
struct Window
{
    const char *nameP;
    int bank;
    int first;
    int last;
    int twopass;                // am1's twopass, which writes back, then reads
    SrcLoc loc;
    int automatic;              // c1 made it
    Window *nextP;
};

// An overlay, the functions defined between its #pragma overlay and the
// next #pragma endoverlay or the end of the file (am1's %%overlay).
struct Overlay
{
    const char *nameP;
    const char *windowNameP;
    Window *windowP;
    int persistent;             // written back to the drum when evicted
    int reloadable;             // #pragma overlay's reloadable, so it may be
                                // read again after a nested call evicts it
    SrcLoc loc;
    int used;                   // it holds a reachable function
    int words;                  // banks.c: its words, header included
    // An automatic overlay's fields.
    int automatic;              // c1 made it, not a #pragma overlay
    FuncInfo *rootP;            // the function the root calls it by
    FuncInfo **copiesPP;        // the small functions copied into it
    int copyCount;
    int copyCap;
    int index;                  // overlays.c: its place in the list, from 0
    Overlay *nextP;
};

// A #pragma drumtext, whose places keep their string literals on the drum.
// min is its min(N), 0 when it has none.
// A literal of fewer than min chars stays in core.
typedef struct DtPragma
{
    SrcLoc loc;
    long min;
    struct DtPragma *nextP;
} DtPragma;

// A place a #pragma drumtext names.
// It is a struct's char * member, tagP the struct's tag or a typedef name
// of it, or a char * object or array of static storage, tagP NULL.
// check.c counts what the program stores there, for -map.
typedef struct DtPlace
{
    const char *tagP;
    const char *nameP;
    DtPragma *pragmaP;
    int drumCount;              // literals kept on the drum, and their words
    int drumWords;
    int coreCount;              // literals min(N) keeps in core
    int coreWords;
    struct DtPlace *nextP;
} DtPlace;

// A line of am1 text kept for later, such as a jump table's entry.
typedef struct TextLine
{
    const char *textP;
    struct TextLine *nextP;
} TextLine;

// One scalar of an initializer, at its offset in chars from the start of
// the object.
// It is a char, a word, a bit-field's part of a word, or a whole struct
// copied from a struct value.
// valueP is NULL for a char of a string literal, whose code is in bits.
typedef struct InitItem
{
    int offset;
    Type *typeP;
    Node *valueP;
    TaBits bits;
    Member *fieldP;     // the field when it holds part of its word, else NULL
} InitItem;

// The items of an initializer, in the order written.
typedef struct InitItems
{
    InitItem *itemsP;
    int count;
    int cap;
} InitItems;

// One call from a function to another, kept for finding the recursive
// functions and for the overlays' checks.
struct CallEdge
{
    FuncInfo *calleeP;
    SrcLoc loc;
    Node *loopP;                // the outermost loop holding it, or NULL
    CallEdge *nextP;
};

// A word or block of a function's frame and the slot frames.c gave it.
// Words never live at once share a slot.
typedef struct FrameSlot
{
    const char *labelP;         // F<n>r, F<n>p<k>, F<n>a<k>, F<n>t<k>
    const char *commentP;       // its C name, for the listing, or NULL
    int width;                  // its words, a run of slots
    int slot;                   // its first slot
    int split;                  // frames.c: a jda entry's separate word,
                                // so not written on its slot
    int inRun;                  // a word of a run of temporaries, which the
                                // code names from the run's first word
                                // (F<n>t3+01), so the run stays together
} FrameSlot;

// What a call of a function may write, it and everything it calls.
// It holds the words named, by their bases, and three wider claims.
// A cycle's members share one.
typedef struct WriteSummary
{
    int all;                    // everything, for an __asm line, an IOT or
                                // an operand the recognizer does not know
    int pointer;                // every word a pointer may reach, for a
                                // store through one or an unknown run-time
                                // routine
    int runtimeAll;             // every run-time word but those in keptPP
    const char **keptPP;        // with runtimeAll, the words never written
    int keptCount;
    const char **namesPP;       // the bases of the words written
    int nameCount;
    int nameCap;
    int ready;                  // made, so its callers' passes may use it
    const char **hashPP;        // namesPP again, open addressed by hash,
                                // so a name is found without a walk
    int hashCap;                // a power of two, or 0 with no names
    int *framesP;               // each n of a name "F<n>*" in namesPP
    int frameCount;
    int frameCap;
} WriteSummary;

// A function of the program, one defined in C or one the run-time library
// provides in am1 under the same calling convention.
struct FuncInfo
{
    const char *nameP;          // the C name
    const char *labelP;         // its am1 entry label
    int number;                 // n in its frame words' names, F<n>...
    Node *defP;                 // the N_FUNCDEF, NULL for a run-time one
    int fileIndex;              // the file defining it, from 1
    int paramCount;
    const char *runtimeFileP;   // the run-time source providing it, or NULL
    int reachable;
    int visiting;               // on the break level's cycle check's path
    int checked;                // the break level's cycle check is done with it
    CallEdge *callsP;
    FuncInfo *nextP;
    // Set by layout.c and gen.c:
    int localCount;             // F<n>a1 .. F<n>a<localCount>
    const char **localNamesPP;  // the C name of each, for the listing
    int *localWordsP;           // the words each takes
    int localCap;
    int tempCount;              // F<n>t1 .. F<n>t<tempCount>
    int labelCount;
    Insn *codeP;
    TextLine *tablesP;          // its switches' jump tables, after the frame
    TextLine *tablesTailP;
    // Set by negzero.c:
    int resultMayNegZero;       // its result may be -0
    unsigned char *paramMayNegZeroP;    // [k]: parameter k may be -0
    int resultOnesMay;          // an unsigned result's word may be all ones
    unsigned char *paramOnesMayP;       // [k]: so may unsigned parameter k's
    // Set by layout.c, the symbols given frame words, so a second
    // generation can name them again.
    Symbol **namedPP;
    int namedCount;
    int namedCap;
    // Set by banks.c:
    int pin;                    // #pragma bank's bank, or -1
    int bank;                   // the bank it is placed in
    int words;                  // its code, frame and tables
    int poolBound;              // most constant-pool words it can need
    int order;                  // its place in the call-graph order
    // Set by callgraph.c, for function pointers:
    Type *typeP;                // its function type
    int addrTaken;              // its address is taken, so it has the entry
                                // F<n>i, or __<name>_i for a run-time one
    PtrCall *ptrCallsP;         // its calls through pointers as written, an
                                // inlined callee's not among them
    SrcLoc addrLoc;             // where its address was first taken
    // Set by overlays.c:
    Overlay *ovlP;              // the overlay its code is in, NULL in the root
    // and for automatic overlays:
    int keepResident;           // #pragma resident, or a split overlay's
                                // root, or KEEP_ASM or KEEP_UNIT
    int resident;               // in the root
    int copied;                 // its code copied into each overlay using it
    FuncInfo *autoRootP;        // the overlay root reaching it first
    int autoShared;             // reached from more than one overlay root
    // and for nested calls:
    int nestedEntry;            // #pragma nested names it, so it may be called
                                // while an overlay runs
    int stubbed;                // another overlay calls it, through its stub
                                // F<n>v in its window bank's root
    // Set by callgraph.c, for the break handler:
    int atBreak;                // its code runs at break level
    FuncInfo *breakP;           // the copy calls at break level reach
    FuncInfo *twinP;            // the other copy of the same definition
    // Set by callgraph.c, for the signal handlers, when a handler can reach
    // it.
    // Its frame is then pushed around a handler's call and kept out of the
    // bank's sharing, and it stays in the root.
    int sigSet;
    // Set by callgraph.c above -O0 when it never returns, every path to its
    // end passing through a direct call of exit, _Exit, abort or another
    // such function.
    int noReturn;
    // Set the same way when a call of longjmp also counts as such a call, for
    // the uninitialized warning alone.
    int jumpsAway;
    // Set by callgraph.c, for recursion:
    int component;              // its strongly connected component, from 1
    int recursive;              // its component holds a cycle
    int sccIndex;               // its visit in the components' search, from 1
    int sccLow;
    int sccOnStack;
    // Set by callgraph.c, the words of its activation block, 0 for none, and
    // the hidden automatic that holds the block's base.
    // The block holds its variables whose address is taken, and is reserved
    // on the recursion stack at each entry.
    int blockWords;
    Symbol *blockBaseP;
    // Set by gen.c before any function is generated, for a member of a cycle
    // whose every call within the cycle is a tail call, so it is never left
    // active with words to keep.
    // Its saved run is empty, so a call of it needs no push and no pop, and
    // one in tail position is a tail call.
    int runEmpty;
    // Set by frames.c, the frame's slots, each word or block at its slot in
    // slotsP.
    // frameSlots is 0 when the frame is written a word each, as layout.c
    // lays it out.
    int frameSlots;
    FrameSlot *slotsP;
    int slotCount;
    // Set by frames.c, what the bank's sharing needs of the function, NULL
    // when its frame is not shared, and its place in the bank's work.
    // The sharing needs its graph, its words live at the same time as other
    // functions' words, and its calls.
    struct FrInfo *framesP;
    int frIndex;
    // Set by gen.c's first pass for its passes on the IR, which genAll runs
    // later, callees first.
    // They are the value runs and loop statements its code was generated
    // with.
    struct GenRun *genRunsP;
    struct GenLoop *genLoopsP;
    long cycleTails;            // the cycle's calls made tail calls
    long skipCombined;          // comparisons written for a combined skip
    long eqConstDropped;        // add [0]s left out before a compare
                                // with a nonzero constant
    long eqSwapped;             // == and != with the simple operand
                                // moved second
    long elemOperands;          // elements read as an operation's operand
    struct IrTables *irTablesP; // ir.c: its operand records
    // Set by callgraph.c once its passes are done, what a call of it may
    // write, and what its code alone writes, its callees' left out.
    WriteSummary summary;
    WriteSummary ownWrites;
    int sumIndex;               // callgraph.c: its place in the label table
    // Set by layout.c beside namedPP, the frame word each symbol names in
    // this function, so a pass run after the twin was generated can name
    // this copy's words again (layoutRestoreNames).
    const char **namedWordsPP;
    // Set by gen.c as its calls are generated, and by callgraph.c once its
    // passes are done.
    // They are its direct calls, each parameter's bits at them, and the bits
    // its code leaves in AC at every return.
    int callSites;
    struct ParamSeen *paramSeenP;   // [k], k from 1 to paramCount
    int resultKnown;
    unsigned long resultBits;
    // Set by gen.c once the frames are shared, when its entry takes the
    // first argument by jda.
    // The word at its label is the slot of its first parameter, moved there
    // from the frames with every name on it, or the parameter's word alone
    // where the slot stays (jdaSplit), and its code starts after it.
    int jdaEntry;
    char *slotMovedP;           // frames.c: [s] set for its slot s moved
    int jdaWordMoved;           // frames.c: F<n>p1, a separate word, moved
    int jdaSplit;               // frames.c: F<n>p1 taken off a shared slot
    // Inlining.
    // inline.c sets inlineWords once its passes are done, the words its body
    // takes, less the entry's dac and the return.
    // It sets inlineDepth as its calls are chosen, the bodies its code nests
    // at most, kept to INLINE_DEPTH_MAX.
    // inlineDepth is 0 when it inlines nothing.
    // gen.c sets the calls of it written as its body, and whether every call
    // was, so it is not written.
    // layout.c sets namedInlinedP beside namedPP, [i] set when namedPP[i] is
    // a symbol of a callee inlined here, and gen.c the function each such
    // symbol is named in, for negzero.c.
    int inlineWords;
    int inlineDepth;
    int inlinedSites;
    int dropped;
    unsigned char *namedInlinedP;
    struct InlineOwner *inlineOwnersP;
    int inlineOwnerCount;
    int inlineOwnerCap;
};

// A symbol a function names in a callee's inlined body, and that callee.
// A parameter's -0 is its callee's to say, and a static's label its
// callee's file's.
typedef struct InlineOwner
{
    Symbol *symP;
    FuncInfo *srcP;
} InlineOwner;

// What a function's calls store in one of its parameters.
// It holds how many store it, whether one stores anything but a one-word
// constant, and the constant the first stores.
// Once its passes are done, it also holds whether it is known as that
// constant from the entry and whether no code reads its word.
typedef struct ParamSeen
{
    int sites;
    int varies;
    int constSeen;              // a call stores a constant, held in bits
    unsigned long bits;
    int known;
    int unread;
} ParamSeen;

// A call through a function pointer, kept until every address taken is
// known, when it becomes an edge to each function it may reach.
struct PtrCall
{
    Type *typeP;                // the function type called
    SrcLoc loc;
    Node *loopP;                // the outermost loop holding it, or NULL
    Node *fnExprP;              // the call's pointer expression, for a
                                // signal handler's reach (callgraph.c)
    PtrCall *nextP;
};

// A data object of static storage, an external or file-static variable or
// a static local.
struct DataInfo
{
    const char *nameP;
    const char *labelP;
    Symbol *symP;               // a declaration of it, for its type and place
    Node *initP;                // its initializer, NULL when none
    const char *runtimeFileP;   // the run-time source defining it, or NULL
    int reachable;
    int fileIndex;              // the file naming it, for its initializer
    int mayNegZero;             // negzero.c: it may hold -0
    int nzOwn;                  // negzero.c: no pointer may reach it, so
                                // mayNegZero alone judges it (NZ_ kinds)
    int nzEscapes;              // negzero.c: a pointer or __asm may reach it
    int onesMay;                // negzero.c: an unsigned's word may be all
                                // ones
    const char **wordsPP;       // layout.c: its initialized words as am1
    int wordCount;              // text, made once for the data and its copy
    int pin;                    // banks.c: #pragma bank's bank, or -1
    int bank;                   // banks.c: the bank it starts in
    int span;                   // banks.c: it crosses into the next bank
    DataInfo *nextP;
    FuncInfo *ownerP;           // gen.c: the function a static local is of
    Overlay *inOverlayP;        // banks.c: the persistent overlay holding it
    int breakOnly;              // callgraph.c: only the break level reaches it
};

// The program, every function and data word, joined across files.
typedef struct Program
{
    FuncInfo *funcsP;
    DataInfo *dataP;
    FuncInfo *mainP;
    int funcCount;
    int needConsole;            // console.am1 is linked
    int needDcs;                // dcs.am1 is linked
    int needFault;              // fault.am1 is linked
    int needBytes;              // bytes.am1 is linked
    int needBlock;              // block.am1 is linked
    int needExit;               // crt0.am1's exit is linked
    int needAbort;              // fault.am1's abort is linked (C1_ABORT)
    int needLong;               // long.am1 is linked
    int needULong;              // with its unsigned routines (C1_ULONG)
    int needLrem;               // with __lrem (C1_LREM)
    int needFloat;              // float.am1 is linked, with its FL_
                                // sections
    int memMayNegZero;          // negzero.c: a store through a pointer may
                                // leave -0 in memory
    int multiBank;              // generated for several banks, so no static
                                // word is used as a pointer by "i name"
    int argsWords;              // the words of __args, the arguments of a
                                // call through a pointer, for the longest
                                // list
    int needDevio;              // the RT_ sections of the drivers' run-time
                                // in devio.am1 and dcs.am1's line-0 entries
    FuncInfo *closeP;           // the library's __c1_closeall, which the
                                // start-up code and __fault call at every
                                // end when a descriptor may be open
    FuncInfo *dkfsP;            // the library's __c1_dkfsblock, which
                                // devio.am1's disk layer calls inside
                                // __c1_fscall, in a program naming disk
                                // and fs
    FuncInfo *atexitP;          // the library's __c1_atexitrun, which the
                                // start-up code calls at main's return and
                                // at exit when the program calls atexit
    FuncInfo *argsP;            // the library's __c1_argsmain, which the
                                // start-up code calls in place of main
                                // when main is given its command line
    FuncInfo *clockP;           // the library's __c1_clockstart, which the
                                // start-up code calls before main when
                                // the program reaches clock
    FuncInfo **atStartPP;       // the functions #pragma atstart names, which
    int atStartCount;           // the start-up code calls in this order
                                // before main, through gen.c's __atstrt
    FuncInfo *handlerP;         // the break handler's break-level copy, or
                                // NULL (#pragma interrupt).
                                // Under sbs16 it is the lowest channel's.
    int sbs16;                  // nonzero under #pragma sbs16, for the
                                // sixteen-channel break system
    FuncInfo *channelsPP[SBS_CHANNELS]; // under sbs16, each channel's
                                // handler as handlerP is, or NULL
    int sbsDisables;            // the program reaches sbs_disable()
    int breakOff;               // the break level reaches sbs_off(), so
                                // breaks can be held off by sbs.am1's
                                // __sboff
    int breakCopies;            // gen.c: the run-time sources both levels
                                // use, each renamed at break level (BRK_)
    // Recursion:
    int recursive;              // callgraph.c: some function is recursive,
                                // so the program has a stack
    int stackWords;             // #pragma stack's words, 0 for none named
    int stackBank;              // #pragma stack's bank, -1 for none named
    int stackSignals;           // #pragma stack's signals, so its words also
                                // hold the handlers' saved words
    SrcLoc stackLoc;            // where #pragma stack is
    int stackFirst;             // banks.c: the stack's first word, a 16-bit
    int stackSize;              // address, and its words
    // The heap, set aside only when the program reaches the table of its
    // runs, __c1_hruns, which malloc.c reads:
    int needHeap;               // callgraph.c: the table is reached
    int heapWords;              // #pragma heap's words, 0 for none named
    int heapAll;                // #pragma heap(all ...)
    int heapBank;               // #pragma heap's bank, -1 for none named
    SrcLoc heapLoc;             // where #pragma heap is
    int needHeapFault;          // fault.am1's __c1_heapfault is linked for
                                // -heapcheck's fault 7 (C1_HEAPFAULT)
    // Signals:
    int needSignal;             // the library's signal is reached, so the
                                // handlers and the raise points are linked
                                // (C1_SIGNAL)
    int needSigRaise;           // signal.am1 is linked
    int needSigDie;             // fault.am1's __c1_sigdie is linked for
                                // raise's faults 6 and 8 (C1_SIGDIE)
    int needSetjmp;             // setjmp.am1 is linked because setjmp or
                                // longjmp is reached, C1_LONGJMP marking
                                // longjmp
    int needAlarm;              // signal.am1's alarm is linked because alarm
                                // or setitimer is reached (C1_ALARM)
    int sigStackApart;          // callgraph.c: no handler can run while a
                                // recursive call is active, so the stack
                                // holds the larger of the recursion's words
                                // and a handler's saved words
} Program;

// The heap's words when no #pragma heap names them.
#define HEAP_WORDS 02000

// The run-time sources the break level gets a renamed copy of when main
// uses them too (gen.c, genBreakRename).
enum
{
    BRK_BLOCK = 01,             // block.am1
    BRK_LONG = 02,              // long.am1
    BRK_DISPLAY = 04,           // display.am1
    BRK_FLOAT = 010,            // float.am1
    BRK_FCONV = 020             // fconv.am1
};

// The sections of float.am1 a program uses (Program's needFloat), each
// with a separate C1_ name.
// FL_BASE, the loads, stores, add, subtract, negate and compare, is always
// there.
enum
{
    FL_BASE = 01,
    FL_MUL = 02,                // C1_FMUL
    FL_DIV = 04,                // C1_FDIV
    FL_F27 = 010,               // C1_F27, the float format
    FL_FROMI = 020,             // C1_FFROMI, from an integer
    FL_TOI = 040,               // C1_FTOI, to an integer
    FL_CONV = 0100,             // fconv.am1, the decimal conversions, whose
                                // functions the library calls (callgraph.c)
    FL_TOU = 0200,              // C1_FTOU, to an 18-bit unsigned
    FL_FROMUL = 0400,           // C1_FFROMUL, from a 36-bit unsigned long
    FL_TOUL = 01000,            // C1_FTOUL, to a 36-bit unsigned long
    FL_CVRD = 02000,            // C1_FCVRD, fconv.am1's read half
    FL_CVWR = 04000             // C1_FCVWR, fconv.am1's write half
};

// The run-time sections the device drivers reach, each with a separate C1_
// name in the run-time sources.
enum
{
    RT_TTYIO = 01,              // the typewriter whatever the console
    RT_PTPIO = 02,              // the punch
    RT_PTRIO = 04,              // the reader
    RT_DCSIO = 010,             // DCS2 channels by number
    RT_DCS0IO = 020,            // DCS2 line 0, the console's, from C
    RT_DRUMIO = 040,            // the raw drum, and the overlays' tracks
    RT_MTIO = 0100,             // the raw microtape, by mtblock.ac
    RT_FSIO = 0200,             // the file system's calls, by farjda into
                                // its library outside bank 0
    RT_PENAP = 0400,            // the pen's aperture (display.am1)
    RT_T340 = 01000,            // the Type 340's functions (display.am1)
    RT_FIOCODE = 02000,         // a FIODEC code typed as it is (console.am1)
    RT_HEAPFAULT = 04000,       // fault.am1's heap fault, not a driver's,
                                // an entry separate from abort
    RT_SIGDIE = 010000,         // fault.am1's raise fault, not a driver's,
                                // an entry separate from abort
    RT_T33 = 020000,            // the Type 33's functions (display.am1)
    RT_T33TAB = 040000,         // t33_putc, t33_puts and their glyph
                                // table (display.am1), with RT_T33
    RT_DISKIO = 0100000,        // the IBM 1301 disk's commands
    RT_ALARM = 0200000,         // signal.am1's alarm, not a driver's
    RT_DRUMTEXT = 0400000       // #pragma drumtext's fetch, with RT_DRUMIO
};

extern Program gProgram;

// main.c
int pkgPragma(SrcLoc loc, const char *textP);

// callgraph.c
void progAddUnit(Node *unitP, int fileIndex, int isLibrary);
void progAddPackageUnit(Node *unitP, int fileIndex, const char *packageP);
const char *progPackageOf(int fileIndex);
void progLink(void);
void progEachOwnUnit(void (*visitP)(Node *itemsP));
void progEachPackageUnit(void (*visitP)(Node *itemsP));
FuncInfo *progFuncByLabel(const char *labelP);
int progIsLibraryFile(int fileIndex);
FuncInfo *progCallee(Node *callP, int fileIndex);
int progIsVaStart(Node *callP);
int progIsCaller(Node *callP);
int progIsBuiltinCall(Node *callP);
int progIsSetjmp(Node *callP);
int progIsVariadicCall(FuncInfo *calleeP, Node *callP);
const char *progSymLabel(Symbol *symP, int fileIndex);
int progIsStatic(Symbol *symP);
DataInfo *progDataOf(Symbol *symP, int fileIndex);
int progIsPtrCall(Node *callP);
Type *progCallType(Node *callP);
int progPtrTarget(FuncInfo *fnP, Type *callTypeP);
const char *progEntryLabel(FuncInfo *fnP);
const char *progEntryOf(Symbol *symP, int fileIndex);
int progArgSlots(Type *fnTypeP, int count);
int progNamesAny(const char *const *namesPP);
int progOwnNamesAny(const char *const *namesPP);
int progUsesLong(void);
int progUsesFloat(void);
int progPragma(SrcLoc loc, const char *textP);
int progArgsPragma(const char **promptPP, SrcLoc *locP);
int progEnvOption(const char *textP);
void progEnvClose(void);
char *progEnvInit(void);
void progEnvCheck(void);
int progEnvLineMay(void);
int progEnvLine(void);
int lexPragmaLiteral(const char *pP, unsigned short *outP, const char **endPP);
void progAtStartCheck(void);
int progIsAtStart(const FuncInfo *fnP);
int progHasHandler(void);
int progIsHandler(const FuncInfo *fnP);
void progSbs16Check(void);
FuncInfo *progCalleeAt(Node *callP, FuncInfo *callerP);
int progNoReturnLabel(const char *labelP);
// While gProgNoReturn is set, the functions that never return are found.
// -fno-noreturn clears it.
// gProgNoReturnAll is a control that takes a function of the program's
// files that calls exit, _Exit or abort on any one path as never returning.
// While gProgJumpsAway is set, progNoReturnLabel also takes longjmp, and each
// function that ends in it, as never returning.
// Only the uninitialized warning sets it, and the optimizer takes longjmp as
// returning.
extern int gProgNoReturn;
extern int gProgNoReturnAll;
extern int gProgJumpsAway;
int progSameCycle(FuncInfo *callerP, FuncInfo *calleeP);
Node *progBlockRef(FuncInfo *fnP, Symbol *symP, Type *typeP, SrcLoc loc);
extern int gProgSharedActivation;   // a test fault in which no variable
                                    // moves to an activation block, and the
                                    // active calls share its frame word
// The write summaries.
// -fno-summaries clears gProgSummaries, and every call is then taken as
// writing all it may, as at -O0.
// -fcontrol-summary-own-only leaves each summary's callees out.
extern int gProgSummaries;
extern int gProgSummaryOwnOnly;
void progSummariesReset(void);
void progSummaryOwn(FuncInfo *fnP);
void progSummaryJoin(FuncInfo **membersPP, int count);
const WriteSummary *progSummaryOf(const char *labelP);
FuncInfo *progFuncInC(const char *labelP);
unsigned progTextHash(const char *textP);
int progSummaryWrites(const WriteSummary *sP, const char *baseP, int runtime);
void progSummaryDumpWrite(FILE *outP);
// The constant parameters and results, found with the summaries.
// -fcontrol-const-param-any takes a parameter one call stores a constant in
// as that constant.
extern int gProgConstParamAny;
void progCallsReset(void);
void progNoteCall(FuncInfo *calleeP);
void progNoteArg(FuncInfo *calleeP, int k, int isConst, unsigned long bits);
void progConstDecide(FuncInfo *fnP);
int progParamBits(const char *labelP, int k, unsigned long *bitsP);
void progConstDone(FuncInfo *fnP);
int progResultBits(const char *labelP, unsigned long *bitsP);
int progWordUnread(const char *baseP);

// devices.c
int devPragma(SrcLoc loc, const char *textP);
int devTmpdirPragma(SrcLoc loc, const char *textP);
int devFormatsPragma(SrcLoc loc, const char *textP);
int devFormatsAll(void);
int devConsolePragma(SrcLoc loc, const char *textP);
int devNoConsole(void);
int devAny(void);
void devCheck(void);
void devPackageDefines(void (*addArg)(const char *argP));
void devLibraryDefines(void (*addArg)(const char *argP));
int devFsNamed(void);
void devFsLibrary(FILE *outP);
void devFsDefines(FILE *outP);

// negzero.c
// A static scalar whose address no file takes, and a static array whose
// name is only subscripted, are judged by their stores alone.
// -fno-negzero-own clears gNzOwn.
// gNzStaticClean and gNzArrayClean are controls that take every static
// scalar, or every static array, of the program's files as never -0.
// Above -O0, a conversion to int is judged by whether its value may be all
// ones, an unsigned's by a separate flag.
// -fno-negzero-conv clears gNzConv.
// Above -O0, a struct member's read is judged by separate flags, set by
// every store to that member of that struct type, unless its word escapes.
// -fno-negzero-member clears gNzMember.
// Above -O0, a | or ^ of two words whose sign bits are known clear is never
// -0.
// -fno-negzero-sign clears gNzSign.
extern int gNzOwn;
extern int gNzConv;
extern int gNzMember;
extern int gNzSign;
extern int gNzStaticClean;
extern int gNzArrayClean;
void nzAnalyze(void);
int nzMay(FuncInfo *fnP, Node *nP);
int nzSymMay(FuncInfo *fnP, Symbol *symP);

// layout.c
int layoutWords(Type *typeP);
int layoutSupported(Type *typeP);
const char *layoutName(FuncInfo *fnP, Symbol *symP);
void layoutNameAs(FuncInfo *fnP, Symbol *symP, const char *wordP);
void layoutMarkInlined(FuncInfo *fnP, int from);
const char *layoutParam(FuncInfo *fnP, int index);
const char *layoutParamWord(FuncInfo *fnP, int index);
const char *layoutLocalWord(FuncInfo *fnP, int index);
int layoutNameTail(const char *pP);
const char *layoutTemp(FuncInfo *fnP, int index);
const char *layoutBlock(FuncInfo *fnP, int words, const char *commentP);
const char *layoutString(StrLit *strP);
const char *layoutFiodec(StrLit *strP);
const char *layoutType340(StrLit *strP);
void layoutStringAddr(StrLit *strP, char *textP, size_t size);
int layoutStringsMerge(void);
void layoutStringsUnmerge(void);
int layoutStringTail(const char *labelP, const char **rootPP, int *offsetP);
void layoutStringOwn(const char *labelP);
int layoutStringsSaved(int *tailsP);
int layoutTailText(const char *textP, char *outP, size_t size, const char **badPP);
void layoutStringsEnterData(void);
void layoutStringsTailData(int rewrite);
TaBits layoutPtrConvBits(ConvKind kind, TaBits bits);
int layoutAddrConst(FuncInfo *fnP, int fileIndex, Node *nP, char *textP, size_t size);
int layoutObjectAddr(FuncInfo *fnP, int fileIndex, Node *nP, int byte, char *textP, size_t size);
void layoutInitItems(InitItems *itemsP, Type *typeP, Node *initP, int offset);
DataInfo *layoutStaticLocal(Symbol *symP, Node *initP, int fileIndex);
void layoutWriteFrame(FILE *outP, FuncInfo *fnP);
void layoutWriteSlots(FILE *outP, const FrameSlot *slotsP, int count, int size, const char *movedP);
void layoutWriteEntryWords(FILE *outP, FuncInfo *fnP);
void layoutWriteData(FILE *outP, int restartable);
void layoutWriteStrings(FILE *outP);
void layoutResetFunction(FuncInfo *fnP);
void layoutForgetNames(FuncInfo *fnP);
void layoutRestoreNames(FuncInfo *fnP);
int layoutFrameWords(FuncInfo *fnP);
DataInfo *layoutStatics(void);
int layoutDataReady(DataInfo *dP);
const char *layoutDataWord(DataInfo *dP, int i);
int layoutStringCount(void);
void layoutStringInfo(int index, const char **labelPP, int *wordsP);
void layoutWriteString(FILE *outP, int index);
void layoutWriteDataLabel(FILE *outP, DataInfo *dP);

// gen.c
// Each test fault is a deliberate fault that proves a test can fail.
// Each -fno- option clears its flag, and its comment says what the code
// does then.
extern int gGenSwapSub;     // a test fault, every subtract made an add
extern int gGenShareBreak;  // a test fault, the break handler sharing main's
                            // functions and run-time words, no copies
extern int gGenRestartable; // -restartable, initialized data restored at start
extern int gGenStackCheck;  // -stackcheck, each push checks the stack's end
extern int gGenFpCheck;     // -fpcheck, a floating error condition stops
extern int gGenNoSave;      // a test fault, a call in a cycle saving only
                            // the callee's return address
extern int gGenRestoreResult;   // a test fault, a struct result's block
                                // restored with the frame
extern int gGenAsmClear;   // a test fault, a flag clear written after
                            // each __asm block, where c1 writes nothing
extern int gGenTailInCycle; // a test fault, a tail call to another member
                            // of the caller's cycle made unsaved
extern int gGenPushLive;    // -fno-push-live, a push of a member of a
                            // cycle saving its whole frame, and no call to
                            // another member a tail call
extern int gGenNoCycleTemp; // a test fault, a self call's parallel move
                            // breaking a cycle without its temporary
extern int gGenNoNormalize; // a test fault, a value that may be -0 tested
                            // and compared without its add [0], and a
                            // long's truth without its __lnz
extern int gGenUnsAsInt;    // a test fault, every unsigned operation
                            // written as the int one
extern int gGenNoOvClear;   // a test fault, a signed + or - leaving the
                            // overflow flag as it set it
extern int gGenULongAsLong; // a test fault, every unsigned long operation
                            // written as the long one
extern int gGenLongZeroLow; // a test fault, a long tested against 0 by its
                            // low word alone
extern int gGenJda;         // -fno-jda, no entry taking its first argument
                            // by jda
extern int gGenJdaFirstEarly;   // a test fault, a jda callee's first
                                // argument stored before the others are
                                // computed, so an inner call may overwrite it
extern int gGenJdaPtrNoStore;   // a test fault, a run-time routine's pointer
                                // entry not storing its jda entry's word
extern int gGenFcvCopyBank0;    // a test fault, the break level's copy of
                                // the decimal conversions pasted with its
                                // two addresses bank 0's, in whatever bank
                                // it is in
extern int gGenHomeBank0;   // a test fault, the run-time of a program with a
                            // home bank pasted with its own addresses bank
                            // 0's
extern int gGenHomeNoExchange;  // a test fault, the home bank's addresses
                                // written in bank 0 for the code of another
                                // bank
extern int gGenNoSigSave;   // a test fault, a signal handler's call pushing
                            // only signal.am1's words
extern int gGenNoTagPops;   // a test fault, longjmp setting __stp back
                            // without copying the pushed runs back
                            // (C1_LJNOPOP)
extern int gGenNoOvActive;  // a test fault, longjmp leaving the overlay
                            // manager's ovActive as it is (C1_LJNOOV)
extern int gGenNoReload;    // a test fault, no overlay written reloadable
extern int gGenNoSkipRewrite; // a test fault, a skip before an overlay call
                            // written as it stands and not refused, so it
                            // passes over the call's first word only
extern int gGenNoSigAct;    // a test fault, longjmp leaving __sigact as it
                            // is (C1_LJNOSIG)
extern int gGenDcsPutBlind; // a test fault, a DCS2 send on a connected line
                            // ignoring a failure (C1_CTL_DCSPUT_BLIND)
extern int gGenNoAlarmWait; // a test fault, the console's read waits not
                            // testing the alarm, C1_ALWAIT left undefined
extern int gGenIntrWriteCtl;   // a test fault in the ^C at a console write
                                // (C1_INTRW), one of INTRW_CTL_
#define INTRW_CTL_NONE 0        // none
#define INTRW_CTL_OFF 1         // C1_INTRW never defined
#define INTRW_CTL_ALL 2         // defined though console_getc is reached
#define INTRW_CTL_DROP 3        // a char other than ^C dropped, not held
                                // (C1_CTL_IWDROP)
extern int gGenInlineStaticCopy;    // a test fault, each inlined body of a
                                    // callee given a separate copy of the
                                    // callee's static locals
extern int gGenStrTails;    // -fno-str-suffix, no string literal sharing
                            // another's words
extern int gGenStrTailOffByOne; // a test fault, the code naming a tail one
                                // char past its place in its root
extern int gGenDivPow2;     // -fno-div-pow2, / and % by a constant power
                            // of two going through div
extern int gGenDivPow2NoZero;   // a test fault, a signed / by a power of
                                // two leaving its sar's -0, as in -1 / 4
extern int gGenDivConst;    // -fno-div-const, / by any other constant
                            // going through div
extern int gGenDivConstNoZero;  // a test fault, the multiply's add [0]
                                // left out, so -1 / 3 is -0
extern int gGenDivConstMLess;   // a test fault, the multiplier one less
                                // than the search's
extern int gGenDivShare;    // -fno-div-share, a / and a % of the same
                            // operands each having a separate div
extern int gGenDivShareStore;   // a test fault, a / and % sharing their div
                                // across a store to the dividend or divisor
extern int gGenSkipCombine; // -fno-skip-combine, a comparison keeping its
                            // turned difference and sign skip
extern int gGenSkipNoZero;  // a test fault, a <='s combined skip losing
                            // sza, so a difference of +0 is taken as above 0
extern int gGenEqConst;     // -fno-eq-const, a compare with a nonzero
                            // constant keeping its add [0]
extern int gGenEqDropZero;  // a test fault, the add [0] going before a
                            // compare with 0 also, so -0 == 0 is false
extern int gGenEqSwap;      // -fno-eq-swap, == and != keeping a computed
                            // right operand in a temporary
extern int gGenElemOperand; // -fno-elem-operand, an element as an
                            // operation's right operand loaded and stored
                            // first
extern int gGenElemOverCall;    // a test fault, the element read after a
                                // left operand that calls
extern int gGenVolatilePtrUnkept;   // a test fault, a read through a pointer
                                    // to volatile, of an array of volatile's
                                    // element and of a volatile member not
                                    // KEEP
extern int gGenByteConst;   // -fno-byte-const, a char at a byte address
                            // known when compiling reached as one at any
                            // other
extern int gGenByteConstSwap;   // a test fault, such a char taken from the
                                // word's other half
extern int gGenRoundOnce;   // -fno-round-once, a value already a float's
                            // rounded to float again
extern int gGenRoundDropAll;    // a test fault, no __frnd written
extern int gGenRoundPairAny;    // a test fault, opt.c's roundPair deleting
                                // a __frnd before any float.am1 routine
extern int gGenFloatSign;   // -fno-float-sign, a floating value's sign and
                            // zero tested by the package, not by its words
extern int gGenFsignWrongWord;  // a test fault, a double's first word
                                // tested, not its middle one
extern int gGenFloatCopy;   // -fno-float-copy, a floating value copied
                            // from one object to another through FA
extern int gGenFloatCopyShort;  // a test fault, such a copy leaving its
                                // last word out
extern int gGenFloatReload; // -fno-float-reload, FA loaded with the object
                            // just stored from it
extern int gGenFloatReloadAny;  // a test fault, a load after a store
                                // deleted whatever it names
extern int gGenFloatPtr;    // -fno-float-ptr, a floating operand whose
                            // address is computed, and a compound
                            // assignment's object, moved through FA
extern int gGenFloatInline; // -fno-float-inline, a double named in memory
                            // loaded and stored by __fld and __fst under
                            // -O also
extern int gGenVarShift;    // -fno-varshift, a shift by a count not
                            // constant counting in AC, as at -O0, not by
                            // isp
extern int gGenVarShiftOffByOne;    // a test fault, such a shift taking one
                                    // turn less
extern int gGenLmodPow2;    // -fno-lmod-pow2, a long's or an unsigned
                            // long's % by a constant power of two calling
                            // __lmod or __lumod
extern int gGenLmodPow2And; // a test fault, a long's % by 2^k taken as its
                            // low bits, as an unsigned long's is
extern int gGenLdivShare;   // -fno-ldiv-share, a long's / and % of the
                            // same operands each calling long.am1
extern int gGenLdivShareStale;  // a test fault, the two sharing one call
                                // across a store to the dividend or divisor
extern int gGenLdivShort;   // -fno-ldiv-short, a long division by a divisor
                            // within 17 bits calling the general entry
extern int gGenLdivShortAll;    // a test fault, every divisor taken as
                                // within 17 bits
extern int gGenLongSect;    // -fno-long-sect, long.am1 assembled whole
                            // above -O0 also
extern int gGenLongIo;      // -fno-long-io, a long.am1 call storing a's
                            // low word in __la1 itself above -O0 also
extern int gGenFloatFb;     // -fno-float-fb, a floating operation on a
                            // double in memory loading FB by __flb first
                            // above -O0 also
extern int gGenLongSign;    // -fno-long-sign, a signed long against 0
                            // calling __lcmp above -O0 also
extern int gGenLongWideMul; // -fno-long-widemul, a long product of two
                            // widened ints calling __lmul above -O0 also
extern int gGenLongMulPow2; // -fno-long-mul-pow2, a long's or an unsigned
                            // long's product by a constant power of two
                            // calling __lmul or __lumul above -O0 also
extern int gGenLongMulPow2Zero; // a test fault, a long's product by 2^k
                                // leaving a -0 operand -0
extern int gGenRtSect;      // -fno-rt-sect, the console's, DCS2's, the
                            // typewriter's, float.am1's and fconv.am1's
                            // parts linked whole above -O0 also, and the
                            // sections read from every reachable function
extern int gGenDropUnnamed; // -fno-drop-unnamed, a function no written code
                            // names kept above -O0 also, unless inlined at
                            // every call
extern int gGenPartStore;   // -fno-part-store, a store of a word's low 12 bits
                            // or high 6 merged into the word above -O0 also,
                            // not made by dap or dip
extern int gGenPartStoreSwap; // -fcontrol-part-store-swap, dip written for
                            // dap and dap for dip, which is wrong
extern int gGenPlusOne;     // -fno-plus-one, x = x + 1 and x += 1 written as
                            // an add above -O0 also, not as the idx of ++x
extern int gGenPlusOneUns;  // -fcontrol-plus-one-unsigned, an unsigned's made
                            // idx too, which is wrong from 0777777
extern int gGenPartMask;    // -fno-part-mask, x = (x & 0770000) | y and its
                            // kind merged into the word above -O0 also, not
                            // made by dap or dip
extern int gGenPartMaskInt; // -fcontrol-part-mask-int, a plain int's made dap
                            // or dip too, which is wrong for a negative one
extern int gGenShortTurn;   // -fno-short-turn, a rotate of 10 to 17 places, a
                            // shift by a constant above 9 among them, turning
                            // that way in two instructions, not the other way in one
extern int gGenShortTurnSame; // -fcontrol-short-turn-same, such a rotate
                            // turned the same way by 18 minus its count,
                            // which is wrong

// Nonzero when the expression reads or writes a volatile object, through a
// pointer, an element or a member included.
// Its instructions are then KEEP, and loops.c hoists no load of it.
int genHasVolatile(const Node *nP);

// A / by a constant d as a multiply, from the dividend n in AC, as
//     sar pre, add [1] when down, mul [m], sar s, add [0] when addZero.
// mul leaves the sign and floor(|n| * m / 2^17) in AC, so the sar s
// truncates the magnitude of n * m / 2^(17 + s) toward 0, as C's / does.
// down applies m = floor(2^(17 + s) / d) to n + 1, n 0 or more.
typedef struct DivConstForm
{
    int pre;                    // the sar's places before, d's factor 2^pre
    int down;                   // the round-down form, add [1] first
    long m;                     // the multiplier, 1 to 0377777
    int s;                      // the sar's places after
    int addZero;                // a -0 quotient made +0
    int words;                  // its instructions and pool words
    int time;                   // its microseconds
} DivConstForm;

// Finds the form for n / d, n from lo to hi, at the level's choice, which at
// -O is the fastest, else the fewest words.
// It must be faster than the div it replaces, whose code after n is in AC
// takes divWords words, pool words among them, and divTime us, and at the
// default and -Os no larger.
// Returns 0 when there is none, at -O0 and under -fno-div-const.
int genDivConstForm(long d, long lo, long hi, int divWords, int divTime, DivConstForm *fP);

// Nonzero when the pointer entry of the run-time routine fnP stores its
// parameter k from __args.
// genWritePtrEntries and interp.c's map of it both use it.
int genPtrEntryStores(const FuncInfo *fnP, int k);

// The optimization level.
// -O0 is the unoptimized code, the default every change no worse in time
// or words, -O the default and the speed choices, -Os the default and the
// space choices.
enum
{
    OPT_O0,
    OPT_DEFAULT,
    OPT_SPEED,
    OPT_SPACE
};
extern int gGenOpt;

// A value's run, the instructions genExpr wrote for one expression of a
// one-word type whose value it left in AC, those after beforeP up to lastP,
// for the common subexpressions.
// Each function's runs are recorded as it is generated, the last first.
// A run in an inlined body has its callee's nodes, the same for every body
// of the callee, so it keeps the words its variables had in that body,
// symsPP[i]'s in namesPP[i].
typedef struct GenRun
{
    Node *nodeP;
    Insn *beforeP;
    Insn *lastP;
    const Symbol **symsPP;
    const char **namesPP;
    int names;
    int changed;                // its code no longer computes its value, by
                                // a fold across its edge (opt.c's
                                // runsSplit) or the dead code (runsDying),
                                // so it is not a run
    struct GenRun *nextP;
} GenRun;
const GenRun *genRuns(void);
void genRunChanged(const GenRun *rP);
void genRunsRestore(const char *changedP);

// A loop statement as genLoop wrote it, its node and its labels, the
// body's first, the step's (continue's), the test's and the one after the
// loop (break's).
// The test sits after the body, a while and a for entered by a jmp to it.
// Each function's loops are recorded as it is generated, the last first.
typedef struct GenLoop
{
    Node *nodeP;
    const char *bodyP;
    const char *stepP;
    const char *testP;
    const char *endP;
    struct GenLoop *nextP;
} GenLoop;
const GenLoop *genLoops(void);
const char *genNewLabel(void);
const char *genNewTemp(void);
int genDropTemp(const char *nameP);
int genTempCount(void);
void genTempReset(int count);
int genResultInAc(void);
FuncInfo *genCurrent(void);

// The start-up console, -console's choice.
// CONS_AUTO lets sense switch 6 choose.
enum
{
    CONS_AUTO,
    CONS_PUNCH,
    CONS_TTY,
    CONS_DCS
};
extern int gGenConsole;
extern int gGenConsoleGiven;    // -console was given
void genFunction(FuncInfo *fnP);
int genAll(void);
int genAgainForBanks(void);
int genAgainForZero(void);
void genNoteStaticPtr(void);
void genJdaEntries(void);
void genParkLate(void);
int genPasteRuntime(FILE *outP, const char *dirP, const char *fileP);
void genFconvDefines(FILE *outP);
int genPasteBank0Runtime(FILE *outP, const char *runtimeDirP);
void genSetFcvBank(int bank);
void genSetFcvBreakBank(int bank);
int genPasteFcvBreakCopy(FILE *outP, const char *runtimeDirP);
int genSigSaveWords(void);
int genStackNeed(int recursionWords);
int genSigTableWords(void);
void genSetSigTableBank(int bank);
int genSigTableBank(void);
int genSigTableZero(int *funcsP);
void genWriteSigTable(FILE *outP, int bank);
void genWritePtrEntries(FILE *outP);
void genWriteAtStart(FILE *outP);
void genWriteHeader(FILE *outP, const char *titleP);
void genWriteBreakVector(FILE *outP);
extern const char *gGenRuntimeDirP;  // the run-time sources, set before genAll
int genProgram(FILE *outP, const char *titleP, const char *runtimeDirP);

// inline.c
// The inlined bodies one function's code may nest.
// inline.c chooses no call past it, and gen.c's genInlineBody stops at it
// as a guard.
#define INLINE_DEPTH_MAX 64
extern int gInline;         // -fno-inline clears it
extern long gInlineLimit;   // -inline-limit, the words no caller grows past
struct Mark;
void inlineReset(void);
void inlineAllow(int on);
int inlineCan(void);
int inlineAllowed(void);
int inlineMade(void);
int inlineChoose(FuncInfo *fnP);
int inlineAt(Node *callP, FuncInfo *calleeP);
const struct Mark *inlineNext(const struct Mark *afterP, FuncInfo **callerPP, FuncInfo **calleePP);
void inlineSized(FuncInfo *fnP);
void inlineDrop(void);
void inlineDumpWrite(FILE *outP);
int inlineCodeWords(const Insn *codeP);

// pfsplit.c
extern int gPfSplit;        // the program's literal-format calls are split
extern int gPfSplitAllowed; // -fno-printf-split clears it
extern int gPfSplitNoWidth; // -fcontrol-split-no-width
extern int gPfPrecOff;      // -fcontrol-no-pf-prec
extern int gPfFlagsOff;     // -fcontrol-no-pf-flags
int pfSplitCandidates(void);
void pfSplitRewrite(void);
const char *pfSplitCallName(SrcLoc loc);
int pfFormatsC99(void);
int pfFormatsPrec(void);
int pfFormatsFlags(void);
void pfRedirectPutchar(void);

// gen.c: a rotate by a count not constant made a call
void genRotateCalls(Node *itemsP);
// gen.c: a line of an __asm outside a function
const char *genAsmText(const char *codeP, size_t len, const char *blockP, Node **identPP, AsmUse **usesPP, int fileIndex, SrcLoc loc);

// banks.c
// The banks of the emulator's 64K words, the most -banks allows.
#define MAX_BANKS 16
extern int gBankCount;      // the banks the program can use, the smaller
                            // of -banks and #pragma banks
extern int gBankOption;     // -banks' count, 0 when it is not given
extern int gBankSpread;     // -spread, every function in a separate bank
extern int gHomeBank;       // the bank, 1 or more, the program starts in,
                            // 0 without a home bank, when it starts in
                            // bank 0
extern int gBankMap;        // -map, reporting each bank's contents
extern int gBankFill;       // bank 0's free room filled, cleared by
                            // -fno-bank0-fill
extern int gBankFillGroups; // the fill moving a group of functions that
                            // gain together, cleared by -fno-fill-groups
void bankPragma(SrcLoc loc, int bank);
void bankCountPragma(SrcLoc loc, int count);
void bankCountJoin(void);
const char *bankCountSource(void);
const char *bankCountSetting(void);
void bankHomeOption(int bank);
void bankHomePragma(SrcLoc loc, int bank);
int bankHomeJoin(void);
void bankHomeCheck(void);
int bankInProgram(long bank);
int bankLasting(long bank);
const char *bankRange(long bank);
int bankNumber(int bank);
int bankMayTake(int bank);
int bankOthers(void);
const char *bankHomeText(const char *labelP);
void bankWriteHomeCode(FILE *outP, Insn *firstP);
const char *bankHomeWord(const char *textP);
int bankFilesRead(void);
int bankForced(void);
int bankPinned(FuncInfo *fnP);
int bankPlan(void);
int bankPlanCheck(void);
int bankPlace(int bytesWords, int fsWords, int fcvWords, int zeroHighest);
int bankOpenWanted(void);
int bankPlaceMeasure(void);
int bankPlaceOpen(int highest);
int bankOpenHolds(int highest);
int bankOpenEnd(int held);
int bankWrite(FILE *outP, const char *titleP, const char *runtimeDirP);
int bankFillMay(void);
int bankFillWanted(void);
void bankMap(int bank0Words);
int bankZeroPlace(void);
void bankWriteHeapTable(FILE *outP);
int bankSkipRewritten(FuncInfo *fnP, Insn *iP, int prevSkips);
void bankWriteZeroTail(FILE *outP);
void bankHeapMap(FILE *outP);
void bankHeapCheck(const int *highestP);
int bankHeapWords(const int *highestP);
int bankUnitBank(void);
extern int gBankOpenGuess;  // a test fault, words added to bank 0's
                            // measured room when it is opened,
                            // -fcontrol-open-guess
extern int gBankDtStamp;    // a test fault, the drum text's check expecting
                            // the wrong overlay, -fcontrol-dtstamp
int bankDrumTextPack(StrLit **textsPP, int count, TaBits *marksP, SrcLoc *locsP);
int bankDrumText(void);
int bankDrumTextWindow(int *bankP, int *firstP, int *lastP);
void bankDrumTextZero(void);
int bankZeroEnd(void);
int bankZeroWords(void);
void bankWriteDrumTextZero(FILE *outP);
void bankWriteZeroTableDefines(FILE *outP);
void bankDrumTextZeroMap(void);

// rtmap.c: -map's run-time section, read from am1 -l's listing and origin
// map
typedef struct RtMap RtMap;
RtMap *rtmapRead(const char *am1P, const char *lstP, const char *mapP, const char *runtimeDirP, const char *libDirP);
int rtmapBank0Words(const RtMap *mP);
void rtmapWrite(FILE *outP, const RtMap *mP);

// overlays.c
int ovlPragma(SrcLoc loc, const char *textP);
int ovlDeclared(void);
int ovlUsed(void);
void ovlCheck(void);
const char *ovlCallText(FuncInfo *callerP, FuncInfo *calleeP);
Window *ovlWindows(void);
Overlay *ovlOverlays(void);
const char *ovlDrumReserve(void);
int ovlAutomatic(void);
void ovlAutoReset(void);
int ovlPartition(void);
int ovlNeedTwoWindows(void);
Window *ovlAddWindow(const char *nameP, int bank, int first, int last);
void ovlAssignWindows(Window *firstP, Window *secondP);
void ovlLoopWarnings(void);
int ovlNestDepth(void);
FuncInfo *ovlStubCallee(FuncInfo *callerP, FuncInfo *calleeP);
int ovlReloadable(Overlay *oP);
void ovlNestChecks(void);
void ovlMapNestLoads(void);
DtPlace *ovlDrumTextPlaces(void);

#endif
