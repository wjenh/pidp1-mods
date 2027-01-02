// gen.c - c1's code generator.
// It writes the checked tree of each reachable function as PDP-1 code, for
// an accumulator machine, and the one am1 file holding the whole program.
//
// An expression's value ends in AC.
// A binary operator whose right operand is in a memory word applies that
// word directly.
// Such a word is a variable, a constant or a word a pointer variable points
// to.
// Any other right operand goes first into a frame temporary.
// Conditions compile to jumps, never to a value tested afterwards.
//
// The values are one word each.
// They are int, short and enum in ones' complement, unsigned in all 18 bits,
// a char and an object pointer.
// A char holds 0 to 0777, and a signed char uses all nine bits.
// An object pointer is a word address, or a byte address for a pointer to a
// character type or void.
// A char object outside an array has a separate word, its value in the low
// half.
// A char in an array is half a word, read and written by __ldb and __stb.
//
// AC and memory keep a -0 the bitwise operators make.
// Where a value, not its bits, is used, an add [0] makes it +0 first when
// negzero.c says it may be -0.
// A test, a comparison and a conversion to unsigned, char or a pointer use
// the value.
// The arithmetic operators leave no -0.
// An unsigned's 0777777 is a value, never made +0.
// The overflow flag is clear between operations.
// The unsigned sequences clear what they set, the comparisons' szo what
// their subtract sets, and a signed + or - is followed by a clear, since an
// int overflow C leaves undefined must not reach a later comparison's szo.
// Pointer arithmetic needs no clear, since within C's rules it never
// overflows.
//
// A struct or union value is handled by its address.
// An expression of struct type leaves the word address of its words in AC,
// and assignment, arguments, results and initializers copy the words.
// A struct result goes to a block in the caller's frame, whose address the
// caller passes as the hidden parameter F<n>p0.
//
// The caller stores variable arguments one word each, in a block of its
// frame made for the call, and passes the block's word address in the
// callee's hidden last parameter, F<n>p<k+1> for k parameters.
// The built-in __va_start() reads that word back.
//
// A function pointer's value is the 16-bit address of its function's
// pointer entry, F<n>i, which a function whose address is taken has before
// its ordinary entry.
// A call through a pointer stores its arguments in __args, in bank 0, and
// does jsp i through the pointer.
// The pointer entry copies them into the frame and joins the ordinary entry.
// A run-time function's entry, __<name>_i, is written with __args
// (genWritePtrEntries).
//
// A long or unsigned long is two words, its high word in AC and its low
// word in IO while it is a value, in two consecutive words in memory.
// Bitwise operators, complement, constant shifts and conversions are
// inline.
// The rest call the run-time's long.am1 by jsp, with the operands in its
// words __la and __lb and the result back in AC and IO.
// A __word is one word of raw bits.
// No -0 is ever made +0 in it, and its shifts are logical.
//
// A float, double or long double is computed in float.am1's register FA,
// which holds a double's three words, as an int is in AC.
// FB holds a second operand.
// Each operation is a jsp into float.am1, with an operand in memory named
// by the word after the jsp.
// A right operand not in memory goes first into three temporaries, as a
// double.
// A float is rounded to its 27 bits where it is stored, converted, passed
// or returned.
// A floating constant's three words follow the function, after its jump
// tables.

#include <ctype.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include "am1unit.h"
#include "check.h"
#include "dataflow.h"
#include "factor.h"
#include "frames.h"
#include "gen.h"
#include "loops.h"
#include "opt.h"
#include "placed.h"
#include "types.h"

int gGenSwapSub = 0;
int gGenShareBreak = 0;
int gGenRestartable = 0;
int gGenStackCheck = 0;
int gGenFpCheck = 0;
int gGenNoSave = 0;
int gGenRestoreResult = 0;
int gGenAsmClear = 0;
int gGenTailInCycle = 0;
int gGenPushLive = 1;
int gGenNoCycleTemp = 0;
int gGenNoNormalize = 0;
int gGenUnsAsInt = 0;
int gGenNoOvClear = 0;
int gGenULongAsLong = 0;
int gGenLongZeroLow = 0;
int gGenJda = 1;
int gGenJdaFirstEarly = 0;
int gGenJdaPtrNoStore = 0;
int gGenFcvCopyBank0 = 0;
int gGenHomeBank0 = 0;
int gGenHomeNoExchange = 0;
int gGenNoSigSave = 0;
int gGenNoTagPops = 0;
int gGenNoOvActive = 0;
int gGenNoReload = 0;
int gGenNoSkipRewrite = 0;
int gGenNoSigAct = 0;
int gGenDcsPutBlind = 0;
int gGenNoAlarmWait = 0;
int gGenIntrWriteCtl = INTRW_CTL_NONE;
int gGenInlineStaticCopy = 0;
int gGenStrTails = 1;
int gGenStrTailOffByOne = 0;
int gGenDivPow2 = 1;
int gGenDivPow2NoZero = 0;
int gGenDivConst = 1;
int gGenDivConstNoZero = 0;
int gGenDivConstMLess = 0;
int gGenDivShare = 1;
int gGenDivShareStore = 0;
int gGenSkipCombine = 1;
int gGenSkipNoZero = 0;
int gGenEqConst = 1;
int gGenEqDropZero = 0;
int gGenEqSwap = 1;
int gGenElemOperand = 1;
int gGenElemOverCall = 0;
int gGenVolatilePtrUnkept = 0;
int gGenByteConst = 1;
int gGenByteConstSwap = 0;
int gGenRoundOnce = 1;
int gGenRoundDropAll = 0;
int gGenRoundPairAny = 0;
int gGenFloatSign = 1;
int gGenFsignWrongWord = 0;
int gGenFloatCopy = 1;
int gGenFloatCopyShort = 0;
int gGenFloatReload = 1;
int gGenFloatReloadAny = 0;
int gGenFloatInline = 1;
int gGenFloatPtr = 1;
int gGenVarShift = 1;
int gGenVarShiftOffByOne = 0;
int gGenLmodPow2 = 1;
int gGenLmodPow2And = 0;
int gGenLdivShare = 1;
int gGenLdivShareStale = 0;
int gGenLdivShort = 1;
int gGenLdivShortAll = 0;
int gGenLongSect = 1;
int gGenLongIo = 1;
int gGenFloatFb = 1;
int gGenLongSign = 1;
int gGenLongWideMul = 1;
int gGenLongMulPow2 = 1;
int gGenLongMulPow2Zero = 0;
int gGenRtSect = 1;
int gGenDropUnnamed = 1;
int gGenPartStore = 1;
int gGenPartStoreSwap = 0;
int gGenPlusOne = 1;
int gGenPlusOneUns = 0;
int gGenPartMask = 1;
int gGenPartMaskInt = 0;
int gGenShortTurn = 1;
int gGenShortTurnSame = 0;
int gGenOpt = OPT_DEFAULT;
int gGenConsole = CONS_AUTO;
int gGenConsoleGiven = 0;

// The kinds of scalar value.
// Each is one word, but for the two-word long and unsigned long.
typedef enum ValClass
{
    VC_NONE,        // not a scalar class generated here
    VC_INT,         // int, short, enum
    VC_UNS,         // unsigned int, unsigned short
    VC_UCHAR,       // char, unsigned char
    VC_SCHAR,       // signed char
    VC_PTR,         // a pointer
    VC_WORD,        // __word: 18 raw bits
    VC_LONG,        // long: two words
    VC_ULONG        // unsigned long: two words, the top bit 0
} ValClass;

// Where an lvalue's object is.
typedef enum LvKind
{
    LV_DIRECT,      // a word an operand names, a variable or a constant address
    LV_INDIRECT,    // a word whose address is in the word named
    LV_BYTE,        // a char whose byte address is in the word named, or a
                    // pool constant
    LV_FIELD        // a bit-field holding part of the word wordKind and
                    // nameP name
} LvKind;

typedef struct LVal
{
    LvKind kind;
    const char *nameP;
    int temps;      // temporaries taken for the address
    LvKind wordKind;    // a field's word: LV_DIRECT or LV_INDIRECT
    Member *fieldP;     // the field
    int keep;       // a store leaves the value stored in AC, else AC is lost.
                    // Only a field's store tells the two apart.
    const char *byteWordP;  // the word of an LV_BYTE at a byte address
                            // known when compiling, else NULL
    int byteLow;            // that char is the word's low half
} LVal;

// A goto label of the current function and its am1 label.
typedef struct GotoLabel
{
    const char *nameP;
    const char *labelP;
    struct GotoLabel *nextP;
} GotoLabel;

// A case of a switch and the label of its code.
typedef struct CaseLabel
{
    Node *nodeP;
    const char *labelP;
    long long value;
} CaseLabel;

// The switch being generated, with its cases, its default's label, NULL
// when it has none, and the switch around it.
typedef struct SwitchGen
{
    CaseLabel *casesP;
    int count;
    int cap;
    const char *defaultP;
    struct SwitchGen *outerP;
} SwitchGen;

static FuncInfo *gFnP = NULL;
static int gTempDepth = 0;
static const char *gBreakP = NULL;
static const char *gContinueP = NULL;
static GotoLabel *gGotoP = NULL;
static SwitchGen *gSwitchP = NULL;
// Tail calls.
// Whether the statement genStmt is given is in tail position, the call that
// may be made a tail call, and whether it was.
static int gInTail = 0;
static Node *gTailCallP = NULL;
static int gTailMade = 0;
// The current function's tail calls to other members of its cycle, for
// -opt-counts.
static long gCycleTails = 0;
// The current function's comparisons written for a combined skip, for
// -opt-counts.
static long gSkipCombined = 0;
// The current function's add [0]s left out before a compare with a nonzero
// constant, == and != written with the simple operand second, and
// elements read as an operation's operand, for -opt-counts.
static long gEqConstDropped = 0;
static long gEqSwapped = 0;
static long gElemOperands = 0;
// The current function's entry store, dac F<n>r, and the label after it a
// self tail call jumps to, made by the first.
static Insn *gEntryP = NULL;
static const char *gBodyLabelP = NULL;
// The one exit of a function with an activation block, which releases the
// block.
// Every return jumps to it.
// NULL for any other function.
static const char *gBlockExitP = NULL;
// The file and line a source-line comment named last in the function.
static const char *gCmtFileP = NULL;
static int gCmtLine = 0;
// The current function's value runs (genExpr), the last first.
static GenRun *gRunsP = NULL;
// The current function's loop statements (genLoop), the last first.
static GenLoop *gLoopsP = NULL;
// Inlining.
// gSrcP is the function whose checked tree is being walked, gFnP itself or
// a callee inlined in it, whose file names its statics and whose -0 flags
// answer for its nodes.
// gInlP is the inlined body being generated, the innermost first, NULL in
// gFnP's code.
typedef struct InlineBody
{
    FuncInfo *calleeP;
    const char *endP;           // the label after the body, each return's jmp
    int jumps;                  // the returns' jmps to it
    Insn *lastJmpP;             // the last return's jmp, and the word before it
    Insn *beforeP;
    const char *p0P;            // for a struct result, the word holding its block's
                                // address
    struct InlineBody *outerP;
    int depth;
} InlineBody;
static FuncInfo *gSrcP = NULL;
static InlineBody *gInlP = NULL;
// Set while a function is generated again with its calls inlined, since its
// calls were noted for the constant parameters when it was first generated.
static int gNoteOff = 0;
// The count of static pointer words genAll's generation for bank 0 went
// through by an indirect, counted by pointerWordOf and, for the copy
// rename, by genNoteStaticPtr.
// With none, the code is the same for several banks, so genAgainForBanks
// keeps it.
static int gStaticPtrs = 0;
// Whether inlining was allowed when genAll last ran, for genAgainForBanks.
static int gGenAllowed = 1;
// The same for the inline loads and stores of doubles (optFloatAllow).
static int gGenFloatAllowed = 1;

static void genExpr(Node *nP, int want);
static void genCond(Node *nP, const char *labelP, int when);
static void genStmt(Node *nP);
static void genBinary(NodeKind kind, Type *typeP, Node *aP, Node *bP);
static void markAddr(void);
static void genStructExpr(Node *nP, int want);
static void genCall(Node *nP);
static void genObjectInit(Symbol *symP, Node *initP);
static void genLineComment(SrcLoc loc);

// Reports a construct c1 does not generate.
static void
unsupported(SrcLoc loc, const char *whatP)
{
    diagError(loc, "%s not supported", whatP);
}

// Returns the class of a value of the type.
static ValClass
valClass(Type *typeP)
{
    if( !typeP )
    {
        return VC_NONE;
    }
    typeP = typeUnqualified(typeP);
    switch( typeP->kind )
    {
    case TY_INT:
    case TY_SHORT:
    case TY_ENUM:
        return VC_INT;
    case TY_UINT:
    case TY_USHORT:
        return VC_UNS;
    case TY_CHAR:
    case TY_UCHAR:
    case TY_BOOL:
        return VC_UCHAR;
    case TY_SCHAR:
        return VC_SCHAR;
    case TY_POINTER:
        return VC_PTR;
    case TY_WORD:
        return VC_WORD;
    case TY_LONG:
        return VC_LONG;
    case TY_ULONG:
        return VC_ULONG;
    default:
        return VC_NONE;
    }
}

// Returns nonzero for the two-word classes.
static int
isPairClass(ValClass cls)
{
    return ( (cls == VC_LONG) || (cls == VC_ULONG) );
}

// Returns nonzero when nP's value is a long or an unsigned long.
static int
isPair(Node *nP)
{
    return ( nP && nP->typeP && isPairClass(valClass(nP->typeP)) );
}

// Returns nonzero when a value of the type is a 36-bit unsigned long, whose
// operations take long.am1's unsigned routines (C1_ULONG), and notes them
// as linked.
// The control switch -fcontrol-ulong-as-long writes them as the long ones.
static int
isULong(Type *typeP)
{
    if( (valClass(typeP) != VC_ULONG) || gGenULongAsLong )
    {
        return 0;
    }
    gProgram.needULong = 1;
    return 1;
}

// Reports a type c1 does not generate.
static void
reportType(SrcLoc loc, Type *typeP)
{
    if( typeIsStructOrUnion(typeP) )
    {
        unsupported(loc, "structs and unions are");
    }
    else
    {
        diagError(loc, "type '%s' is not supported", typeName(typeP));
    }
}

// Checks that an expression's type is one c1 generates.
// Returns nonzero when it is, and reports it otherwise.
static int
checkType(Node *nP)
{
    if( (valClass(nP->typeP) != VC_NONE) || (nP->typeP && typeIsFloating(typeUnqualified(nP->typeP))) )
    {
        return 1;
    }
    reportType(nP->loc, nP->typeP);
    return 0;
}

// Returns the element step of a pointer type, in chars for a byte address,
// in words for a word address.
static long
ptrScale(Type *pointerP)
{
int size;

    pointerP = typeUnqualified(pointerP);
    size = typeSize(pointerP->baseP);
    if( size <= 0 )
    {
        return 1;
    }
    if( typeIsByteAddressed(pointerP) )
    {
        return size;
    }
    return ( size / 2 );
}

// Returns nonzero when the type is stored in one char, a char of any
// signedness or a _Bool.
static int
isCharType(Type *typeP)
{
    return typeIsByte(typeUnqualified(typeP));
}

// Returns nonzero when the type is _Bool.
static int
isBoolType(Type *typeP)
{
    return ( typeUnqualified(typeP)->kind == TY_BOOL );
}

// Returns a new label of the current function.
static const char *
newLabel(void)
{
char *labelP;

    gFnP->labelCount++;
    labelP = treeAlloc(32);
    snprintf(labelP, 32, "F%dL%d", gFnP->number, gFnP->labelCount);
    return labelP;
}

// Returns the next free temporary.
// tempFree releases the temporaries, the last taken first.
static const char *
tempGet(void)
{
const char *nameP;

    gTempDepth++;
    nameP = layoutTemp(gFnP, gTempDepth);
    irNoteWord(nameP, NULL);
    return nameP;
}

// Releases the last temporary taken.
static void
tempFree(void)
{
    gTempDepth--;
}

// Returns a new label of the current function, for a pass on the IR that
// copies code holding labels, such as loops.c's invariant code.
const char *
genNewLabel(void)
{
    return newLabel();
}

// Returns a temporary of the current function past every one its code
// took, for a pass on the IR such as opt.c's common subexpressions.
// The temporary is never released.
const char *
genNewTemp(void)
{
const char *nameP;

    nameP = layoutTemp(gFnP, gFnP->tempCount + 1);
    irNoteWord(nameP, NULL);
    return nameP;
}

// Gives back the current function's last temporary, nameP, when opt.c's
// rewrites have left nothing naming it, so its frame does not hold it.
// Returns nonzero when it was the last and is gone.
int
genDropTemp(const char *nameP)
{
char last[64];

    snprintf(last, sizeof(last), "F%dt%d", gFnP->number, gFnP->tempCount);
    if( (gFnP->tempCount > 0) && (strcmp(last, nameP) == 0) )
    {
        gFnP->tempCount--;
        return 1;
    }
    return 0;
}

// Returns the current function's count of temporaries, for genTempReset.
int
genTempCount(void)
{
    return gFnP->tempCount;
}

// Resets the current function's count of temporaries to one genTempCount
// gave, with which opt.c gives back the temporaries of a loop rewrite it
// does not keep.
void
genTempReset(int count)
{
    gFnP->tempCount = count;
}

// Returns the current function's value runs, for opt.c.
const GenRun *
genRuns(void)
{
    return gRunsP;
}

// Marks one of the current function's runs changed, in GenRun's changed.
void
genRunChanged(const GenRun *rP)
{
GenRun *gP;

    for( gP = gRunsP; gP; gP = gP->nextP )
    {
        if( gP == rP )
        {
            gP->changed = 1;
        }
    }
}

// Puts back the changed marks of the current function's runs, one a run in
// genRuns' order, as opt.c's snapshot of the code saved them.
void
genRunsRestore(const char *changedP)
{
GenRun *gP;
int n;

    for( n = 0, gP = gRunsP; gP; gP = gP->nextP, n++ )
    {
        gP->changed = changedP[n];
    }
}

// Returns the current function's loop statements, for dataflow.c and
// loops.c.
const GenLoop *
genLoops(void)
{
    return gLoopsP;
}

// Returns the function being generated, or NULL between functions.
// The passes on the IR ask negzero.c about its variables, as dataflow.c's
// range facts do.
FuncInfo *
genCurrent(void)
{
    return gFnP;
}

// Returns nonzero when the current function returns nothing or one word in
// AC, so no caller reads IO after it returns.
int
genResultInAc(void)
{
Type *resultP;
int cls;

    resultP = gFnP->defP->typeP->baseP;
    if( typeIsVoid(resultP) )
    {
        return 1;
    }
    // A long's second word, a float and a struct's block are the only
    // results IO carries.
    cls = valClass(resultP);
    return ( (cls != VC_NONE) && !isPairClass(cls) );
}

// Notes that gFnP names symP in gSrcP's inlined body, so negzero.c asks
// gSrcP about it.
static void
noteOwner(Symbol *symP)
{
int i;

    for( i = 0; i < gFnP->inlineOwnerCount; i++ )
    {
        if( gFnP->inlineOwnersP[i].symP == symP )
        {
            return;
        }
    }
    if( gFnP->inlineOwnerCount >= gFnP->inlineOwnerCap )
    {
        gFnP->inlineOwnerCap = (gFnP->inlineOwnerCap * 2) + 16;
        gFnP->inlineOwnersP = realloc(gFnP->inlineOwnersP, (size_t)gFnP->inlineOwnerCap * sizeof(InlineOwner));
        if( !gFnP->inlineOwnersP )
        {
            diagFatal("out of memory");
        }
    }
    gFnP->inlineOwnersP[gFnP->inlineOwnerCount].symP = symP;
    gFnP->inlineOwnersP[gFnP->inlineOwnerCount].srcP = gSrcP;
    gFnP->inlineOwnerCount++;
}

// Returns the word of a variable in the current function (layoutName),
// recorded with its C object for the IR.
static const char *
nameOf(Symbol *symP)
{
const char *nameP;

    // A variable with linkage is named by the file of the code naming it,
    // an inlined callee's file in its body.
    if( progIsStatic(symP) )
    {
        nameP = layoutName(gSrcP, symP);
    }
    else
    {
        nameP = layoutName(gFnP, symP);
    }
    if( gInlP && (symP->isParam || progIsStatic(symP)) )
    {
        noteOwner(symP);
    }
    irNoteWord(nameP, symP);
    return nameP;
}

// Returns the word of parameter index of fnP (layoutParam), recorded.
static const char *
paramOf(FuncInfo *fnP, int index)
{
const char *nameP;

    nameP = layoutParam(fnP, index);
    irNoteWord(nameP, NULL);
    return nameP;
}

// Returns a new automatic block of the current function (layoutBlock),
// recorded.
static const char *
blockOf(int words, const char *commentP)
{
const char *nameP;

    nameP = layoutBlock(gFnP, words, commentP);
    irNoteWord(nameP, NULL);
    return nameP;
}

// Returns fmtP formatted with aP, in the compiler's memory.
static const char *
textOf(const char *fmtP, const char *aP)
{
char *textP;
size_t size;

    size = strlen(fmtP) + strlen(aP) + 8;
    textP = treeAlloc(size);
    snprintf(textP, size, fmtP, aP);
    return textP;
}

// Returns a pool literal holding an 18-bit pattern.
static const char *
literal(TaBits bits)
{
char *textP;

    textP = treeAlloc(16);
    snprintf(textP, 16, "[0%06llo]", (bits & 0777777));
    irNoteConst(textP, (unsigned long)(bits & 0777777));
    return textP;
}

// Returns the pattern of a value in a word, ones' complement for a
// negative.
static TaBits
bitsOf(long long value)
{
    if( value < 0 )
    {
        return ( (~(TaBits)(-value)) & 0777777 );
    }
    return ( (TaBits)value & 0777777 );
}

// Returns nonzero when a conversion of a value of class from to class to
// changes no bits.
static int
sameBits(ValClass from, ValClass to)
{
    if( from == to )
    {
        return 1;
    }
    // A __word converts by keeping its bits, but is never one of these.
    // A -0 int is made +0 where its value is used, a -0 __word never.
    switch( from )
    {
    case VC_UNS:
        return ( to == VC_INT );
    case VC_UCHAR:
        return ( (to == VC_INT) || (to == VC_UNS) );
    case VC_ULONG:
        return ( to == VC_LONG );
    default:
        return 0;
    }
}

// Returns the expression with the conversions that change no bits removed.
static Node *
strip(Node *nP)
{
    while( (nP->kind == N_CONV) || (nP->kind == N_CAST) )
    {
        if( (nP->op == CV_NONE) || (nP->op == CV_PTR) || (nP->op == CV_PTR2INT) )
        {
            nP = nP->aP;
        }
        else if( (nP->op == CV_INT) && sameBits(valClass(nP->aP->typeP), valClass(nP->typeP)) && (valClass(nP->typeP) != VC_NONE) )
        {
            nP = nP->aP;
        }
        else
        {
            break;
        }
    }
    return nP;
}

// Returns nonzero when nP is a constant of a one-word class, and puts its
// bits in *bitsP.
static int
constBits(Node *nP, TaBits *bitsP)
{
    nP = strip(nP);
    if( (nP->kind != N_CONST) || (valClass(nP->typeP) == VC_NONE) || isPair(nP) )
    {
        return 0;
    }
    *bitsP = (nP->bits & 0777777);
    return 1;
}

// Returns nonzero when nP is an integer constant, and puts its value in
// *valueP, a -0 as 0.
static int
constValue(Node *nP, long long *valueP)
{
    nP = strip(nP);
    if( (nP->kind != N_CONST) || !typeIsInteger(nP->typeP) || (valClass(nP->typeP) == VC_NONE) )
    {
        return 0;
    }
    *valueP = taToValue(typeTaKind(nP->typeP), nP->bits);
    return 1;
}

// Returns nonzero when the pointer expression is an address constant, and
// puts its am1 text in textP.
static int
addrConst(Node *nP, char *textP, size_t size)
{
    if( !typeIsPointer(nP->typeP) )
    {
        return 0;
    }
    return layoutAddrConst(gFnP, gSrcP->fileIndex, nP, textP, size);
}

// Returns nonzero when the value may be -0, as the function whose tree it
// is says.
// An inlined callee answers for its nodes.
static int
may(Node *nP)
{
    return nzMay(gSrcP, nP);
}

// Makes a -0 in AC +0, when the one-word value nP left there may be one.
static void
normalize(Node *nP)
{
    if( !isPair(nP) && may(nP) && !gGenNoNormalize )
    {
        emitOp("add", "[0]");
    }
}

static int isFloat(Node *nP);
static const char *operandOf(Node *nP);

// Returns nonzero when a value compared with nP, or less nP, needs no
// add [0].
// A nonzero constant differs from +0 and -0 alike, and (-0) - k is
// (+0) - k.
static int
constSpares(Node *nP)
{
long long value;

    return ( (gGenOpt != OPT_O0) && gGenEqConst && constValue(nP, &value) && (value != 0) );
}

// Returns constSpares(nP), and counts the add [0] nP's other operand xP
// would have taken.
static int
spareNormal(Node *xP, Node *nP)
{
    if( !constSpares(nP) )
    {
        return 0;
    }
    if( !isPair(xP) && may(xP) && !gGenNoNormalize )
    {
        gEqConstDropped++;
    }
    return 1;
}

// Returns nonzero when == or != takes nP's word as its operand with the
// other operand computed in AC, and counts it.
// nP is then simple and never -0, so the other operand needs no temporary.
static int
eqSwaps(Node *nP)
{
    if( (gGenOpt == OPT_O0) || !gGenEqSwap || isPair(nP) || isFloat(nP) || may(nP) || !operandOf(nP) )
    {
        return 0;
    }
    gEqSwapped++;
    return 1;
}

// Normalizes xP as normalize does, except where xP is compared with nP and
// spareNormal says it need not be.
static void
normalizeFor(Node *xP, Node *nP)
{
    if( !spareNormal(xP, nP) )
    {
        normalize(xP);
    }
}

// Returns a node for a value already in a memory word.
static Node *
operandNode(const char *nameP, Type *typeP, int mayNegZero, SrcLoc loc)
{
Node *nP;

    nP = treeNew(GN_OPERAND, loc);
    nP->nameP = nameP;
    nP->typeP = typeP;
    nP->op = mayNegZero;
    return nP;
}

// Returns the word a one-word scalar variable is in, or NULL when nP is not
// one.
static const char *
variableOf(Node *nP)
{
    if( (nP->kind == N_IDENT) && (nP->symP->kind == SYM_VAR) && (valClass(nP->symP->typeP) != VC_NONE) && !isPairClass(valClass(nP->symP->typeP)) )
    {
        return nameOf(nP->symP);
    }
    return NULL;
}

// Returns the word of a pointer variable that an indirect "i name" may go
// through, or NULL when nP is not one.
static const char *
pointerWordOf(Node *nP)
{
const char *nameP;

    if( (nP->kind == N_IDENT) && (nP->symP->kind == SYM_VAR) && !nP->symP->isParam && (progIsStatic(nP->symP) || (nP->symP->storage == SC_STATIC)) )
    {
        // For several banks only a frame word serves.
        // A static word may be in another bank, and an indirect reaches
        // only the current one, so its value is first copied to a
        // temporary.
        if( gProgram.multiBank )
        {
            return NULL;
        }
        nameP = variableOf(nP);
        if( nameP )
        {
            gStaticPtrs++;
        }
        return nameP;
    }
    return variableOf(nP);
}

// Returns the am1 operand naming nP's value in memory, or NULL for anything
// that must be computed.
// Such a value is a variable, a pooled constant, or a word at a constant
// address or through a pointer variable.
static const char *
operandOf(Node *nP)
{
TaBits bits;
char text[256];
const char *nameP;
const char *textP;

    nP = strip(nP);
    if( isPair(nP) )
    {
        return NULL;
    }
    if( nP->kind == GN_OPERAND )
    {
        return nP->nameP;
    }
    if( constBits(nP, &bits) )
    {
        return literal(bits);
    }
    if( addrConst(nP, text, sizeof(text)) )
    {
        return textOf("[%s]", text);
    }
    if( (nameP = variableOf(nP)) )
    {
        return nameP;
    }
    if( (nP->kind == N_DEREF) && (valClass(nP->typeP) != VC_NONE) && !isCharType(nP->typeP) )
    {
        if( addrConst(nP->aP, text, sizeof(text)) )
        {
            return textOf("%s", text);
        }
        if( (nameP = pointerWordOf(strip(nP->aP))) )
        {
            textP = textOf("i %s", nameP);
            irNoteIndirect(textP, nameP);
            return textP;
        }
    }
    // A field holding part of its word is computed from the word.
    if( (nP->kind == N_MEMBER) && (valClass(nP->typeP) != VC_NONE) && !isCharType(nP->typeP) && !typeIsPartField(nP->memberP) )
    {
        if( layoutObjectAddr(gFnP, gSrcP->fileIndex, nP, 0, text, sizeof(text)) )
        {
            return textOf("%s", text);
        }
        // The first member through a pointer variable.
        if( (nP->memberP->offset == 0) && (nP->aP->kind == N_DEREF) && (nameP = pointerWordOf(strip(nP->aP->aP))) )
        {
            textP = textOf("i %s", nameP);
            irNoteIndirect(textP, nameP);
            return textP;
        }
    }
    return NULL;
}

// Loads an 18-bit pattern into AC by the shortest form, cla, a law or the
// pool.
// law i n loads the complement of n, so it loads -0 as law i 0.
static void
loadBits(TaBits bits)
{
char text[16];

    bits = (bits & 0777777);
    if( bits == 0 )
    {
        emitOp("cla", NULL);
    }
    else if( bits <= 07777 )
    {
        snprintf(text, sizeof(text), "0%llo", bits);
        emitOp("law", text);
    }
    else if( ((~bits) & 0777777) <= 07777 )
    {
        snprintf(text, sizeof(text), "i 0%llo", ((~bits) & 0777777));
        emitOp("law", text);
    }
    else
    {
        emitOp("lac", literal(bits));
    }
}

// Loads an address constant's text.
// law reaches a bank-0 word address.
// A byte address can be larger, so it comes from the pool, as do a number
// and an expression in parentheses.
static void
loadAddrText(const char *textP, int byte)
{
    if( byte || ((textP[0] >= '0') && (textP[0] <= '9')) || (textP[0] == '(') )
    {
        emitOp("lac", textOf("[%s]", textP));
    }
    else
    {
        emitOp("law", textP);
    }
}

// Loads the address constant a pointer expression is.
static void
loadAddress(Node *nP, const char *textP)
{
    loadAddrText(textP, typeIsByteAddressed(nP->typeP));
}

// Returns an address constant's text plus words words.
static const char *
offsetText(const char *textP, int words)
{
char *resultP;
size_t size;

    if( words == 0 )
    {
        return textP;
    }
    size = strlen(textP) + 16;
    resultP = treeAlloc(size);
    snprintf(resultP, size, "%s+0%o", textP, words);
    irNoteOffset(resultP, textP, words);
    return resultP;
}

// Puts in textP the constant word address of the object an lvalue names,
// looking through conversions that change nothing.
// Returns 0 when it is not a constant.
static int
objectConst(Node *nP, char *textP, size_t size)
{
    return layoutObjectAddr(gFnP, gSrcP->fileIndex, strip(nP), 0, textP, size);
}

// Sets AC to the address of the object an lvalue or a struct value names,
// its byte address when byte is set, else its word address.
static void
genAddrOf(Node *nP, int byte)
{
char text[256];
int pointerByte;
int offset;

    if( layoutObjectAddr(gFnP, gSrcP->fileIndex, nP, byte, text, sizeof(text)) )
    {
        loadAddrText(text, byte);
        return;
    }
    switch( nP->kind )
    {
    case N_DEREF:
        genExpr(nP->aP, 1);
        pointerByte = typeIsByteAddressed(nP->aP->typeP);
        if( byte && !pointerByte )
        {
            emitOp("sal", "1s");
        }
        else if( !byte && pointerByte )
        {
            emitOp("sar", "1s");
        }
        break;
    case N_MEMBER:
        // A struct starts on a word, so its word address, then the
        // member's offset in chars or words.
        genAddrOf(nP->aP, 0);
        offset = nP->memberP->offset;
        if( byte )
        {
            emitOp("sal", "1s");
            if( offset != 0 )
            {
                emitOp("add", literal((TaBits)offset));
                markAddr();
            }
        }
        else if( (offset / 2) != 0 )
        {
            emitOp("add", literal((TaBits)(offset / 2)));
            markAddr();
        }
        break;
    default:
        if( typeIsStructOrUnion(nP->typeP) )
        {
            genStructExpr(nP, 1);
            if( byte )
            {
                emitOp("sal", "1s");
            }
        }
        else
        {
            unsupported(nP->loc, "this address is");
        }
        break;
    }
}

// Copies words words from a source to a destination, inline for two
// constants and a few words, else through __mcpy.
// Each is given by its constant word address, constP, or by a word holding
// its address, wordP.
static void
genCopy(const char *dstConstP, const char *dstWordP, const char *srcConstP, const char *srcWordP, int words)
{
int i;

    if( dstConstP && srcConstP && (words <= 8) )
    {
        for( i = 0; i < words; i++ )
        {
            emitOp("lac", offsetText(srcConstP, i));
            emitOp("dac", offsetText(dstConstP, i));
        }
        return;
    }
    if( srcConstP )
    {
        loadAddrText(srcConstP, 0);
    }
    else
    {
        emitOp("lac", srcWordP);
    }
    emitOp("dac", "__mcs");
    if( dstConstP )
    {
        loadAddrText(dstConstP, 0);
    }
    else
    {
        emitOp("lac", dstWordP);
    }
    emitOp("dac", "__mcd");
    loadBits(bitsOf(-(long long)words));
    emitOp("dac", "__mcn");
    emitOp("jsp", "__mcpy");
    gProgram.needBlock = 1;
}

// Copies a struct value into the destination, a constant address or a word
// holding one.
// The source is named directly when its address is a constant, else
// computed into a temporary first.
static void
genCopyFrom(const char *dstConstP, const char *dstWordP, Node *srcP)
{
char text[256];
const char *tP;
int words;

    words = layoutWords(srcP->typeP);
    if( objectConst(srcP, text, sizeof(text)) )
    {
        genCopy(dstConstP, dstWordP, text, NULL, words);
        return;
    }
    tP = tempGet();
    genStructExpr(srcP, 1);
    emitOp("dac", tP);
    genCopy(dstConstP, dstWordP, NULL, tP, words);
    tempFree();
}

// Generates a struct assignment, leaving the destination's address in AC
// when want is set.
// The source is computed before the destination's address, each into a
// temporary when not a constant.
static void
genStructAssign(Node *nP, int want)
{
char dst[256];
char src[256];
const char *dstWordP;
const char *srcWordP;
int haveDst;
int haveSrc;
int temps;

    temps = 0;
    dstWordP = NULL;
    srcWordP = NULL;
    haveSrc = objectConst(nP->bP, src, sizeof(src));
    if( !haveSrc )
    {
        srcWordP = tempGet();
        temps++;
        genStructExpr(nP->bP, 1);
        emitOp("dac", srcWordP);
    }
    haveDst = objectConst(nP->aP, dst, sizeof(dst));
    if( !haveDst )
    {
        dstWordP = tempGet();
        temps++;
        genAddrOf(nP->aP, 0);
        emitOp("dac", dstWordP);
    }
    genCopy(haveDst?dst:NULL, dstWordP, haveSrc?src:NULL, srcWordP, layoutWords(nP->typeP));
    if( want )
    {
        if( haveDst )
        {
            loadAddrText(dst, 0);
        }
        else
        {
            emitOp("lac", dstWordP);
        }
    }
    while( temps > 0 )
    {
        tempFree();
        temps--;
    }
}

// Returns nonzero when the type is an array whose element, at any depth,
// is volatile, since an array's qualifier is its element type's.
static int
arrayOfVolatile(const Type *typeP)
{
    while( typeP && (typeP->kind == TY_ARRAY) )
    {
        typeP = typeP->baseP;
        if( typeP && (typeP->quals & Q_VOLATILE) )
        {
            return 1;
        }
    }
    return 0;
}

// Returns nonzero when the expression reads or writes a volatile object.
// That is a node of volatile type, a volatile variable or array of volatile
// named, a read through a pointer to volatile, or a volatile member.
int
genHasVolatile(const Node *nP)
{
const Node *argP;
const Type *ptrP;

    if( !nP || (nP->kind == GN_OPERAND) )
    {
        return 0;
    }
    if( nP->typeP && (nP->typeP->quals & Q_VOLATILE) )
    {
        return 1;
    }
    if( (nP->kind == N_IDENT) && nP->symP && nP->symP->typeP && (nP->symP->typeP->quals & Q_VOLATILE) )
    {
        return 1;
    }
    // check.c gives a value read its type unqualified, in place, as an
    // rvalue's.
    // A read through a pointer, of an element and of a member is known by
    // the pointer's type, the array's element and the member's declared
    // type.
    // -fcontrol-volatile-ptr-unkept tests only the node's type and the
    // variable's.
    if( !gGenVolatilePtrUnkept )
    {
        if( (nP->kind == N_IDENT) && nP->symP && arrayOfVolatile(nP->symP->typeP) )
        {
            return 1;
        }
        if( (nP->kind == N_DEREF) && nP->aP )
        {
            ptrP = nP->aP->typeP;
            if( ptrP && (ptrP->kind == TY_POINTER) && ptrP->baseP && (ptrP->baseP->quals & Q_VOLATILE) )
            {
                return 1;
            }
        }
        if( (nP->kind == N_MEMBER) && nP->memberP && nP->memberP->typeP && ((nP->memberP->typeP->quals & Q_VOLATILE) || arrayOfVolatile(nP->memberP->typeP)) )
        {
            return 1;
        }
    }
    if( (nP->kind == N_CALL) || (nP->kind == N_INITLIST) )
    {
        // The arguments, or the elements, as a list.
        for( argP = ((nP->kind == N_CALL)?nP->bP:nP->aP); argP; argP = argP->nextP )
        {
            if( genHasVolatile(argP) )
            {
                return 1;
            }
        }
        return ( (nP->kind == N_CALL) && genHasVolatile(nP->aP) );
    }
    return ( genHasVolatile(nP->aP) || genHasVolatile(nP->bP) || genHasVolatile(nP->cP) || genHasVolatile(nP->dP) );
}

// Generates code for nP by gen, tagging each instruction with nP until a
// subexpression tags it.
// When nP reads or writes a volatile object it marks them all INSN_KEEP, so
// no rule deletes, merges or moves them.
static void
genKeeping(Node *nP, int arg, void (*gen)(Node *, int))
{
int saved;
Node *savedNodeP;

    saved = gEmitFlags;
    savedNodeP = gIrNodeP;
    if( !(gEmitFlags & INSN_KEEP) && genHasVolatile(nP) )
    {
        gEmitFlags |= INSN_KEEP;
    }
    gIrNodeP = nP;
    gen(nP, arg);
    gEmitFlags = saved;
    gIrNodeP = savedNodeP;
}

static void genStructCode(Node *nP, int want);

// Generates a struct or union value, its word address in AC when want is
// set.
static void
genStructExpr(Node *nP, int want)
{
    genKeeping(nP, want, genStructCode);
}

// Generates a struct or union value for genStructExpr, under genKeeping.
static void
genStructCode(Node *nP, int want)
{
const char *elseP;
const char *endP;

    switch( nP->kind )
    {
    case N_IDENT:
        if( want )
        {
            genAddrOf(nP, 0);
        }
        break;
    case N_DEREF:
    case N_MEMBER:
        genAddrOf(nP, 0);
        break;
    case N_CALL:
        genCall(nP);
        break;
    case N_ASSIGN:
        genStructAssign(nP, want);
        break;
    case N_COND:
        elseP = newLabel();
        endP = newLabel();
        genCond(nP->aP, elseP, 0);
        genStructExpr(nP->bP, want);
        emitOp("jmp", endP);
        emitLabel(elseP);
        genStructExpr(nP->cP, want);
        emitLabel(endP);
        break;
    case N_COMMA:
        genExpr(nP->aP, 0);
        genStructExpr(nP->bP, want);
        break;
    case N_CONV:
    case N_CAST:
        if( nP->op == CV_NONE )
        {
            genStructExpr(nP->aP, want);
            break;
        }
        unsupported(nP->loc, "this struct value is");
        break;
    default:
        unsupported(nP->loc, "this struct value is");
        break;
    }
}

// Returns the rotate that turns the other way, or NULL for a shift.
static const char *
otherTurn(const char *opP)
{
static const char *const turnsPP[] = { "ral", "rar", "ril", "rir", NULL };
int i;

    for( i = 0; turnsPP[i]; i++ )
    {
        if( strcmp(opP, turnsPP[i]) == 0 )
        {
            return turnsPP[i ^ 1];
        }
    }
    return NULL;
}

// Emits a shift of AC by count places, nine at most per instruction, or
// of IO by an IO shift or rotate.
static void
shiftBy(const char *opP, long long count)
{
const char *otherP;
char text[8];
int step;

    if( count > 18 )
    {
        count = 18;
    }
    // A turn of 10 to 17 places is two instructions, and the turn the other
    // way, 18 minus the count, leaves the same word in one.
    // -O0 keeps the two.
    if( (count > 9) && (count < 18) && (gGenOpt != OPT_O0) && gGenShortTurn && ((otherP = otherTurn(opP)) != NULL) )
    {
        // The control switch's deliberate fault turns the same way.
        opP = ( gGenShortTurnSame?opP:otherP );
        count = (18 - count);
    }
    while( count > 0 )
    {
        step = (count > 9)?9:(int)count;
        snprintf(text, sizeof(text), "%ds", step);
        emitOp(opP, text);
        count -= step;
    }
}

// Sets AC to the value modulo 2^17 of the ones' complement int in AC, not
// -0.
// A negative -k becomes 2^17 - k, by two adds that stay in range.
// Only a char's conversions use it, and their low nine bits match 2^18's.
static void
charWrap(void)
{
const char *doneP;

    doneP = newLabel();
    emitSkip("sma", NULL);
    emitOp("jmp", doneP);
    emitOp("add", "[0377777]");
    emitOp("add", "[01]");
    emitLabel(doneP);
}

// The one-word clear of the overflow flag.
// No AC fails both spa and sma, so with the i bit the skip never skips, and
// szo clears the flag.
// It is a separate instruction in the IR, not a skip.
#define CLEAR_OV "szo i spa sma"

// Emits the clear after a signed int + or -, since one that overflows sets the
// flag, which the next comparison's szo would take for its own.
// The range facts drop it where the sum cannot overflow.
static void
clearAfterIntSum(void)
{
    if( !gGenNoOvClear )
    {
        emitOp(CLEAR_OV, NULL);
    }
}

// Marks the add or subtract just written as pointer arithmetic, which takes
// no clear since within C's rules it never overflows.
// The facts take it as leaving the flag, so it does not keep a later clear
// or szo.
static void
markAddr(void)
{
    emitLast()->flags |= INSN_ADDR;
}

// Returns nonzero when a value of the type is an 18-bit unsigned, whose
// operations take the sequences below.
// The control switch -fcontrol-unsigned-as-int writes them as the int ones.
static int
isUns(Type *typeP)
{
    return ( (valClass(typeP) == VC_UNS) && !gGenUnsAsInt );
}

// Starts recording a wide unsigned sequence as a group, an UnsGroup of
// emit.h, for the range facts' short forms.
// firstP holds the entry before its first instruction until unsEnd.
static UnsGroup *
unsBegin(UnsKind kind)
{
UnsGroup *gP;

    gP = treeAlloc(sizeof(UnsGroup));
    gP->kind = kind;
    gP->firstP = emitLast();
    return gP;
}

// Ends the group, from the instruction after the entry unsBegin kept to the
// last appended, with its record on the first.
// B is named by the group's first instruction whose mnemonic starts with
// opP, any mnemonic for NULL, and whose operand is bP.
static void
unsEnd(UnsGroup *gP, const char *opP, const char *bP)
{
Insn *iP;

    for( iP = ( gP->firstP?gP->firstP->nextP:NULL ); iP && (!iP->opP || iP->commentP); iP = iP->nextP )
    {
    }
    gP->firstP = iP;
    gP->lastP = emitLast();
    if( !iP )
    {
        return;
    }
    iP->unsP = gP;
    for( ; bP && iP; iP = iP->nextP )
    {
        if( iP->opP && iP->argP && (strcmp(iP->argP, bP) == 0) && (!opP || (strncmp(iP->opP, opP, strlen(opP)) == 0)) )
        {
            gP->bInsnP = iP;
            break;
        }
        if( iP == gP->lastP )
        {
            break;
        }
    }
}

// Sets AC to the value modulo 2^18 of the ones' complement int in AC, not
// -0.
// A negative -k becomes 2^18 - k, written as ~(k - 1), whose subtract
// stays in range.
static void
unsignedWrap(void)
{
const char *doneP;

    doneP = newLabel();
    emitSkip("sma", NULL);
    emitOp("jmp", doneP);
    emitOp("cma", NULL);
    emitOp("sub", "[01]");
    emitOp("cma", NULL);
    emitLabel(doneP);
}

// Sets AC to the unsigned in AC plus one, modulo 2^18.
// 0777777 steps to 0, any other A to ~(~A - 1).
static void
unsignedInc(void)
{
const char *doneP;

    doneP = newLabel();
    emitOp("cma", NULL);
    emitSkip("sza i", NULL);
    emitOp("jmp", doneP);
    emitOp("sub", "[01]");
    emitOp(CLEAR_OV, NULL);
    emitOp("cma", NULL);
    emitLabel(doneP);
}

// Sets AC to the unsigned in AC less one, modulo 2^18.
// 0 steps to 0777777, the subtract's overflow from 0400000 cleared.
static void
unsignedDec(void)
{
const char *notZeroP;
const char *doneP;

    notZeroP = newLabel();
    doneP = newLabel();
    emitSkip("sza", NULL);
    emitOp("jmp", notZeroP);
    emitOp("cma", NULL);
    emitOp("jmp", doneP);
    emitLabel(notZeroP);
    emitOp("sub", "[01]");
    emitOp(CLEAR_OV, NULL);
    emitLabel(doneP);
}

// Sets AC to -A modulo 2^18 for the unsigned A in AC.
// 0 stays 0, any other is ~(A - 1).
static void
unsignedNeg(void)
{
const char *doneP;

    doneP = newLabel();
    emitSkip("sza i", NULL);
    emitOp("jmp", doneP);
    emitOp("sub", "[01]");
    emitOp(CLEAR_OV, NULL);
    emitOp("cma", NULL);
    emitLabel(doneP);
}

static void longCall(const char *routineP, Node *aP, Node *bP);

// Returns nonzero when long.am1's entries take a's low word in IO
// (C1_LIO), which they do above -O0 unless -fno-long-io is given.
static int
longIo(void)
{
    return ( (gGenOpt != OPT_O0) && gGenLongIo );
}

// Stores a, the two-word value in AC and IO, for a call of long.am1.
// Its high word goes in __la, and its low word in __la1 unless the entry
// takes it from IO (longIo).
// Then nothing between here and the jsp may change IO.
static void
longStoreA(void)
{
    emitOp("dac", "__la");
    if( !longIo() )
    {
        emitOp("dio", "__la1");
    }
}

// Calls a run-time routine of long.am1 on the two-word value in AC and IO,
// which it takes in __la.
// Its result comes back in AC and IO.
static void
longUnary(const char *routineP)
{
    longStoreA();
    emitOp("jsp", routineP);
    gProgram.needLong = 1;
}

// Converts a value to or from a two-word class.
// A one-word value is in AC, a two-word one in AC, its high word, and IO,
// its low word.
static void
convertPair(ValClass from, ValClass to)
{
const char *posP;
const char *doneP;

    if( (to == VC_UNS) && (from == VC_LONG) && !gGenUnsAsInt )
    {
        // A negative long's low word is the complement of its magnitude's
        // low 18 bits, so the value modulo 2^18 is that word plus one,
        // unsignedInc's sequence from its cma.
        // -0 gives 0.
        posP = newLabel();
        doneP = newLabel();
        emitSkip("sma", NULL);
        emitOp("jmp", posP);
        emitOp("lai", NULL);
        emitOp("cma", NULL);
        emitSkip("sza i", NULL);
        emitOp("jmp", doneP);
        emitOp("sub", "[01]");
        emitOp(CLEAR_OV, NULL);
        emitOp("cma", NULL);
        emitOp("jmp", doneP);
        emitLabel(posP);
        emitOp("lai", NULL);
        emitLabel(doneP);
        return;
    }
    else if( (to == VC_UNS) && isPairClass(from) )
    {
        // An unsigned long's low word, whole.
        emitOp("lai", NULL);
        return;
    }

    // A long becomes unsigned modulo 2^36 by __lu, and an unsigned long a
    // long by its bits, so ULONG_MAX gives -0.
    if( isPairClass(from) && isPairClass(to) )
    {
        if( (from == VC_LONG) && (to == VC_ULONG) && !gGenULongAsLong )
        {
            gProgram.needULong = 1;
            longUnary("__lu");
        }
        return;
    }
    // An int widens by its sign, the other one-word classes with a high
    // word of 0.
    if( isPairClass(to) )
    {
        if( from == VC_SCHAR )
        {
            emitOp("ral", "9s");
            emitOp("sar", "9s");
            from = VC_INT;
        }
        if( from == VC_INT )
        {
            // The value in both registers, shifted 18 places right, leaves
            // AC all its sign and IO the value.
            emitOp("lia", NULL);
            emitOp("scr", "9s");
            emitOp("scr", "9s");
            if( (to == VC_ULONG) && !gGenULongAsLong )
            {
                gProgram.needULong = 1;
                longUnary("__lu");
            }
        }
        else
        {
            emitOp("lia", NULL);
            emitOp("cla", NULL);
        }
        return;
    }
    // Narrowing keeps the low word, its bits for an int, a signed char, a
    // __word or a pointer, its value modulo 2^18 for an unsigned, modulo 2^9
    // for a char.
    // A negative long -k gives 2^18 - (k mod 2^18) or 2^9 - (k mod 2^9).
    switch( to )
    {
    case VC_INT:
    case VC_WORD:
        emitOp("lai", NULL);
        break;
    case VC_SCHAR:
        emitOp("lai", NULL);
        emitOp("and", "[0777]");
        break;
    case VC_PTR:
        // A long's low word is an int's, whose -0 is null.
        emitOp("lai", NULL);
        if( from == VC_LONG )
        {
            emitOp("add", "[0]");
        }
        break;
    default:
        if( from == VC_LONG )
        {
            posP = newLabel();
            doneP = newLabel();
            emitSkip("sma", NULL);
            emitOp("jmp", posP);
            // The complement's low 17 bits plus one, a carry out of them
            // dropped by the mask.
            // szo clears the flag it sets.
            emitOp("lai", NULL);
            emitOp("and", "[0377777]");
            emitOp("add", "[01]");
            emitSkip("szo", NULL);
            emitOp("and", "[0377777]");
            emitOp("jmp", doneP);
            emitLabel(posP);
            emitOp("lai", NULL);
            emitOp("and", "[0377777]");
            emitLabel(doneP);
        }
        else
        {
            emitOp("lai", NULL);
            emitOp("and", "[0377777]");
        }
        if( to == VC_UCHAR )
        {
            emitOp("and", "[0777]");
        }
        break;
    }
}

// Makes the value in AC, or a two-word one in AC and IO, a _Bool's, 0 when
// it is 0 or -0, else 1.
static void
boolFromAC(ValClass from, int mayNegZero)
{
const char *tP;

    // Only a compound assignment to a _Bool reaches this, since check.c
    // makes every other conversion to _Bool a test against 0.
    if( isPairClass(from) )
    {
        if( mayNegZero )
        {
            longUnary("__lnz");
        }
        tP = tempGet();
        emitOp("dac", tP);
        emitOp("lai", NULL);
        emitOp("ior", tP);
        tempFree();
    }
    else if( from == VC_SCHAR )
    {
        // Bit 8 copied into the top nine bits makes 0777 -0, then +0.
        emitOp("ral", "9s");
        emitOp("sar", "9s");
        emitOp("add", "[0]");
    }
    else if( (from == VC_WORD) || ((from == VC_INT) && mayNegZero) )
    {
        emitOp("add", "[0]");
    }
    emitSkip("sza", NULL);
    emitOp("law", "01");
}

// Converts the value in AC from one type to another.
// mayNegZero says the value may be -0.
// A two-word value is in AC and IO.
static void
convertAC(Type *fromP, Type *toP, int mayNegZero)
{
ValClass from;
ValClass to;

    from = valClass(fromP);
    to = valClass(toP);
    if( toP && fromP && isBoolType(toP) && !isBoolType(fromP) )
    {
        boolFromAC(from, mayNegZero);
        return;
    }
    if( isPairClass(from) || isPairClass(to) )
    {
        convertPair(from, to);
        return;
    }
    if( sameBits(from, to) || (from == VC_PTR) || (to == VC_PTR) )
    {
        return;
    }
    // A __word keeps its bits, to and from int and unsigned as they are, to
    // a char its low 9.
    if( (to == VC_WORD) && (from != VC_SCHAR) )
    {
        return;
    }
    if( from == VC_WORD )
    {
        if( (to == VC_UCHAR) || (to == VC_SCHAR) )
        {
            emitOp("and", "[0777]");
        }
        return;
    }
    if( from == VC_SCHAR )
    {
        // Bit 8 copied into the top nine bits.
        emitOp("ral", "9s");
        emitOp("sar", "9s");
        from = VC_INT;
        mayNegZero = 1;
        if( (to == VC_INT) || (to == VC_WORD) )
        {
            return;
        }
    }
    if( to == VC_SCHAR )
    {
        emitOp("and", "[0777]");
        return;
    }
    if( (from == VC_INT) && (to == VC_UNS) && gGenUnsAsInt )
    {
        return;
    }
    if( from == VC_INT )
    {
        if( mayNegZero )
        {
            emitOp("add", "[0]");
        }
        if( to == VC_UNS )
        {
            unsignedWrap();
        }
        else
        {
            charWrap();
        }
    }
    if( to == VC_UCHAR )
    {
        emitOp("and", "[0777]");
    }
}

// Fills lvP with the word of nP, a struct member that is not a char, as an
// lvalue, and returns 1.
// The word is named directly at a constant address, through a pointer
// variable when it is the first word, else through a temporary holding its
// address.
static int
genWordLvalue(Node *nP, LVal *lvP)
{
char text[256];
const char *nameP;

    if( layoutObjectAddr(gFnP, gSrcP->fileIndex, nP, 0, text, sizeof(text)) )
    {
        lvP->kind = LV_DIRECT;
        lvP->nameP = textOf("%s", text);
        return 1;
    }
    if( (nP->memberP->offset == 0) && (nP->aP->kind == N_DEREF) && (nameP = pointerWordOf(strip(nP->aP->aP))) )
    {
        lvP->kind = LV_INDIRECT;
        lvP->nameP = nameP;
        return 1;
    }
    lvP->kind = LV_INDIRECT;
    lvP->nameP = tempGet();
    lvP->temps = 1;
    genAddrOf(nP, 0);
    emitOp("dac", lvP->nameP);
    return 1;
}

// Returns nonzero for a character of an am1 name.
static int
nameByte(char c)
{
    return ( ((c >= 'a') && (c <= 'z')) || ((c >= 'A') && (c <= 'Z')) || ((c >= '0') && (c <= '9')) || (c == '_') );
}

// Returns nonzero when the am1 text names a string literal's label, Str<k>.
// The tail merge (layoutStringsMerge) rewrites such an address after the
// code is generated, so its half is not known here.
static int
namesString(const char *textP)
{
const char *pP;

    for( pP = textP; *pP; pP++ )
    {
        if( ((pP == textP) || !nameByte(pP[-1])) && (strncmp(pP, "Str", 3) == 0) && (pP[3] >= '0') && (pP[3] <= '9') )
        {
            return 1;
        }
    }
    return 0;
}

// Finds the word and the half of a char at a byte address known when
// compiling, from the address's am1 text, "X*2" then any "+0n" and "-0n"
// terms.
// Returns nonzero when found, 0 for any other form and for a string's
// address.
static int
byteWordOf(const char *textP, const char **wordPP, int *lowP)
{
const char *starP;
const char *pP;
char *endP;
char *wordP;
size_t size;
long n;
long term;
long q;

    // A bare number is refused too, since its bank is not the code's.
    starP = NULL;
    for( pP = strstr(textP, "*2"); pP; pP = strstr(pP + 2, "*2") )
    {
        starP = pP;
    }
    if( !starP || (starP == textP) || namesString(textP) )
    {
        return 0;
    }
    n = 0;
    pP = starP + 2;
    while( *pP )
    {
        if( ((*pP != '+') && (*pP != '-')) || (pP[1] != '0') )
        {
            return 0;
        }
        term = strtol(pP + 1, &endP, 8);
        if( endP == (pP + 1) )
        {
            return 0;
        }
        n += ( (*pP == '-')?-term:term );
        pP = endP;
    }
    // The char is in the word X plus n/2 rounded down.
    // The first char of a word is its high half, so an odd n is the low one.
    *lowP = ( (n % 2) != 0 );
    q = ( (n >= 0)?(n / 2):-((-n + 1) / 2) );
    size = (size_t)(starP - textP) + 32;
    wordP = treeAlloc(size);
    if( q == 0 )
    {
        snprintf(wordP, size, "%.*s", (int)(starP - textP), textP);
    }
    else
    {
        snprintf(wordP, size, "%.*s%c0%lo", (int)(starP - textP), textP, (q < 0)?'-':'+', (unsigned long)((q < 0)?-q:q));
    }
    *wordPP = wordP;
    if( gGenByteConstSwap )
    {
        *lowP = !*lowP;
    }
    return 1;
}

// Returns nonzero when a char at a byte address known when compiling is
// reached by its word and half, above -O0, the break level's copies
// included.
static int
byteConstOn(void)
{
    return ( (gGenOpt != OPT_O0) && gGenByteConst );
}

// Sets a char lvalue's word and half when its byte address, textP, is
// known when compiling and byteConstOn says so.
static void
noteByteWord(LVal *lvP, const char *textP)
{
    if( !byteConstOn() || !byteWordOf(textP, &lvP->byteWordP, &lvP->byteLow) )
    {
        lvP->byteWordP = NULL;
    }
}

// Returns nonzero, with its word and half, when nP is a char or _Bool at a
// byte address known when compiling and byteConstOn says so.
// Writes no code.
static int
constByteOf(Node *nP, const char **wordPP, int *lowP)
{
char text[256];

    if( !byteConstOn() || !isCharType(nP->typeP) )
    {
        return 0;
    }
    if( (nP->kind == N_MEMBER) && !typeIsPartField(nP->memberP) )
    {
        if( !layoutObjectAddr(gFnP, gSrcP->fileIndex, nP, 1, text, sizeof(text)) )
        {
            return 0;
        }
    }
    else if( nP->kind == N_DEREF )
    {
        if( !addrConst(nP->aP, text, sizeof(text)) )
        {
            return 0;
        }
    }
    else
    {
        return 0;
    }
    return byteWordOf(text, wordPP, lowP);
}

// Computes an lvalue's address as far as it needs computing, filling *lvP.
// Returns nonzero on success, or 0, reported, for an lvalue c1 does not
// generate.
static int
genLvalue(Node *nP, LVal *lvP)
{
char text[256];
const char *nameP;
Node *pP;
int isChar;

    lvP->temps = 0;
    lvP->keep = 1;
    lvP->fieldP = NULL;
    lvP->byteWordP = NULL;
    lvP->byteLow = 0;
    if( (nP->kind == N_MEMBER) && typeIsPartField(nP->memberP) )
    {
        // A field's word's place, as an int member's at its offset.
        if( !checkType(nP) || !genWordLvalue(nP, lvP) )
        {
            return 0;
        }
        lvP->wordKind = lvP->kind;
        lvP->kind = LV_FIELD;
        lvP->fieldP = nP->memberP;
        return 1;
    }
    if( (nP->kind == N_IDENT) && (nP->symP->kind == SYM_VAR) )
    {
        if( !checkType(nP) )
        {
            return 0;
        }
        lvP->kind = LV_DIRECT;
        lvP->nameP = nameOf(nP->symP);
        return 1;
    }
    if( nP->kind == GN_OPERAND )
    {
        lvP->kind = LV_DIRECT;
        lvP->nameP = nP->nameP;
        return 1;
    }
    if( nP->kind == N_MEMBER )
    {
        if( !checkType(nP) )
        {
            return 0;
        }
        // A char member is half a word, reached by its byte address.
        isChar = isCharType(nP->typeP);
        if( layoutObjectAddr(gFnP, gSrcP->fileIndex, nP, isChar, text, sizeof(text)) )
        {
            lvP->kind = isChar?LV_BYTE:LV_DIRECT;
            lvP->nameP = isChar?textOf("[%s]", text):textOf("%s", text);
            if( isChar )
            {
                noteByteWord(lvP, text);
            }
            return 1;
        }
        if( !isChar && (nP->memberP->offset == 0) && (nP->aP->kind == N_DEREF) && (nameP = pointerWordOf(strip(nP->aP->aP))) )
        {
            lvP->kind = LV_INDIRECT;
            lvP->nameP = nameP;
            return 1;
        }
        lvP->kind = isChar?LV_BYTE:LV_INDIRECT;
        lvP->nameP = tempGet();
        lvP->temps = 1;
        genAddrOf(nP, isChar);
        emitOp("dac", lvP->nameP);
        return 1;
    }
    if( nP->kind != N_DEREF )
    {
        unsupported(nP->loc, "this lvalue is");
        return 0;
    }
    if( !checkType(nP) )
    {
        return 0;
    }
    pP = nP->aP;
    if( isCharType(nP->typeP) )
    {
        lvP->kind = LV_BYTE;
        if( addrConst(pP, text, sizeof(text)) )
        {
            lvP->nameP = textOf("[%s]", text);
            noteByteWord(lvP, text);
            return 1;
        }
    }
    else
    {
        if( addrConst(pP, text, sizeof(text)) )
        {
            lvP->kind = LV_DIRECT;
            lvP->nameP = textOf("%s", text);
            return 1;
        }
        lvP->kind = LV_INDIRECT;
    }
    // A char's byte address is loaded, never gone through, so any
    // variable holding it serves.
    if( (nameP = (lvP->kind == LV_INDIRECT)?pointerWordOf(strip(pP)):variableOf(strip(pP))) )
    {
        lvP->nameP = nameP;
        return 1;
    }
    lvP->nameP = tempGet();
    lvP->temps = 1;
    genExpr(pP, 1);
    emitOp("dac", lvP->nameP);
    return 1;
}

// Releases an lvalue's temporaries.
static void
lvFree(LVal *lvP)
{
    while( lvP->temps > 0 )
    {
        tempFree();
        lvP->temps--;
    }
}

// Returns the memory operand that reads an lvalue's word, or NULL for a
// char in an array, which only __ldb reads.
static const char *
lvOperand(LVal *lvP)
{
const char *textP;

    switch( lvP->kind )
    {
    case LV_DIRECT:
        return lvP->nameP;
    case LV_INDIRECT:
        textP = textOf("i %s", lvP->nameP);
        irNoteIndirect(textP, lvP->nameP);
        return textP;
    default:
        return NULL;
    }
}

// Sets AC to the char at the byte address the word nameP holds, inline as
// bytes.am1's __ldb reads it.
// IO is not preserved.
static void
inlineLoadByte(const char *nameP)
{
const char *wordP;

    // Inline for the break level, since a break may come while main is
    // inside __ldb, whose words are one set, and under -O for speed.
    wordP = tempGet();
    emitOp("lac", nameP);
    emitOp("cli", NULL);
    emitOp("rcr", "1s");        // the word address, the half in IO's sign
    emitOp("dac", wordP);
    emitOp("lac", textOf("i %s", wordP));
    emitSkip("spi i", NULL);    // skip for the low half
    emitOp("rar", "9s");
    emitOp("and", literal(0777));
    tempFree();
}

// Stores the char in AC at the byte address the word nameP holds, inline as
// __stb does, for the break level and under -O.
// The word's other half is kept as-is.
// AC keeps the char, and IO is not preserved.
static void
inlineStoreByte(const char *nameP)
{
const char *charP;
const char *wordP;

    charP = tempGet();
    wordP = tempGet();
    emitOp("dac", charP);
    emitOp("lac", nameP);
    emitOp("cli", NULL);
    emitOp("rcr", "1s");        // the word address, the half in IO's sign
    emitOp("dac", wordP);
    emitOp("lac", textOf("i %s", wordP));
    // For the high half rar 9s swaps the word's halves, so the half written
    // is always the low one, with one mask and no branch, and a second
    // rar 9s swaps them back.
    emitSkip("spi i", NULL);    // skip for the low half
    emitOp("rar", "9s");
    emitOp("and", literal(0777000));
    emitOp("ior", charP);
    emitSkip("spi i", NULL);    // skip for the low half
    emitOp("rar", "9s");
    emitOp("dac", textOf("i %s", wordP));
    emitOp("lac", charP);
    tempFree();
    tempFree();
}

// Stores the char in AC in a char whose word and half are known when
// compiling, as inlineStoreByte does but with no split and no skip.
// AC keeps the char, and IO is preserved.
static void
constStoreByte(LVal *lvP)
{
const char *charP;

    charP = tempGet();
    emitOp("dac", charP);
    emitOp("lac", lvP->byteWordP);
    // For the high half rar 9s swaps the halves around the one mask.
    if( !lvP->byteLow )
    {
        emitOp("rar", "9s");
    }
    emitOp("and", literal(0777000));
    emitOp("ior", charP);
    if( !lvP->byteLow )
    {
        emitOp("rar", "9s");
    }
    emitOp("dac", lvP->byteWordP);
    emitOp("lac", charP);
    tempFree();
}

// Stores the constant k, 0 to 0777, in a char whose word and half are known
// when compiling, in place with no rotate, leaving k in AC when keep is set.
// Returns nonzero when stored, or 0, writing nothing, where the store is
// left to lvStore.
static int
constStoreByteK(LVal *lvP, long long k)
{
    if( !lvP->byteWordP || (k < 0) || (k > 0777) )
    {
        return 0;
    }
    // Under -O and at the break level the store is always made here.
    // At the default and -Os only a store of 0 whose value is not wanted is
    // made here, since it is no larger than __stb's call.
    // A nonzero k keeps its and, and so is larger.
    if( !gFnP->atBreak && (gGenOpt != OPT_SPEED) && ((k != 0) || lvP->keep) )
    {
        return 0;
    }
    emitOp("lac", lvP->byteWordP);
    emitOp("and", literal(lvP->byteLow?0777000:0000777));
    if( k != 0 )
    {
        emitOp("ior", literal((TaBits)(lvP->byteLow?k:(k << 9))));
    }
    emitOp("dac", lvP->byteWordP);
    if( lvP->keep )
    {
        loadBits((TaBits)k);
    }
    return 1;
}

// Returns the memory operand of a field's word.
static const char *
fieldWord(LVal *lvP)
{
const char *textP;

    if( lvP->wordKind == LV_DIRECT )
    {
        return lvP->nameP;
    }
    textP = textOf("i %s", lvP->nameP);
    irNoteIndirect(textP, lvP->nameP);
    return textP;
}

// Returns nonzero when a field holds an int, whose value spreads its top
// bit.
static int
fieldSigned(Member *fieldP)
{
    return ( typeUnqualified(fieldP->typeP)->kind == TY_INT );
}

// Sets AC to the field's value from its word in AC.
// A signed field is rotated to the top and shifted down by sar, and a field
// of all ones is a -0 that keeps its bits.
// An unsigned one is rotated to the bottom and masked.
static void
fieldExtract(Member *fieldP)
{
    if( fieldSigned(fieldP) )
    {
        shiftBy("ral", fieldP->bitPos);
        shiftBy("sar", (BITS_PER_WORD - fieldP->bitWidth));
        return;
    }
    shiftBy("rar", typeFieldShift(fieldP));
    if( fieldP->bitWidth < BITS_PER_WORD )
    {
        // An 18-bit unsigned field is its whole word.
        emitOp("and", literal(((TaBits)1 << fieldP->bitWidth) - 1));
    }
}

// Returns the one instruction that stores AC's bits of the mask in a word
// and keeps the word's others, or NULL when there is none.
// -O0 has none.
static const char *
partStoreOp(TaBits mask)
{
    if( !gGenPartStore || (gGenOpt == OPT_O0) )
    {
        return NULL;
    }
    mask &= 0777777;
    if( mask == 07777 )
    {
        return ( gGenPartStoreSwap?"dip":"dap" );
    }
    if( mask == 0770000 )
    {
        return ( gGenPartStoreSwap?"dap":"dip" );
    }
    return NULL;
}

// Stores the value in AC, of the field's type, in the field, by dap or dip
// for the word's low 12 bits or high 6, else by a read-modify-write of the
// whole word that keeps its other bits.
// With keep, AC is left holding the value as stored, else AC is lost.
static void
fieldStore(LVal *lvP)
{
Member *fieldP;
const char *wordP;
const char *opP;
const char *tP;
int width;

    fieldP = lvP->fieldP;
    width = fieldP->bitWidth;
    opP = partStoreOp(typeFieldMask(fieldP));
    tP = NULL;
    // The value as stored, truncated to the field, with its top bit spread
    // for a signed one, is kept in a temporary first.
    // dap and dip leave AC as it was, so they need no temporary.
    if( lvP->keep )
    {
        if( fieldSigned(fieldP) )
        {
            shiftBy("ral", (BITS_PER_WORD - width));
            shiftBy("sar", (BITS_PER_WORD - width));
        }
        else if( !isBoolType(fieldP->typeP) && (width < BITS_PER_WORD) )
        {
            // A _Bool is already 0 or 1.
            // An 18-bit field takes every bit.
            emitOp("and", literal(((TaBits)1 << width) - 1));
        }
        if( !opP )
        {
            tP = tempGet();
            emitOp("dac", tP);
        }
    }
    // The rotate takes the value's low bits to the field's place, merged
    // into the word as word ^ ((word ^ bits) & mask).
    // A field of the whole word is stored as a word.
    shiftBy("ral", typeFieldShift(fieldP));
    wordP = fieldWord(lvP);
    if( opP )
    {
        emitOp(opP, wordP);
        if( lvP->keep )
        {
            shiftBy("rar", typeFieldShift(fieldP));
        }
        return;
    }
    if( (typeFieldMask(fieldP) & 0777777) != 0777777 )
    {
        emitOp("xor", wordP);
        emitOp("and", literal(typeFieldMask(fieldP)));
        emitOp("xor", wordP);
    }
    emitOp("dac", wordP);
    if( tP )
    {
        emitOp("lac", tP);
        tempFree();
    }
}

// Sets AC to the lvalue's value.
static void
lvLoad(LVal *lvP)
{
    switch( lvP->kind )
    {
    case LV_FIELD:
        emitOp("lac", fieldWord(lvP));
        fieldExtract(lvP->fieldP);
        break;
    case LV_DIRECT:
        emitOp("lac", lvP->nameP);
        break;
    case LV_INDIRECT:
        emitOp("lac", textOf("i %s", lvP->nameP));
        break;
    default:
        // At a byte address known when compiling, the word and the half
        // are known.
        // The low half's load is the call's 2 words at every level.
        // The high half's rotate makes it 3, against 2 and a pool word the
        // call can share with another access, so at the default and -Os it
        // keeps the call.
        if( lvP->byteWordP && (lvP->byteLow || gFnP->atBreak || (gGenOpt == OPT_SPEED)) )
        {
            emitOp("lac", lvP->byteWordP);
            if( !lvP->byteLow )
            {
                emitOp("rar", "9s");
            }
            emitOp("and", literal(0777));
            break;
        }
        // Inline at the break level, and everywhere under -O, which saves
        // the jda, __ldb's entry and its return for 6 more words.
        if( gFnP->atBreak || (gGenOpt == OPT_SPEED) )
        {
            inlineLoadByte(lvP->nameP);
            break;
        }
        emitOp("lac", lvP->nameP);
        emitOp("jda", "__ldb");
        gProgram.needBytes = 1;
        break;
    }
}

// Stores AC, already of the lvalue's type, in the lvalue.
// AC keeps the value, except for a field's store without keep set.
static void
lvStore(LVal *lvP)
{
    switch( lvP->kind )
    {
    case LV_FIELD:
        fieldStore(lvP);
        break;
    case LV_DIRECT:
        emitOp("dac", lvP->nameP);
        break;
    case LV_INDIRECT:
        emitOp("dac", textOf("i %s", lvP->nameP));
        break;
    default:
        // Inline at the break level, and everywhere under -O, without the
        // split at a byte address known when compiling.
        // The default and -Os keep the call, the inline store of a value
        // being the larger.
        if( lvP->byteWordP && (gFnP->atBreak || (gGenOpt == OPT_SPEED)) )
        {
            constStoreByte(lvP);
            break;
        }
        if( gFnP->atBreak || (gGenOpt == OPT_SPEED) )
        {
            inlineStoreByte(lvP->nameP);
            break;
        }
        emitOp("lio", lvP->nameP);
        emitOp("jda", "__stb");
        gProgram.needBytes = 1;
        break;
    }
}

// Two-word values.

// The two memory words of a long, high then low.
typedef struct Pair
{
    const char *hiP;
    const char *loP;
} Pair;

// Returns nonzero when the two-word value nP is in two memory words a load
// can name, and puts its words in *pP.
// They are a constant's two pool words, a variable, an object at a constant
// address, or gen.c's operand node.
static int
pairOf(Node *nP, Pair *pP)
{
char text[256];
const char *nameP;

    nP = strip(nP);
    if( !isPair(nP) )
    {
        return 0;
    }
    switch( (int)nP->kind )
    {
    case GN_OPERAND:
        nameP = nP->nameP;
        break;
    case N_CONST:
        pP->hiP = literal((nP->bits >> 18) & 0777777);
        pP->loP = literal(nP->bits & 0777777);
        return 1;
    case N_IDENT:
        if( nP->symP->kind != SYM_VAR )
        {
            return 0;
        }
        nameP = nameOf(nP->symP);
        break;
    case N_DEREF:
    case N_MEMBER:
        if( !layoutObjectAddr(gFnP, gSrcP->fileIndex, nP, 0, text, sizeof(text)) )
        {
            return 0;
        }
        nameP = textOf("%s", text);
        break;
    default:
        return 0;
    }
    pP->hiP = nameP;
    pP->loP = offsetText(nameP, 1);
    return 1;
}

// Returns a two-word operand named by its first word, the second following
// it, such as a pair of temporaries taken one after the other.
static Node *
pairNode(const char *nameP, Type *typeP, int mayNegZero, SrcLoc loc)
{
    return operandNode(nameP, typeP, mayNegZero, loc);
}

// Takes two temporaries in a row, for a two-word value, and returns the
// first.
// Two tempFree calls release both.
static const char *
tempPair(void)
{
const char *firstP;

    firstP = tempGet();
    tempGet();
    return firstP;
}

// Sets AC and IO to a long constant's two words.
static void
loadPairBits(TaBits bits)
{
TaBits lo;

    lo = (bits & 0777777);
    if( lo == 0 )
    {
        emitOp("cli", NULL);
    }
    else
    {
        emitOp("lio", literal(lo));
    }
    loadBits((bits >> 18) & 0777777);
}

// Sets AC and IO to the two-word lvalue's value.
// Through a pointer, the low word is at the address after the one the
// pointer word holds.
static void
lvLoadPair(LVal *lvP)
{
const char *tP;

    if( lvP->kind == LV_DIRECT )
    {
        emitOp("lac", lvP->nameP);
        emitOp("lio", offsetText(lvP->nameP, 1));
        return;
    }
    tP = tempGet();
    emitOp("lac", lvP->nameP);
    emitOp("add", "[01]");
    markAddr();
    emitOp("dac", tP);
    emitOp("lio", textOf("i %s", tP));
    emitOp("lac", textOf("i %s", lvP->nameP));
    tempFree();
}

// Stores AC and IO, a two-word value of the lvalue's type, in the lvalue.
// AC and IO keep the value.
static void
lvStorePair(LVal *lvP)
{
const char *tP;

    if( lvP->kind == LV_DIRECT )
    {
        emitOp("dac", lvP->nameP);
        emitOp("dio", offsetText(lvP->nameP, 1));
        return;
    }
    tP = tempPair();
    emitOp("dac", textOf("i %s", lvP->nameP));
    emitOp("dac", tP);
    emitOp("lac", lvP->nameP);
    emitOp("add", "[01]");
    markAddr();
    emitOp("dac", offsetText(tP, 1));
    emitOp("dio", textOf("i %s", offsetText(tP, 1)));
    emitOp("lac", tP);
    tempFree();
    tempFree();
}

// Returns nonzero when evaluating nP leaves long.am1's words and every
// temporary below it as they were, calling no function and no routine of
// long.am1.
// Any two-word operation but a load or a routine-free conversion calls one.
static int
pairSafe(Node *nP)
{
ValClass from;
ValClass to;

    if( !nP )
    {
        return 1;
    }
    switch( (int)nP->kind )
    {
    case GN_OPERAND:
    case N_CONST:
    case N_IDENT:
    case N_STRING:
        return 1;
    case N_CALL:
    case GN_INIT:
        return 0;
    case N_CONV:
    case N_CAST:
        from = valClass(nP->aP->typeP);
        to = valClass(nP->typeP);
        if( (to == VC_ULONG) && (from != VC_ULONG) && (from != VC_UNS) && (from != VC_UCHAR) && (from != VC_PTR) && (from != VC_WORD) )
        {
            return 0;
        }
        return pairSafe(nP->aP);
    case N_DEREF:
    case N_MEMBER:
    case N_ADDR:
        return pairSafe(nP->aP);
    default:
        if( isPair(nP) || isPair(nP->aP) || isPair(nP->bP) )
        {
            return 0;
        }
        return ( pairSafe(nP->aP) && pairSafe(nP->bP) && pairSafe(nP->cP) );
    }
}

static void genLong(Node *nP, int want);

// Stores b's two words in __lb, from its memory words or through IO.
static void
storeLb(Node *bP)
{
Pair pair;

    if( pairOf(bP, &pair) )
    {
        emitOp("lac", pair.hiP);
        emitOp("dac", "__lb");
        emitOp("lac", pair.loP);
        emitOp("dac", "__lb1");
        return;
    }
    genLong(bP, 1);
    emitOp("dac", "__lb");
    emitOp("dio", "__lb1");
}

// Sets AC and IO to a op b by the run-time routine, a's words in __la and
// b's in __lb.
// b is computed first when a cannot disturb __lb, else into two
// temporaries.
// With skips set, the routine can skip, as division does, and its jsp is
// written as a skip.
static void
longCallTo(const char *routineP, Node *aP, Node *bP, int skips)
{
Pair pair;
const char *tP;

    if( pairOf(bP, &pair) || !pairSafe(aP) )
    {
        if( !pairOf(bP, &pair) )
        {
            tP = tempPair();
            genLong(bP, 1);
            emitOp("dac", tP);
            emitOp("dio", offsetText(tP, 1));
            genLong(aP, 1);
            longStoreA();
            emitOp("lac", tP);
            emitOp("dac", "__lb");
            emitOp("lac", offsetText(tP, 1));
            emitOp("dac", "__lb1");
            tempFree();
            tempFree();
        }
        else
        {
            // b from its memory words by lac and dac alone, so IO keeps
            // a's low word.
            genLong(aP, 1);
            longStoreA();
            storeLb(bP);
        }
    }
    else
    {
        storeLb(bP);
        genLong(aP, 1);
        longStoreA();
    }
    if( skips )
    {
        emitSkip("jsp", routineP);
    }
    else
    {
        emitOp("jsp", routineP);
    }
    gProgram.needLong = 1;
}

// Sets AC and IO to a op b by the run-time routine named, which does not
// skip, its operands' two words each in __la and __lb.
static void
longCall(const char *routineP, Node *aP, Node *bP)
{
    longCallTo(routineP, aP, bP, 0);
}

// Sets AC and IO to a & b, a | b or a ^ b, word by word, b from its memory
// words or from two temporaries.
// IO's word goes through AC by lai and lia.
static void
genLongBitwise(const char *opP, Node *aP, Node *bP)
{
Pair pair;
const char *tP;
const char *bTempP;

    bTempP = NULL;
    if( !pairOf(bP, &pair) )
    {
        bTempP = tempPair();
        genLong(bP, 1);
        emitOp("dac", bTempP);
        emitOp("dio", offsetText(bTempP, 1));
        pair.hiP = bTempP;
        pair.loP = offsetText(bTempP, 1);
    }
    tP = tempGet();
    genLong(aP, 1);
    emitOp("dac", tP);
    emitOp("lai", NULL);
    emitOp(opP, pair.loP);
    emitOp("lia", NULL);
    emitOp("lac", tP);
    emitOp(opP, pair.hiP);
    tempFree();
    if( bTempP )
    {
        tempFree();
        tempFree();
    }
}

// Shifts AC and IO together by count places, nine at most per instruction.
static void
shiftPairBy(const char *opP, long long count)
{
char text[8];
int step;

    if( count > 36 )
    {
        count = 36;
    }
    while( count > 0 )
    {
        step = (count > 9)?9:(int)count;
        snprintf(text, sizeof(text), "%ds", step);
        emitOp(opP, text);
        count -= step;
    }
}

// Returns the int an expression of any integer class converts to, as a
// node, for a shift's count or a pointer's step given as a long.
static Node *
asInt(Node *nP)
{
Node *convP;

    if( !isPair(nP) )
    {
        return nP;
    }
    convP = treeNew(N_CONV, nP->loc);
    convP->op = CV_INT;
    convP->typeP = typeBasic(TY_INT);
    convP->aP = nP;
    return convP;
}

// Returns the mask of an 18-bit word's low n bits, n 0 to 18, as a pool
// literal.
static const char *
lowMask(int n)
{
    return literal((TaBits)((1UL << n) - 1));
}

// Shifts the unsigned long in AC and IO logically by a constant count.
static void
shiftULongBy(NodeKind kind, long long count)
{
long long rest;

    if( count <= 0 )
    {
        return;
    }
    if( count >= 36 )
    {
        emitOp("cla", NULL);
        emitOp("cli", NULL);
        return;
    }
    // By k below 18, >> rotates k and clears AC's top k bits, which the
    // rotate brought from IO, and << clears them first, so the rotate
    // brings zeros into IO.
    if( count < 18 )
    {
        if( kind == N_SHL )
        {
            emitOp("and", lowMask(18 - (int)count));
            shiftPairBy("rcl", count);
        }
        else
        {
            shiftPairBy("rcr", count);
            emitOp("and", lowMask(18 - (int)count));
        }
        return;
    }
    // By 18 or more, one word moves to the other, shifted by the rest as an
    // 18-bit word, and the other is cleared.
    rest = (count - 18);
    if( kind == N_SHL )
    {
        emitOp("lai", NULL);
        if( rest > 0 )
        {
            shiftPairBy("ral", rest);
            emitOp("and", literal((TaBits)(0777777 & ~((1UL << rest) - 1))));
        }
        emitOp("cli", NULL);
    }
    else
    {
        if( rest > 0 )
        {
            shiftPairBy("rar", rest);
            emitOp("and", lowMask(18 - (int)rest));
        }
        emitOp("lia", NULL);
        emitOp("cla", NULL);
    }
}

// Sets AC and IO to a << b or a >> b on a two-word value.
// A long's shift is by the combined shifts, which keep the sign and fill
// with it, and an unsigned long's is logical.
// A variable count goes to __lshl, __lshr, __lushl or __lushr.
static void
genLongShift(NodeKind kind, Node *aP, Node *bP)
{
long long count;
const char *tP;
const char *routineP;
int isUnsigned;

    isUnsigned = isULong(aP->typeP);
    bP = asInt(bP);
    if( constValue(bP, &count) )
    {
        genLong(aP, 1);
        if( isUnsigned )
        {
            shiftULongBy(kind, count);
        }
        else
        {
            shiftPairBy((kind == N_SHL)?"scl":"scr", (count < 0)?0:count);
        }
        return;
    }
    if( isUnsigned )
    {
        routineP = (kind == N_SHL)?"__lushl":"__lushr";
    }
    else
    {
        routineP = (kind == N_SHL)?"__lshl":"__lshr";
    }
    if( longIo() && pairSafe(aP) )
    {
        // a's low word stays in IO, which b's code can change, so the
        // count is computed first.
        // a's code leaves __lb as it was.
        genExpr(bP, 1);
        emitOp("dac", "__lb");
        genLong(aP, 1);
        longStoreA();
    }
    else if( !longIo() && pairSafe(bP) )
    {
        genLong(aP, 1);
        longStoreA();
        genExpr(bP, 1);
        emitOp("dac", "__lb");
    }
    else
    {
        tP = tempGet();
        genExpr(bP, 1);
        emitOp("dac", tP);
        genLong(aP, 1);
        longStoreA();
        emitOp("lac", tP);
        emitOp("dac", "__lb");
        tempFree();
    }
    emitOp("jsp", routineP);
    gProgram.needLong = 1;
}

static int pow2Of(Node *bP, int maxK);
static int genLongModPow2(Type *typeP, Node *aP, Node *bP);
static int ldivShared(int isMod, int isUns, Node *aP, Node *bP);
static void ldivRecord(int isMod, int isUns, Node *aP, Node *bP, Insn *callP, Insn *afterP);
static void genMemOp(const char *opP, Node *aP, Node *bP, int commutative);

// Returns nonzero when a long product of two widened ints is made by mul,
// above -O0 unless -fno-long-widemul.
static int
mulWideOn(void)
{
    return ( (gGenOpt != OPT_O0) && gGenLongWideMul );
}

// Returns the int, short, enum or char value that a long product's factor
// nP widens, a sign and at most 17 bits that mul takes whole, or NULL.
// A constant within +-0377777 returns nP itself, with *isConstP and *kP set.
static Node *
mulWideOf(Node *nP, int *isConstP, long long *kP)
{
long long value;
ValClass cls;
Node *convP;

    *isConstP = 0;
    if( constValue(nP, &value) )
    {
        if( (value < -0377777) || (value > 0377777) )
        {
            return NULL;
        }
        *isConstP = 1;
        *kP = value;
        return nP;
    }
    if( ((nP->kind != N_CONV) && (nP->kind != N_CAST)) || (nP->op != CV_INT) || !nP->aP )
    {
        return NULL;
    }
    cls = valClass(nP->aP->typeP);
    if( (cls == VC_INT) || (cls == VC_UCHAR) )
    {
        return nP->aP;
    }
    if( cls == VC_SCHAR )
    {
        // A signed char's word holds its 9 bits alone, so it is made an
        // int first to carry its sign through the word.
        convP = treeNew(N_CONV, nP->loc);
        convP->op = CV_INT;
        convP->typeP = typeBasic(TY_INT);
        convP->aP = nP->aP;
        return convP;
    }
    return NULL;
}

// Sets AC and IO to the signed long a * b with no __lmul, when both are
// one-word values widened or one is a literal that fits a word.
// Returns 1, or 0 with nothing written for any other product.
// Notes:
// - mul of two 17-bit magnitudes leaves twice their 34-bit product over
//   AC:IO, with the low word's last bit a copy of the sign.
//   scr 1s, a combined shift, therefore leaves the long itself.
// - A -0 factor gives +0.
static int
genLongMulWide(Node *aP, Node *bP)
{
Node *xP;
Node *yP;
Node *tP;
int aConst;
int bConst;
long long ka;
long long kb;

    if( !mulWideOn() )
    {
        return 0;
    }
    xP = mulWideOf(aP, &aConst, &ka);
    yP = mulWideOf(bP, &bConst, &kb);
    if( !xP || !yP || (aConst && bConst) )
    {
        return 0;
    }
    if( aConst )
    {
        tP = xP;
        xP = yP;
        yP = tP;
        kb = ka;
        bConst = 1;
    }
    if( bConst )
    {
        genExpr(xP, 1);
        emitOp("mul", literal((kb < 0)?(TaBits)(0777777 & ~(TaBits)(-kb)):(TaBits)kb));
    }
    else
    {
        genMemOp("mul", xP, yP, 1);
    }
    emitOp("scr", "1s");
    return 1;
}

// Sets AC and IO to a * b for a long or an unsigned long when either is a
// constant 2^k, by the shift a << k is written as.
// Returns nonzero when written, or 0, writing nothing, for any other
// product, at -O0 and under -fno-long-mul-pow2.
static int
genLongMulPow2(int isUnsigned, Node *aP, Node *bP)
{
int maxK;
int k;

    if( !gGenLongMulPow2 || (gGenOpt == OPT_O0) )
    {
        return 0;
    }
    maxK = isUnsigned?35:34;
    if( (k = pow2Of(bP, maxK)) < 0 )
    {
        if( (k = pow2Of(aP, maxK)) < 0 )
        {
            return 0;
        }
        aP = bP;
    }
    genLong(aP, 1);
    if( isUnsigned )
    {
        shiftULongBy(N_SHL, k);
        return 1;
    }
    // The shift keeps a -0, and a product is taken as never -0 (opMay), so
    // an operand that may be one is made +0 first.
    // The control switch's deliberate fault leaves it.
    if( may(aP) && !gGenLongMulPow2Zero )
    {
        longUnary("__lnz");
    }
    shiftPairBy("scl", k);
    return 1;
}

// Returns nonzero when the divisor of a two-word division is known to be
// within 17 bits, as a literal or a one-word value widened.
// An int made an unsigned long is not, since a negative one is near 2^36.
static int
shortDivisor(Node *bP, int isUns)
{
long long value;
ValClass cls;

    if( !gGenLdivShort || (gGenOpt == OPT_O0) )
    {
        return 0;
    }
    // The control switch's deliberate fault takes any divisor.
    if( gGenLdivShortAll )
    {
        return 1;
    }
    if( constValue(bP, &value) )
    {
        return ( (value >= (isUns?0:-0377777)) && (value <= 0377777) );
    }
    bP = strip(bP);
    if( ((bP->kind != N_CONV) && (bP->kind != N_CAST)) || (bP->op != CV_INT) || !bP->aP )
    {
        return 0;
    }
    cls = valClass(bP->aP->typeP);
    return ( (cls == VC_UCHAR) || (!isUns && ((cls == VC_INT) || (cls == VC_SCHAR))) );
}

// Returns long.am1's entry for a / b, or a % b when isMod, on two words.
// The entries for a short divisor do not bring in the divide by more than
// 17 bits.
static const char *
longDivEntry(int isMod, int isUns, Node *bP)
{
    if( shortDivisor(bP, isUns) )
    {
        if( isUns )
        {
            return ( isMod?"__lumods":"__ludivs" );
        }
        return ( isMod?"__lmods":"__ldivs" );
    }
    if( isUns )
    {
        return ( isMod?"__lumod":"__ludiv" );
    }
    return ( isMod?"__lmod":"__ldiv" );
}

// Sets AC and IO to a op b, the operator of a binary node or of a compound
// assignment, in the two-word type typeP, an unsigned long's modulo 2^36.
// A / or % shares the call of the other on the same operands (ldivShared).
static void
genLongBinary(NodeKind kind, Type *typeP, Node *aP, Node *bP)
{
int isUnsigned;
Insn *callP;

    isUnsigned = isULong(typeP);
    switch( kind )
    {
    case N_ADD:
        longCall(isUnsigned?"__luadd":"__ladd", aP, bP);
        break;
    case N_SUB:
        if( isUnsigned )
        {
            longCall(gGenSwapSub?"__luadd":"__lusub", aP, bP);
        }
        else
        {
            longCall(gGenSwapSub?"__ladd":"__lsub", aP, bP);
        }
        break;
    case N_MUL:
        if( !isUnsigned && genLongMulWide(aP, bP) )
        {
            break;
        }
        if( genLongMulPow2(isUnsigned, aP, bP) )
        {
            break;
        }
        longCall(isUnsigned?"__lumul":"__lmul", aP, bP);
        break;
    case N_DIV:
    case N_MOD:
        if( ldivShared((kind == N_MOD), isUnsigned, aP, bP) )
        {
            break;
        }
        if( (kind == N_MOD) && genLongModPow2(typeP, aP, bP) )
        {
            break;
        }
        longCallTo(longDivEntry((kind == N_MOD), isUnsigned, bP), aP, bP, 1);
        callP = emitLast();
        emitOp("jsp", "__fdiv");
        gProgram.needFault = 1;
        ldivRecord((kind == N_MOD), isUnsigned, aP, bP, callP, emitLast());
        break;
    case N_BAND:
        genLongBitwise("and", aP, bP);
        break;
    case N_BOR:
        genLongBitwise("ior", aP, bP);
        break;
    case N_BXOR:
        genLongBitwise("xor", aP, bP);
        break;
    default:
        genLongShift(kind, aP, bP);
        break;
    }
}

// Sets AC to -1, 0 or 1 as the two-word x is less than, equal to or greater
// than y.
// It calls __lcmp, which makes a -0 +0 first, or for two unsigned longs
// __lucmp, which takes every pattern as a value.
static void
genLongCompare(Node *xP, Node *yP)
{
    longCall(isULong(xP->typeP)?"__lucmp":"__lcmp", xP, yP);
}

// Sets AC to one word of the two-word value nP, its low word when low is
// set, else its high word.
// The word comes from memory when it has a memory word, else from the pair
// loaded.
static void
genLongWord(Node *nP, int low)
{
Pair pair;
ValClass from;
ValClass to;

    nP = strip(nP);
    if( pairOf(nP, &pair) )
    {
        emitOp("lac", low?pair.loP:pair.hiP);
        return;
    }
    // The low word of a one-word value widened is that value as genExpr
    // leaves it.
    // The exceptions are a signed char, widened by its sign first, and an
    // int made an unsigned long, since __lu adds 1 to a negative one.
    if( low && ((nP->kind == N_CONV) || (nP->kind == N_CAST)) && ((nP->op == CV_INT) || (nP->op == CV_PTR2INT)) && !isPair(nP->aP) )
    {
        from = valClass(nP->aP->typeP);
        to = valClass(nP->typeP);
        if( (from == VC_UNS) || (from == VC_UCHAR) || (from == VC_WORD) || (from == VC_PTR) || ((from == VC_INT) && (to == VC_LONG)) )
        {
            genExpr(nP->aP, 1);
            return;
        }
    }
    genLong(nP, 1);
    if( low )
    {
        emitOp("lai", NULL);
    }
}

// Returns nonzero when nP is a two-word constant, and puts its 36 bits in
// *bitsP.
static int
pairConstBits(Node *nP, TaBits *bitsP)
{
    nP = strip(nP);
    if( (nP->kind != N_CONST) || !isPair(nP) )
    {
        return 0;
    }
    *bitsP = (nP->bits & 0777777777777LL);
    return 1;
}

// Sets AC to +0 when the two-word value nP is 0, any other pattern
// otherwise, with no __lcmp.
// The control switch -fcontrol-long-zero-low takes the low word alone.
static void
genLongTruth(Node *nP)
{
Pair pair;
Node *sP;
Node *aP;
TaBits bits;
const char *tP;

    sP = strip(nP);
    if( gGenLongZeroLow )
    {
        genLongWord(sP, 1);
        return;
    }
    // For nP = a & c, c a constant with a word of 0, the value is a's other
    // word and c's.
    // A value with a +0 word is never -0, whose words are both all ones,
    // and sza skips on +0 alone.
    aP = NULL;
    if( sP->kind == N_BAND )
    {
        if( pairConstBits(sP->bP, &bits) )
        {
            aP = sP->aP;
        }
        else if( pairConstBits(sP->aP, &bits) )
        {
            aP = sP->bP;
        }
    }
    // A volatile operand is read whole, as genLong reads it.
    if( aP && !genHasVolatile(aP) )
    {
        if( ((bits >> 18) & 0777777) == 0 )
        {
            genLongWord(aP, 1);
            emitOp("and", literal(bits & 0777777));
            return;
        }
        if( (bits & 0777777) == 0 )
        {
            genLongWord(aP, 0);
            emitOp("and", literal((bits >> 18) & 0777777));
            return;
        }
    }
    // For a value in two memory words that cannot be -0, an unsigned
    // long's included, the words or'ed.
    // may asks of nP itself, since strip drops an unsigned long's
    // conversion to long, whose all ones is -0.
    if( !may(nP) && pairOf(sP, &pair) )
    {
        emitOp("lac", pair.hiP);
        emitOp("ior", pair.loP);
        return;
    }
    // Otherwise the pair, made +0 by __lnz when it may be -0, its words
    // or'ed.
    genLong(nP, 1);
    if( may(nP) && !gGenNoNormalize )
    {
        longUnary("__lnz");
    }
    tP = tempGet();
    emitOp("dac", tP);
    emitOp("lai", NULL);
    emitOp("ior", tP);
    tempFree();
}

// Sets AC to +0 exactly when the two-word values x and y are equal.
// Against the constant 0, a -0 constant included, it uses x's truth,
// otherwise __lcmp's or __lucmp's 0.
static void
genLongEq(Node *xP, Node *yP)
{
long long value;

    if( constValue(yP, &value) && (value == 0) )
    {
        genLongTruth(xP);
    }
    else if( constValue(xP, &value) && (value == 0) )
    {
        genLongTruth(yP);
    }
    else
    {
        genLongCompare(xP, yP);
    }
}

// Generates -x and ~x on a two-word value.
// ~ is inline on both words, keeping a -0.
// - is by __lneg, which gives no -0, or for an unsigned long by __luneg,
// modulo 2^36.
static void
genLongNegate(Node *nP, int want)
{
const char *tP;

    if( !want )
    {
        genExpr(nP->aP, 0);
        return;
    }
    genLong(nP->aP, 1);
    if( nP->kind == N_COMPL )
    {
        tP = tempGet();
        emitOp("cma", NULL);
        emitOp("dac", tP);
        emitOp("lai", NULL);
        emitOp("cma", NULL);
        emitOp("lia", NULL);
        emitOp("lac", tP);
        tempFree();
        return;
    }
    longUnary(isULong(nP->typeP)?"__luneg":"__lneg");
}

// Generates a two-word assignment, the value left in AC and IO.
static void
genLongAssign(Node *nP)
{
LVal lv;

    if( !genLvalue(nP->aP, &lv) )
    {
        return;
    }
    genLong(nP->bP, 1);
    lvStorePair(&lv);
    lvFree(&lv);
}

// Generates ++ and -- on a two-word lvalue, one added or taken by __ladd or
// __lsub.
static void
genLongIncDec(Node *nP, int want)
{
LVal lv;
const char *tP;
int up;
int post;

    if( !genLvalue(nP->aP, &lv) )
    {
        return;
    }
    up = ( (nP->kind == N_PREINC) || (nP->kind == N_POSTINC) );
    post = ( (nP->kind == N_POSTINC) || (nP->kind == N_POSTDEC) );
    lvLoadPair(&lv);
    tP = NULL;
    if( post && want )
    {
        tP = tempPair();
        emitOp("dac", tP);
        emitOp("dio", offsetText(tP, 1));
    }
    // dzm, law and dac leave IO, a's low word, as it is.
    longStoreA();
    emitOp("dzm", "__lb");
    emitOp("law", "1");
    emitOp("dac", "__lb1");
    if( isULong(nP->typeP) )
    {
        emitOp("jsp", up?"__luadd":"__lusub");
    }
    else
    {
        emitOp("jsp", up?"__ladd":"__lsub");
    }
    gProgram.needLong = 1;
    lvStorePair(&lv);
    if( tP )
    {
        emitOp("lac", tP);
        emitOp("lio", offsetText(tP, 1));
        tempFree();
        tempFree();
    }
    lvFree(&lv);
}

// Floating values.

static void genFloat(Node *nP, int want);
static void genCondValue(Node *nP, int want);
static void tableLine(const char *fmtP, const char *aP);

// The floating constants of the current function, kept after its frame.
typedef struct FloatConst
{
    TaBits bits;
    const char *labelP;
    struct FloatConst *nextP;
} FloatConst;

static FloatConst *gFloatConstsP = NULL;

// A floating operand in memory, named by the word after a jsp into
// float.am1.
typedef struct FloatAt
{
    const char *wordP;      // the operand's address, or a word holding it
    int indirect;           // wordP holds the address
    int isFloat27;          // a float's two words, not a double's three
} FloatAt;

// Returns nonzero when the type is float, double or long double.
static int
isFloatType(Type *typeP)
{
    return ( typeP && typeIsFloating(typeUnqualified(typeP)) );
}

// Returns nonzero when nP's value is floating.
static int
isFloat(Node *nP)
{
    return ( nP && isFloatType(nP->typeP) );
}

// Returns nonzero for float, two words in memory.
// A double and a long double are three.
static int
isFloat27(Type *typeP)
{
    return ( typeUnqualified(typeP)->kind == TY_FLOAT );
}

// Notes float.am1 as linked, with its section sec (FL_).
// Under -fpcheck it stops in __fault.
static void
needFloat(int sec)
{
    gProgram.needFloat |= (FL_BASE | sec);
    if( gGenFpCheck )
    {
        gProgram.needFault = 1;
    }
}

// Emits a jsp to a routine of float.am1 of the section sec.
static void
floatCall(const char *routineP, int sec)
{
    emitOp("jsp", routineP);
    needFloat(sec);
}

// Emits a jsp to a routine of float.am1 followed by its operand's word.
// The word is the operand's address, or with indirect the address of a word
// holding it, the routine's name then ending in i.
static void
floatCallAt(const char *routineP, const char *wordP, int indirect, int sec)
{
    emitOp("jsp", indirect?textOf("%si", routineP):routineP);
    emitWord(wordP);
    needFloat(sec);
}

// Returns the label of a floating constant's three words, kept after the
// current function, once for each value.
static const char *
floatConst(TaBits bits)
{
FloatConst *cP;
unsigned long words[3];
char text[32];
int k;

    for( cP = gFloatConstsP; cP; cP = cP->nextP )
    {
        if( cP->bits == bits )
        {
            return cP->labelP;
        }
    }
    cP = treeAlloc(sizeof(FloatConst));
    cP->bits = bits;
    cP->labelP = newLabel();
    cP->nextP = gFloatConstsP;
    gFloatConstsP = cP;
    taFloatWords(bits, TA_F35, words);
    tableLine("%s,", cP->labelP);
    for( k = 0; k < 3; k++ )
    {
        snprintf(text, sizeof(text), "0%06lo", words[k]);
        tableLine("    %s", text);
    }
    return cP->labelP;
}

// Returns nonzero when the floating value nP is in memory a jsp's word can
// name with no code first, and sets *atP to say where.
// Such a value is a constant, a variable, a constant address, a double
// operand node, or what a pointer variable points to.
static int
floatAtOf(Node *nP, FloatAt *atP)
{
char text[256];
const char *nameP;

    nP = strip(nP);
    // A float widened is widened exactly by its loader.
    while( ((nP->kind == N_CONV) || (nP->kind == N_CAST)) && (nP->op == CV_F2F) && !isFloat27(nP->typeP) && isFloat27(nP->aP->typeP) )
    {
        nP = strip(nP->aP);
    }
    atP->indirect = 0;
    atP->isFloat27 = isFloat27(nP->typeP);
    switch( (int)nP->kind )
    {
    case N_CONST:
        atP->wordP = floatConst(nP->bits);
        atP->isFloat27 = 0;
        return 1;
    case GN_OPERAND:
        atP->wordP = nP->nameP;
        return 1;
    case N_IDENT:
        if( nP->symP->kind != SYM_VAR )
        {
            return 0;
        }
        atP->wordP = nameOf(nP->symP);
        return 1;
    case N_DEREF:
    case N_MEMBER:
        if( layoutObjectAddr(gFnP, gSrcP->fileIndex, nP, 0, text, sizeof(text)) )
        {
            atP->wordP = textOf("%s", text);
            return 1;
        }
        if( (nP->kind == N_MEMBER) && ((nP->memberP->offset != 0) || (nP->aP->kind != N_DEREF)) )
        {
            return 0;
        }
        nameP = pointerWordOf(strip((nP->kind == N_MEMBER)?nP->aP->aP:nP->aP));
        if( !nameP )
        {
            return 0;
        }
        atP->wordP = nameP;
        atP->indirect = 1;
        return 1;
    default:
        return 0;
    }
}

// Loads FA, or FB when toB is set, with the operand in memory.
static void
floatLoadAt(FloatAt *atP, int toB)
{
const char *routineP;

    if( atP->isFloat27 )
    {
        routineP = toB?"__fflb":"__ffld";
    }
    else
    {
        routineP = toB?"__flb":"__fld";
    }
    floatCallAt(routineP, atP->wordP, atP->indirect, atP->isFloat27?FL_F27:0);
}

// Loads FA with the floating lvalue's value, of the type.
static void
floatLoadLv(LVal *lvP, Type *typeP)
{
int f27;

    f27 = isFloat27(typeP);
    floatCallAt(f27?"__ffld":"__fld", lvP->nameP, (lvP->kind == LV_INDIRECT), f27?FL_F27:0);
}

// Stores FA in the floating lvalue of the type, a float rounded to 27 bits
// first, which FA keeps.
static void
floatStoreLv(LVal *lvP, Type *typeP)
{
int f27;

    f27 = isFloat27(typeP);
    floatCallAt(f27?"__ffst":"__fst", lvP->nameP, (lvP->kind == LV_INDIRECT), f27?FL_F27:0);
}

// Stores FA in the floating object of the type at the address text, a
// float rounded first.
static void
floatStoreAt(const char *nameP, Type *typeP)
{
int f27;

    f27 = isFloat27(typeP);
    floatCallAt(f27?"__ffst":"__fst", nameP, 0, f27?FL_F27:0);
}

// Loads FA with the floating object of the type at the address text.
static void
floatLoadFrom(const char *nameP, Type *typeP)
{
int f27;

    f27 = isFloat27(typeP);
    floatCallAt(f27?"__ffld":"__fld", nameP, 0, f27?FL_F27:0);
}

// Copies a floating value to the object of type toTypeP named toP, word by
// word and not through FA, when nothing wants the value after the store.
// The value is one of the same format named in memory, or a constant.
// At the default and -Os it does so only where the words are no more than
// the calls' four, as a zero's and a float's are.
// Returns 1 when it did, else 0 with nothing generated.
static int
genFloatCopy(const char *toP, Type *toTypeP, Node *nP)
{
FloatAt at;
unsigned long words[3];
const char *fromP;
int f27;
int count;
int cost;
int k;

    if( (gGenOpt == OPT_O0) || !gGenFloatCopy || (toTypeP->quals & Q_VOLATILE) || genHasVolatile(nP) )
    {
        return 0;
    }
    nP = strip(nP);
    f27 = isFloat27(toTypeP);
    count = f27?2:3;
    fromP = NULL;
    cost = 2 * count;
    if( nP->kind == N_CONST )
    {
        if( isFloat27(nP->typeP) != f27 )
        {
            return 0;
        }
        taFloatWords(nP->bits, f27?TA_F27:TA_F35, words);
        for( k = 0; k < count; k++ )
        {
            cost -= (words[k] == 0);
        }
    }
    else
    {
        if( (nP->kind != N_IDENT) && (nP->kind != N_DEREF) && (nP->kind != N_MEMBER) && (nP->kind != GN_OPERAND) )
        {
            return 0;
        }
        if( !floatAtOf(nP, &at) || at.indirect || (at.isFloat27 != f27) )
        {
            return 0;
        }
        fromP = at.wordP;
    }
    if( (cost > 4) && (gGenOpt != OPT_SPEED) )
    {
        return 0;
    }
    // -fcontrol-float-copy-short leaves the last word out.
    for( k = 0; k < (count - gGenFloatCopyShort); k++ )
    {
        if( fromP )
        {
            emitOp("lac", offsetText(fromP, k));
        }
        else if( words[k] == 0 )
        {
            emitOp("dzm", offsetText(toP, k));
            continue;
        }
        else
        {
            loadBits(words[k]);
        }
        emitOp("dac", offsetText(toP, k));
    }
    return 1;
}

// Takes count temporaries in a row and returns the first.
// Each is released by a tempFree call.
static const char *
tempWords(int count)
{
const char *firstP;

    firstP = tempGet();
    while( count > 1 )
    {
        tempGet();
        count--;
    }
    return firstP;
}

// Releases count temporaries.
static void
tempFreeWords(int count)
{
    while( count > 0 )
    {
        tempFree();
        count--;
    }
}

// Returns the routine of + - * / on FA and FB, or reversed of FB op FA,
// and puts its section in *secP.
static const char *
floatRoutine(NodeKind kind, int reversed, int *secP)
{
    *secP = 0;
    switch( kind )
    {
    case N_ADD:
        return "__fadd";
    case N_SUB:
        return reversed?"__frsb":"__fsub";
    case N_MUL:
        *secP = FL_MUL;
        return "__fmul";
    default:
        *secP = FL_DIV;
        return reversed?"__frqu":"__fquo";
    }
}

// Returns nonzero when float.am1's operation entries take a double in
// memory as FB themselves, as __faddm A does.
// They do above -O0 unless -fno-float-fb is given.
static int
floatFb(void)
{
    return ( (gGenOpt != OPT_O0) && gGenFloatFb );
}

// Returns nonzero when an operand in memory whose address is computed is
// taken from there, not moved through FA to a temporary.
// It is above -O0 unless -fno-float-ptr is given.
static int
floatPtr(void)
{
    return ( floatFb() && gGenFloatPtr );
}

// Computes the address of the floating object nP, such as a[i] or p->x, and
// sets *atP to say where it is, *lvP its lvalue, which lvFree then frees.
// Returns 0 with nothing generated for any other expression.
static int
floatAtLv(Node *nP, FloatAt *atP, LVal *lvP)
{
    nP = strip(nP);
    // A float widened is widened exactly by its loader.
    while( ((nP->kind == N_CONV) || (nP->kind == N_CAST)) && (nP->op == CV_F2F) && !isFloat27(nP->typeP) && isFloat27(nP->aP->typeP) )
    {
        nP = strip(nP->aP);
    }
    if( !floatPtr() || ((nP->kind != N_DEREF) && (nP->kind != N_MEMBER)) || !genLvalue(nP, lvP) )
    {
        return 0;
    }
    atP->wordP = lvP->nameP;
    atP->indirect = (lvP->kind == LV_INDIRECT);
    atP->isFloat27 = isFloat27(nP->typeP);
    return 1;
}

// Sets FA to FA op the operand in memory, by the routine named, which takes
// FB, as __fadd does.
// With floatFb and a double by name, it is jsp OPm A, as with __faddm, and
// the operation takes the double as FB itself.
// With floatPtr and a double through a pointer it is jsp OPi P in the same
// way.
// Otherwise FB is loaded first.
static void
floatOpAt(const char *routineP, FloatAt *atP, int sec)
{
    if( floatFb() && !atP->isFloat27 && !atP->indirect )
    {
        floatCallAt(textOf("%sm", routineP), atP->wordP, 0, sec);
        return;
    }
    if( floatPtr() && !atP->isFloat27 && atP->indirect )
    {
        floatCallAt(routineP, atP->wordP, 1, sec);
        return;
    }
    floatLoadAt(atP, 1);
    floatCall(routineP, sec);
}

// Sets FA to a op b for + - * /, or for compare sets AC to -1, 0 or 1 by
// __fcmp.
// b comes from memory when it is there.
// Otherwise, except for compare, a comes from memory and the operation is
// reversed.
// An object whose address must be computed comes next, in the same order,
// its address computed first (floatAtLv).
// Otherwise b is computed first into a temporary.
static void
genFloatOp(NodeKind kind, int compare, Node *aP, Node *bP)
{
FloatAt at;
LVal lv;
const char *tP;
const char *routineP;
int sec;

    sec = 0;
    routineP = compare?"__fcmp":floatRoutine(kind, 0, &sec);
    if( floatAtOf(bP, &at) )
    {
        genFloat(aP, 1);
        floatOpAt(routineP, &at, sec);
        return;
    }
    if( !compare && floatAtOf(aP, &at) )
    {
        genFloat(bP, 1);
        floatOpAt(floatRoutine(kind, 1, &sec), &at, sec);
        return;
    }
    if( floatAtLv(bP, &at, &lv) )
    {
        genFloat(aP, 1);
        floatOpAt(routineP, &at, sec);
        lvFree(&lv);
        return;
    }
    if( !compare && floatAtLv(aP, &at, &lv) )
    {
        genFloat(bP, 1);
        floatOpAt(floatRoutine(kind, 1, &sec), &at, sec);
        lvFree(&lv);
        return;
    }
    tP = tempWords(3);
    genFloat(bP, 1);
    floatCallAt("__fst", tP, 0, 0);
    genFloat(aP, 1);
    at.wordP = tP;
    at.indirect = 0;
    at.isFloat27 = 0;
    floatOpAt(routineP, &at, sec);
    tempFreeWords(3);
}

// Sets AC to -1, 0 or 1 as the floating x is less than, equal to or
// greater than y.
static void
genFloatCompare(Node *xP, Node *yP)
{
    genFloatOp(N_SUB, 1, xP, yP);
}

// Returns nonzero when nP is the floating constant 0.
static int
floatZero(Node *nP)
{
    nP = strip(nP);
    return ( (nP->kind == N_CONST) && isFloat(nP) && (nP->bits == 0) );
}

// Returns nonzero when a floating value's sign and zero are tested by its
// words, which is above -O0 unless -fno-float-sign is given.
static int
floatSignOn(void)
{
    return ( (gGenOpt != OPT_O0) && gGenFloatSign );
}

// Sets AC to the word of the floating value nP in memory that is +0 exactly
// when the value is 0 and has its sign, a double's middle word, a float's
// first.
// Returns nonzero when loaded, or 0, writing nothing, where that word is
// not loaded.
static int
floatWordLoad(Node *nP)
{
FloatAt at;
const char *tP;
const char *textP;
int middle;

    // Not for a volatile nP, whose read is the package's, never deleted.
    if( !floatSignOn() || genHasVolatile(nP) || (strip(nP)->kind == N_CONST) || !floatAtOf(nP, &at) )
    {
        return 0;
    }
    // A nonzero value's word can be -0, a negative one's top bits all ones,
    // which sza and the sign skips read correctly.
    // -fcontrol-fsign-wrong-word reads a double's first word, its exponent.
    middle = ( !at.isFloat27 && !gGenFsignWrongWord );
    if( !at.indirect )
    {
        emitOp("lac", middle?textOf("%s+1", at.wordP):at.wordP);
        return 1;
    }
    // A double through a pointer only under -O, where its address + 1 in a
    // temporary is 4 words for the load's 2 and the call's time.
    if( middle && (gGenOpt != OPT_SPEED) )
    {
        return 0;
    }
    tP = at.wordP;
    if( middle )
    {
        tP = tempGet();
        emitOp("lac", at.wordP);
        emitOp("add", "[01]");
        emitOp("dac", tP);
    }
    textP = textOf("i %s", tP);
    irNoteIndirect(textP, tP);
    emitOp("lac", textP);
    if( middle )
    {
        tempFree();
    }
    return 1;
}

// Sets AC to 0 when the floating value is 0, nonzero otherwise, from its
// word in memory (floatWordLoad), else from FA's middle word.
static void
genFloatTruth(Node *nP)
{
    if( floatWordLoad(nP) )
    {
        return;
    }
    genFloat(nP, 1);
    emitOp("lac", "__faH");
}

// Sets AC's sign exactly when the floating nP is below 0, or with above
// when it is above 0, with no call of __fcmp.
static void
floatSignWord(Node *nP, int above)
{
    // FA holds a double's words, so its middle word serves as one in memory
    // does (floatWordLoad).
    if( !floatWordLoad(nP) )
    {
        genFloat(nP, 1);
        emitOp("lac", "__faH");
    }
    // For above, the word is made its complement unless +0.
    // A positive word is then negative, and a negative one positive or +0.
    if( above )
    {
        emitSkip("sza", NULL);
        emitOp("cma", NULL);
    }
}

// Sets AC to 0 exactly when the floating a and b are equal, by the other's
// truth against a constant 0, else by __fcmp.
static void
genFloatEq(Node *aP, Node *bP)
{
    if( floatZero(bP) )
    {
        genFloatTruth(aP);
    }
    else if( floatZero(aP) )
    {
        genFloatTruth(bP);
    }
    else
    {
        genFloatCompare(aP, bP);
    }
}

// Sets FA to the integer value of the type in AC, or a long's in AC and IO.
// An unsigned converts as a long with a high word of 0, an unsigned long by
// __fltou, which takes its top bit as a value bit.
static void
floatFromAC(Type *fromP)
{
ValClass from;

    from = valClass(fromP);
    if( isPairClass(from) )
    {
        emitOp("dac", "__fi");
        emitOp("dio", "__fi1");
        if( isULong(fromP) )
        {
            floatCall("__fltou", FL_FROMI | FL_FROMUL);
        }
        else
        {
            floatCall("__fltof", FL_FROMI);
        }
        return;
    }
    if( isUns(fromP) )
    {
        emitOp("dac", "__fi1");
        emitOp("dzm", "__fi");
        floatCall("__fltof", FL_FROMI);
        return;
    }
    if( from == VC_SCHAR )
    {
        convertAC(fromP, typeBasic(TY_INT), 0);
    }
    emitOp("dac", "__fi");
    floatCall("__fitof", FL_FROMI);
}

// Sets AC, or a long's AC and IO, to FA truncated toward zero to the
// integer type, leaving no -0.
static void
floatToAC(Type *toP)
{
    if( isBoolType(toP) )
    {
        // A compound assignment to a _Bool, where FA's middle word is 0
        // exactly when its value is.
        emitOp("lac", "__faH");
        emitSkip("sza", NULL);
        emitOp("law", "01");
        return;
    }
    if( isULong(toP) )
    {
        floatCall("__fftoul", FL_TOI | FL_TOUL);
        return;
    }
    if( isPairClass(valClass(toP)) )
    {
        floatCall("__fftol", FL_TOI);
        return;
    }
    if( isUns(toP) )
    {
        floatCall("__fftou", FL_TOU);
        return;
    }
    floatCall("__fftoi", FL_TOI);
    convertAC(typeBasic(TY_INT), toP, 0);
}

// Rounds FA to a float's 27 bits, __frnd's one rounding.
// -fcontrol-frnd-drop-all writes none.
static void
floatRound(void)
{
    if( gGenRoundDropAll )
    {
        needFloat(FL_F27);
        return;
    }
    floatCall("__frnd", FL_F27);
}

// Returns nonzero when a value already a float's is not rounded again,
// which is above -O0 unless -fno-round-once is given.
static int
roundOnce(void)
{
    return ( (gGenOpt != OPT_O0) && gGenRoundOnce );
}

// Returns nonzero when FA holds a float's value after genFloat(nP, 1), so
// a rounding would change nothing.
static int
floatIsRounded(Node *nP)
{
    nP = strip(nP);
    if( !isFloat27(nP->typeP) )
    {
        return 0;
    }
    // A conversion to float rounds, though an int's 18 bits need none.
    // A float loaded by __ffld is exact, and a store by __ffst leaves FA
    // rounded.
    // A float function's result was rounded by its return, and a tail call
    // takes it as it stands.
    // A constant is left out, its three words a double's.
    switch( (int)nP->kind )
    {
    case N_CONV:
    case N_CAST:
        return ( (nP->op == CV_F2F) || (nP->op == CV_I2F) );
    case N_IDENT:
        return ( nP->symP->kind == SYM_VAR );
    case N_DEREF:
    case N_MEMBER:
    case N_ASSIGN:
    case N_CALL:
        return 1;
    default:
        return 0;
    }
}

// Sets FA to a value to be stored in a float by __ffst or __ffsti, which
// round it themselves, so a conversion to float leaves its rounding to the
// store.
// Returns nonzero when it was generated so, else 0 with nothing generated.
static int
genFloatToStore(Node *nP, Type *toP)
{
Node *sP;

    // Under -fpcheck the store stops where the conversion would have, at
    // its jsp.
    sP = strip(nP);
    if( !roundOnce() || !isFloat27(toP) || ((sP->kind != N_CONV) && (sP->kind != N_CAST)) || !isFloat27(sP->typeP) )
    {
        return 0;
    }
    if( sP->op == CV_F2F )
    {
        genExpr(sP->aP, 1);
        return 1;
    }
    if( sP->op == CV_I2F )
    {
        genExpr(sP->aP, 1);
        floatFromAC(sP->aP->typeP);
        return 1;
    }
    return 0;
}

// Generates lhs = rhs, both floating, the value stored left in FA when
// want is set.
static void
genFloatAssign(Node *nP, int want)
{
LVal lv;

    if( !genLvalue(nP->aP, &lv) )
    {
        return;
    }
    if( !want && (lv.kind == LV_DIRECT) && genFloatCopy(lv.nameP, nP->aP->typeP, nP->bP) )
    {
        lvFree(&lv);
        return;
    }
    if( !genFloatToStore(nP->bP, nP->aP->typeP) )
    {
        genFloat(nP->bP, 1);
    }
    floatStoreLv(&lv, nP->aP->typeP);
    lvFree(&lv);
}

// Generates lhs op= rhs when the operation's type is floating.
// rhs goes first, into a temporary unless it is in memory.
// Under floatPtr a floating lhs is then taken from memory, the operation
// reversed, with no temporary.
// The result is left in FA, or for an integer lhs in AC, or AC and IO.
static void
genFloatOpAssign(Node *nP)
{
LVal lv;
FloatAt at;
Type *lhsTypeP;
const char *tP;
const char *routineP;
int sec;

    lhsTypeP = typeUnqualified(nP->aP->typeP);
    if( !genLvalue(nP->aP, &lv) )
    {
        return;
    }
    tP = NULL;
    if( !floatAtOf(nP->bP, &at) )
    {
        if( floatPtr() && isFloatType(lhsTypeP) )
        {
            genFloat(nP->bP, 1);
            at.wordP = lv.nameP;
            at.indirect = (lv.kind == LV_INDIRECT);
            at.isFloat27 = isFloat27(lhsTypeP);
            routineP = floatRoutine((NodeKind)nP->op, 1, &sec);
            floatOpAt(routineP, &at, sec);
            floatStoreLv(&lv, lhsTypeP);
            lvFree(&lv);
            return;
        }
        tP = tempWords(3);
        genFloat(nP->bP, 1);
        floatCallAt("__fst", tP, 0, 0);
        at.wordP = tP;
        at.indirect = 0;
        at.isFloat27 = 0;
    }
    if( isFloatType(lhsTypeP) )
    {
        floatLoadLv(&lv, lhsTypeP);
    }
    else
    {
        if( isPairClass(valClass(lhsTypeP)) )
        {
            lvLoadPair(&lv);
        }
        else
        {
            lvLoad(&lv);
        }
        floatFromAC(lhsTypeP);
    }
    routineP = floatRoutine((NodeKind)nP->op, 0, &sec);
    floatOpAt(routineP, &at, sec);
    if( isFloatType(lhsTypeP) )
    {
        floatStoreLv(&lv, lhsTypeP);
    }
    else
    {
        floatToAC(lhsTypeP);
        if( isPairClass(valClass(lhsTypeP)) )
        {
            lvStorePair(&lv);
        }
        else
        {
            lvStore(&lv);
        }
    }
    if( tP )
    {
        tempFreeWords(3);
    }
    lvFree(&lv);
}

// Generates ++ and -- on a floating lvalue, adding or taking away 1.0,
// float.am1's __fone.
// A postfix one's old value is kept in a temporary when wanted.
static void
genFloatIncDec(Node *nP, int want)
{
LVal lv;
const char *tP;
int up;
int post;

    if( !genLvalue(nP->aP, &lv) )
    {
        return;
    }
    up = ( (nP->kind == N_PREINC) || (nP->kind == N_POSTINC) );
    post = ( (nP->kind == N_POSTINC) || (nP->kind == N_POSTDEC) );
    floatLoadLv(&lv, nP->aP->typeP);
    tP = NULL;
    if( post && want )
    {
        tP = tempWords(3);
        floatCallAt("__fst", tP, 0, 0);
    }
    if( floatFb() )
    {
        floatCallAt(up?"__faddm":"__fsubm", "__fone", 0, 0);
    }
    else
    {
        floatCallAt("__flb", "__fone", 0, 0);
        floatCall(up?"__fadd":"__fsub", 0);
    }
    floatStoreLv(&lv, nP->aP->typeP);
    if( tP )
    {
        floatCallAt("__fld", tP, 0, 0);
        tempFreeWords(3);
    }
    lvFree(&lv);
}

// Sets FA to a floating expression's value, or with want 0 generates only
// its effects.
// An object through a pointer is still read, as it can be volatile.
static void
genFloat(Node *nP, int want)
{
FloatAt at;
LVal lv;

    switch( (int)nP->kind )
    {
    case N_CONST:
        if( !want )
        {
            break;
        }
        if( nP->bits == 0 )
        {
            floatCall("__fzro", 0);
        }
        else if( floatAtOf(nP, &at) )
        {
            floatLoadAt(&at, 0);
        }
        break;
    case GN_OPERAND:
    case N_IDENT:
        if( (nP->kind == N_IDENT) && (nP->symP->kind != SYM_VAR) )
        {
            unsupported(nP->loc, "this use of a function is");
        }
        else if( want && floatAtOf(nP, &at) )
        {
            floatLoadAt(&at, 0);
        }
        break;
    case N_DEREF:
    case N_MEMBER:
        if( floatAtOf(nP, &at) )
        {
            floatLoadAt(&at, 0);
        }
        else if( genLvalue(nP, &lv) )
        {
            floatLoadLv(&lv, nP->typeP);
            lvFree(&lv);
        }
        break;
    case N_CONV:
    case N_CAST:
        switch( nP->op )
        {
        case CV_NONE:
            genFloat(nP->aP, want);
            break;
        case CV_I2F:
            if( !want )
            {
                genExpr(nP->aP, 0);
                break;
            }
            genExpr(nP->aP, 1);
            floatFromAC(nP->aP->typeP);
            // An int fits a float's 27 bits, but a long might not.
            if( isFloat27(nP->typeP) && isPair(nP->aP) )
            {
                floatRound();
            }
            break;
        case CV_F2F:
            genFloat(nP->aP, want);
            if( want && isFloat27(nP->typeP) )
            {
                floatRound();
            }
            break;
        default:
            unsupported(nP->loc, "this conversion is");
            break;
        }
        break;
    case N_NEG:
        genFloat(nP->aP, want);
        if( want )
        {
            floatCall("__fneg", 0);
        }
        break;
    case N_ADD:
    case N_SUB:
    case N_MUL:
    case N_DIV:
        if( want || (nP->kind == N_DIV) )
        {
            // A discarded division still runs, for its stop under
            // -fpcheck.
            genFloatOp(nP->kind, 0, nP->aP, nP->bP);
        }
        else
        {
            genExpr(nP->aP, 0);
            genExpr(nP->bP, 0);
        }
        break;
    case N_ASSIGN:
        genFloatAssign(nP, want);
        break;
    case N_OPASSIGN:
        genFloatOpAssign(nP);
        break;
    case N_PREINC:
    case N_PREDEC:
    case N_POSTINC:
    case N_POSTDEC:
        genFloatIncDec(nP, want);
        break;
    case N_COMMA:
        genExpr(nP->aP, 0);
        genExpr(nP->bP, want);
        break;
    case N_COND:
        genCondValue(nP, want);
        break;
    case N_CALL:
        genCall(nP);
        break;
    default:
        unsupported(nP->loc, "this floating expression is");
        break;
    }
}

static int hasSideEffect(Node *nP);

// Returns nonzero when b, the right operand of an operation whose left
// operand a is computed after it, is a word element read through its
// address as the operation's operand.
// It then computes the address into *lvP.
static int
elemOperand(Node *aP, Node *bP, LVal *lvP)
{
Node *eP;

    eP = strip(bP);
    if( (gGenOpt == OPT_O0) || !gGenElemOperand || isPair(eP) || isFloat(eP) || (valClass(eP->typeP) == VC_NONE) || isCharType(eP->typeP) )
    {
        return 0;
    }
    if( !((eP->kind == N_DEREF) || ((eP->kind == N_MEMBER) && !typeIsPartField(eP->memberP))) )
    {
        return 0;
    }
    // a must call nothing and store nothing, and neither may be volatile,
    // so reading the element after a reads what reading it first would.
    if( genHasVolatile(aP) || genHasVolatile(bP) || (!gGenElemOverCall && hasSideEffect(aP)) )
    {
        return 0;
    }
    if( !genLvalue(eP, lvP) )
    {
        return 0;
    }
    if( (lvP->kind != LV_DIRECT) && (lvP->kind != LV_INDIRECT) )
    {
        lvFree(lvP);
        return 0;
    }
    gElemOperands++;
    return 1;
}

// Sets AC to a op b for an operator with a memory form, using b's operand
// directly when it has one.
// The operators with a memory form are add, sub, and, ior, xor and mul.
// A commutative operator may take a's operand instead.
static void
genMemOp(const char *opP, Node *aP, Node *bP, int commutative)
{
const char *operandP;
const char *tP;
LVal lv;

    if( (operandP = operandOf(bP)) )
    {
        genExpr(aP, 1);
        emitOp(opP, operandP);
    }
    else if( commutative && (operandP = operandOf(aP)) )
    {
        genExpr(bP, 1);
        emitOp(opP, operandP);
    }
    else if( elemOperand(aP, bP, &lv) )
    {
        // b's address first, then a, then the operation through it.
        genExpr(aP, 1);
        emitOp(opP, lvOperand(&lv));
        lvFree(&lv);
    }
    else if( (strcmp(opP, "sub") == 0) && (operandP = operandOf(aP)) )
    {
        // a - b is written as a + (-b).
        // The cma of +0 is -0, which the add clears.
        genExpr(bP, 1);
        emitOp("cma", NULL);
        emitOp("add", operandP);
    }
    else
    {
        tP = tempGet();
        genExpr(bP, 1);
        emitOp("dac", tP);
        genExpr(aP, 1);
        emitOp(opP, tP);
        tempFree();
    }
}

// Sets AC to a * b.
static void
genMul(Node *aP, Node *bP)
{
    genMemOp("mul", aP, bP, 1);
    // mul leaves the product shifted one place left in AC:IO.
    // Shifting the pair 17 places left leaves its low word, with its sign,
    // in AC, when the product fits a word as C requires.
    emitOp("scl", "9s");
    emitOp("scl", "8s");
}

// The last division of one word by div in the current function, which a
// later / or % of the same operands may share, since div leaves the
// quotient in AC and the remainder in IO.
typedef struct DivShare
{
    int valid;
    const char *aP;             // the dividend's word
    const char *bP;             // the divisor's word or pool literal
    int isUns;
    int isMod;                  // it was a %
    Insn *afterP;               // the entry after which its code went on,
                                // the div's no-skip instruction or a
                                // multiply form's last
    UnsGroup *gP;               // its UNS_DIVCONST group, or NULL
    Insn *formBeforeP;          // a / written as a multiply (genDivConst),
                                // the entry before the form, a in AC
    const char *quotP;          // a %'s quotient kept for the / that
                                // shares its div
} DivShare;

static DivShare gDivShare;


// Returns nonzero when nP, stripped, is a local scalar no pointer reaches,
// since code between two divisions can store through a pointer.
// Such a scalar is a parameter or an automatic with its frame words, its
// address never taken, and not volatile.
static int
shareLocal(Node *nP)
{
Symbol *symP;

    nP = strip(nP);
    if( (nP->kind != N_IDENT) || !(symP = nP->symP) || (symP->kind != SYM_VAR) )
    {
        return 0;
    }
    if( !(symP->isParam || ((symP->scopeLevel > 0) && (symP->storage != SC_STATIC) && (symP->storage != SC_EXTERN))) )
    {
        return 0;
    }
    return !( symP->addressTaken || symP->blockWord || (symP->typeP->quals & Q_VOLATILE) );
}

// Returns the word of a one-word shareLocal, NULL for any other.
static const char *
shareWord(Node *nP)
{
    if( !shareLocal(nP) )
    {
        return NULL;
    }
    return variableOf(strip(nP));
}

// Finds the operands a division can share by, the dividend a local's word,
// the divisor one too or a constant other than 0 and a power of two.
// A power of two's / and % are not both div (genDivPow2).
// Returns nonzero with *aPP and *bPP set when found.
static int
shareOperands(Node *aP, Node *bP, const char **aPP, const char **bPP)
{
long long value;

    if( !gGenDivShare || (gGenOpt == OPT_O0) || !(*aPP = shareWord(aP)) )
    {
        return 0;
    }
    if( constValue(bP, &value) )
    {
        if( (value == 0) || (pow2Of(bP, 17) >= 0) )
        {
            return 0;
        }
        *bPP = operandOf(bP);
    }
    else
    {
        *bPP = shareWord(bP);
    }
    return ( *bPP != NULL );
}

// Records the division just written for a later one to share.
static void
divRecord(const char *aP, const char *bP, int isUns, int isMod, Insn *afterP, UnsGroup *gP, Insn *formBeforeP)
{
    gDivShare.valid = 1;
    gDivShare.aP = aP;
    gDivShare.bP = bP;
    gDivShare.isUns = isUns;
    gDivShare.isMod = isMod;
    gDivShare.afterP = afterP;
    gDivShare.gP = gP;
    gDivShare.formBeforeP = formBeforeP;
    gDivShare.quotP = NULL;
}

// Returns nonzero when the code written since afterP, a division's last
// entry, leaves its results good for one of the same operands.
// stale, a test fault, ignores stores to the count words of wordsPP.
static int
shareClear(const Insn *afterP, const char *const *wordsPP, int count, int ioFree, int stale)
{
const Insn *iP;
const OpInfo *infoP;
int k;

    // The code must hold no label, which would be another way in, and no
    // __asm, volatile access, call or IOT.
    // Nothing may write IO unless ioFree says the results are not in IO.
    // Nothing may store to any of the count words of wordsPP, the
    // dividend's and divisor's.
    // A store through a pointer cannot reach them (shareLocal).
    for( iP = afterP->nextP; iP; iP = iP->nextP )
    {
        if( iP->commentP || iP->deleted )
        {
            continue;
        }
        if( !iP->opP )
        {
            return 0;
        }
        infoP = iP->infoP;
        if( iP->raw || (iP->flags & INSN_KEEP) || !infoP || (infoP->flags & (OPF_CALL | OPF_IOT)) || ((infoP->writes & LOC_IO) && !ioFree) )
        {
            return 0;
        }
        if( (infoP->writes & LOC_MEM) && iP->argP && !stale )
        {
            for( k = 0; k < count; k++ )
            {
                if( strcmp(iP->argP, wordsPP[k]) == 0 )
                {
                    return 0;
                }
            }
        }
    }
    return 1;
}

// Returns shareClear's answer for the recorded division of one word.
static int
divShareClear(void)
{
const char *wordsPP[2];

    wordsPP[0] = gDivShare.aP;
    wordsPP[1] = gDivShare.bP;
    return shareClear(gDivShare.afterP, wordsPP, 2, 0, gGenDivShareStore);
}

// Puts an instruction after afterP, an entry of the division's code, with
// its tree node, and returns it.
static Insn *
divInsert(Insn *afterP, const char *opP, const char *argP)
{
Insn *iP;

    iP = emitInsertAfter(afterP, opP, argP);
    iP->nodeP = afterP->nodeP;
    return iP;
}

// Generates a / or % of a by b that shares the recorded division's div,
// when that was the other of the two on the same operands and the code
// since leaves its results (divShareClear).
// Returns nonzero when it wrote the result into AC.
static int
divShared(Node *aP, Node *bP, int isUns, int isMod)
{
const char *aWordP;
const char *bWordP;
Insn *iP;
const char *tP;

    if( !gDivShare.valid || !shareOperands(aP, bP, &aWordP, &bWordP) )
    {
        return 0;
    }
    if( (strcmp(aWordP, gDivShare.aP) != 0) || (strcmp(bWordP, gDivShare.bP) != 0) || (isUns != gDivShare.isUns) || (isMod == gDivShare.isMod) || !divShareClear() )
    {
        return 0;
    }
    gDivShare.valid = 0;
    // A % after a / takes the remainder from IO.
    if( isMod )
    {
        // A / made a multiply goes back to div, its form's words given
        // back, and its group is never made one.
        // The multiply and a second div cost more than the one div.
        if( gDivShare.formBeforeP )
        {
            // The multiply's form back to div, after a's load.
            for( iP = gDivShare.formBeforeP->nextP; iP; iP = iP->nextP )
            {
                if( iP->opP && !iP->commentP )
                {
                    iP->deleted = 1;
                }
                if( iP == gDivShare.afterP )
                {
                    break;
                }
            }
            iP = divInsert(gDivShare.formBeforeP, "lio", gDivShare.aP);
            iP = divInsert(iP, "scr", "9s");
            iP = divInsert(iP, "scr", "8s");
            iP = divInsert(iP, "div", gDivShare.bP);
            iP->isSkip = 1;
            divInsert(iP, "jsp", "__fdiv");
            gProgram.needFault = 1;
        }
        if( gDivShare.gP )
        {
            gDivShare.gP->shared = 1;
        }
        if( isUns )
        {
            emitOp("lai", NULL);
        }
        else
        {
            // IO to AC through a temporary, as genDiv takes it.
            tP = tempGet();
            emitOp("dio", tP);
            emitOp("lac", tP);
            tempFree();
        }
        return 1;
    }
    // A / after a % takes the %'s quotient, in AC from its div until the
    // %'s code, kept in a separate word.
    tP = blockOf(1, "a quotient kept");
    divInsert(gDivShare.afterP, "dac", tP);
    emitOp("lac", tP);
    return 1;
}

// The last long division by long.am1 in the current function, which a
// later / or % of the same operands may share.
// Each call but __lmod's leaves the other result in long.am1's words.
// __ldiv leaves the remainder's magnitude in __lb and the dividend's sign
// in __ldsa, which __lrem makes the remainder.
// __ludiv and __lumod leave the remainder in __lb and __lb1, the quotient
// in __ls and __ls1.
// __lmod leaves no quotient, so a / sharing it makes its call __ldiv.
// The entries for a short divisor, __ldivs and the others, do the same.
typedef struct LdivShare
{
    int valid;
    const char *aP;             // the dividend's first word
    const char *bP;             // the divisor, its first word, a one-word
                                // local's word and class, or "=" and a
                                // constant's value
    const char *wordsPP[4];     // the words whose store ends the share
    int words;
    int isUns;
    int isMod;                  // it was a %
    Insn *callP;                // its jsp to long.am1
    Insn *afterP;               // the jsp __fdiv after it
} LdivShare;

static LdivShare gLdivShare;

// Puts in *sP the operands a long division can share by, and returns
// nonzero when there are such operands.
// The dividend is a two-word shareLocal, and the divisor one too, a
// one-word shareLocal widened, or a constant other than 0 and a power of
// two.
static int
ldivOperands(Node *aP, Node *bP, LdivShare *sP)
{
Pair pair;
Node *nP;
long long value;
const char *wordP;
char *keyP;
size_t size;

    if( !gGenLdivShare || (gGenOpt == OPT_O0) || !shareLocal(aP) || !pairOf(aP, &pair) )
    {
        return 0;
    }
    sP->aP = pair.hiP;
    sP->wordsPP[0] = pair.hiP;
    sP->wordsPP[1] = pair.loP;
    sP->words = 2;
    if( constValue(bP, &value) )
    {
        // A power of two's % is inline (genLongModPow2), and its / is a
        // lone call.
        if( (value == 0) || (pow2Of(bP, 35) >= 0) )
        {
            return 0;
        }
        keyP = treeAlloc(32);
        snprintf(keyP, 32, "=%lld", value);
        sP->bP = keyP;
        return 1;
    }
    if( shareLocal(bP) && pairOf(bP, &pair) )
    {
        sP->bP = pair.hiP;
        sP->wordsPP[2] = pair.hiP;
        sP->wordsPP[3] = pair.loP;
        sP->words = 4;
        return 1;
    }
    // A one-word local widened is named by the conversion's operand, since
    // the same word and class, widened to the operator's type, is the same
    // value.
    nP = strip(bP);
    if( ((nP->kind == N_CONV) || (nP->kind == N_CAST)) && (nP->aP->kind == N_IDENT) && (wordP = shareWord(nP->aP)) )
    {
        size = strlen(wordP) + 16;
        keyP = treeAlloc(size);
        snprintf(keyP, size, "%s/%d", wordP, (int)valClass(nP->aP->typeP));
        sP->bP = keyP;
        sP->wordsPP[2] = wordP;
        sP->words = 3;
        return 1;
    }
    return 0;
}

// Records the long division just written, its call callP and its jsp
// __fdiv afterP, for a later one to share.
// Any other ends the record.
static void
ldivRecord(int isMod, int isUns, Node *aP, Node *bP, Insn *callP, Insn *afterP)
{
    gLdivShare.valid = ldivOperands(aP, bP, &gLdivShare);
    gLdivShare.isUns = isUns;
    gLdivShare.isMod = isMod;
    gLdivShare.callP = callP;
    gLdivShare.afterP = afterP;
}

// Sets AC and IO to a / b or a % b on two words from the recorded
// division's call, when that was the other of the two on the same operands
// and the code since leaves its results (shareClear).
// Returns nonzero when it wrote them.
static int
ldivShared(int isMod, int isUns, Node *aP, Node *bP)
{
LdivShare now;
const char *qP;
Insn *iP;

    if( !gLdivShare.valid || !ldivOperands(aP, bP, &now) )
    {
        return 0;
    }
    if( (strcmp(now.aP, gLdivShare.aP) != 0) || (strcmp(now.bP, gLdivShare.bP) != 0) || (isUns != gLdivShare.isUns) || (isMod == gLdivShare.isMod) || !shareClear(gLdivShare.afterP, gLdivShare.wordsPP, gLdivShare.words, 1, gGenLdivShareStale) )
    {
        return 0;
    }
    gLdivShare.valid = 0;
    // An unsigned long's is loaded from the words __ludiv and __lumod
    // leave.
    if( isUns )
    {
        emitOp("lac", isMod?"__lb":"__ls");
        emitOp("lio", isMod?"__lb1":"__ls1");
        return 1;
    }
    // A long's % after a / is jsp __lrem.
    // A long's / after a % makes the %'s call __ldiv, keeps its quotient in
    // a block of two words, takes the remainder by __lrem, and loads the
    // quotient.
    gProgram.needLrem = 1;
    if( isMod )
    {
        emitOp("jsp", "__lrem");
        return 1;
    }
    iP = gLdivShare.callP;
    iP->argP = treeStrdup(longDivEntry(0, 0, bP));
    irDecode(iP);
    qP = blockOf(2, "a long quotient kept");
    iP = divInsert(gLdivShare.afterP, "dac", qP);
    iP = divInsert(iP, "dio", offsetText(qP, 1));
    divInsert(iP, "jsp", "__lrem");
    emitOp("lac", qP);
    emitOp("lio", offsetText(qP, 1));
    return 1;
}

// Returns the group genDiv records from a in AC, a % 2^k's with maskP, a
// / d's with divisor, else NULL.
static UnsGroup *
divGroup(const char *maskP, long divisor)
{
    if( maskP )
    {
        return unsBegin(UNS_MODPOW2);
    }
    return ( divisor?unsBegin(UNS_DIVCONST):NULL );
}

// Sets AC to a / b, or a % b when isMod.
// With maskP for a % 2^k, or divisor for a / d, the code from a in AC to
// the result is recorded as a group the range facts can rewrite (divGroup).
static void
genDiv(Node *aP, Node *bP, int isMod, const char *maskP, long divisor)
{
UnsGroup *gP;
Insn *noSkipP;
const char *aWordP;
const char *bWordP;
const char *divisorP;
const char *dividendP;
const char *tP;
int temps;

    temps = 0;
    tP = NULL;
    gP = NULL;
    if( !(divisorP = operandOf(bP)) )
    {
        divisorP = tempGet();
        temps++;
        genExpr(bP, 1);
        emitOp("dac", divisorP);
    }
    if( (dividendP = operandOf(aP)) && (dividendP[0] != '[') )
    {
        emitOp("lac", dividendP);
        gP = divGroup(maskP, divisor);
        emitOp("lio", dividendP);
    }
    else
    {
        tP = tempGet();
        temps++;
        genExpr(aP, 1);
        gP = divGroup(maskP, divisor);
        emitOp("dac", tP);
        emitOp("lio", tP);
    }
    // div wants the dividend sign-extended over AC:IO and shifted one place
    // left.
    // With a in both registers, an arithmetic shift of the pair 17 places
    // right gives exactly that.
    // A divisor of zero or -0 is div's no-skip return, into __fdiv.
    // The range facts make a % 2^k's group an and of maskP where a is 0 or
    // more (loops.c's unsShort).
    // They make a / d's group a multiply where a's range has one.
    emitOp("scr", "9s");
    emitOp("scr", "8s");
    emitSkip("div", divisorP);
    emitOp("jsp", "__fdiv");
    noSkipP = emitLast();
    if( isMod )
    {
        // The remainder is in IO.
        // It goes to AC through a temporary, never through the dividend's
        // word, which can be a variable.
        if( !tP )
        {
            tP = tempGet();
            temps++;
        }
        emitOp("dio", tP);
        emitOp("lac", tP);
    }
    if( gP )
    {
        unsEnd(gP, NULL, NULL);
        gP->maskP = maskP;
        gP->divisor = divisor;
    }
    if( !maskP && shareOperands(aP, bP, &aWordP, &bWordP) )
    {
        divRecord(aWordP, bWordP, 0, isMod, noSkipP, gP, NULL);
    }
    while( temps > 0 )
    {
        tempFree();
        temps--;
    }
    gProgram.needFault = 1;
}

// Returns the k of a constant divisor 2^k from 1 to 2^maxK, or -1 for any
// other.
static int
pow2Of(Node *bP, int maxK)
{
long long value;
int k;

    if( !constValue(bP, &value) || (value <= 0) )
    {
        return -1;
    }
    for( k = 0; k <= maxK; k++ )
    {
        if( value == (1LL << k) )
        {
            return k;
        }
    }
    return -1;
}

// Sets AC to a / 2^k, or a % 2^k when isMod, a an int.
// Returns nonzero when written, or 0, writing nothing, for any other
// divisor, at -O0 and under -fno-div-pow2.
static int
genDivPow2(Node *aP, Node *bP, int isMod)
{
int k;

    if( !gGenDivPow2 || (gGenOpt == OPT_O0) || ((k = pow2Of(bP, 16)) < 0) )
    {
        return 0;
    }
    // a % 2^k stays on div, its group made an and where a is 0 or more.
    // By 1, a / 1 is a, its -0 made +0, and a % 1 is 0.
    if( isMod && (k > 0) )
    {
        genDiv(aP, bP, 1, literal(((TaBits)1 << k) - 1), 0);
        return 1;
    }
    if( isMod )
    {
        // Still run for its side effects, as any discarded division is.
        genExpr(aP, 0);
        emitOp("cla", NULL);
        return 1;
    }
    // a / 2^k is a's sar, which truncates the magnitude toward 0, as C's /
    // does.
    // It leaves -0 where a negative a's quotient is 0, as in -1 / 4, so an
    // add [0] follows, as div makes its -0 +0.
    // The range facts delete it where a is 0 or more.
    genExpr(aP, 1);
    shiftBy("sar", k);
    // -fcontrol-div-pow2-no-zero's deliberate fault keeps the sar's -0.
    if( (k > 0)?!gGenDivPow2NoZero:may(aP) )
    {
        emitOp("add", "[0]");
    }
    return 1;
}

// Sets AC and IO to a % 2^k for a long or an unsigned long a, inline in
// place of __lmod's or __lumod's call.
// Returns nonzero when written, or 0, writing nothing, for any other
// divisor, at -O0 and under -fno-lmod-pow2.
static int
genLongModPow2(Type *typeP, Node *aP, Node *bP)
{
const char *doneP;
int isUnsigned;
int k;

    isUnsigned = isULong(typeP);
    if( !gGenLmodPow2 || (gGenOpt == OPT_O0) || ((k = pow2Of(bP, isUnsigned?35:34)) < 0) )
    {
        return 0;
    }
    // A long's by 2^18 or more needs a test of both words for -0, 12 words
    // at most, more than the call's 8, so it is written at -O alone.
    if( !isUnsigned && !gGenLmodPow2And && (k >= 18) && (gGenOpt != OPT_SPEED) )
    {
        return 0;
    }
    // By 1 the result is 0, and a is run for its side effects.
    if( k == 0 )
    {
        genLong(aP, 0);
        emitOp("cla", NULL);
        emitOp("cli", NULL);
        return 1;
    }
    genLong(aP, 1);
    // An unsigned long's is its low k bits.
    // The control switch's deliberate fault takes a long's low bits as an
    // unsigned long's, so a negative dividend's remainder is wrong.
    if( isUnsigned || gGenLmodPow2And )
    {
        if( k < 18 )
        {
            emitOp("lai", NULL);
            emitOp("and", lowMask(k));
            emitOp("lia", NULL);
            emitOp("cla", NULL);
        }
        else if( k == 18 )
        {
            emitOp("cla", NULL);
        }
        else
        {
            emitOp("and", lowMask(k - 18));
        }
        return 1;
    }
    // A long's takes the dividend's sign, as __lmod's does.
    // The combined shifts keep the sign and fill from it (F15D, "Shift
    // Group"), so for k below 18 scl 18 - k leaves IO's low k bits at its
    // top with copies of the sign below them, and the rotate brings them
    // back.
    // IO is then the remainder as an int, the magnitude's low bits,
    // complemented for a negative dividend.
    // That is -0 where a negative dividend's remainder is 0.
    // add [0] makes it +0, as __lmod returns it, and scr 18 widens the int
    // by its sign.
    if( k < 18 )
    {
        shiftPairBy("scl", 18 - k);
        if( k < 9 )
        {
            shiftBy("ril", k);
        }
        else
        {
            shiftBy("rir", 18 - k);
        }
        emitOp("lai", NULL);
        emitOp("add", "[0]");
        shiftPairBy("scr", 18);
        return 1;
    }
    // For k from 18 the low word stays and the high word keeps its low
    // k - 18 bits, filled above by the sign by sal then sar.
    if( k == 18 )
    {
        shiftBy("sar", 17);
    }
    else
    {
        shiftBy("sal", 35 - k);
        shiftBy("sar", 35 - k);
    }
    // Both words all ones, a remainder of 0 from a negative dividend, is
    // -0.
    // AC is then +0 after the cma, and lia makes IO +0 also.
    // Otherwise AC is all ones again, from the literal the sas reads, since
    // am1 has no clc, and IO is the low word.
    doneP = newLabel();
    emitSkip("sas", "[0777777]");
    emitOp("jmp", doneP);
    emitOp("lai", NULL);
    emitOp("cma", NULL);
    emitSkip("sza i", NULL);
    emitOp("lia", NULL);
    emitSkip("sza", NULL);
    emitOp("lac", "[0777777]");
    emitLabel(doneP);
    return 1;
}

// Returns the words of the shifts shiftBy writes for count places, one for
// each nine.
static int
shiftWords(int count)
{
    return ( (count + 8) / 9 );
}

// Returns nonzero when m = ceil(2^k / d), or floor(2^k / d) on n + 1 when
// down, gives n / d for every n from 0 to top.
static int
divConstServes(long d, long long m, int k, long top, int down)
{
long long q;
long long n;

    // Down, m d = 2^k - e gives (n + 1) m / 2^k = q + (r + 1) / d -
    // (n + 1) e / (d 2^k).
    // That is never q + 1 while e is not 0, d not being a power of two, and
    // is below q first where r is 0, so the last multiple of d decides it.
    if( down )
    {
        if( ((1LL << k) % d) == 0 )
        {
            return 0;
        }
        n = (top / d) * d;
        return ( ((((n + 1) * m) >> k) == (n / d)) && ((((top + 1) * m) >> k) == (top / d)) );
    }
    // Up, m d = 2^k + e, so n = q d + r gives n m / 2^k = q + r / d +
    // n e / (d 2^k), never below q, and q + 1 first where r is d - 1, so the
    // last whole period's end and top decide it.
    q = ((top + 1) / d) - 1;
    n = (q * d) + d - 1;
    if( (q >= 0) && (((n * m) >> k) != q) )
    {
        return 0;
    }
    return ( (((long long)top * m) >> k) == (top / d) );
}

// Finds the smallest s, and its m, for n / d over n from 0 to top.
// Returns nonzero when found, or 0 for none with m a positive word.
static int
divConstShift(long d, long top, int down, long *mP, int *sP)
{
long long m;
int s;

    for( s = 0; s <= 17; s++ )
    {
        m = ( down?((1LL << (17 + s)) / d):(((1LL << (17 + s)) + d - 1) / d) );
        if( m > 0377777 )
        {
            return 0;
        }
        if( (m > 0) && divConstServes(d, m, 17 + s, top, down) )
        {
            *mP = (long)m;
            *sP = s;
            return 1;
        }
    }
    return 0;
}

// Returns nonzero when form a is the better at the level, at -O the faster,
// else the one of fewer words, the other measure breaking a tie.
static int
divConstBetter(const DivConstForm *aP, const DivConstForm *bP)
{
    if( gGenOpt == OPT_SPEED )
    {
        return ( (aP->time < bP->time) || ((aP->time == bP->time) && (aP->words < bP->words)) );
    }
    return ( (aP->words < bP->words) || ((aP->words == bP->words) && (aP->time < bP->time)) );
}

// Puts in *fP the form for n / d (gen.h), n from lo to hi.
// Returns nonzero when one beats div's divWords and divTime at the level.
int
genDivConstForm(long d, long lo, long hi, int divWords, int divTime, DivConstForm *fP)
{
DivConstForm f;
long top;
int found;
int pre;
int t;

    if( !gGenDivConst || (gGenOpt == OPT_O0) || (d < 3) || (d > 0377777) || (lo > hi) )
    {
        return 0;
    }
    for( t = 0; !((d >> t) & 1); t++ )
    {
    }
    if( (d >> t) == 1 )
    {
        // A power of two is genDivPow2's.
        return 0;
    }
    // The candidates are m on n itself, and for an even d = 2^t o, m for o
    // on n's sar t, which truncates the magnitude as the / does.
    // Each is tried rounded up, and rounded down on n + 1 where n is 0 or
    // more and n + 1 cannot overflow.
    // A round-up form's quotient of a negative n can be -0, so its add [0]
    // follows unless n is 0 or more.
    // A -0 n gives mul's +0.
    top = ( (-lo > hi)?-lo:hi );
    found = 0;
    for( pre = 0; pre <= t; pre += ( (t > 0)?t:1 ) )
    {
        memset(&f, 0, sizeof(f));
        f.pre = pre;
        for( f.down = 0; f.down <= 1; f.down++ )
        {
            if( f.down && ((lo < 0) || ((hi >> pre) > 0377776)) )
            {
                break;
            }
            if( !divConstShift(d >> pre, top >> pre, f.down, &f.m, &f.s) )
            {
                continue;
            }
            f.addZero = ( !f.down && (lo < 0) );
            // A pool word each for [m], [1] and [0], as the cost table has
            // it.
            f.words = shiftWords(pre) + (f.down?2:0) + 2 + shiftWords(f.s) + (f.addZero?2:0);
            f.time = (5 * shiftWords(pre)) + (f.down?10:0) + 20 + (5 * shiftWords(f.s)) + (f.addZero?10:0);
            if( (f.time >= divTime) || ((gGenOpt != OPT_SPEED) && (f.words > divWords)) )
            {
                continue;
            }
            if( !found || divConstBetter(&f, fP) )
            {
                *fP = f;
                found = 1;
            }
        }
    }
    if( found && gGenDivConstNoZero )
    {
        // The control switch's deliberate fault keeps the -0.
        fP->addZero = 0;
    }
    if( found && gGenDivConstMLess )
    {
        // The control switch's deliberate fault, one less than the
        // search's.
        fP->m--;
    }
    return found;
}

// Puts in *loP and *hiP the range of an int dividend's value by its type,
// a char's widened nine bits, else the whole word.
static void
dividendRange(Node *aP, long *loP, long *hiP)
{
    switch( valClass(aP->typeP) )
    {
    case VC_UCHAR:
        *loP = 0;
        *hiP = 0777;
        break;
    case VC_SCHAR:
        *loP = -0377;
        *hiP = 0377;
        break;
    default:
        *loP = -0377777;
        *hiP = 0377777;
        break;
    }
}

// Emits the form, gen.h's DivConstForm, after the dividend in AC.
static void
emitDivConst(const DivConstForm *fP)
{
    shiftBy("sar", fP->pre);
    if( fP->down )
    {
        emitOp("add", literal(1));
    }
    emitOp("mul", literal((TaBits)fP->m));
    shiftBy("sar", fP->s);
    if( fP->addZero )
    {
        emitOp("add", "[0]");
    }
}

// Sets AC to a / d, a an int and d a constant from 3 that is not a power
// of two.
// Returns nonzero when written, or 0, writing nothing, for any other
// divisor, at -O0 and under -fno-div-const.
static int
genDivConst(Node *aP, Node *bP)
{
DivConstForm f;
Insn *beforeP;
const char *aWordP;
const char *bWordP;
const char *dividendP;
long long value;
long lo;
long hi;
int words;
int time;

    if( !gGenDivConst || (gGenOpt == OPT_O0) || !constValue(bP, &value) || (value < 3) || (value > 0377777) || (pow2Of(bP, 17) >= 0) )
    {
        return 0;
    }
    // A multiply where one serves a's whole range at the level's cost, else
    // div recorded as a group, which the range facts make a multiply where
    // a's range has one (loops.c's unsShort).
    // div's code after a is in AC (genDiv) is lio, scr, scr, div and its
    // pool word, the jsp not run, with a dac t first for a dividend with no
    // operand.
    words = 6;
    time = 55;
    if( !(dividendP = operandOf(aP)) || (dividendP[0] == '[') )
    {
        words++;
        time += 10;
    }
    dividendRange(aP, &lo, &hi);
    if( genDivConstForm((long)value, lo, hi, words, time, &f) )
    {
        genExpr(aP, 1);
        beforeP = emitLast();
        emitDivConst(&f);
        if( shareOperands(aP, bP, &aWordP, &bWordP) )
        {
            divRecord(aWordP, bWordP, 0, 0, emitLast(), NULL, beforeP);
        }
        return 1;
    }
    genDiv(aP, bP, 0, NULL, (long)value);
    return 1;
}

// Returns nonzero when a shift by a count not constant is counted by isp,
// which is above -O0 unless -fno-varshift is given.
static int
varShiftOn(void)
{
    return ( (gGenOpt != OPT_O0) && gGenVarShift );
}

// Sets AC to a shifted by b, a count not constant, one place a turn, with
// the value in IO and minus the count in its temporary.
// -fcontrol-varshift-off-by-one takes one turn less.
static void
genShiftCounted(const char *opP, int logical, Node *aP, Node *bP)
{
const char *tP;
const char *topP;
const char *doneP;

    // A turn is the shift, isp and jmp, 20 us.
    // -O0's loop counts in AC and takes 30 us for sil and sir, or about
    // 65 us for a logical shift's rotate and mask.
    // A count not above 0, -0 included, shifts nothing, as -O0's loop does.
    // cma makes minus the count with no overflow, and isp counts up to +0
    // with none.
    tP = tempGet();
    genExpr(aP, 1);
    emitOp("dac", tP);
    genExpr(bP, 1);
    emitOp("lio", tP);
    topP = newLabel();
    doneP = newLabel();
    emitSkip("sza sma i", NULL);
    emitOp("jmp", doneP);
    emitOp("cma", NULL);
    if( gGenVarShiftOffByOne )
    {
        emitOp("add", "[01]");
    }
    // The value is in IO, so its temporary holds the count.
    emitOp("dac", tP);
    emitLabel(topP);
    // A logical shift is cla then rcl or rcr, whose AC of 0 fills the
    // vacated bit with 0.
    if( logical )
    {
        emitOp("cla", NULL);
    }
    emitOp(opP, "1s");
    emitSkip("isp", tP);
    emitOp("jmp", topP);
    emitLabel(doneP);
    emitOp("lai", NULL);
    tempFree();
}

// Sets AC to the __word or unsigned a shifted logically by b, a rotate
// with its wrapped bits masked off.
// A constant count rotates AC once.
// Any other counts down a loop of one-place rotates, genShiftCounted's
// above -O0.
static void
genWordShift(int left, Node *aP, Node *bP)
{
long long count;
TaBits mask;
const char *tP;
const char *countP;
const char *topP;
const char *doneP;

    if( !constValue(bP, &count) && varShiftOn() )
    {
        genShiftCounted(left?"rcl":"rcr", 1, aP, bP);
        return;
    }
    if( constValue(bP, &count) )
    {
        genExpr(aP, 1);
        if( count >= 18 )
        {
            emitOp("cla", NULL);
        }
        else if( count > 0 )
        {
            shiftBy(left?"ral":"rar", count);
            mask = left?((0777777ULL << count) & 0777777):(0777777ULL >> count);
            emitOp("and", literal(mask));
        }
        return;
    }
    tP = tempGet();
    countP = tempGet();
    genExpr(aP, 1);
    emitOp("dac", tP);
    genExpr(bP, 1);
    topP = newLabel();
    doneP = newLabel();
    // The count is in AC at the top, and one not above 0 ends the loop.
    emitLabel(topP);
    emitSkip("sma", NULL);
    emitSkip("sza i", NULL);
    emitOp("jmp", doneP);
    emitOp("sub", "[01]");
    emitOp("dac", countP);
    emitOp("lac", tP);
    emitOp(left?"ral":"rar", "1s");
    emitOp("and", left?"[0777776]":"[0377777]");
    emitOp("dac", tP);
    emitOp("lac", countP);
    emitOp("jmp", topP);
    emitLabel(doneP);
    emitOp("lac", tP);
    tempFree();
    tempFree();
}

// Returns the width of a rotate's value, a char's 9 bits, a two-word
// value's 36, any other's 18.
static int
rotateWidth(Type *typeP)
{
ValClass cls;

    cls = valClass(typeP);
    if( cls == VC_UCHAR )
    {
        return 9;
    }
    return ( isPairClass(cls)?36:18 );
}

// Sets AC, or a long's AC and IO, to a rotate's value turned by its count,
// left for N_ROTL, right for N_ROTR.
static void
genRotate(Node *nP, int want)
{
long long count;
const char *operandP;
const char *tP;
int width;
int left;
char text[8];

    if( !want )
    {
        genExpr(nP->aP, 0);
        genExpr(nP->bP, 0);
        return;
    }
    // A count not constant was made a call of Lib/rotate.c's routine at the
    // link (genRotateCalls).
    // One is left only when the library has no such routine.
    if( !constValue(nP->bP, &count) )
    {
        unsupported(nP->loc, "a rotate by a count not constant is");
        return;
    }
    // A constant count is taken modulo the width, a negative one turning
    // the other way, as the one left turn it equals.
    width = rotateWidth(nP->typeP);
    left = (int)(count % width);
    if( left < 0 )
    {
        left += width;
    }
    if( nP->kind == N_ROTR )
    {
        left = ((width - left) % width);
    }
    // A long's is rcl or rcr by 9 or fewer in one, else two.
    // swp, one word for 18, is not in the IR's table, so 18 is two rcl.
    if( width == 36 )
    {
        genLong(nP->aP, 1);
        if( left <= 18 )
        {
            shiftPairBy("rcl", left);
        }
        else
        {
            shiftPairBy("rcr", 36 - left);
        }
        return;
    }
    // An 18-bit word's is one instruction, whichever way turns 9 places or
    // fewer.
    if( width == 18 )
    {
        genExpr(nP->aP, 1);
        if( left <= 9 )
        {
            shiftBy("ral", left);
        }
        else
        {
            shiftBy("rar", 18 - left);
        }
        return;
    }
    if( left == 0 )
    {
        genExpr(nP->aP, 1);
        return;
    }
    // A char's 9 bits are copied into both halves of AC and turned, and the
    // low half kept, its top bits then coming from the high half's copy,
    // which wraps the char within its 9 bits.
    // The second copy is from the char's word when it has one, else from a
    // temporary.
    tP = NULL;
    operandP = operandOf(nP->aP);
    if( operandP )
    {
        emitOp("lac", operandP);
    }
    else
    {
        genExpr(nP->aP, 1);
        tP = tempGet();
        emitOp("dac", tP);
        operandP = tP;
    }
    emitOp("ral", "9s");
    emitOp("ior", operandP);
    snprintf(text, sizeof(text), "%ds", left);
    emitOp("ral", text);
    emitOp("and", "[0777]");
    if( tP )
    {
        tempFree();
    }
}

// Returns Lib/rotate.c's routine for a rotate of width bits by a count not
// constant, __c1_rot9, 18 or 36, as an identifier.
// Returns NULL when the library has none.
static Node *
rotateRoutine(int width, SrcLoc loc)
{
char label[32];
FuncInfo *fnP;
Node *nP;

    snprintf(label, sizeof(label), "c___c1_rot%d", width);
    fnP = progFuncByLabel(label);
    if( !fnP || !fnP->defP || !fnP->defP->symP )
    {
        return NULL;
    }
    nP = treeNew(N_IDENT, loc);
    nP->symP = fnP->defP->symP;
    nP->typeP = nP->symP->typeP;
    return nP;
}

// Makes each rotate in the list nP and under it whose count gen.c does not
// take as a constant, in place, a call of its width's routine.
// A left turn passes its count, a right turn minus its count.
static void
rotateCallsIn(Node *nP)
{
Node *fnP;
Node *valueP;
Node *countP;
Node *resultP;
Node *nextP;
long long count;

    for( ; nP; nP = nP->nextP )
    {
        rotateCallsIn(nP->aP);
        rotateCallsIn(nP->bP);
        rotateCallsIn(nP->cP);
        rotateCallsIn(nP->dP);
        if( ((nP->kind != N_ROTL) && (nP->kind != N_ROTR)) || constValue(nP->bP, &count) )
        {
            continue;
        }
        fnP = rotateRoutine(rotateWidth(nP->typeP), nP->loc);
        if( !fnP )
        {
            continue;
        }
        valueP = nP->aP;
        countP = nP->bP;
        valueP->nextP = NULL;
        countP->nextP = NULL;
        if( nP->kind == N_ROTR )
        {
            countP = exprUnary(N_NEG, countP, nP->loc);
        }
        resultP = exprCall(fnP, treeAppend(valueP, countP), nP->loc);
        // The result is the rotate's type with its bits as they are,
        // CV_NONE, since a routine's long made an unsigned long by value
        // would lose a -0's bits.
        if( !typeCompatible(resultP->typeP, nP->typeP) )
        {
            valueP = resultP;
            resultP = treeNew(N_CONV, nP->loc);
            resultP->op = CV_NONE;
            resultP->typeP = nP->typeP;
            resultP->aP = valueP;
        }
        nextP = nP->nextP;
        *nP = *resultP;
        nP->nextP = nextP;
    }
}

// Makes the rotates by a count not constant in a file's items calls of
// Lib/rotate.c's routines.
// progLink calls it for every file before what main reaches is found, so a
// program reaches a routine as any function.
void
genRotateCalls(Node *itemsP)
{
    rotateCallsIn(itemsP);
}

// Sets AC to a shifted by b, in the type typeP, by sal and sar, which keep
// the sign.
// A __word's and an unsigned's shift is logical (genWordShift).
// A long count is taken as the int it converts to.
static void
genShift(NodeKind kind, Type *typeP, Node *aP, Node *bP)
{
long long count;
const char *tP;
const char *topP;
const char *doneP;
int left;

    left = ( kind == N_SHL );
    bP = asInt(bP);
    if( (valClass(typeP) == VC_WORD) || isUns(typeP) )
    {
        genWordShift(left, aP, bP);
        return;
    }
    // A constant count shifts AC directly.
    // Any other counts down a loop shifting IO, genShiftCounted's above -O0.
    if( constValue(bP, &count) )
    {
        genExpr(aP, 1);
        shiftBy(left?"sal":"sar", (count < 0)?0:count);
        return;
    }
    if( varShiftOn() )
    {
        genShiftCounted(left?"sil":"sir", 0, aP, bP);
        return;
    }
    tP = tempGet();
    genExpr(aP, 1);
    emitOp("dac", tP);
    genExpr(bP, 1);
    emitOp("lio", tP);
    topP = newLabel();
    doneP = newLabel();
    // AC counts down while IO shifts, and a count not above 0 ends the
    // loop.
    emitLabel(topP);
    emitSkip("sma", NULL);
    emitSkip("sza i", NULL);
    emitOp("jmp", doneP);
    emitOp(left?"sil":"sir", "1s");
    emitOp("sub", "[01]");
    emitOp("jmp", topP);
    emitLabel(doneP);
    emitOp("dio", tP);
    emitOp("lac", tP);
    tempFree();
}

// Multiplies AC by a positive constant, by a shift for a power of two.
static void
scaleAC(long scale)
{
char text[16];
int bits;

    if( scale <= 1 )
    {
        return;
    }
    for( bits = 0; (1L << bits) < scale; bits++ )
    {
    }
    if( (1L << bits) == scale )
    {
        shiftBy("sal", bits);
        return;
    }
    snprintf(text, sizeof(text), "[0%lo]", scale);
    emitOp("mul", text);
    emitOp("scl", "9s");
    emitOp("scl", "8s");
    emitOp("add", "[0]");
}

// Sets AC to pointer + or - an integer, which counts elements.
static void
genPtrArith(NodeKind kind, Type *typeP, Node *ptrP, Node *intP)
{
long long value;
long scale;
const char *operandP;
const char *tP;

    scale = ptrScale(typeP);
    intP = asInt(intP);
    if( constValue(intP, &value) )
    {
        genExpr(ptrP, 1);
        value = value * scale;
        if( value != 0 )
        {
            emitOp((kind == N_ADD)?"add":"sub", literal(bitsOf(value)));
            markAddr();
        }
        return;
    }
    if( scale == 1 )
    {
        genMemOp((kind == N_ADD)?"add":"sub", ptrP, intP, (kind == N_ADD));
        markAddr();
        return;
    }
    genExpr(intP, 1);
    scaleAC(scale);
    if( kind == N_SUB )
    {
        // p - n is written as -n + p.
        // The cma of +0 is -0, which the add clears.
        emitOp("cma", NULL);
    }
    if( (operandP = operandOf(ptrP)) )
    {
        emitOp("add", operandP);
        markAddr();
    }
    else
    {
        tP = tempGet();
        emitOp("dac", tP);
        genExpr(ptrP, 1);
        emitOp("add", tP);
        markAddr();
        tempFree();
    }
}

// Sets AC to the difference of two pointers, in elements of size scale.
static void
genPtrDiff(Node *aP, Node *bP, long scale)
{
char text[16];
const char *tP;
int bits;

    genMemOp("sub", aP, bP, 0);
    markAddr();
    if( scale <= 1 )
    {
        return;
    }
    for( bits = 0; (1L << bits) < scale; bits++ )
    {
    }
    if( (1L << bits) == scale )
    {
        // The difference is a whole number of elements, so the shift is
        // exact, and neither it nor the subtract of two positive
        // addresses leaves -0.
        shiftBy("sar", bits);
        return;
    }
    tP = tempGet();
    emitOp("dac", tP);
    emitOp("lio", tP);
    emitOp("scr", "9s");
    emitOp("scr", "8s");
    snprintf(text, sizeof(text), "[0%lo]", scale);
    // With a nonzero constant divisor, div always skips.
    emitSkip("div", text);
    emitOp("nop", NULL);
    if( gGenOpt == OPT_O0 )
    {
        // div leaves no -0 quotient.
        // -O0 keeps an add [0] all the same.
        emitOp("add", "[0]");
    }
    tempFree();
}

// The 18-bit unsigned.
// The machine's add folds a carry out of the word back in and never leaves
// 0777777, and its mul, div and sar take the top bit as a sign.
// An unsigned operation works on the low 17 bits, whose sums and
// differences stay in range, and puts the top bit back as their xor.
// A compare moves both operands by 2^17, flipping the top bit, into the
// signed range.

// Returns nonzero when the unsigned value of nP is known from the tree
// alone to be below 2^17.
// Such a value is a constant, a char or _Bool widened, an & with such a
// constant, or a >> by a constant of 1 or more.
// The range facts know more.
static int
unsSmall(Node *nP)
{
long long value;

    if( constValue(nP, &value) )
    {
        return ( (value >= 0) && (value <= 0377777) );
    }
    nP = strip(nP);
    if( valClass(nP->typeP) == VC_UCHAR )
    {
        return 1;
    }
    if( !isUns(nP->typeP) )
    {
        return 0;
    }
    if( nP->kind == N_BAND )
    {
        return ( unsSmall(nP->aP) || unsSmall(nP->bP) );
    }
    if( (nP->kind == N_SHR) && constValue(nP->bP, &value) )
    {
        return ( value >= 1 );
    }
    return 0;
}

// Leaves A in AC and returns the operand naming B, for a sequence that
// names B more than once.
// That is B's operand, or a temporary holding B, which *tempsP counts and
// the caller frees.
static const char *
unsOperands(Node *aP, Node *bP, int *tempsP)
{
const char *operandP;

    if( (operandP = operandOf(bP)) )
    {
        genExpr(aP, 1);
        return operandP;
    }
    operandP = tempGet();
    (*tempsP)++;
    genExpr(bP, 1);
    emitOp("dac", operandP);
    genExpr(aP, 1);
    return operandP;
}

// Frees count temporaries.
static void
tempFreeN(int count)
{
    while( count > 0 )
    {
        tempFree();
        count--;
    }
}

// Computes the top bits' xor and A's low 17 bits, for a wide add or
// subtract.
// A in AC becomes A's low bits, with t holding A and u the top bits' xor.
// With B wide, B's low bits go to v.
// vP is NULL when B is small, its top bit 0.
static void
unsSplit(const char *bP, const char *tP, const char *uP, const char *vP)
{
    emitOp("dac", tP);
    if( vP )
    {
        emitOp("xor", bP);
        emitOp("and", "[0400000]");
        emitOp("dac", uP);
        emitOp("lac", bP);
        emitOp("and", "[0377777]");
        emitOp("dac", vP);
        emitOp("lac", tP);
        emitOp("and", "[0377777]");
        return;
    }
    emitOp("and", "[0400000]");
    emitOp("dac", uP);
    emitOp("xor", tP);
}

// Sets AC to AC - B for two values below 2^17, modulo 2^18, a negative
// difference -k becoming ~(k - 1), its top bit the borrow.
// The control switch's swapped subtract adds.
static void
unsSubSmall(const char *bP)
{
const char *doneP;

    doneP = newLabel();
    emitOp(gGenSwapSub?"add":"sub", bP);
    emitSkip("sma", NULL);
    emitOp("jmp", doneP);
    emitOp("cma", NULL);
    emitOp("sub", "[01]");
    emitOp("cma", NULL);
    emitLabel(doneP);
}

// Sets AC to a + b, or a - b when sub is set, modulo 2^18.
static void
genUnsAddSub(Node *aP, Node *bP, int sub)
{
UnsGroup *gP;
const char *operandP;
const char *tP;
const char *uP;
const char *vP;
int smallA;
int smallB;
int temps;

    smallA = unsSmall(aP);
    smallB = unsSmall(bP);
    if( !sub && smallA && !smallB )
    {
        // The small operand as B.
        genUnsAddSub(bP, aP, 0);
        return;
    }
    temps = 0;
    operandP = unsOperands(aP, bP, &temps);
    if( smallA && smallB )
    {
        if( sub )
        {
            unsSubSmall(operandP);
        }
        else
        {
            emitOp("add", operandP);
            emitOp(CLEAR_OV, NULL);
        }
        tempFreeN(temps);
        return;
    }
    tP = tempGet();
    uP = tempGet();
    vP = ( smallB?NULL:tempGet() );
    gP = unsBegin(sub?UNS_SUB:UNS_ADD);
    gP->bSmall = smallB;
    gP->tP = tP;
    gP->uP = uP;
    unsSplit(operandP, tP, uP, vP);
    if( sub )
    {
        unsSubSmall(vP?vP:operandP);
        emitOp("xor", uP);
    }
    else
    {
        // The low bits' sum, below 2^18 - 1, sets the flag past 2^17.
        emitOp("add", vP?vP:operandP);
        emitOp("xor", uP);
        emitOp(CLEAR_OV, NULL);
    }
    // B is named first by the wide form's xor, the B-small one's add or
    // sub.
    unsEnd(gP, NULL, operandP);
    tempFreeN((vP?3:2) + temps);
}

// Returns nonzero when value is a power of two above 1, and puts its
// exponent in *bitsP.
static int
powerOfTwo(long long value, int *bitsP)
{
int bits;

    for( bits = 1; bits < 18; bits++ )
    {
        if( value == (1LL << bits) )
        {
            *bitsP = bits;
            return 1;
        }
    }
    return 0;
}

// Sets AC to a * b modulo 2^18, by mul on the low 17 bits of each.
// The product's pair is rotated down one place, and its top bit xor'ed
// with (a.top & b.lsb) ^ (b.top & a.lsb), the only other terms below 2^18.
static void
genUnsMul(Node *aP, Node *bP)
{
UnsGroup *gP;
const char *operandP;
const char *tP;
const char *uP;
const char *vP;
const char *wP;
long long value;
int temps;
int bits;

    if( constValue(aP, &value) && !constValue(bP, &value) )
    {
        genUnsMul(bP, aP);
        return;
    }
    if( constValue(bP, &value) && (value >= 0) && (value <= 0377777) )
    {
        genExpr(aP, 1);
        if( value == 1 )
        {
            return;
        }
        if( powerOfTwo(value, &bits) )
        {
            shiftBy("ral", bits);
            emitOp("and", literal((0777777ULL << bits) & 0777777));
            return;
        }
        // A small constant's top bit is 0, so only a.top & c.lsb joins.
        gP = unsBegin(UNS_MUL);
        tP = NULL;
        if( (value % 2) != 0 )
        {
            tP = tempGet();
            emitOp("dac", tP);
        }
        emitOp("and", "[0377777]");
        emitOp("mul", literal((TaBits)value));
        emitOp("rcl", "9s");
        emitOp("rcl", "8s");
        if( tP )
        {
            vP = tempGet();
            emitOp("dac", vP);
            emitOp("lac", tP);
            emitOp("and", "[0400000]");
            emitOp("xor", vP);
            tempFree();
            tempFree();
        }
        unsEnd(gP, "mul", literal((TaBits)value));
        return;
    }
    temps = 0;
    operandP = unsOperands(aP, bP, &temps);
    if( unsSmall(aP) && unsSmall(bP) )
    {
        emitOp("mul", operandP);
        emitOp("rcl", "9s");
        emitOp("rcl", "8s");
        tempFreeN(temps);
        return;
    }
    tP = tempGet();
    uP = tempGet();
    vP = tempGet();
    wP = tempGet();
    gP = unsBegin(UNS_MUL);
    emitOp("dac", tP);
    emitOp("and", "[0377777]");
    emitOp("dac", uP);
    emitOp("lac", operandP);
    emitOp("and", "[0377777]");
    emitOp("mul", uP);
    emitOp("rcl", "9s");
    emitOp("rcl", "8s");
    emitOp("dac", vP);
    // b's low bit goes to the top, against a's top bit, and then a's
    // against b's.
    emitOp("lac", operandP);
    emitOp("rar", "1s");
    emitOp("and", tP);
    emitOp("dac", wP);
    emitOp("lac", tP);
    emitOp("rar", "1s");
    emitOp("and", operandP);
    emitOp("xor", wP);
    emitOp("and", "[0400000]");
    emitOp("xor", vP);
    // B's and after a's rotated top bit names B in an operation, which no
    // rule makes a register's move as it can a lac.
    unsEnd(gP, "and", operandP);
    tempFreeN(4 + temps);
}

// Sets AC to a / b, or a % b when isMod, unsigned.
static void
genUnsDiv(Node *aP, Node *bP, int isMod)
{
UnsGroup *gP;
Insn *noSkipP;
const char *aWordP;
const char *bWordP;
const char *divisorP;
const char *dividendP;
const char *tP;
const char *uP;
const char *lessP;
const char *smallP;
const char *divP;
const char *doneP;
long long value;
int temps;
int k;

    // A divisor from 2 to 0377777 gives a quotient below 2^17, so div
    // serves on the dividend's 36-bit form with a high word of 0, shifted
    // one place left.
    // div's no-skip return is then only a divisor of 0's, into __fdiv.
    // A divisor of 0400000 or more gives 0 or 1.
    // A divisor of 1 would overflow div for a dividend of 2^17 or more, so
    // it is tested first and gives the dividend, remainder 0.
    // The quotient ends in AC and the remainder in IO, taken by lai.
    if( constValue(bP, &value) && (value == 1) )
    {
        genExpr(aP, !isMod);
        if( isMod )
        {
            emitOp("cla", NULL);
        }
        return;
    }
    if( gGenDivPow2 && (gGenOpt != OPT_O0) && ((k = pow2Of(bP, 17)) > 0) )
    {
        // By 2^k the quotient is a >> k, a's rotate with the wrapped bits
        // masked off (genWordShift), and the remainder is a's low k bits.
        genExpr(aP, 1);
        if( !isMod )
        {
            shiftBy("rar", k);
        }
        emitOp("and", literal(isMod?(((TaBits)1 << k) - 1):((TaBits)0777777 >> k)));
        return;
    }
    if( constValue(bP, &value) && (value >= 0) && (value <= 0377777) && divShared(aP, bP, 1, isMod) )
    {
        return;
    }
    if( constValue(bP, &value) && (value >= 0) && (value <= 0377777) )
    {
        divisorP = literal((TaBits)value);
        // A / by d from 3 is a group, which the range facts make a multiply
        // where they show the dividend below 2^17, since mul would read a
        // dividend's top bit as its sign.
        gP = ( (!isMod && (value >= 3) && gGenDivConst && (gGenOpt != OPT_O0))?unsBegin(UNS_DIVCONST):NULL );
        if( (dividendP = operandOf(aP)) && (dividendP[0] != '[') )
        {
            emitOp("lio", dividendP);
            if( gP )
            {
                // a is not in AC, so the short form loads it.
                gP->aInsnP = emitLast();
            }
        }
        else
        {
            genExpr(aP, 1);
            if( gP )
            {
                // The group starts after a's code, with a in AC.
                gP->firstP = emitLast();
            }
            emitOp("lia", NULL);
        }
        emitOp("cla", NULL);
        emitOp("scl", "1s");
        emitSkip("div", divisorP);
        if( value == 0 )
        {
            emitOp("jsp", "__fdiv");
            gProgram.needFault = 1;
        }
        else
        {
            // With a divisor from 2, div always skips.
            emitOp("nop", NULL);
        }
        noSkipP = emitLast();
        if( gP )
        {
            unsEnd(gP, NULL, NULL);
            gP->divisor = (long)value;
            gP->isUnsigned = 1;
        }
        if( shareOperands(aP, bP, &aWordP, &bWordP) )
        {
            divRecord(aWordP, bWordP, 1, isMod, noSkipP, gP, NULL);
        }
        if( isMod )
        {
            emitOp("lai", NULL);
        }
        return;
    }
    temps = 0;
    divisorP = unsOperands(aP, bP, &temps);
    tP = tempGet();
    doneP = newLabel();
    lessP = newLabel();
    // A variable divisor's sequence is a group, up to the remainder's lai.
    gP = ( constValue(bP, &value)?NULL:unsBegin(UNS_DIV) );
    emitOp("dac", tP);
    if( constValue(bP, &value) )
    {
        // With a constant divisor of 0400000 or more, a >= b, whose top bits
        // are both set, gives 1 and the remainder a - b.
        // Otherwise the result is 0 and the remainder a.
        // The compare moves both by 2^17, b's at compile time.
        emitOp("xor", "[0400000]");
        emitOp("sub", literal(((TaBits)value ^ 0400000) & 0777777));
        emitSkip("szo", NULL);
        emitOp("cma", NULL);
        emitSkip("spa", NULL);
        emitOp("jmp", lessP);
        emitOp("lac", tP);
        emitOp("sub", divisorP);
        emitOp("lia", NULL);
        emitOp("law", "01");
        emitOp("jmp", doneP);
        emitLabel(lessP);
        emitOp("lio", tP);
        emitOp("cla", NULL);
        emitLabel(doneP);
    }
    else
    {
        uP = tempGet();
        smallP = newLabel();
        divP = newLabel();
        emitOp("lac", divisorP);
        emitSkip("sma", NULL);
        emitOp("jmp", smallP);
        // b of 0400000 or more.
        emitOp("lac", divisorP);
        emitOp("xor", "[0400000]");
        emitOp("dac", uP);
        emitOp("lac", tP);
        emitOp("xor", "[0400000]");
        emitOp("sub", uP);
        emitSkip("szo", NULL);
        emitOp("cma", NULL);
        emitSkip("spa", NULL);
        emitOp("jmp", lessP);
        emitOp("lac", tP);
        emitOp("sub", divisorP);
        emitOp("lia", NULL);
        emitOp("law", "01");
        emitOp("jmp", doneP);
        emitLabel(lessP);
        emitOp("lio", tP);
        emitOp("cla", NULL);
        emitOp("jmp", doneP);
        // With b below 2^17, 1 gives a, remainder 0, without div, which
        // would overflow for an a of 2^17 or more.
        // Any other goes to div, whose no-skip return is then a divisor of
        // 0's, the fault at the div.
        emitLabel(smallP);
        emitOp("lio", tP);
        emitOp("lac", divisorP);
        emitSkip("sas", "[01]");
        emitOp("jmp", divP);
        emitOp("lac", tP);
        emitOp("cli", NULL);
        emitOp("jmp", doneP);
        emitLabel(divP);
        emitOp("cla", NULL);
        emitOp("scl", "1s");
        emitSkip("div", divisorP);
        emitOp("jsp", "__fdiv");
        emitLabel(doneP);
        unsEnd(gP, "div", divisorP);
        tempFree();
        gProgram.needFault = 1;
    }
    if( isMod )
    {
        emitOp("lai", NULL);
    }
    tempFree();
    tempFreeN(temps);
}

// Records a compare's group as the six instructions after y's load, on the
// two xors, where the range facts read y and x in AC, or else takes it back.
// The group is y's load, xor, dac t, x's load and xor, sub t, szo and cma,
// each load one instruction.
static void
unsLessParts(UnsGroup *gP)
{
static const char *const opsPP[8] = { NULL, "xor", "dac", NULL, "xor", "sub", "szo", "cma" };
Insn *iP;
int n;
int k;

    if( !gP->firstP )
    {
        return;
    }
    gP->firstP->unsP = NULL;
    n = 0;
    k = 0;
    for( iP = gP->firstP; iP; iP = iP->nextP )
    {
        if( iP->opP && !iP->commentP )
        {
            if( (n >= 8) || (opsPP[n] && (strcmp(iP->opP, opsPP[n]) != 0)) )
            {
                return;
            }
            if( opsPP[n] )
            {
                gP->partsPP[k++] = iP;
            }
            n++;
        }
        if( iP == gP->lastP )
        {
            break;
        }
    }
    if( n != 8 )
    {
        return;
    }
    gP->firstP = gP->partsPP[0];
    gP->partsPP[0]->unsP = gP;
    gP->partsPP[2]->unsP = gP;
}

// Leaves in AC the sign of the unsigned comparison's difference x - y, set
// exactly when x < y.
static void
genUnsCompareSign(Node *xP, Node *yP)
{
UnsGroup *gP;
const char *tP;
long long value;

    if( constValue(yP, &value) && (value == 0) )
    {
        // x < 0 never holds.
        genExpr(xP, 0);
        emitOp("cla", NULL);
        return;
    }
    // Against a constant c up to 0377777, or 0377776 on the left, the
    // operand is first made 0377777 if 2^17 or more.
    if( constValue(yP, &value) && (value > 0) && (value <= 0377777) )
    {
        genExpr(xP, 1);
        emitSkip("spa", NULL);
        emitOp("lac", "[0377777]");
        emitOp("sub", literal((TaBits)value));
        return;
    }
    if( constValue(xP, &value) && (value >= 0) && (value <= 0377776) )
    {
        // c - y is written as -y + c.
        // The add makes the cma of +0 +0.
        genExpr(yP, 1);
        emitSkip("spa", NULL);
        emitOp("lac", "[0377777]");
        emitOp("cma", NULL);
        emitOp("add", literal((TaBits)value));
        return;
    }
    // Otherwise both are moved by 2^17 and subtracted as genDiff does.
    tP = tempGet();
    // A group when both operands are words, since the range facts can then
    // make it lac x / sub y.
    gP = ( (operandOf(xP) && operandOf(yP))?unsBegin(UNS_LESS):NULL );
    genExpr(yP, 1);
    emitOp("xor", "[0400000]");
    emitOp("dac", tP);
    genExpr(xP, 1);
    emitOp("xor", "[0400000]");
    emitOp("sub", tP);
    emitSkip("szo", NULL);
    emitOp("cma", NULL);
    if( gP )
    {
        unsEnd(gP, NULL, NULL);
        unsLessParts(gP);
    }
    tempFree();
}

// Sets AC to a op b, the operator of a binary node or of a compound
// assignment, in the result type typeP.
static void
genBinary(NodeKind kind, Type *typeP, Node *aP, Node *bP)
{
ValClass cls;

    if( ((kind == N_ADD) || (kind == N_SUB)) && typeIsPointer(typeP) )
    {
        genPtrArith(kind, typeP, aP, bP);
        return;
    }
    if( (kind == N_SUB) && typeIsPointer(aP->typeP) && typeIsPointer(bP->typeP) )
    {
        genPtrDiff(aP, bP, ptrScale(aP->typeP));
        return;
    }
    cls = valClass(typeP);
    if( isUns(typeP) )
    {
        switch( kind )
        {
        case N_ADD:
        case N_SUB:
            genUnsAddSub(aP, bP, (kind == N_SUB));
            return;
        case N_MUL:
            genUnsMul(aP, bP);
            return;
        case N_DIV:
        case N_MOD:
            genUnsDiv(aP, bP, (kind == N_MOD));
            return;
        default:
            break;
        }
    }
    switch( kind )
    {
    case N_ADD:
        genMemOp("add", aP, bP, 1);
        clearAfterIntSum();
        break;
    case N_SUB:
        // The control switch's deliberate fault makes subtract add.
        genMemOp(gGenSwapSub?"add":"sub", aP, bP, 0);
        if( may(aP) )
        {
            // sub leaves -0 for (-0) - (+0).
            emitOp("add", "[0]");
        }
        clearAfterIntSum();
        break;
    case N_MUL:
        genMul(aP, bP);
        // A product that overflows a word can be -0, since one whose
        // magnitude is a nonzero multiple of 2^17, such as -512 * 256,
        // leaves 777777 once the shifts keep its low 17 bits.
        emitOp("add", "[0]");
        break;
    case N_DIV:
    case N_MOD:
        // An int's value, a char's promoted one among them, but not a
        // __word's.
        if( ((cls == VC_INT) || (cls == VC_UCHAR) || (cls == VC_SCHAR)) && (divShared(aP, bP, 0, (kind == N_MOD)) || genDivPow2(aP, bP, (kind == N_MOD)) || ((kind == N_DIV) && genDivConst(aP, bP))) )
        {
            break;
        }
        genDiv(aP, bP, (kind == N_MOD), NULL, 0);
        if( (cls != VC_UNS) && (gGenOpt == OPT_O0) )
        {
            // div itself makes a -0 quotient or remainder +0, as the PDP-1
            // handbook says, so only -O0 keeps this add [0].
            emitOp("add", "[0]");
        }
        break;
    case N_BAND:
        genMemOp("and", aP, bP, 1);
        break;
    case N_BOR:
        genMemOp("ior", aP, bP, 1);
        break;
    case N_BXOR:
        genMemOp("xor", aP, bP, 1);
        break;
    default:
        genShift(kind, typeP, aP, bP);
        break;
    }
}

// Returns nonzero when the result of op may be -0, given mayA, whether its
// left operand may be -0, and its right operand bP.
static int
opMay(NodeKind kind, int mayA, Node *bP)
{
    switch( kind )
    {
    case N_BAND:
        return ( mayA && may(bP) );
    case N_BOR:
    case N_BXOR:
    case N_SHL:
    case N_SHR:
        return 1;
    default:
        return 0;
    }
}

// Sets AC to x - y with the sign of the true difference, which cma turns
// over when the subtract overflows, the difference then being far from
// zero.
// szo also clears the flag.
static void
genDiff(Node *xP, Node *yP)
{
const char *operandP;
const char *tP;
LVal lv;

    // A -0 x is made +0 first by add [0], since (-0) - (+0) is -0, whose
    // sign is set.
    if( !may(xP) )
    {
        genMemOp("sub", xP, yP, 0);
    }
    else if( (operandP = operandOf(yP)) )
    {
        genExpr(xP, 1);
        if( !gGenNoNormalize && !spareNormal(xP, yP) )
        {
            emitOp("add", "[0]");
        }
        emitOp("sub", operandP);
    }
    else if( elemOperand(xP, yP, &lv) )
    {
        genExpr(xP, 1);
        if( !gGenNoNormalize )
        {
            emitOp("add", "[0]");
        }
        emitOp("sub", lvOperand(&lv));
        lvFree(&lv);
    }
    else
    {
        tP = tempGet();
        genExpr(yP, 1);
        emitOp("dac", tP);
        genExpr(xP, 1);
        if( !gGenNoNormalize )
        {
            emitOp("add", "[0]");
        }
        emitOp("sub", tP);
        tempFree();
    }
    emitSkip("szo", NULL);
    emitOp("cma", NULL);
}

// Shapes the comparison as a difference whose sign decides it.
// It gives the operands in the order to subtract, and *negTrueP set when
// the comparison holds when the difference is negative, clear when it holds
// when the difference is not negative.
static void
compareShape(Node *nP, Node **xPP, Node **yPP, int *negTrueP)
{
    switch( nP->kind )
    {
    case N_LT:
        *xPP = nP->aP;
        *yPP = nP->bP;
        *negTrueP = 1;
        break;
    case N_GT:
        *xPP = nP->bP;
        *yPP = nP->aP;
        *negTrueP = 1;
        break;
    case N_LE:
        *xPP = nP->bP;
        *yPP = nP->aP;
        *negTrueP = 0;
        break;
    default:
        *xPP = nP->aP;
        *yPP = nP->bP;
        *negTrueP = 0;
        break;
    }
}

// Returns nonzero when a signed long against 0 is tested by its words,
// above -O0 unless -fno-long-sign.
static int
longSignOn(void)
{
    return ( (gGenOpt != OPT_O0) && gGenLongSign );
}

// Sets AC's sign exactly when the signed two-word nP is below 0, or, with
// above, when it is above 0, with no __lcmp.
// Notes:
// - A -0 long is 0, and its words are both all ones.
// - A computed value takes 6 or 7 words against the call's 5, but leaves no
//   call to keep long.am1's compare family, 51 words, linked.
static void
longSignWord(Node *nP, int above)
{
Pair pair;
const char *hiP;
const char *loP;
const char *tP;
int mayZ;
int inMemory;

    mayZ = may(nP);
    // A long in memory is read by its words' names.
    // Any other long is loaded, the high word in AC and the low in IO, and
    // one of the words is kept in a temporary.
    // A volatile long is read once, as genLong reads it.
    tP = NULL;
    inMemory = ( !genHasVolatile(nP) && pairOf(nP, &pair) );
    if( inMemory )
    {
        hiP = pair.hiP;
        loP = pair.loP;
    }
    else
    {
        genLong(nP, 1);
        hiP = NULL;
        loP = NULL;
    }
    if( above )
    {
        // The low word is a magnitude whose first bit is not a sign, so it
        // is taken as 1 when not 0 and or'ed with the high word.
        // The result is +0 for +0 alone, positive for a positive value and
        // negative otherwise.
        // The complement, taken unless the result is +0, makes a positive
        // value's result negative and the others positive or +0.
        if( hiP )
        {
            emitOp("lac", loP);
        }
        else
        {
            tP = tempGet();
            emitOp("dac", tP);
            emitOp("lai", NULL);
            hiP = tP;
        }
        emitSkip("sza", NULL);
        emitOp("law", "1");
        emitOp("ior", hiP);
        emitSkip("sza", NULL);
        emitOp("cma", NULL);
        if( tP )
        {
            tempFree();
        }
        return;
    }
    // Below 0 is the high word's sign, except for -0.
    if( !mayZ )
    {
        if( hiP )
        {
            emitOp("lac", hiP);
        }
        return;
    }
    // The words and'ed are all ones for -0 alone, and the complement makes
    // that +0.
    // Any other value gives its high word.
    if( hiP )
    {
        emitOp("lac", hiP);
        emitOp("and", loP);
    }
    else
    {
        tP = tempGet();
        emitOp("dac", tP);
        emitOp("lai", NULL);
        emitOp("and", tP);
        hiP = tP;
    }
    emitOp("cma", NULL);
    emitSkip("sza", NULL);
    emitOp("lac", hiP);
    if( tP )
    {
        tempFree();
    }
}

// Leaves in AC the sign of the comparison's difference, x - y.
// When y is the constant 0 it is x alone, made +0 if -0, since x - 0
// cannot overflow.
static void
genCompareSign(Node *xP, Node *yP)
{
long long value;

    if( isFloat(xP) )
    {
        // Against a constant 0, the value's sign, since x - 0 is negative
        // when x is, 0 - y when y is above 0.
        if( floatSignOn() && floatZero(yP) && !floatZero(xP) )
        {
            floatSignWord(xP, 0);
            return;
        }
        if( floatSignOn() && floatZero(xP) && !floatZero(yP) )
        {
            floatSignWord(yP, 1);
            return;
        }
        // -1, 0 or 1, whose sign is the difference's.
        genFloatCompare(xP, yP);
        return;
    }
    if( isPair(xP) )
    {
        // A signed long against 0 is tested by its words (longSignWord).
        if( longSignOn() && !isULong(xP->typeP) )
        {
            if( constValue(yP, &value) && (value == 0) && !(constValue(xP, &value) && (value == 0)) )
            {
                longSignWord(xP, 0);
                return;
            }
            if( constValue(xP, &value) && (value == 0) && !(constValue(yP, &value) && (value == 0)) )
            {
                longSignWord(yP, 1);
                return;
            }
        }
        // -1, 0 or 1, whose sign is the difference's.
        genLongCompare(xP, yP);
        return;
    }
    if( isUns(xP->typeP) )
    {
        genUnsCompareSign(xP, yP);
        return;
    }
    if( constValue(yP, &value) && (value == 0) )
    {
        genExpr(xP, 1);
        normalize(xP);
    }
    else
    {
        genDiff(xP, yP);
    }
}

// Sets AC to the value 0 or 1 of a relational comparison, the difference's
// sign bit rotated to the low end.
static void
genRelValue(Node *nP)
{
Node *xP;
Node *yP;
int negTrue;

    compareShape(nP, &xP, &yP, &negTrue);
    genCompareSign(xP, yP);
    emitOp("ral", "1s");
    emitOp("and", "[01]");
    if( !negTrue )
    {
        emitOp("xor", "[01]");
    }
}

// A computed operand's words in diffWords, the same in either order, since
// it is computed in both, so only its being computed counts.
#define DIFF_COMPUTED 100

// Returns the words of a comparison's difference x - y in AC, not counting
// its skip.
// With combined it counts the one a combined skip reads, genCombinedDiff's
// with no -0 made +0, otherwise the one a sign skip reads, genCompareSign's.
static int
diffWords(Node *xP, Node *yP, int combined)
{
long long value;
int xWords;
int ySimple;
int normal;

    xWords = ( operandOf(xP)?1:DIFF_COMPUTED );
    ySimple = ( operandOf(yP) != NULL );
    normal = ( (!combined && may(xP) && !constSpares(yP))?1:0 );
    if( constValue(yP, &value) && (value == 0) )
    {
        return ( xWords + normal );
    }
    // A simple operand costs its load only where it is not the subtract's.
    // The subtract, then szo and cma.
    if( ySimple )
    {
        return ( xWords + normal + 3 );
    }
    if( (xWords == 1) && !normal )
    {
        // genMemOp's y, cma, add x.
        return ( DIFF_COMPUTED + 4 );
    }
    // y into a temporary, then x, its add [0], the subtract.
    return ( DIFF_COMPUTED + 1 + xWords + normal + 3 );
}

// Returns nonzero when a signed one-word comparison is written as a
// difference that a combined skip reads.
// It then swaps compareShape's operands *xPP and *yPP, and sets *aboveTrueP
// when the difference being above 0 makes the comparison hold.
static int
combineCompare(Node *nP, Node **xPP, Node **yPP, int *aboveTrueP)
{
Node *tP;

    // sza sma skips when AC is 0 or below, -0 included by its sign, so
    // neither the difference nor its first operand needs an add [0].
    if( (gGenOpt == OPT_O0) || !gGenSkipCombine || isFloat(*xPP) || isPair(*xPP) || isUns((*xPP)->typeP) )
    {
        return 0;
    }
    // Only when the other order costs fewer words.
    // Ties keep compareShape's order, which the loop passes and the range
    // facts read most often.
    if( diffWords(*yPP, *xPP, 1) >= diffWords(*xPP, *yPP, 0) )
    {
        return 0;
    }
    tP = *xPP;
    *xPP = *yPP;
    *yPP = tP;
    // a < b is b - a above 0, and a > b is a - b above 0.
    // a <= b is a - b 0 or below, and a >= b is b - a 0 or below.
    *aboveTrueP = ( (nP->kind == N_LT) || (nP->kind == N_GT) );
    return 1;
}

// Sets AC to x - y, its sign and its being 0 the true difference's, by szo
// and cma as genDiff's.
// An overflowed difference is never 0, so cma leaves no 0 either.
// A -0 is left as it is, since a combined skip takes it as 0.
static void
genCombinedDiff(Node *xP, Node *yP)
{
long long value;

    if( constValue(yP, &value) && (value == 0) )
    {
        genExpr(xP, 1);
        return;
    }
    genMemOp("sub", xP, yP, 0);
    emitSkip("szo", NULL);
    emitOp("cma", NULL);
}

// Sets AC to a xor b with neither a -0, so the bits differ exactly when
// the values do.
static void
genXorValues(Node *aP, Node *bP)
{
const char *tP;

    if( isFloat(aP) )
    {
        // Two floating values give __fcmp's 0 exactly when they are equal.
        genFloatEq(aP, bP);
        return;
    }
    if( isPair(aP) )
    {
        // Two longs give the value's truth against the constant 0,
        // otherwise __lcmp's 0 exactly when they are equal.
        genLongEq(aP, bP);
        return;
    }
    if( !may(aP) && !may(bP) )
    {
        genMemOp("xor", aP, bP, 1);
        return;
    }
    // With one operand simple and never -0, the other is computed, made +0
    // unless the simple one is a nonzero constant, then xor'ed with the
    // simple one's word.
    if( eqSwaps(bP) )
    {
        genExpr(aP, 1);
        normalizeFor(aP, bP);
        emitOp("xor", operandOf(bP));
        return;
    }
    if( eqSwaps(aP) )
    {
        genExpr(bP, 1);
        normalizeFor(bP, aP);
        emitOp("xor", operandOf(aP));
        return;
    }
    tP = tempGet();
    genExpr(bP, 1);
    normalize(bP);
    emitOp("dac", tP);
    genExpr(aP, 1);
    normalize(aP);
    emitOp("xor", tP);
    tempFree();
}

// Sets AC to the value 0 or 1 of == or !=.
static void
genEqValue(Node *nP)
{
    genXorValues(nP->aP, nP->bP);
    emitSkip("sza", NULL);
    emitOp("law", "1");
    if( nP->kind == N_EQ )
    {
        emitOp("xor", "[01]");
    }
}

// Checks that the operand types of a comparison are ones c1 generates.
// Returns nonzero when they are, and reports it otherwise.
static int
checkOperands(Node *nP)
{
    return ( checkType(nP->aP) && checkType(nP->bP) );
}

// Returns the current function's return word, F<n>r.
static const char *
returnWord(void)
{
char *nameP;

    nameP = treeAlloc(24);
    snprintf(nameP, 24, "F%dr", gFnP->number);
    irNoteWord(nameP, NULL);
    return nameP;
}

// Returns nonzero when evaluating nP calls a function.
// The built-ins __va_start() and __c1_caller() call nothing.
static int
containsCall(Node *nP)
{
Node *eP;

    if( !nP )
    {
        return 0;
    }
    if( nP->kind == N_CALL )
    {
        return !progIsBuiltinCall(nP);
    }
    if( nP->kind == N_INITLIST )
    {
        // A compound literal's initializer, every element.
        for( eP = nP->aP; eP; eP = eP->nextP )
        {
            if( containsCall(eP) )
            {
                return 1;
            }
        }
        return 0;
    }
    return ( containsCall(nP->aP) || containsCall(nP->bP) || containsCall(nP->cP) || containsCall(nP->dP) );
}

// Where a call's arguments go.
// A direct call's go into its callee's parameter words, and a call through
// a pointer's into __args.
// A struct result's address is first, then the parameters, then the
// variable arguments' address.
typedef struct CallTo
{
    FuncInfo *calleeP;      // a direct call's callee, NULL through a pointer
    int fixed;              // the arguments that are parameters
    int hidden;             // through a pointer, __args+0 is a struct
                            // result's address
    int variadic;           // the call passes variable arguments
    const char **wordsPP;   // a call inlined, [k] parameter k's words,
                            // blocks of the caller's frame, [0] a struct
                            // result's address word, NULL for a jsp
} CallTo;

// Returns the words of a direct call's parameter index, 0 a struct
// result's address, the callee's or an inlined body's in the caller's
// frame.
static const char *
callParam(const CallTo *toP, int index)
{
    if( toP->wordsPP )
    {
        return toP->wordsPP[index];
    }
    return paramOf(toP->calleeP, index);
}

// Returns the word of argument slot slot of __args.
static const char *
argsWord(int slot)
{
    irNoteWord("__args", NULL);
    return offsetText("__args", slot);
}

// Returns the words an argument takes in __args or the variable arguments'
// block, three for a double, two for a long or a float, one for anything
// else, such as a struct's address through a pointer.
static int
argWords(Node *argP)
{
    if( isFloat(argP) )
    {
        return isFloat27(argP->typeP)?2:3;
    }
    return isPair(argP)?2:1;
}

// Stores a value in the words at nameP.
// The value is in AC, a long's two words in AC and IO, a floating value in
// FA.
static void
storeWords(const char *nameP, Node *argP)
{
    if( isFloat(argP) )
    {
        floatStoreAt(nameP, argP->typeP);
        return;
    }
    emitOp("dac", nameP);
    if( isPair(argP) )
    {
        emitOp("dio", offsetText(nameP, 1));
    }
}

// Stores argument i, already in AC, or a long in AC and IO, in its
// parameter word or words.
// A variable argument goes in its words of the block varP from word slot.
// Through a pointer, slot is its first word of __args.
static void
storeArg(CallTo *toP, int i, Node *argP, const char *varP, int slot)
{
const char *tP;
TaBits bits;

    // A direct call's store is noted for the constant parameters, a
    // one-word constant's bits, or anything else, but not again in a
    // function generated again with its calls inlined (gNoteOff).
    if( toP->calleeP && (i < toP->fixed) && !gNoteOff )
    {
        bits = 0;
        if( !typeIsStructOrUnion(argP->typeP) && !isFloat(argP) && !isPair(argP) && constBits(argP, &bits) )
        {
            progNoteArg(toP->calleeP, (i + 1), 1, (unsigned long)bits);
        }
        else
        {
            progNoteArg(toP->calleeP, (i + 1), 0, 0UL);
        }
    }
    // An argument beyond the callee's parameters with no block, an
    // unprototyped call's extra, is computed and dropped.
    if( i >= toP->fixed )
    {
        if( varP )
        {
            storeWords(offsetText(varP, slot), argP);
        }
        return;
    }
    // A struct argument's AC is its address.
    // A call through a pointer stores the address, and the callee's pointer
    // entry copies the words.
    if( !toP->calleeP )
    {
        storeWords(argsWord(slot), argP);
        return;
    }
    // A direct call copies a struct's words into the callee's parameter
    // block.
    if( typeIsStructOrUnion(argP->typeP) )
    {
        tP = tempGet();
        emitOp("dac", tP);
        genCopy(callParam(toP, (i + 1)), NULL, NULL, tP, layoutWords(argP->typeP));
        tempFree();
        return;
    }
    storeWords(callParam(toP, (i + 1)), argP);
}

// Generates an argument's value into AC, a struct's address.
static void
genArg(Node *argP)
{
    if( typeIsStructOrUnion(argP->typeP) )
    {
        genStructExpr(argP, 1);
    }
    // A float argument is stored by __ffst (storeWords), which rounds it,
    // so its conversion need not.
    // No float argument is dropped unstored, since a variable or
    // unprototyped one is promoted to double.
    else if( !(isFloat(argP) && genFloatToStore(argP, argP->typeP)) )
    {
        genExpr(argP, 1);
    }
}

// Copies a floating argument of a direct call to its parameter's words
// (genFloatCopy).
// Returns 1 when it did, else 0 with nothing generated.
static int
copyFloatArg(CallTo *toP, int i, Node *argP)
{
    if( !toP->calleeP || (i >= toP->fixed) || !isFloat(argP) || !genFloatCopy(callParam(toP, (i + 1)), argP->typeP, argP) )
    {
        return 0;
    }
    if( !gNoteOff )
    {
        progNoteArg(toP->calleeP, (i + 1), 0, 0UL);
    }
    return 1;
}

// Returns nonzero when the argument is one c1 passes, a one-word value or
// a struct, and reports it otherwise.
static int
checkArg(Node *argP)
{
    if( typeIsStructOrUnion(argP->typeP) && layoutSupported(argP->typeP) )
    {
        return 1;
    }
    return checkType(argP);
}

// Generates __va_start(), which leaves in AC the current function's hidden
// last parameter, the word address of its variable arguments.
static void
genVaStart(Node *nP)
{
    if( !gFnP->defP->typeP->isVariadic )
    {
        diagError(nP->loc, "va_start used in a function without variable arguments");
        return;
    }
    emitOp("lac", paramOf(gFnP, (gFnP->paramCount + 1)));
}

// Generates __c1_caller(), which leaves in AC the current function's
// return word, the return address of the call that entered it.
// Lib/malloc.c's -heapcheck uses it.
static void
genCaller(void)
{
    emitOp("lac", returnWord());
}

// Returns a word of fnP's frame by its suffix, "r" the first, "z" the word
// after the last (layoutWriteFrame).
static const char *
frameWord(FuncInfo *fnP, const char *suffixP)
{
char *nameP;

    nameP = treeAlloc(32);
    snprintf(nameP, 32, "F%d%s", fnP->number, suffixP);
    irNoteWord(nameP, NULL);
    return nameP;
}

// Returns "a-b", an address difference, minus the words from a to b.
static const char *
minusWords(const char *aP, const char *bP)
{
char *textP;
size_t size;

    size = strlen(aP) + strlen(bP) + 4;
    textP = treeAlloc(size);
    snprintf(textP, size, strpbrk(bP, "+-")?"%s-(%s)":"%s-%s", aP, bP);
    return textP;
}

// Returns nonzero when the program reaches longjmp, whose walk needs every
// entry on the recursion stack tagged (stack.am1).
static int
genStackTagged(void)
{
FuncInfo *fnP;

    if( !gProgram.needSetjmp )
    {
        return 0;
    }
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->reachable && (strcmp(fnP->labelP, "c_longjmp") == 0) )
        {
            return 1;
        }
    }
    return 0;
}

// Returns nonzero when a reachable function reserves an activation block,
// so the run-time's routines for one are assembled.
static int
genBlockReserved(void)
{
FuncInfo *fnP;

    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->reachable && fnP->blockWords )
        {
            return 1;
        }
    }
    return 0;
}

// Copies the words from firstP to the word before endP onto the recursion
// stack (stack.am1) by jsp __push, followed by the first word's address
// and minus the count, which __push reads and steps over.
// AC is not preserved.
static void
genPush(const char *firstP, const char *endP)
{
    emitOp("jsp", "__push");
    emitWord(firstP);
    emitWord(minusWords(firstP, endP));
}

// Copies the stack's top words back to firstP up to the word before endP.
// When drop is not 0 it first drops drop words from the top unrestored,
// by __popx.
// AC holds __sac after it, and IO is preserved.
static void
genPop(int drop, const char *firstP, const char *endP)
{
char text[16];

    if( drop > 0 )
    {
        emitOp("jsp", "__popx");
        // Minus drop, as an 18-bit ones' complement word.
        snprintf(text, sizeof(text), "0%o", (0777777 - drop));
        emitWord(text);
    }
    else
    {
        emitOp("jsp", "__pop");
    }
    emitWord(firstP);
    emitWord(minusWords(firstP, endP));
}

// Returns the word after the last a call in fnP's cycle saves, F<n>z, the
// frame's end.
// Under the control switch -fcontrol-no-save it returns the word after
// F<n>r, so only the return address is kept and the run ends with wrong
// answers.
static const char *
saveEnd(FuncInfo *fnP)
{
    if( gGenNoSave )
    {
        return offsetText(frameWord(fnP, "r"), 1);
    }
    return frameWord(fnP, "z");
}

// Restores calleeP's frame after a call that saved it, the result kept in
// __sac.
// A self call returning a struct leaves its result's block, blockP,
// unrestored, the words above it coming back first, then those below it.
static void
genRestore(Node *nP, FuncInfo *calleeP, const char *blockP)
{
const char *firstP;
const char *endP;
const char *aboveP;

    firstP = frameWord(calleeP, "r");
    endP = saveEnd(calleeP);
    if( !typeIsVoid(nP->typeP) )
    {
        emitOp("dac", "__sac");
    }
    if( blockP && (calleeP == gFnP) && !gGenRestoreResult && !gGenNoSave )
    {
        aboveP = offsetText(blockP, layoutWords(nP->typeP));
        genPop(0, aboveP, endP);
        genPop(layoutWords(nP->typeP), firstP, blockP);
        return;
    }
    genPop(0, firstP, endP);
}

// Returns nonzero when evaluating nP may change something an argument
// reads, and then a self call's parallel move is not made.
// Such a change is an assignment, a step, a call, or one of the displays'
// and the break system's built-ins.
static int
hasSideEffect(Node *nP)
{
    if( !nP )
    {
        return 0;
    }
    switch( (int)nP->kind )
    {
    case N_ASSIGN:
    case N_OPASSIGN:
    case N_PREINC:
    case N_PREDEC:
    case N_POSTINC:
    case N_POSTDEC:
    case N_CALL:
    case N_DPY:
    case N_DPYI:
    case N_SBS:
    case GN_INIT:
        return 1;
    default:
        break;
    }
    return ( hasSideEffect(nP->aP) || hasSideEffect(nP->bP) || hasSideEffect(nP->cP) || hasSideEffect(nP->dP) );
}

// Notes in readsP[k] each parameter k, from 1 up to count, of the function
// being generated that the expression reads.
// Sets *allP when it may read any of them, through a pointer or by an
// address.
static void
argReads(Node *nP, char *readsP, int count, int *allP)
{
    if( !nP )
    {
        return;
    }
    switch( (int)nP->kind )
    {
    case N_IDENT:
        if( (nP->symP->kind == SYM_VAR) && nP->symP->isParam )
        {
            if( (nP->symP->paramIndex >= 1) && (nP->symP->paramIndex <= count) )
            {
                readsP[nP->symP->paramIndex] = 1;
            }
            else
            {
                *allP = 1;
            }
        }
        return;
    case N_DEREF:
    case N_ADDR:
    case N_CALL:
    case GN_OPERAND:
        *allP = 1;
        return;
    default:
        break;
    }
    argReads(nP->aP, readsP, count, allP);
    argReads(nP->bP, readsP, count, allP);
    argReads(nP->cP, readsP, count, allP);
    argReads(nP->dP, readsP, count, allP);
}

// Stores a self call's arguments as a parallel move.
// Under -fcontrol-no-cycle-temp a cycle is stored without the temporary,
// wrongly.
static void
genParallelMove(CallTo *toP, Node **argsPP, int *slotP, int count)
{
char *readsP;
char state[256];        // 0 not computed, 1 in its temporary, 2 stored
char all[256];
const char *temps[256];
const char *blockP;
int allReads;
int taken;
int pick;
int pending;
int blocked;
int words;
int i;
int j;

    // An argument that is its parameter's value is dropped.
    // The others are stored in an order that overwrites a parameter only
    // after every argument reading it has been computed.
    // A cycle, such as two parameters swapped, is broken by computing one
    // argument into a temporary, stored last.
    // A struct kept that way is copied to a separate block, as its words
    // may be a parameter's.
    readsP = calloc((size_t)count * (size_t)(count + 1), 1);
    if( !readsP )
    {
        diagFatal("out of memory");
    }
    for( i = 0; i < count; i++ )
    {
        allReads = 0;
        argReads(argsPP[i], readsP + (i * (count + 1)), count, &allReads);
        all[i] = (char)allReads;
        temps[i] = NULL;
        state[i] = 0;
        if( (argsPP[i]->kind == N_IDENT) && (argsPP[i]->symP->kind == SYM_VAR) && argsPP[i]->symP->isParam && (argsPP[i]->symP->paramIndex == (i + 1)) && !genHasVolatile(argsPP[i]) )
        {
            // Its parameter is already in its word.
            // A volatile one is still read, as the source says.
            state[i] = 2;
        }
    }
    taken = 0;
    for( ;; )
    {
        pick = -1;
        pending = 0;
        for( i = 0; (i < count) && (pick < 0); i++ )
        {
            if( state[i] != 0 )
            {
                continue;
            }
            pending = 1;
            blocked = 0;
            for( j = 0; j < count; j++ )
            {
                if( (j != i) && (state[j] == 0) && (all[j] || readsP[(j * (count + 1)) + (i + 1)]) )
                {
                    blocked = 1;
                    break;
                }
            }
            if( !blocked )
            {
                pick = i;
            }
        }
        if( !pending )
        {
            break;
        }
        if( (pick >= 0) || gGenNoCycleTemp )
        {
            if( pick < 0 )
            {
                for( pick = 0; state[pick] != 0; pick++ )
                {
                }
            }
            if( !copyFloatArg(toP, pick, argsPP[pick]) )
            {
                genArg(argsPP[pick]);
                storeArg(toP, pick, argsPP[pick], NULL, slotP[pick]);
            }
            state[pick] = 2;
            continue;
        }
        // In a cycle the first argument left goes to a temporary.
        for( pick = 0; state[pick] != 0; pick++ )
        {
        }
        words = argWords(argsPP[pick]);
        temps[pick] = tempWords(words);
        taken += words;
        genArg(argsPP[pick]);
        storeWords(temps[pick], argsPP[pick]);
        if( typeIsStructOrUnion(argsPP[pick]->typeP) )
        {
            blockP = blockOf(layoutWords(argsPP[pick]->typeP), "an argument kept");
            genCopy(blockP, NULL, NULL, temps[pick], layoutWords(argsPP[pick]->typeP));
            loadAddrText(blockP, 0);
            emitOp("dac", temps[pick]);
        }
        state[pick] = 1;
    }
    for( i = 0; i < count; i++ )
    {
        if( state[i] != 1 )
        {
            continue;
        }
        if( isFloat(argsPP[i]) )
        {
            floatLoadFrom(temps[i], argsPP[i]->typeP);
        }
        else
        {
            emitOp("lac", temps[i]);
            if( isPair(argsPP[i]) )
            {
                emitOp("lio", offsetText(temps[i], 1));
            }
        }
        storeArg(toP, i, argsPP[i], NULL, slotP[i]);
    }
    while( taken > 0 )
    {
        tempFree();
        taken--;
    }
    free(readsP);
}

// Returns nonzero when a call in tail position may be made a tail call.
static int
tailAllowed(CallTo *toP, Node *nP)
{
    // The call must not be under -O0 or at break level, and must be to a
    // function written in C, since a run-time routine's entry is not
    // dac F<n>r.
    // It must have no variable arguments and no struct or union result,
    // whose block is copied after the call, and not go through the overlay
    // manager.
    // A function with an activation block makes none, since a jump to
    // another function would skip the block's release, and a jump back to
    // its body would reuse the block, which an argument may point into.
    return ( (gGenOpt != OPT_O0) && !gFnP->atBreak && !gFnP->blockWords && toP->calleeP && toP->calleeP->defP && !toP->variadic
             && !typeIsStructOrUnion(nP->typeP) && !ovlCallText(gFnP, toP->calleeP) );
}

// The run-time routines written in am1 whose one-word first parameter may
// be their entry's word.
// Each one's source holds the word at its entry under the #ifdef named
// here, which genWriteHeader defines only for a routine taking the entry,
// so a program that gains nothing assembles the source without the word.
static const struct
{
    const char *nameP;
    const char *defineP;
} gJdaRuntime[] =
{
    { "putchar", "C1_JDA_PUTCHAR" },
    { "__c1_tyocode", "C1_JDA_TYOCODE" },
    { "exit", "C1_JDA_EXIT" },
    { "__c1_dcs0set", "C1_JDA_DCS0SET" },
    { "__c1_ttyput", "C1_JDA_TTYPUT" },
    { "__c1_ptpput", "C1_JDA_PTPPUT" },
    { "__c1_ptrget", "C1_JDA_PTRGET" },
    { "__c1_dcsset", "C1_JDA_DCSSET" },
    { "__c1_dcsmod", "C1_JDA_DCSMOD" },
    { "__c1_dcsscb", "C1_JDA_DCSSCB" },
    { "__c1_dcsstat", "C1_JDA_DCSSTAT" },
    { "__c1_dcsrd", "C1_JDA_DCSRD" },
    { "__c1_dcswr", "C1_JDA_DCSWR" },
    { "__c1_drio", "C1_JDA_DRIO" },
    { "__c1_ovtrack", "C1_JDA_OVTRACK" },
    { "__c1_dtfetch", "C1_JDA_DTFETCH" },
    { "__c1_mtio", "C1_JDA_MTIO" },
    { "__c1_mtmount", "C1_JDA_MTMOUNT" },
    { "__c1_fscall", "C1_JDA_FSCALL" },
    { "__c1_dkio", "C1_JDA_DKIO" },
    { "pen_aperture", "C1_JDA_PEN_APERTURE" },
    { "t340_start", "C1_JDA_T340_START" },
    { "t340_pen", "C1_JDA_T340_PEN" },
    { "t33_format", "C1_JDA_T33_FORMAT" },
    { "t33_at", "C1_JDA_T33_AT" },
    { "t33_glyph", "C1_JDA_T33_GLYPH" },
    { "t33_putc", "C1_JDA_T33_PUTC" },
    { "t33_puts", "C1_JDA_T33_PUTS" },
    { "__c1_fcvdig", "C1_JDA_FCVDIG" },
    { "__c1_fcvend", "C1_JDA_FCVEND" },
    { "__c1_fcvrnd", "C1_JDA_FCVRND" },
    { NULL, NULL }
};

// Returns the #ifdef under which the run-time routine fnP has a jda entry,
// or NULL for a routine without one.
static const char *
jdaRuntimeDefine(const FuncInfo *fnP)
{
int i;

    if( !fnP->runtimeFileP )
    {
        return NULL;
    }
    for( i = 0; gJdaRuntime[i].nameP; i++ )
    {
        if( strcmp(gJdaRuntime[i].nameP, fnP->nameP) == 0 )
        {
            return gJdaRuntime[i].defineP;
        }
    }
    return NULL;
}

// Returns nonzero when fnP may take its first argument by jda, as far as
// its definition shows.
// Whether its word may move is the frames' to say, once they are shared
// (genJdaEntries).
static int
jdaCandidate(FuncInfo *fnP)
{
Param *pP;
ValClass cls;

    if( (gGenOpt == OPT_O0) || !gGenJda || !fnP )
    {
        return 0;
    }
    // A run-time routine in am1 qualifies when gJdaRuntime names it and the
    // type its calls see has a one-word first parameter.
    if( fnP->runtimeFileP )
    {
        if( !jdaRuntimeDefine(fnP) || !fnP->typeP || !fnP->typeP->isPrototype || !(pP = fnP->typeP->paramsP) )
        {
            return 0;
        }
        cls = valClass(pP->typeP);
        return ( (cls != VC_NONE) && !isPairClass(cls) );
    }
    // A function in C qualifies when it has a first parameter of one word
    // and is none of these:
    // - a member of a cycle, whose push moves F<n>r up to F<n>z as one
    //   range
    // - in an overlay or copied into one, where the word would be on the
    //   drum
    // - one the run-time enters by its label, main, the break handler, and
    //   the library's __c1_closeall and __c1_dkfsblock
    // A function a signal handler can reach keeps every parameter in its
    // frame, which the handler's call pushes whole.
    if( !fnP->defP || fnP->dropped || fnP->recursive || fnP->ovlP || fnP->copied || fnP->sigSet )
    {
        return 0;
    }
    if( (fnP == gProgram.mainP) || progIsHandler(fnP) || (fnP == gProgram.closeP) || (fnP == gProgram.dkfsP)
        || (fnP->paramCount < 1) )
    {
        return 0;
    }
    if( progIsHandler(fnP->twinP) )
    {
        return 0;
    }
    pP = fnP->defP->typeP->paramsP;
    if( !pP )
    {
        return 0;
    }
    cls = valClass(pP->typeP);
    return ( (cls != VC_NONE) && !isPairClass(cls) );
}

// Loads argument i into AC and stores it, once genCall's last loop has the
// arguments with calls computed.
// The value comes from the argument's temporary when it has one.
// A struct with a constant address is copied straight into its parameter
// block.
static void
storeLater(CallTo *toP, Node **argsPP, const char **tempsPP, int i, const char *varP, const int *slotP)
{
char text[256];

    if( tempsPP[i] && isFloat(argsPP[i]) )
    {
        floatLoadFrom(tempsPP[i], argsPP[i]->typeP);
    }
    else if( tempsPP[i] )
    {
        emitOp("lac", tempsPP[i]);
        if( isPair(argsPP[i]) )
        {
            emitOp("lio", offsetText(tempsPP[i], 1));
        }
    }
    else if( toP->calleeP && typeIsStructOrUnion(argsPP[i]->typeP) && (i < toP->fixed) && objectConst(argsPP[i], text, sizeof(text)) )
    {
        genCopy(callParam(toP, (i + 1)), NULL, text, NULL, layoutWords(argsPP[i]->typeP));
        return;
    }
    else
    {
        genArg(argsPP[i]);
    }
    storeArg(toP, i, argsPP[i], varP, slotP[i]);
}

// Inlined calls.

// Returns the words an inlined call of calleeP stores its arguments in,
// blocks made in the current function's frame.
// Element [k] is parameter k's, sized by its type.
// Element [0] is a struct result's address word, NULL for any other result.
static const char **
inlineParamWords(FuncInfo *calleeP, Node *callP)
{
const char **wordsPP;
Param *pP;
int k;

    wordsPP = treeAlloc((size_t)(calleeP->paramCount + 1) * sizeof(const char *));
    wordsPP[0] = NULL;
    if( typeIsStructOrUnion(callP->typeP) )
    {
        wordsPP[0] = blockOf(1, "an inlined call's result address");
    }
    k = 1;
    for( pP = calleeP->defP->typeP->paramsP; pP && (k <= calleeP->paramCount); pP = pP->nextP )
    {
        wordsPP[k] = blockOf(layoutWords(pP->typeP), pP->nameP?pP->nameP:"an inlined parameter");
        k++;
    }
    for( ; k <= calleeP->paramCount; k++ )
    {
        wordsPP[k] = blockOf(1, "an inlined parameter");
    }
    return wordsPP;
}

// The variables an inlined body names by separate words, each with the
// word it was named by before the body.
typedef struct InlineSyms
{
    Symbol **symsPP;
    const char **savedPP;
    int count;
    int cap;
} InlineSyms;

// Adds symP to sP, once.
static void
inlineSymAdd(InlineSyms *sP, Symbol *symP)
{
int i;

    for( i = 0; i < sP->count; i++ )
    {
        if( sP->symsPP[i] == symP )
        {
            return;
        }
    }
    if( sP->count >= sP->cap )
    {
        sP->cap = (sP->cap * 2) + 16;
        sP->symsPP = realloc(sP->symsPP, (size_t)sP->cap * sizeof(Symbol *));
        sP->savedPP = realloc(sP->savedPP, (size_t)sP->cap * sizeof(const char *));
        if( !sP->symsPP || !sP->savedPP )
        {
            diagFatal("out of memory");
        }
    }
    sP->symsPP[sP->count] = symP;
    sP->savedPP[sP->count] = symP->asmNameP;
    sP->count++;
}

// Collects the variables of a callee's tree below nP, nP's followers
// included, that an inlined body names afresh, its parameters and
// automatics, and its static locals too under -fcontrol-inline-static-copy.
static void
inlineSymsOf(InlineSyms *sP, Node *nP)
{
Symbol *symP;

    for( ; nP; nP = nP->nextP )
    {
        symP = nP->symP;
        if( symP && (symP->kind == SYM_VAR) && (symP->storage != SC_EXTERN) && (symP->isParam || (symP->scopeLevel > 0)) )
        {
            if( (symP->storage != SC_STATIC) || gGenInlineStaticCopy )
            {
                inlineSymAdd(sP, symP);
            }
        }
        inlineSymsOf(sP, nP->aP);
        inlineSymsOf(sP, nP->bP);
        inlineSymsOf(sP, nP->cP);
        inlineSymsOf(sP, nP->dP);
    }
}

// Generates a call of calleeP inlined, by walking the callee's checked tree
// again inside the current function.
// genCall has already stored the arguments in wordsPP's words.
// The result is in AC, as a jsp leaves it.
static void
genInlineBody(FuncInfo *calleeP, const char **wordsPP, SrcLoc loc)
{
InlineSyms syms;
InlineBody body;
Insn *heldP;
Symbol *symP;
FuncInfo *srcP;
const char *breakP;
const char *continueP;
GotoLabel *gotoP;
SwitchGen *switchP;
int inTail;
int namedFrom;
int i;

    // A guard only: inlineChoose takes no call whose nest would pass the
    // cap, so a program never meets it.
    if( gInlP && (gInlP->depth >= INLINE_DEPTH_MAX) )
    {
        diagError(loc, "internal error: calls inlined more than %d deep", INLINE_DEPTH_MAX);
        return;
    }
    // Its parameters are named by those words, its automatics by new words
    // of this frame, its static locals by its code's (one copy).
    memset(&syms, 0, sizeof(syms));
    inlineSymsOf(&syms, calleeP->defP->aP);
    namedFrom = gFnP->namedCount;
    for( i = 0; i < syms.count; i++ )
    {
        symP = syms.symsPP[i];
        symP->asmNameP = NULL;
        if( symP->isParam && (symP->paramIndex >= 1) && (symP->paramIndex <= calleeP->paramCount) )
        {
            layoutNameAs(gFnP, symP, wordsPP[symP->paramIndex]);
        }
    }
    body.calleeP = calleeP;
    body.endP = newLabel();
    body.p0P = wordsPP[0];
    body.outerP = gInlP;
    body.depth = gInlP?(gInlP->depth + 1):1;
    body.jumps = 0;
    body.lastJmpP = NULL;
    body.beforeP = NULL;
    // While the tree is walked, the generator's state for a function body
    // is the body's, and the callee (gSrcP) answers for its file's names
    // and its nodes' -0.
    // Each return computes the result and jumps to the label after the
    // body.
    srcP = gSrcP;
    breakP = gBreakP;
    continueP = gContinueP;
    gotoP = gGotoP;
    switchP = gSwitchP;
    inTail = gInTail;
    gBreakP = NULL;
    gContinueP = NULL;
    gGotoP = NULL;
    gSwitchP = NULL;
    gInTail = 0;
    gTailCallP = NULL;
    gTailMade = 0;
    gSrcP = calleeP;
    gInlP = &body;
    // The call's line, when its statement has written no code yet, is held
    // through the body's first line, so the listing shows it and -map's
    // run-time section (rtmap.c) names it, not the line before.
    // The callee's first line names its file.
    heldP = emitCommentHold();
    gCmtFileP = NULL;
    genStmt(calleeP->defP->aP);
    // A last return's jmp to the next word goes, and the label with it when
    // no other return jumps to it, so the body is not split into blocks
    // for nothing.
    if( body.lastJmpP && (emitLast() == body.lastJmpP) && !(body.beforeP && body.beforeP->isSkip) )
    {
        body.lastJmpP->deleted = 1;
        body.jumps--;
    }
    if( body.jumps > 0 )
    {
        emitLabel(body.endP);
    }
    // A body that wrote no code drops the call's held line, which the
    // comment below restates for the code that follows, if any.
    emitCommentDrop(heldP);
    gInlP = body.outerP;
    gSrcP = srcP;
    gBreakP = breakP;
    gContinueP = continueP;
    gGotoP = gotoP;
    gSwitchP = switchP;
    gInTail = inTail;
    gTailCallP = NULL;
    gTailMade = 0;
    // The caller's line is commented again after the body, so ad1 shows
    // where the caller's code resumes.
    // The body's words are marked as an inlined callee's, whose warnings
    // its code gives.
    gCmtFileP = NULL;
    genLineComment(loc);
    layoutMarkInlined(gFnP, namedFrom);
    for( i = 0; i < syms.count; i++ )
    {
        syms.symsPP[i]->asmNameP = syms.savedPP[i];
    }
    free(syms.symsPP);
    free(syms.savedPP);
}

// Generates a return in an inlined body, then a jump past the body.
// The result goes into AC, as the callee's return leaves it.
// A struct's words are copied to the block whose address the call stored.
static void
genInlineReturn(Node *nP)
{
Type *resultP;

    resultP = gInlP->calleeP->defP->typeP->baseP;
    if( nP->aP && typeIsStructOrUnion(resultP) )
    {
        genCopyFrom(NULL, gInlP->p0P, nP->aP);
        emitOp("lac", gInlP->p0P);
    }
    else if( nP->aP )
    {
        genExpr(nP->aP, !typeIsVoid(resultP));
        // A float result, computed at double's precision, becomes a float
        // here, unless it already is one.
        if( isFloatType(resultP) && isFloat27(resultP) && !(roundOnce() && floatIsRounded(nP->aP)) )
        {
            floatRound();
        }
    }
    gInlP->beforeP = emitLast();
    emitOp("jmp", gInlP->endP);
    gInlP->lastJmpP = emitLast();
    gInlP->jumps++;
}

// Generates a call, the arguments stored in the callee's parameter words,
// or in __args through a pointer, then a jsp, an inlined body or a tail
// call.
// The result is in AC, a struct's as its block's address.
static void
genCall(Node *nP)
{
CallTo to;
FuncInfo *saveP;
int selfCall;
int tail;
int parallel;
Type *fnTypeP;
Node *argP;
Node *ptrP;
Node *args[256];
const char *temps[256];
int slot[256];
char stored[256];
const char *blockP;
const char *varP;
const char *pointerP;
const char *ovlTextP;
int count;
int lastCall;
int taken;
int pointerTemp;
int slots;
int fixedWords;
int varWords;
int jdaFirst;
int deferFirst;
int i;

    // Only this call may be the tail call, not one among its arguments.
    tail = ( nP == gTailCallP );
    gTailCallP = NULL;
    if( progIsVaStart(nP) )
    {
        genVaStart(nP);
        return;
    }
    if( progIsCaller(nP) )
    {
        genCaller();
        return;
    }
    count = 0;
    for( argP = nP->bP; argP; argP = argP->nextP )
    {
        count++;
    }
    if( progIsPtrCall(nP) )
    {
        fnTypeP = progCallType(nP);
        to.calleeP = NULL;
        to.hidden = typeIsStructOrUnion(fnTypeP->baseP)?1:0;
        to.fixed = fnTypeP->isPrototype?fnTypeP->paramCount:count;
        to.variadic = ( fnTypeP->isPrototype && fnTypeP->isVariadic );
        to.wordsPP = NULL;
    }
    else
    {
        to.calleeP = progCalleeAt(nP, gSrcP);
        if( !to.calleeP )
        {
            return;
        }
        to.wordsPP = NULL;
        if( !gNoteOff )
        {
            progNoteCall(to.calleeP);
        }
        to.hidden = 0;
        to.fixed = to.calleeP->paramCount;
        to.variadic = progIsVariadicCall(to.calleeP, nP);
    }
    if( !typeIsVoid(nP->typeP) && !checkArg(nP) )
    {
        return;
    }
    // A call inlineAt marks stores its arguments as any direct call does,
    // but in new blocks of this function's frame, and is then written as
    // the callee's body (genInlineBody), never a tail call, a push, a jda or
    // a jsp.
    if( to.calleeP && (gGenOpt != OPT_O0) && inlineAt(nP, to.calleeP) )
    {
        to.wordsPP = inlineParamWords(to.calleeP, nP);
        tail = 0;
    }
    // Above -O0 a call in tail position (gTailCallP) may become a tail call.
    // A self call stores its arguments and jumps back to the body, with no
    // push and no pop, the frame being dead.
    // Any other loads this function's return address and jumps to the
    // callee's entry, which stores it as its return address.
    // A callee in this function's cycle that is not the function itself is
    // tail called only when its run is empty.
    // Otherwise it may be active further up, and its run must be restored
    // after it returns.
    tail = ( tail && tailAllowed(&to, nP) );
    if( tail && progSameCycle(gFnP, to.calleeP) && (to.calleeP != gFnP) && !gGenTailInCycle && !to.calleeP->runEmpty )
    {
        tail = 0;
    }
    if( tail && progSameCycle(gFnP, to.calleeP) && (to.calleeP != gFnP) )
    {
        gCycleTails++;
    }
    if( to.calleeP && progSameCycle(gFnP, to.calleeP) && !tail && gFnP->runEmpty )
    {
        // findEmptyRuns took every such call for a tail call.
        diagError(nP->loc, "internal error: a call within the cycle of '%s' is not a tail call", gFnP->nameP);
    }
    // A call to a function in the caller's cycle first saves the callee's
    // saved run on the recursion stack, before anything is computed or
    // stored, and restores it after the jsp, the result kept across.
    // The callee may be active further up, and its words are about to be
    // overwritten.
    // The run is F<n>r up to F<n>z, which frames.c places after the words
    // the callee keeps across its calls in the cycle.
    // A callee whose run is empty (runEmpty) is never active further up
    // with words to keep, so it is called with no push and no pop.
    // A call of the function itself that returns a struct has a temporary
    // in its frame, so there are always words above the result's block,
    // which the restore leaves unrestored.
    saveP = NULL;
    selfCall = 0;
    if( to.calleeP && progSameCycle(gFnP, to.calleeP) && !tail && !to.calleeP->runEmpty )
    {
        saveP = to.calleeP;
        genPush(frameWord(saveP, "r"), saveEnd(saveP));
        if( (saveP == gFnP) && typeIsStructOrUnion(nP->typeP) )
        {
            layoutTemp(gFnP, 1);
        }
    }
    if( to.calleeP && (to.calleeP == gFnP) && to.calleeP->recursive )
    {
        // The parameter words stored are the caller's, which a later
        // argument may read, so every argument is computed first, as an
        // argument with a call is.
        // A struct argument's words are copied to a separate block.
        selfCall = 1;
    }
    // Arguments that call a function are computed first, all but the last
    // of them into temporaries, so no call can overwrite a parameter word
    // already stored.
    // The rest follow straight into their words.
    // A struct argument is copied into its parameter block, from a
    // constant address directly.
    // The variable arguments of a call to a function with "..." go to a
    // block of the caller's frame made for the call, one word each, or two
    // for a long.
    // The block's address goes to the callee's hidden last parameter,
    // after every argument.
    // A call made while computing one leaves the caller's frame as it found
    // it, since a call in the caller's cycle restores it.
    // A variable argument that calls a function is therefore stored in the
    // block at once, never through a temporary.
    count = 0;
    lastCall = -1;
    fixedWords = 0;
    varWords = 0;
    for( argP = nP->bP; argP; argP = argP->nextP )
    {
        if( count >= 256 )
        {
            unsupported(nP->loc, "more than 256 arguments are");
            return;
        }
        if( to.variadic && (count >= to.fixed) && typeIsStructOrUnion(argP->typeP) )
        {
            diagError(argP->loc, "a struct or union passed through '...' is not supported");
            return;
        }
        if( !checkArg(argP) )
        {
            return;
        }
        args[count] = argP;
        temps[count] = NULL;
        stored[count] = 0;
        // A parameter's first word of __args, or a variable argument's of
        // its block.
        if( count < to.fixed )
        {
            slot[count] = to.hidden + fixedWords;
            fixedWords += argWords(argP);
        }
        else
        {
            slot[count] = varWords;
            varWords += argWords(argP);
        }
        if( (selfCall || containsCall(argP)) && !(to.variadic && (count >= to.fixed)) )
        {
            lastCall = count;
        }
        count++;
    }
    // Above -O0 a self call of a recursive function whose arguments change
    // nothing stores them as a parallel move.
    parallel = ( selfCall && (gGenOpt != OPT_O0) && (count == to.fixed) && !to.variadic && !typeIsStructOrUnion(nP->typeP) );
    for( i = 0; parallel && (i < count); i++ )
    {
        if( hasSideEffect(args[i]) )
        {
            parallel = 0;
        }
    }

    // A call through a pointer computes the pointer first, into a temporary
    // unless it is a frame word, or in bank 0 alone any variable.
    // It stores the arguments in __args the same way, a struct's address
    // rather than its words, and does jsp i through the pointer.
    pointerP = NULL;
    pointerTemp = 0;
    if( !to.calleeP )
    {
        // (*p)(...) calls p's value.
        ptrP = nP->aP;
        while( (ptrP->kind == N_CONV) && (ptrP->op == CV_FUNC2PTR) && (ptrP->aP->kind == N_DEREF) )
        {
            ptrP = ptrP->aP->aP;
        }
        if( !(pointerP = pointerWordOf(strip(ptrP))) )
        {
            pointerP = tempGet();
            pointerTemp = 1;
            genExpr(ptrP, 1);
            emitOp("dac", pointerP);
        }
        slots = to.hidden + fixedWords + (to.variadic?1:0);
        if( slots > gProgram.argsWords )
        {
            gProgram.argsWords = slots;
        }
    }
    varP = NULL;
    if( to.variadic && (count > to.fixed) )
    {
        varP = blockOf(varWords, "variable arguments");
    }

    // A callee that may take its first argument by jda (jdaCandidate) has
    // that argument stored last, after the other arguments, the struct
    // result's address and the variable arguments' block.
    // Its dac is then the word before the jsp, which genJdaEntries makes one
    // jda once the frames are shared.
    // The exception is the argument with a call that goes straight to its
    // word, which stays where it was, since a temporary would cost more
    // than the jda saves.
    taken = 0;
    jdaFirst = ( to.calleeP && jdaCandidate(to.calleeP) && !to.wordsPP && !selfCall && !parallel && (count >= 1) && (to.fixed >= 1) );
    if( jdaFirst && gGenJdaFirstEarly && !containsCall(args[0]) )
    {
        // The control switch -fcontrol-jda-first-early's fault stores a
        // first argument with no call before any other is computed, so an
        // inner call of the same callee overwrites it.
        genArg(args[0]);
        storeArg(&to, 0, args[0], varP, slot[0]);
        stored[0] = 1;
    }
    deferFirst = ( jdaFirst && !stored[0] && (lastCall != 0) );
    if( parallel )
    {
        genParallelMove(&to, args, slot, count);
        // Every argument is stored, so the loops below pass over them all.
        lastCall = -1;
        for( i = 0; i < count; i++ )
        {
            stored[i] = 1;
        }
    }
    for( i = 0; i < count; i++ )
    {
        if( stored[i] || (!selfCall && !containsCall(args[i])) )
        {
            continue;
        }
        if( varP && (i >= to.fixed) )
        {
            genArg(args[i]);
            storeArg(&to, i, args[i], varP, slot[i]);
            stored[i] = 1;
        }
        else if( i != lastCall )
        {
            temps[i] = tempWords(argWords(args[i]));
            taken += argWords(args[i]);
            genArg(args[i]);
            storeWords(temps[i], args[i]);
            if( selfCall && typeIsStructOrUnion(args[i]->typeP) && (i < to.fixed) )
            {
                // A struct's words, which may be a parameter's, are kept in
                // a separate block until stored.
                blockP = blockOf(layoutWords(args[i]->typeP), "an argument kept");
                genCopy(blockP, NULL, NULL, temps[i], layoutWords(args[i]->typeP));
                loadAddrText(blockP, 0);
                emitOp("dac", temps[i]);
            }
        }
    }
    if( lastCall >= 0 )
    {
        genArg(args[lastCall]);
        storeArg(&to, lastCall, args[lastCall], varP, slot[lastCall]);
    }
    for( i = 0; i < count; i++ )
    {
        if( (i == lastCall) || stored[i] || ((i == 0) && deferFirst) )
        {
            continue;
        }
        storeLater(&to, args, temps, i, varP, slot);
    }
    // A struct result goes to a block of the caller's frame, whose address
    // goes in F<n>p0 last, after any call an argument makes, and comes back
    // in AC.
    blockP = NULL;
    if( typeIsStructOrUnion(nP->typeP) )
    {
        blockP = blockOf(layoutWords(nP->typeP), "a call's result");
        emitOp("law", blockP);
        emitOp("dac", to.calleeP?callParam(&to, 0):argsWord(0));
    }
    if( varP )
    {
        emitOp("law", varP);
        emitOp("dac", to.calleeP?paramOf(to.calleeP, (to.fixed + 1)):argsWord(to.hidden + fixedWords));
    }
    else if( to.variadic )
    {
        // With no variable arguments the word is 0 rather than an earlier
        // call's block, so a va_arg past the end reads a fixed word, not a
        // stale value.
        emitOp("dzm", to.calleeP?paramOf(to.calleeP, (to.fixed + 1)):argsWord(to.hidden + fixedWords));
    }
    if( deferFirst )
    {
        // The jda callee's first argument goes last, its dac before the jsp.
        storeLater(&to, args, temps, 0, varP, slot);
    }
    while( taken > 0 )
    {
        tempFree();
        taken--;
    }
    if( to.wordsPP )
    {
        genInlineBody(to.calleeP, to.wordsPP, nP->loc);
        return;
    }
    if( tail && (to.calleeP == gFnP) )
    {
        // Back to the body, past the entry's dac of the return word, which
        // still holds the caller's return address.
        if( !gBodyLabelP )
        {
            gBodyLabelP = newLabel();
            emitLabelAfter(gEntryP, gBodyLabelP);
        }
        emitOp("jmp", gBodyLabelP);
        gTailMade = 1;
        return;
    }
    if( tail )
    {
        emitOp("lac", returnWord());
        emitTail(to.calleeP->labelP);
        gTailMade = 1;
        return;
    }
    if( to.calleeP )
    {
        // A call into an overlay from outside it goes through the overlay
        // manager, which reads the overlay in when it is not in its
        // window.
        // The arguments are already in the callee's frame, a root word.
        if( (ovlTextP = ovlCallText(gFnP, to.calleeP)) )
        {
            emitOp("%%ovcall", ovlTextP);
        }
        else
        {
            emitOp("jsp", to.calleeP->labelP);
        }
        if( saveP )
        {
            genRestore(nP, saveP, blockP);
        }
        return;
    }
    emitOp("jsp", textOf("i %s", pointerP));
    if( pointerTemp )
    {
        tempFree();
    }
}

static int sameValue(const Node *aP, const Node *bP, int *readsP);

// Returns nonzero when aP and bP are one lvalue, whose address is computed
// twice to the same word.
// Sets *readsP when computing it reads a variable, and leaves it alone
// otherwise.
// Notes:
// - The word itself may be volatile, since the caller's one instruction
//   makes the read and the write the C has.
//   A volatile that the address is computed from is refused, since it would
//   be read once in place of twice.
static int
sameLvalue(const Node *aP, const Node *bP, int *readsP)
{
    if( !aP || !bP || (aP->kind != bP->kind) || !aP->typeP || !bP->typeP || !typeCompatible(typeUnqualified(aP->typeP), typeUnqualified(bP->typeP)) )
    {
        return 0;
    }
    switch( (int)aP->kind )
    {
    case N_IDENT:
        return ( aP->symP && (aP->symP == bP->symP) );
    case N_MEMBER:
        return ( (aP->memberP == bP->memberP) && sameLvalue(aP->aP, bP->aP, readsP) );
    case N_DEREF:
        return sameValue(aP->aP, bP->aP, readsP);
    default:
        return 0;
    }
}

// Returns nonzero when aP and bP are one value, made of variables not
// volatile, constants, addresses, conversions and one-instruction or
// multiply operators.
// Sets *readsP when it reads a variable.
static int
sameValue(const Node *aP, const Node *bP, int *readsP)
{
    if( !aP || !bP || (aP->kind != bP->kind) || (aP->op != bP->op) || !aP->typeP || !bP->typeP || !typeCompatible(typeUnqualified(aP->typeP), typeUnqualified(bP->typeP)) )
    {
        return 0;
    }
    switch( (int)aP->kind )
    {
    case N_CONST:
        return ( (aP->bits == bP->bits) && !aP->nameP && !bP->nameP );
    case N_IDENT:
    case N_MEMBER:
    case N_DEREF:
        *readsP = 1;
        return ( !genHasVolatile(aP) && !genHasVolatile(bP) && sameLvalue(aP, bP, readsP) );
    case N_CONV:
    case N_CAST:
        if( aP->op == CV_DECAY )
        {
            return sameLvalue(aP->aP, bP->aP, readsP);
        }
        return sameValue(aP->aP, bP->aP, readsP);
    case N_ADDR:
        return sameLvalue(aP->aP, bP->aP, readsP);
    case N_ADD:
    case N_SUB:
    case N_MUL:
    case N_BAND:
    case N_BOR:
    case N_BXOR:
    case N_SHL:
    case N_SHR:
        return ( sameValue(aP->aP, bP->aP, readsP) && sameValue(aP->bP, bP->bP, readsP) );
    default:
        return 0;
    }
}

// Returns nonzero when idx adds 1 to a variable of the type, a plain int or
// a pointer of scale 1.
static int
stepsByIdx(Type *typeP)
{
ValClass cls;

    cls = valClass(typeP);
    return ( (cls == VC_INT) || ((cls == VC_PTR) && (ptrScale(typeP) == 1)) || ((cls == VC_UNS) && gGenPlusOneUns) );
}

// Generates x = x + 1, x = 1 + x or x += 1 as the idx that ++x is, the
// lvalue x already in *lvP and the new value left in AC.
// Returns zero, with nothing generated, when nP is none of them or idx does
// not serve.
static int
plusOne(Node *nP, LVal *lvP)
{
Type *typeP;
Node *sumP;
Node *oneP;
const char *operandP;
TaBits bits;
int reads;

    typeP = typeUnqualified(nP->aP->typeP);
    if( !gGenPlusOne || (gGenOpt == OPT_O0) || !stepsByIdx(typeP) )
    {
        return 0;
    }
    reads = 0;
    if( nP->kind == N_OPASSIGN )
    {
        // The sum is made in rhs's type, a pointer's in its own.
        if( ((NodeKind)nP->op != N_ADD) || ((valClass(typeP) != VC_PTR) && (valClass(nP->bP->typeP) != valClass(typeP))) )
        {
            return 0;
        }
        oneP = nP->bP;
    }
    else
    {
        // A sum made unsigned or in two words wraps otherwise, and one made
        // through a cast to another pointer steps by that one's size.
        sumP = strip(nP->bP);
        if( (sumP->kind != N_ADD) || (valClass(sumP->typeP) != valClass(typeP)) || !stepsByIdx(sumP->typeP) )
        {
            return 0;
        }
        if( sameLvalue(nP->aP, strip(sumP->aP), &reads) )
        {
            oneP = sumP->bP;
        }
        else if( sameLvalue(nP->aP, strip(sumP->bP), &reads) )
        {
            oneP = sumP->aP;
        }
        else
        {
            return 0;
        }
    }
    if( !constBits(oneP, &bits) || (bits != 1) )
    {
        return 0;
    }
    operandP = lvOperand(lvP);
    if( !operandP )
    {
        return 0;
    }
    emitOp("idx", operandP);
    return 1;
}

// Returns nonzero when a value of class from converts to class to with its
// 18 bits kept, as sameBits's do and a __word's to and from an int or an
// unsigned.
static int
keepsWord(ValClass from, ValClass to)
{
    if( (from == VC_WORD) || (to == VC_WORD) )
    {
        return ( ((from == VC_WORD) || (from == VC_INT) || (from == VC_UNS) || (from == VC_UCHAR)) &&
                 ((to == VC_WORD) || (to == VC_INT) || (to == VC_UNS)) );
    }
    return ( sameBits(from, to) || (gGenPartMaskInt && (from == VC_INT) && (to == VC_UNS)) );
}

// Returns the bits that may be 1 in a one-word expression's value, all 18
// when nothing is known.
static TaBits
mayBits(Node *nP)
{
ValClass from;
ValClass to;
TaBits bits;
long long count;

    to = valClass(nP->typeP);
    if( (to != VC_INT) && (to != VC_UNS) && (to != VC_WORD) && (to != VC_UCHAR) )
    {
        return 0777777;
    }
    switch( (int)nP->kind )
    {
    case N_CONST:
        return ( nP->nameP?0777777:(nP->bits & 0777777) );
    case N_BAND:
        return ( mayBits(nP->aP) & mayBits(nP->bP) );
    case N_BOR:
    case N_BXOR:
        return ( mayBits(nP->aP) | mayBits(nP->bP) );
    case N_SHL:
    case N_SHR:
        // An int's shifts are of its sign and 17 bits.
        if( (to == VC_INT) || (to == VC_UCHAR) || !constValue(nP->bP, &count) || (count < 0) || (count > 17) )
        {
            return 0777777;
        }
        bits = mayBits(nP->aP);
        return ( (nP->kind == N_SHL)?((bits << count) & 0777777):(bits >> count) );
    case N_CONV:
    case N_CAST:
        if( (nP->op != CV_INT) && (nP->op != CV_NONE) )
        {
            return 0777777;
        }
        from = valClass(nP->aP->typeP);
        bits = mayBits(nP->aP);
        if( keepsWord(from, to) || ((from == VC_INT) && (to == VC_UNS) && !(bits & 0400000)) )
        {
            return bits;
        }
        return 0777777;
    default:
        return ( (to == VC_UCHAR)?0777:0777777 );
    }
}

// Returns the expression with the conversions that keep a word's bits
// removed.
static Node *
stripWord(Node *nP)
{
    while( ((nP->kind == N_CONV) || (nP->kind == N_CAST)) && ((nP->op == CV_INT) || (nP->op == CV_NONE)) && keepsWord(valClass(nP->aP->typeP), valClass(nP->typeP)) )
    {
        nP = nP->aP;
    }
    return nP;
}

// Returns nonzero when nP is lhsP's word and'd or or'd, as kind says, with a
// constant, in either order, and puts the constant in *bitsP.
// Sets *readsP as sameLvalue does.
static int
maskOf(Node *lhsP, Node *nP, NodeKind kind, TaBits *bitsP, int *readsP)
{
    nP = stripWord(nP);
    // In a plain int a -0 is made +0 before the mask, which is another word.
    if( (nP->kind != kind) || ((valClass(nP->typeP) != VC_UNS) && (valClass(nP->typeP) != VC_WORD)) )
    {
        return 0;
    }
    return ( (constBits(nP->bP, bitsP) && sameLvalue(lhsP, stripWord(nP->aP), readsP)) ||
             (constBits(nP->aP, bitsP) && sameLvalue(lhsP, stripWord(nP->bP), readsP)) );
}

// Generates a value whose bits of the part, a dap's or a dip's, are about to
// be stored, and leaves out an outermost mask that passes them all, a shift
// left by 12 places' own included.
// The optimizer drops such a mask too, but not where the statement reads or
// writes a volatile, and only there is it left out here, so a masked value
// used twice stays one value elsewhere.
static void
genPartValue(Node *nP, TaBits part)
{
Node *innerP;
Node *maskedP;
TaBits bits;
long long count;

    if( !(gEmitFlags & INSN_KEEP) )
    {
        genExpr(nP, 1);
        return;
    }
    for( ;; )
    {
        innerP = stripWord(nP);
        // An int and'd with a mask that clears its sign converts to unsigned
        // with its bits kept.
        if( ((innerP->kind == N_CONV) || (innerP->kind == N_CAST)) && (innerP->op == CV_INT) && (valClass(innerP->typeP) == VC_UNS)
            && (valClass(innerP->aP->typeP) == VC_INT) && !(mayBits(innerP->aP) & 0400000) )
        {
            innerP = innerP->aP;
        }
        if( (innerP->kind == N_SHL) && (part == 0770000) && (valClass(innerP->typeP) != VC_INT) && constValue(innerP->bP, &count) && (count == 12) )
        {
            genExpr(innerP->aP, 1);
            shiftBy("ral", 12);
            return;
        }
        if( innerP->kind != N_BAND )
        {
            break;
        }
        if( constBits(innerP->bP, &bits) )
        {
            maskedP = innerP->aP;
        }
        else if( constBits(innerP->aP, &bits) )
        {
            maskedP = innerP->bP;
        }
        else
        {
            break;
        }
        // An int's -0 is made +0 before its mask, so that mask stays.
        if( ((bits & part) != part) || ((valClass(innerP->typeP) == VC_INT) && may(maskedP)) )
        {
            break;
        }
        nP = maskedP;
    }
    genExpr(nP, 1);
}

// Generates the store of part of a word that the C writes with masks, by dap
// or dip, the lvalue already in *lvP:
//   x = (x & 0770000) | y and x = (x & 07777) | y, y within the other bits
//   x = x & K, x = x | K, x &= K and x |= K, K 0770000 or 07777, x volatile
// Leaves the word in AC when want is set.
// Returns zero, with nothing generated, when nP is none of them.
// Notes:
// - The masking is an unsigned's or a __word's.
//   A negative int is converted by its value before the mask, which can
//   carry into the high bits.
// - A volatile word whose value is used keeps the merge, since dap leaves y
//   in AC and the word would be read again.
// - A clear or a set of a word that is not volatile is left to the
//   optimizer, which knows whether AC is needed after it (opt.c's partFillAt).
static int
maskStore(Node *nP, LVal *lvP, int want)
{
Node *orP;
Node *partP;
const char *operandP;
TaBits kept;
TaBits part;
ValClass cls;
NodeKind kind;
int fill;
int isVolatile;
int reads;

    cls = valClass(typeUnqualified(nP->aP->typeP));
    if( !gGenPartMask || (gGenOpt == OPT_O0) || ((cls != VC_UNS) && (cls != VC_WORD) && (cls != VC_INT)) )
    {
        return 0;
    }
    operandP = lvOperand(lvP);
    isVolatile = genHasVolatile(nP->aP);
    if( !operandP || (isVolatile && want) )
    {
        return 0;
    }
    partP = NULL;
    fill = 0;
    reads = 0;
    if( nP->kind == N_OPASSIGN )
    {
        kind = (NodeKind)nP->op;
        // An int's is left to the optimizer, since its -0 is made +0 first.
        if( (cls == VC_INT) || ((kind != N_BAND) && (kind != N_BOR)) || !constBits(nP->bP, &kept) )
        {
            return 0;
        }
        fill = ( kind == N_BOR );
    }
    else if( maskOf(nP->aP, nP->bP, N_BAND, &kept, &reads) )
    {
        fill = 0;
    }
    else if( maskOf(nP->aP, nP->bP, N_BOR, &kept, &reads) )
    {
        fill = 1;
    }
    else
    {
        orP = stripWord(nP->bP);
        if( (orP->kind != N_BOR) || ((valClass(orP->typeP) != VC_UNS) && (valClass(orP->typeP) != VC_WORD)) )
        {
            return 0;
        }
        if( maskOf(nP->aP, orP->aP, N_BAND, &kept, &reads) )
        {
            partP = orP->bP;
        }
        else if( maskOf(nP->aP, orP->bP, N_BAND, &kept, &reads) )
        {
            partP = orP->aP;
        }
        else
        {
            return 0;
        }
    }
    part = ( fill?kept:(~kept & 0777777) );
    if( !partStoreOp(part) )
    {
        return 0;
    }
    if( !partP )
    {
        if( !isVolatile )
        {
            return 0;
        }
        loadBits(fill?0777777:0);
        emitOp(partStoreOp(part), operandP);
        return 1;
    }
    // A y that changes a variable the address reads might change it between
    // the address and the merge's read.
    if( (mayBits(partP) & ~part) || (reads && hasSideEffect(partP)) )
    {
        return 0;
    }
    genPartValue(partP, part);
    emitOp(partStoreOp(part), lvOperand(lvP));
    if( want )
    {
        lvLoad(lvP);
    }
    return 1;
}

// Generates lhs = rhs, the value stored left in AC when want is set.
// Otherwise a field's store may lose it.
// The tree's rhs is already of the lhs's type.
static void
genAssign(Node *nP, int want)
{
LVal lv;
long long value;

    if( !checkType(nP->bP) || !genLvalue(nP->aP, &lv) )
    {
        return;
    }
    lv.keep = want;
    // A constant into a char at a known byte address goes in place, with
    // no value in AC first.
    if( (lv.kind == LV_BYTE) && constValue(nP->bP, &value) && constStoreByteK(&lv, value) )
    {
        lvFree(&lv);
        return;
    }
    if( plusOne(nP, &lv) || maskStore(nP, &lv, want) )
    {
        lvFree(&lv);
        return;
    }
    genExpr(nP->bP, 1);
    lvStore(&lv);
    lvFree(&lv);
}

// Generates lhs op= rhs, the result stored and left in AC when want is set.
// The tree's rhs is in the operation's type.
// The lhs is converted to it, and the result back.
static void
genOpAssign(Node *nP, int want)
{
LVal lv;
Node *lhsP;
Node *leftP;
Type *lhsTypeP;
Type *opTypeP;
Type *resultTypeP;
const char *operandP;
const char *tP;
NodeKind kind;
int mayLeft;

    lhsP = nP->aP;
    kind = (NodeKind)nP->op;
    lhsTypeP = typeUnqualified(lhsP->typeP);
    if( isFloat(nP->bP) )
    {
        // The operation is floating, and rhs is of its type.
        genFloatOpAssign(nP);
        return;
    }
    if( !checkType(nP->bP) || !genLvalue(lhsP, &lv) )
    {
        return;
    }
    lv.keep = want;
    if( plusOne(nP, &lv) || maskStore(nP, &lv, want) )
    {
        lvFree(&lv);
        return;
    }
    if( typeIsPointer(lhsTypeP) )
    {
        opTypeP = lhsTypeP;
    }
    else if( (kind == N_SHL) || (kind == N_SHR) )
    {
        opTypeP = typePromote(lhsTypeP);
    }
    else
    {
        opTypeP = nP->bP->typeP;
    }
    resultTypeP = opTypeP;
    mayLeft = may(lhsP);
    tP = NULL;
    if( isPairClass(valClass(lhsTypeP)) || isPairClass(valClass(opTypeP)) )
    {
        // Two words, the old value, converted to the operation's type,
        // from the variable itself or two temporaries, and the result
        // converted back and stored.
        if( (lv.kind == LV_DIRECT) && (valClass(lhsTypeP) == valClass(opTypeP)) )
        {
            leftP = pairNode(lv.nameP, opTypeP, mayLeft, nP->loc);
        }
        else
        {
            if( isPairClass(valClass(lhsTypeP)) )
            {
                lvLoadPair(&lv);
            }
            else
            {
                lvLoad(&lv);
            }
            convertAC(lhsTypeP, opTypeP, mayLeft);
            tP = tempPair();
            emitOp("dac", tP);
            emitOp("dio", offsetText(tP, 1));
            leftP = pairNode(tP, opTypeP, mayLeft, nP->loc);
        }
        genLongBinary(kind, opTypeP, leftP, nP->bP);
        convertAC(opTypeP, lhsTypeP, opMay(kind, mayLeft, nP->bP));
        if( isPairClass(valClass(lhsTypeP)) )
        {
            lvStorePair(&lv);
        }
        else
        {
            lvStore(&lv);
        }
        if( tP )
        {
            tempFree();
            tempFree();
        }
        lvFree(&lv);
        return;
    }
    operandP = lvOperand(&lv);
    if( operandP && sameBits(valClass(lhsTypeP), valClass(opTypeP)) )
    {
        leftP = operandNode(operandP, opTypeP, mayLeft, nP->loc);
    }
    else
    {
        lvLoad(&lv);
        convertAC(lhsTypeP, opTypeP, mayLeft);
        if( valClass(lhsTypeP) == VC_SCHAR )
        {
            mayLeft = 1;
        }
        else if( valClass(lhsTypeP) != VC_INT )
        {
            mayLeft = 0;
        }
        tP = tempGet();
        emitOp("dac", tP);
        leftP = operandNode(tP, opTypeP, mayLeft, nP->loc);
    }
    genBinary(kind, resultTypeP, leftP, nP->bP);
    convertAC(resultTypeP, lhsTypeP, opMay(kind, mayLeft, nP->bP));
    lvStore(&lv);
    if( tP )
    {
        tempFree();
    }
    lvFree(&lv);
}

// Steps the value in AC by one element of an lvalue of the type, up when
// up is set, else down, wrapped as its type wraps.
static void
stepAC(Type *typeP, int up)
{
UnsGroup *gP;
long scale;

    if( isBoolType(typeP) )
    {
        // A _Bool holds 0 or 1.
        // One more is 1, and one less is its negation, the result converted
        // back to _Bool (C99 6.5.2.4).
        if( up )
        {
            emitOp("law", "01");
        }
        else
        {
            emitOp("xor", "[01]");
        }
        return;
    }
    switch( valClass(typeP) )
    {
    case VC_PTR:
        scale = ptrScale(typeP);
        emitOp(up?"add":"sub", literal((TaBits)scale));
        markAddr();
        break;
    case VC_UNS:
        if( gGenUnsAsInt )
        {
            emitOp(up?"add":"sub", "[01]");
        }
        else
        {
            gP = unsBegin(up?UNS_INC:UNS_DEC);
            if( up )
            {
                unsignedInc();
            }
            else
            {
                unsignedDec();
            }
            unsEnd(gP, NULL, NULL);
        }
        break;
    case VC_UCHAR:
        emitOp(up?"add":"sub", "[01]");
        if( !up )
        {
            charWrap();
        }
        emitOp("and", "[0777]");
        break;
    case VC_SCHAR:
        emitOp("ral", "9s");
        emitOp("sar", "9s");
        emitOp(up?"add":"sub", "[01]");
        emitOp("and", "[0777]");
        break;
    default:
        // idx, which ++ on a variable takes, does not set the flag (F15D).
        // This add does, from 0377777.
        emitOp(up?"add":"sub", "[01]");
        clearAfterIntSum();
        break;
    }
}

// Generates ++ and --, before or after.
// want says whether the value is used.
static void
genIncDec(Node *nP, int want)
{
LVal lv;
Type *typeP;
const char *operandP;
const char *tP;
int up;
int post;

    if( !genLvalue(nP->aP, &lv) )
    {
        return;
    }
    typeP = typeUnqualified(nP->aP->typeP);
    up = ( (nP->kind == N_PREINC) || (nP->kind == N_POSTINC) );
    post = ( (nP->kind == N_POSTINC) || (nP->kind == N_POSTDEC) );
    operandP = lvOperand(&lv);
    if( up && operandP && ((valClass(typeP) == VC_INT) || ((valClass(typeP) == VC_PTR) && (ptrScale(typeP) == 1))) )
    {
        // idx leaves the new value in AC, and idx of -1 gives +0.
        emitOp("idx", operandP);
        if( post && want )
        {
            // From 0377777, idx gives -0377777 without the flag, and this
            // subtract overflows.
            emitOp("sub", "[01]");
            if( valClass(typeP) == VC_INT )
            {
                clearAfterIntSum();
            }
            else
            {
                markAddr();
            }
        }
        lvFree(&lv);
        return;
    }
    tP = NULL;
    lv.keep = ( want && !post );
    lvLoad(&lv);
    if( post && want )
    {
        tP = tempGet();
        emitOp("dac", tP);
    }
    stepAC(typeP, up);
    lvStore(&lv);
    if( tP )
    {
        emitOp("lac", tP);
        tempFree();
    }
    lvFree(&lv);
}

// Generates the value of a conversion.
static void
genConv(Node *nP, int want)
{
    switch( nP->op )
    {
    case CV_VOID:
        genExpr(nP->aP, 0);
        break;
    case CV_NONE:
    case CV_PTR:
        if( checkType(nP) && checkType(nP->aP) )
        {
            genExpr(nP->aP, want);
        }
        break;
    case CV_PTR2INT:
        if( checkType(nP) && checkType(nP->aP) )
        {
            genExpr(nP->aP, want);
            if( want && isPair(nP) )
            {
                convertPair(VC_PTR, valClass(nP->typeP));
            }
        }
        break;
    case CV_INT:
        if( checkType(nP) && checkType(nP->aP) )
        {
            genExpr(nP->aP, want);
            if( want )
            {
                convertAC(nP->aP->typeP, nP->typeP, may(nP->aP));
            }
        }
        break;
    case CV_INT2PTR:
        if( checkType(nP) && checkType(nP->aP) )
        {
            genExpr(nP->aP, want);
            if( want && isPair(nP->aP) )
            {
                convertPair(valClass(nP->aP->typeP), VC_PTR);
            }
            else if( want )
            {
                normalize(nP->aP);
            }
        }
        break;
    case CV_WORD2BYTE:
        genExpr(nP->aP, want);
        if( want )
        {
            emitOp("sal", "1s");
        }
        break;
    case CV_BYTE2WORD:
        genExpr(nP->aP, want);
        if( want )
        {
            emitOp("sar", "1s");
        }
        break;
    case CV_DECAY:
        // An array that is not at a constant address is a member, or one a
        // pointer points to, *pa, whose value is that pointer's.
        if( !want && (nP->aP->kind == N_DEREF) )
        {
            genExpr(nP->aP->aP, 0);
        }
        else
        {
            genAddrOf(nP->aP, typeIsByteAddressed(nP->typeP));
        }
        break;
    case CV_F2I:
        if( checkType(nP) )
        {
            genFloat(nP->aP, want);
            if( want )
            {
                floatToAC(nP->typeP);
            }
        }
        break;
    case CV_FUNC2PTR:
        // A function named is an address constant, which genExpr has
        // loaded.
        // *p as a value is p's.
        if( nP->aP->kind == N_DEREF )
        {
            genExpr(nP->aP->aP, want);
        }
        else if( want )
        {
            unsupported(nP->loc, "this function address is");
        }
        break;
    default:
        unsupported(nP->loc, "this conversion is");
        break;
    }
}

// Generates -x and ~x.
static void
genNegate(Node *nP, int want)
{
const char *operandP;

    if( !checkType(nP) )
    {
        return;
    }
    if( !want )
    {
        genExpr(nP->aP, 0);
        return;
    }
    // ~ is cma, keeping the -0 cma makes of +0.
    // On unsigned it is cma of all 18 bits, 0777777 a value.
    if( nP->kind == N_COMPL )
    {
        genExpr(nP->aP, 1);
        emitOp("cma", NULL);
        return;
    }
    // On unsigned, -x is 2^18 - x (unsignedNeg).
    // On int, unary minus is arithmetic, so it clears the -0 cma makes of
    // +0.
    if( isUns(nP->typeP) )
    {
        genExpr(nP->aP, 1);
        unsignedNeg();
        return;
    }
    if( (operandP = operandOf(nP->aP)) && (operandP[0] != '[') )
    {
        emitOp("cla", NULL);
        emitOp("sub", operandP);
    }
    else
    {
        genExpr(nP->aP, 1);
        emitOp("cma", NULL);
        emitOp("add", "[0]");
    }
}

// Generates && and || as a value, 1 or 0 through the jumps of genCond.
static void
genLogicalValue(Node *nP, int want)
{
const char *falseP;
const char *endP;

    falseP = newLabel();
    if( !want )
    {
        genCond(nP, falseP, 0);
        emitLabel(falseP);
        return;
    }
    endP = newLabel();
    genCond(nP, falseP, 0);
    emitOp("law", "1");
    emitOp("jmp", endP);
    emitLabel(falseP);
    emitOp("cla", NULL);
    emitLabel(endP);
}

// Generates c ? a : b.
static void
genCondValue(Node *nP, int want)
{
const char *elseP;
const char *endP;
long long value;

    if( !typeIsVoid(nP->typeP) && !checkType(nP) )
    {
        return;
    }
    // For a constant condition, such as va_arg's test of its type's size,
    // only the operand it chooses is generated.
    if( constValue(strip(nP->aP), &value) )
    {
        genExpr((value != 0)?nP->bP:nP->cP, want);
        return;
    }
    elseP = newLabel();
    endP = newLabel();
    genCond(nP->aP, elseP, 0);
    genExpr(nP->bP, want);
    emitOp("jmp", endP);
    emitLabel(elseP);
    genExpr(nP->cP, want);
    emitLabel(endP);
}

// Generates &lvalue, an address constant, or the pointer an lvalue *p was
// reached through.
static void
genAddress(Node *nP, int want)
{
    if( nP->aP->kind == N_DEREF )
    {
        genExpr(nP->aP->aP, want);
    }
    else if( nP->aP->typeP->kind == TY_FUNCTION )
    {
        // A function named is an address constant, which genExpr has
        // loaded when it is wanted.
        if( want )
        {
            unsupported(nP->loc, "this function address is");
        }
    }
    else
    {
        genAddrOf(nP->aP, typeIsByteAddressed(nP->typeP));
    }
}

// Loads a Type 30 coordinate into AC, or with io set into IO, its low 10
// bits, ones' complement, in bits 0-9 of the word, where dpy reads them.
// A rotation keeps a negative's pattern, -0 included, drawn as 0.
static void
genDpyCoord(Node *nP, int io)
{
TaBits bits;

    if( constBits(nP, &bits) )
    {
        emitOp(io?"lio":"lac", literal((bits & 01777) << 8));
        return;
    }
    genExpr(nP, 1);
    emitOp("ral", "8s");
    if( io )
    {
        emitOp("lia", NULL);
    }
}

// Generates __dpy(x, y) and __dpyi(x, y), x into AC, y into IO, then dpy
// with the wait or without it.
// __dpy's value, when wanted, is the light pen's hit, cks bit 0, read after
// the wait.
static void
genDpy(Node *nP, int want)
{
const char *tP;
TaBits bits;
char field[16];

    if( constBits(nP->bP, &bits) || constBits(nP->aP, &bits) )
    {
        // With either a constant no temporary is needed, since the
        // constant is loaded last, into its register.
        if( constBits(nP->bP, &bits) )
        {
            genDpyCoord(nP->aP, 0);
            genDpyCoord(nP->bP, 1);
        }
        else
        {
            genDpyCoord(nP->bP, 1);
            genDpyCoord(nP->aP, 0);
        }
    }
    else
    {
        tP = tempGet();
        genDpyCoord(nP->bP, 0);
        emitOp("dac", tP);
        genDpyCoord(nP->aP, 0);
        emitOp("lio", tP);
        tempFree();
    }
    // The level goes in the instruction's intensity field, bits 0700, whose
    // top bit is inverted, so level L is field L ^ 4.
    snprintf(field, sizeof(field), "0%o", ((nP->op ^ 4) << 6));
    emitOp((nP->kind == N_DPY)?"dpy":"dpy-i", ((nP->op ^ 4) != 0)?treeStrdup(field):NULL);
    if( want && (nP->kind == N_DPY) )
    {
        emitOp("cli", NULL);
        emitOp("cks", NULL);
        emitOp("lai", NULL);
        emitOp("ral", "1s");
        emitOp("and", "[01]");
    }
}

// Generates a two-word expression's value into AC, its high word, and IO,
// its low word, for the kinds whose code differs from one word's.
// A call, a conversion, ?: and the comma operator take genExpr's paths,
// which leave it there also.
static void
genLong(Node *nP, int want)
{
Pair pair;
LVal lv;

    switch( (int)nP->kind )
    {
    case N_CONST:
        if( want )
        {
            loadPairBits(nP->bits);
        }
        break;
    case GN_OPERAND:
    case N_IDENT:
        if( want && pairOf(nP, &pair) )
        {
            emitOp("lac", pair.hiP);
            emitOp("lio", pair.loP);
        }
        break;
    case N_DEREF:
    case N_MEMBER:
        // Read even when the value is not wanted, since it may be volatile.
        if( pairOf(nP, &pair) )
        {
            emitOp("lac", pair.hiP);
            emitOp("lio", pair.loP);
        }
        else if( genLvalue(nP, &lv) )
        {
            lvLoadPair(&lv);
            lvFree(&lv);
        }
        break;
    case N_NEG:
    case N_COMPL:
        genLongNegate(nP, want);
        break;
    case N_ADD:
    case N_SUB:
    case N_MUL:
    case N_DIV:
    case N_MOD:
    case N_BAND:
    case N_BOR:
    case N_BXOR:
    case N_SHL:
    case N_SHR:
        if( !checkOperands(nP) )
        {
            break;
        }
        if( want || (nP->kind == N_DIV) || (nP->kind == N_MOD) )
        {
            // A discarded division still runs, for its fault on zero.
            genLongBinary(nP->kind, nP->typeP, nP->aP, nP->bP);
        }
        else
        {
            genExpr(nP->aP, 0);
            genExpr(nP->bP, 0);
        }
        break;
    case N_ROTL:
    case N_ROTR:
        genRotate(nP, want);
        break;
    case N_ASSIGN:
        genLongAssign(nP);
        break;
    case N_PREINC:
    case N_PREDEC:
    case N_POSTINC:
    case N_POSTDEC:
        genLongIncDec(nP, want);
        break;
    default:
        // A call, a conversion, ?:, a comma or a compound assignment takes
        // genExpr's path, which leaves a long in AC and IO.
        genExpr(nP, want);
        break;
    }
}

// Returns nonzero for the kinds genLong generates.
static int
isLongKind(int kind)
{
    switch( kind )
    {
    case N_CONST:
    case GN_OPERAND:
    case N_IDENT:
    case N_DEREF:
    case N_MEMBER:
    case N_NEG:
    case N_COMPL:
    case N_ADD:
    case N_SUB:
    case N_MUL:
    case N_DIV:
    case N_MOD:
    case N_BAND:
    case N_BOR:
    case N_BXOR:
    case N_SHL:
    case N_SHR:
    case N_ROTL:
    case N_ROTR:
    case N_ASSIGN:
    case N_PREINC:
    case N_PREDEC:
    case N_POSTINC:
    case N_POSTDEC:
        return 1;
    default:
        return 0;
    }
}

static void genExprCode(Node *nP, int want);
static void runNames(GenRun *rP, const Node *nP);

// Returns nonzero when the program keeps, in a word __sbd<n> for each channel
// with a handler, whether it has disabled the channel.
// With a home bank sbs_on enables the channels again, and leaves those out.
static int
channelsKept(void)
{
    return ( gProgram.sbsDisables && (gHomeBank > 0) );
}

// Writes one of <pdp1/sbs.h>'s operations.
// Under gProgram.breakOff a handler's sbs_off sets sbs.am1's __sboff, which
// holds breaks off, and sbs_on and sbs_clear are calls that allow for it.
// Notes:
// - Under sbs16 a handler runs with breaks held off, so its sbs_on writes no
//   esm, which would let a higher channel in.
// - A store that tells sbs_on of a channel comes before the asc or dsc, which
//   the passes take to read every word, so none of them drops it.
static void
genSbs(const Node *nP)
{
// In the order of tree.h's SBS_ON.
static const char *const opsPP[] = { "esm", "lsm", "cbs", "isb", "asc", "dsc" };
char field[16];
int kind;
int channel;

    kind = SBS_KIND(nP->op);
    // With a home bank the break's words in bank 0 are written at each
    // sbs_on, since the program may have loaded another there.
    // A handler under sbs16 was run by those words, so its sbs_on needs none.
    if( (gHomeBank > 0) && (kind == SBS_ON) && !(gFnP->atBreak && gProgram.sbs16) )
    {
        emitOp("jsp", "__sbbrg");
    }
    if( gFnP->atBreak )
    {
        if( kind == SBS_OFF )
        {
            emitOp("jsp", "__sbbof");
            return;
        }
        if( (kind == SBS_ON) && gProgram.breakOff )
        {
            emitOp("jsp", "__sbbon");
        }
        if( (kind == SBS_ON) && gProgram.sbs16 )
        {
            return;
        }
    }
    else if( gProgram.breakOff && ((kind == SBS_ON) || (kind == SBS_CLEAR)) )
    {
        emitOp("jsp", (kind == SBS_ON)?"__sbon":"__sbclr");
        return;
    }
    channel = SBS_CHANNEL(nP->op);
    if( channelsKept() && ((kind == SBS_ENABLE) || (kind == SBS_DISABLE)) )
    {
        snprintf(field, sizeof(field), "__sbd%d", channel);
        if( kind == SBS_DISABLE )
        {
            emitOp("law", "1");
        }
        emitOp((kind == SBS_DISABLE)?"dac":"dzm", treeStrdup(field));
    }
    // The channel goes in the instruction's bits 01700.
    snprintf(field, sizeof(field), "0%o", (unsigned)(channel << 6));
    emitOp(opsPP[kind], (channel > 0)?treeStrdup(field):NULL);
}

// Generates an expression, leaving its value in AC when want is set.
// A long's value is left in AC and IO, a floating value in FA, and a
// struct's address in AC.
static void
genExpr(Node *nP, int want)
{
GenRun *rP;
Insn *beforeP;
ValClass cls;

    beforeP = emitLast();
    genKeeping(nP, want, genExprCode);
    // A one-word value left in AC is a run the common subexpressions may
    // reuse.
    // In an inlined body its nodes are its callee's, the same for every
    // body of it, so the run keeps its variables' words, each body's
    // separate ones.
    cls = valClass(nP->typeP);
    if( want && beforeP && (emitLast() != beforeP) && (cls != VC_NONE) && !isPairClass(cls) )
    {
        rP = treeAlloc(sizeof(GenRun));
        rP->nodeP = nP;
        rP->beforeP = beforeP;
        rP->lastP = emitLast();
        if( gInlP )
        {
            runNames(rP, nP);
        }
        rP->nextP = gRunsP;
        gRunsP = rP;
    }
}

// Adds to rP the words of the variables nP names, as they are currently
// named, in GenRun's namesPP.
static void
runNames(GenRun *rP, const Node *nP)
{
const Symbol **symsPP;
const char **namesPP;
int i;

    if( !nP )
    {
        return;
    }
    if( (nP->kind == N_IDENT) && nP->symP && (nP->symP->kind == SYM_VAR) )
    {
        for( i = 0; i < rP->names; i++ )
        {
            if( rP->symsPP[i] == nP->symP )
            {
                return;
            }
        }
        symsPP = treeAlloc((size_t)(rP->names + 1) * sizeof(Symbol *));
        namesPP = treeAlloc((size_t)(rP->names + 1) * sizeof(char *));
        for( i = 0; i < rP->names; i++ )
        {
            symsPP[i] = rP->symsPP[i];
            namesPP[i] = rP->namesPP[i];
        }
        symsPP[rP->names] = nP->symP;
        namesPP[rP->names] = nP->symP->asmNameP;
        rP->symsPP = symsPP;
        rP->namesPP = namesPP;
        rP->names++;
        return;
    }
    runNames(rP, nP->aP);
    runNames(rP, nP->bP);
}

// Generates an expression for genExpr, under genKeeping.
static void
genExprCode(Node *nP, int want)
{
TaBits bits;
LVal lv;
char text[256];

    if( (nP->kind != GN_OPERAND) && nP->typeP && typeIsStructOrUnion(nP->typeP) )
    {
        genStructExpr(nP, want);
        return;
    }
    if( isFloat(nP) )
    {
        genFloat(nP, want);
        return;
    }
    if( isPair(nP) && isLongKind((int)nP->kind) )
    {
        if( (nP->kind == N_IDENT) && (nP->symP->kind != SYM_VAR) )
        {
            unsupported(nP->loc, "this use of a function is");
            return;
        }
        genLong(nP, want);
        return;
    }
    if( want && (nP->kind != N_CONST) && addrConst(nP, text, sizeof(text)) )
    {
        loadAddress(nP, text);
        return;
    }
    // An int switch, since GN_OPERAND is gen.c's kind, beyond NodeKind's.
    switch( (int)nP->kind )
    {
    case GN_OPERAND:
        if( want )
        {
            emitOp("lac", nP->nameP);
        }
        break;
    case N_CONST:
        if( want && constBits(nP, &bits) )
        {
            loadBits(bits);
        }
        else if( want )
        {
            checkType(nP);
        }
        break;
    case N_IDENT:
        if( nP->symP->kind != SYM_VAR )
        {
            // A function is reached only through CV_FUNC2PTR or &.
            unsupported(nP->loc, "this use of a function is");
        }
        else if( checkType(nP) && want )
        {
            emitOp("lac", nameOf(nP->symP));
        }
        break;
    case N_CONV:
    case N_CAST:
        genConv(nP, want);
        break;
    case N_NEG:
    case N_COMPL:
        genNegate(nP, want);
        break;
    case N_NOT:
        if( !want )
        {
            genExpr(nP->aP, 0);
        }
        else if( checkType(strip(nP->aP)) )
        {
            if( isFloat(nP->aP) )
            {
                genFloatTruth(nP->aP);
            }
            else if( isPair(nP->aP) )
            {
                genLongTruth(nP->aP);
            }
            else
            {
                genExpr(nP->aP, 1);
                normalize(nP->aP);
            }
            emitSkip("sza", NULL);
            emitOp("law", "1");
            emitOp("xor", "[01]");
        }
        break;
    case N_ADD:
    case N_SUB:
    case N_MUL:
    case N_DIV:
    case N_MOD:
    case N_BAND:
    case N_BOR:
    case N_BXOR:
    case N_SHL:
    case N_SHR:
        if( !checkType(nP) || !checkOperands(nP) )
        {
            break;
        }
        if( want || (nP->kind == N_DIV) || (nP->kind == N_MOD) )
        {
            // A discarded division still runs, for its fault on zero.
            genBinary(nP->kind, nP->typeP, nP->aP, nP->bP);
        }
        else
        {
            genExpr(nP->aP, 0);
            genExpr(nP->bP, 0);
        }
        break;
    case N_LT:
    case N_GT:
    case N_LE:
    case N_GE:
    case N_EQ:
    case N_NE:
        if( !checkOperands(nP) )
        {
            break;
        }
        if( !want )
        {
            genExpr(nP->aP, 0);
            genExpr(nP->bP, 0);
        }
        else if( (nP->kind == N_EQ) || (nP->kind == N_NE) )
        {
            genEqValue(nP);
        }
        else
        {
            genRelValue(nP);
        }
        break;
    case N_LAND:
    case N_LOR:
        genLogicalValue(nP, want);
        break;
    case N_ASSIGN:
        genAssign(nP, want);
        break;
    case N_OPASSIGN:
        genOpAssign(nP, want);
        break;
    case N_PREINC:
    case N_PREDEC:
    case N_POSTINC:
    case N_POSTDEC:
        genIncDec(nP, want);
        break;
    case N_COMMA:
        genExpr(nP->aP, 0);
        genExpr(nP->bP, want);
        break;
    case N_COND:
        genCondValue(nP, want);
        break;
    case N_CALL:
        genCall(nP);
        break;
    case N_DPY:
    case N_DPYI:
        genDpy(nP, want);
        break;
    case N_SBS:
        genSbs(nP);
        break;
    case N_ROTL:
    case N_ROTR:
        genRotate(nP, want);
        break;
    case N_DEREF:
    case N_MEMBER:
        if( genLvalue(nP, &lv) )
        {
            // Read even when the value is not wanted, since it may be
            // volatile.
            lvLoad(&lv);
            lvFree(&lv);
        }
        break;
    case N_ADDR:
        genAddress(nP, want);
        break;
    case N_STRING:
        unsupported(nP->loc, "this use of a string is");
        break;
    case N_FIODEC:
    case N_TYPE340:
        // An address constant is loaded above when wanted, and has no
        // effect otherwise.
        break;
    case GN_INIT:
        genObjectInit(nP->symP, nP->aP);
        break;
    default:
        unsupported(nP->loc, "this expression is");
        break;
    }
}

// Jumps on == or !=, as jumpOnEqual says, by sza against 0, or sad or sas
// against any other operand, each side made +0 first if it may be -0.
static void
genEqJump(Node *nP, const char *labelP, int jumpOnEqual)
{
const char *operandP;
Node *xP;
Node *yP;
long long value;

    xP = nP->aP;
    yP = nP->bP;
    if( isFloat(xP) )
    {
        genFloatEq(xP, yP);
        emitSkip(jumpOnEqual?"sza i":"sza", NULL);
        emitOp("jmp", labelP);
        return;
    }
    if( isPair(xP) )
    {
        genLongEq(xP, yP);
        emitSkip(jumpOnEqual?"sza i":"sza", NULL);
        emitOp("jmp", labelP);
        return;
    }
    if( constValue(xP, &value) && (value == 0) )
    {
        xP = nP->bP;
        yP = nP->aP;
    }
    if( constValue(yP, &value) && (value == 0) )
    {
        genExpr(xP, 1);
        if( !gGenEqDropZero )
        {
            normalize(xP);
        }
        emitSkip(jumpOnEqual?"sza i":"sza", NULL);
    }
    else if( !may(yP) && (operandP = operandOf(yP)) )
    {
        genExpr(xP, 1);
        normalizeFor(xP, yP);
        emitSkip(jumpOnEqual?"sad":"sas", operandP);
    }
    else if( eqSwaps(xP) )
    {
        // The simple operand second, its word the skip's.
        // y is computed first either way, so x's word is read after it, as
        // in the temporary's form.
        genExpr(yP, 1);
        normalizeFor(yP, xP);
        emitSkip(jumpOnEqual?"sad":"sas", operandOf(xP));
    }
    else
    {
        operandP = tempGet();
        genExpr(yP, 1);
        normalize(yP);
        emitOp("dac", operandP);
        genExpr(xP, 1);
        normalize(xP);
        emitSkip(jumpOnEqual?"sad":"sas", operandP);
        tempFree();
    }
    emitOp("jmp", labelP);
}

static void genCondCode(Node *nP, const char *labelP, int when);

// The label and the truth genCondAt passes to genCondCode.
static const char *gCondLabelP = NULL;

// Calls genCondCode with gCondLabelP, for genKeeping, which passes only
// the node and one argument.
static void
genCondAt(Node *nP, int when)
{
    genCondCode(nP, gCondLabelP, when);
}

// Jumps to label when the condition's truth equals when, 1 for true and 0
// for false, and falls through otherwise.
// A condition reading a volatile object is generated INSN_KEEP, as genExpr's.
static void
genCond(Node *nP, const char *labelP, int when)
{
    gCondLabelP = labelP;
    genKeeping(nP, when, genCondAt);
}

// Generates a truth test of a char or _Bool whose word and half are known
// when compiling, the word and the half's mask with no rotate, so AC is
// nonzero just when the char is.
// Returns nonzero when written, or 0, writing nothing, for any other.
static int
genByteTruth(Node *nP)
{
const char *wordP;
int low;

    // A signed char is left to genExpr, since its 0777 is -0, false.
    if( (valClass(nP->typeP) == VC_SCHAR) || !constByteOf(nP, &wordP, &low) )
    {
        return 0;
    }
    emitOp("lac", wordP);
    emitOp("and", literal(low?0000777:0777000));
    return 1;
}

// Generates genCond's code, a jump to labelP when the condition's truth
// equals when.
static void
genCondCode(Node *nP, const char *labelP, int when)
{
const char *skipP;
Node *origP;
Node *xP;
Node *yP;
long long value;
int negTrue;
int aboveTrue;
int noZero;

    origP = nP;
    nP = strip(nP);
    if( constValue(nP, &value) )
    {
        if( (value != 0) == (when != 0) )
        {
            emitOp("jmp", labelP);
        }
        return;
    }
    switch( nP->kind )
    {
    case N_NOT:
        genCond(nP->aP, labelP, !when);
        break;
    case N_LAND:
    case N_LOR:
        // && jumps away on its first false operand, || on its first true.
        if( (nP->kind == N_LAND) != (when != 0) )
        {
            genCond(nP->aP, labelP, when);
            genCond(nP->bP, labelP, when);
        }
        else
        {
            skipP = newLabel();
            genCond(nP->aP, skipP, !when);
            genCond(nP->bP, labelP, when);
            emitLabel(skipP);
        }
        break;
    case N_EQ:
    case N_NE:
        if( checkOperands(nP) )
        {
            genEqJump(nP, labelP, ((nP->kind == N_EQ) == (when != 0)));
        }
        break;
    case N_LT:
    case N_GT:
    case N_LE:
    case N_GE:
        if( !checkOperands(nP) )
        {
            break;
        }
        compareShape(nP, &xP, &yP, &negTrue);
        if( isUns(xP->typeP) && constValue(xP, &value) && (value == 0) )
        {
            // For an unsigned, 0 < y is y != 0 and 0 >= y is y == 0, a zero
            // test with no compare.
            // Its 0777777 is a value, never made +0, and sza skips on +0
            // alone.
            genExpr(yP, 1);
            emitSkip((negTrue == (when != 0))?"sza":"sza i", NULL);
            emitOp("jmp", labelP);
            break;
        }
        if( combineCompare(nP, &xP, &yP, &aboveTrue) )
        {
            genCombinedDiff(xP, yP);
            gSkipCombined++;
            // sza sma passes over the jump when AC is 0 or below, with i
            // when it is above 0.
            // The control switch's fault is <='s alone, so a program's
            // printing still ends its loops.
            noZero = ( gGenSkipNoZero && (nP->kind == N_LE) );
            if( aboveTrue == (when != 0) )
            {
                emitSkip(noZero?"sma":"sza sma", NULL);
            }
            else
            {
                emitSkip(noZero?"sma i":"sza sma i", NULL);
            }
            emitOp("jmp", labelP);
            break;
        }
        genCompareSign(xP, yP);
        // spa passes over the jump when AC is not negative, sma when it is.
        emitSkip((negTrue == (when != 0))?"spa":"sma", NULL);
        emitOp("jmp", labelP);
        break;
    default:
        if( checkType(nP) )
        {
            if( isFloat(nP) )
            {
                genFloatTruth(nP);
            }
            else if( isPair(nP) )
            {
                genLongTruth(nP);
            }
            else if( !genByteTruth(nP) )
            {
                // The value as converted, not as stripped.
                // A conversion strip passes over writes no code but may
                // still change what is 0, an unsigned's 0777777 being -0
                // as an int, which its add [0] makes +0.
                genExpr(origP, 1);
                normalize(origP);
            }
            emitSkip(when?"sza":"sza i", NULL);
            emitOp("jmp", labelP);
        }
        break;
    }
}

// Zeroes words words of an automatic object from word first, by dzm for a
// few, __mclr for more.
static void
genZero(const char *nameP, int first, int words)
{
int i;

    if( words <= 4 )
    {
        for( i = 0; i < words; i++ )
        {
            emitOp("dzm", offsetText(nameP, (first + i)));
        }
        return;
    }
    emitOp("law", offsetText(nameP, first));
    emitOp("dac", "__mcd");
    loadBits(bitsOf(-(long long)words));
    emitOp("dac", "__mcn");
    emitOp("jsp", "__mclr");
    gProgram.needBlock = 1;
}

// Sets AC to a char item's value, 0 to 0777, a string's char or an
// expression.
static void
genCharItem(InitItem *iP)
{
    if( !iP->valueP )
    {
        loadBits(iP->bits);
    }
    else
    {
        genExpr(iP->valueP, 1);
    }
}

// Returns nonzero when the char item has a constant code, and puts it in
// *bitsP.
static int
charItemConst(InitItem *iP, TaBits *bitsP)
{
    if( !iP->valueP )
    {
        *bitsP = iP->bits;
        return 1;
    }
    if( constBits(iP->valueP, bitsP) )
    {
        *bitsP &= 0777;
        return 1;
    }
    return 0;
}

// Stores one word made of its two char items, either of which may be
// missing and is then 0.
// The first char is the high half.
static void
genCharWord(const char *wordP, InitItem *hiP, InitItem *loP)
{
TaBits hi;
TaBits lo;
const char *tP;
int hiConst;
int loConst;

    hi = 0;
    lo = 0;
    hiConst = ( !hiP || charItemConst(hiP, &hi) );
    loConst = ( !loP || charItemConst(loP, &lo) );
    if( hiConst && loConst )
    {
        loadBits((hi << 9) | lo);
    }
    else if( !hiP )
    {
        genCharItem(loP);
    }
    else
    {
        // A char is 0 to 0777, so a rotate of nine puts it in the high half
        // with zeros below.
        genCharItem(hiP);
        emitOp("ral", "9s");
        if( loP )
        {
            tP = tempGet();
            emitOp("dac", tP);
            genCharItem(loP);
            emitOp("ior", tP);
            tempFree();
        }
    }
    emitOp("dac", wordP);
}

// Stores one word made of the bit-fields' items from firstP on, count at
// most, that share its word.
// c1 puts the constant ones together, and each other is computed, rotated,
// masked and or'ed in.
// A field no item names is 0.
static void
genFieldWord(const char *wordP, InitItem *firstP, int count)
{
InitItem *iP;
TaBits konst;
TaBits bits;
const char *tP;
int word;
int computed;
int i;

    word = (firstP->offset / 2);
    konst = 0;
    computed = 0;
    tP = NULL;
    for( i = 0; (i < count) && firstP[i].fieldP && ((firstP[i].offset / 2) == word); i++ )
    {
        iP = &firstP[i];
        if( constBits(iP->valueP, &bits) )
        {
            konst |= ((bits << typeFieldShift(iP->fieldP)) & typeFieldMask(iP->fieldP));
            continue;
        }
        if( computed )
        {
            if( !tP )
            {
                tP = tempGet();
            }
            emitOp("dac", tP);
        }
        genExpr(iP->valueP, 1);
        shiftBy("ral", typeFieldShift(iP->fieldP));
        emitOp("and", literal(typeFieldMask(iP->fieldP)));
        if( computed )
        {
            emitOp("ior", tP);
        }
        computed = 1;
    }
    if( !computed )
    {
        loadBits(konst);
    }
    else if( konst != 0 )
    {
        emitOp("ior", literal(konst));
    }
    emitOp("dac", wordP);
    if( tP )
    {
        tempFree();
    }
}

// Initializes an automatic array, struct or union, nameP its first word,
// from its checked initializer, at every entry.
// A struct value's words are copied, a braced list's or string's items
// stored, and other words zeroed.
static void
genAggregateInit(const char *nameP, Type *typeP, Node *initP)
{
InitItems items;
InitItem *iP;
InitItem **hiPP;
InitItem **loPP;
char *coveredP;
int words;
int word;
int run;
int i;
int k;

    if( typeIsStructOrUnion(typeP) && (initP->kind != N_INITLIST) )
    {
        genCopyFrom(nameP, NULL, initP);
        return;
    }
    words = layoutWords(typeP);
    items.itemsP = NULL;
    items.count = 0;
    items.cap = 0;
    layoutInitItems(&items, typeP, initP, 0);
    hiPP = calloc((size_t)words, sizeof(InitItem *));
    loPP = calloc((size_t)words, sizeof(InitItem *));
    coveredP = calloc((size_t)words, 1);
    if( !hiPP || !loPP || !coveredP )
    {
        diagFatal("out of memory");
    }
    for( i = 0; i < items.count; i++ )
    {
        iP = &items.itemsP[i];
        word = (iP->offset / 2);
        if( iP->fieldP )
        {
            // The word is written whole from its fields' items.
            coveredP[word] = 1;
        }
        else if( typeSize(iP->typeP) == 1 )
        {
            if( (iP->offset % 2) == 0 )
            {
                hiPP[word] = iP;
            }
            else
            {
                loPP[word] = iP;
            }
            coveredP[word] = 1;
        }
        else
        {
            for( k = 0; (k < layoutWords(iP->typeP)) && ((word + k) < words); k++ )
            {
                coveredP[word + k] = 1;
            }
        }
    }
    for( i = 0; i < words; i = k )
    {
        for( k = i; (k < words) && (coveredP[k] == coveredP[i]); k++ )
        {
        }
        run = (k - i);
        if( !coveredP[i] )
        {
            genZero(nameP, i, run);
        }
    }
    for( i = 0; i < items.count; i++ )
    {
        iP = &items.itemsP[i];
        word = (iP->offset / 2);
        if( iP->fieldP )
        {
            // A word's fields are stored together, at its first field's
            // item.
            if( (i == 0) || !items.itemsP[i - 1].fieldP || ((items.itemsP[i - 1].offset / 2) != word) )
            {
                genFieldWord(offsetText(nameP, word), &items.itemsP[i], (items.count - i));
            }
        }
        else if( typeSize(iP->typeP) == 1 )
        {
            // A word's chars are stored together, at its first char.
            if( (hiPP[word] == iP) || (!hiPP[word] && (loPP[word] == iP)) )
            {
                genCharWord(offsetText(nameP, word), hiPP[word], loPP[word]);
            }
        }
        else if( typeIsStructOrUnion(iP->typeP) )
        {
            genCopyFrom(offsetText(nameP, word), NULL, iP->valueP);
        }
        else if( isFloatType(iP->typeP) && iP->valueP )
        {
            if( genFloatCopy(offsetText(nameP, word), iP->typeP, iP->valueP) )
            {
                continue;
            }
            if( !genFloatToStore(iP->valueP, iP->typeP) )
            {
                genExpr(iP->valueP, 1);
            }
            floatStoreAt(offsetText(nameP, word), iP->typeP);
        }
        else if( (valClass(iP->typeP) != VC_NONE) && iP->valueP )
        {
            genExpr(iP->valueP, 1);
            emitOp("dac", offsetText(nameP, word));
            if( isPairClass(valClass(iP->typeP)) )
            {
                emitOp("dio", offsetText(nameP, (word + 1)));
            }
        }
        else
        {
            reportType(iP->valueP?iP->valueP->loc:initP->loc, iP->typeP);
        }
    }
    free(hiPP);
    free(loPP);
    free(coveredP);
    free(items.itemsP);
}

// Generates a local declaration.
// A static local gets its data object, and an automatic one's initializer
// runs here, at every entry, as C requires.
static void
genDecl(Node *nP)
{
Symbol *symP;

    symP = nP->symP;
    if( (symP->kind != SYM_VAR) || (symP->storage == SC_EXTERN) )
    {
        return;
    }
    if( symP->storage == SC_STATIC )
    {
        // A second generation finds it already made.
        if( !symP->asmNameP )
        {
            // Its function decides where it lives when that is a
            // persistent overlay (banks.c).
            layoutStaticLocal(symP, nP->aP, gSrcP->fileIndex)->ownerP = gSrcP;
        }
        return;
    }
    genObjectInit(symP, nP->aP);
}

// Initializes an automatic object moved to the function's activation block
// from its checked initializer.
// With no initializer nothing is written, since the object has no word to
// name.
static void
genBlockInit(Symbol *symP, Type *typeP, Node *initP)
{
Node *assignP;
const char *imageP;
const char *tP;
int words;

    if( !initP )
    {
        return;
    }
    // A scalar, or a struct from an expression, is assigned through the
    // block.
    // A braced list or a string is written into a separate frame block, the
    // image, and the image copied into the block.
    if( (typeP->kind != TY_ARRAY) && (!typeIsStructOrUnion(typeP) || (initP->kind != N_INITLIST)) )
    {
        assignP = treeNew(N_ASSIGN, initP->loc);
        assignP->typeP = typeP;
        assignP->aP = progBlockRef(gFnP, symP, typeP, initP->loc);
        assignP->bP = initP;
        genExpr(assignP, 0);
        return;
    }
    words = layoutWords(typeP);
    imageP = blockOf(words, symP->nameP);
    genAggregateInit(imageP, typeP, initP);
    tP = tempGet();
    emitOp("lac", nameOf(gFnP->blockBaseP));
    if( symP->blockWord > 1 )
    {
        emitOp("add", literal(bitsOf(symP->blockWord - 1)));
    }
    emitOp("dac", tP);
    genCopy(NULL, tP, imageP, NULL, words);
    tempFree();
}

// Initializes an automatic object's words from its checked initializer, or
// with initP NULL only names its words.
// The object is a declared variable, or a compound literal where the
// literal is evaluated.
static void
genObjectInit(Symbol *symP, Node *initP)
{
Type *typeP;
const char *nameP;

    typeP = typeUnqualified(symP->typeP);
    if( !layoutSupported(typeP) )
    {
        if( symP->isComplit )
        {
            diagError(symP->loc, "compound literal of type '%s' is not supported", typeName(symP->typeP));
        }
        else
        {
            diagError(symP->loc, "type '%s' of '%s' is not supported", typeName(symP->typeP), symP->nameP);
        }
        return;
    }
    if( symP->blockWord > 0 )
    {
        genBlockInit(symP, typeP, initP);
        return;
    }
    nameP = nameOf(symP);
    if( !initP )
    {
        return;
    }
    if( (typeP->kind == TY_ARRAY) || typeIsStructOrUnion(typeP) )
    {
        genAggregateInit(nameP, typeP, initP);
        return;
    }
    if( isFloatType(typeP) && genFloatCopy(nameP, typeP, initP) )
    {
        return;
    }
    if( !(isFloatType(typeP) && genFloatToStore(initP, typeP)) )
    {
        genExpr(initP, 1);
    }
    if( isFloatType(typeP) )
    {
        floatStoreAt(nameP, typeP);
        return;
    }
    emitOp("dac", nameP);
    if( isPairClass(valClass(typeP)) )
    {
        emitOp("dio", offsetText(nameP, 1));
    }
}

// Generates a loop's body, with break and continue aimed at its labels.
static void
genLoopBody(Node *bodyP, const char *breakP, const char *continueP)
{
const char *oldBreakP;
const char *oldContinueP;

    oldBreakP = gBreakP;
    oldContinueP = gContinueP;
    gBreakP = breakP;
    gContinueP = continueP;
    genStmt(bodyP);
    gBreakP = oldBreakP;
    gContinueP = oldContinueP;
}

// Generates if, with or without else, each branch in tail position when
// the if is.
static void
genIf(Node *nP, int tail)
{
const char *elseP;
const char *endP;

    endP = newLabel();
    if( nP->cP )
    {
        elseP = newLabel();
        genCond(nP->aP, elseP, 0);
        gInTail = tail;
        genStmt(nP->bP);
        emitOp("jmp", endP);
        emitLabel(elseP);
        gInTail = tail;
        genStmt(nP->cP);
    }
    else
    {
        genCond(nP->aP, endP, 0);
        gInTail = tail;
        genStmt(nP->bP);
    }
    emitLabel(endP);
}

// Generates while, do and for.
// The test sits after the body, so a pass costs one jump.
// while and for enter at the test.
static void
genLoop(Node *nP)
{
const char *bodyP;
const char *stepP;
const char *testP;
const char *endP;
Node *condP;
Node *loopBodyP;
GenLoop *lP;

    bodyP = newLabel();
    stepP = newLabel();
    testP = newLabel();
    endP = newLabel();
    // Recorded for the loop passes, which match the graph's loops to it.
    lP = treeAlloc(sizeof(GenLoop));
    lP->nodeP = nP;
    lP->bodyP = bodyP;
    lP->stepP = stepP;
    lP->testP = testP;
    lP->endP = endP;
    lP->nextP = gLoopsP;
    gLoopsP = lP;
    condP = nP->aP;
    loopBodyP = nP->bP;
    if( nP->kind == N_FOR )
    {
        if( nP->aP && (nP->aP->kind == N_DECL) )
        {
            genStmt(nP->aP);
        }
        else if( nP->aP )
        {
            genExpr(nP->aP, 0);
        }
        condP = nP->bP;
        loopBodyP = nP->dP;
    }
    if( nP->kind != N_DO )
    {
        emitOp("jmp", testP);
    }
    emitLabel(bodyP);
    genLoopBody(loopBodyP, endP, stepP);
    emitLabel(stepP);
    if( (nP->kind == N_FOR) && nP->cP )
    {
        genExpr(nP->cP, 0);
    }
    emitLabel(testP);
    if( condP )
    {
        genCond(condP, bodyP, 1);
    }
    else
    {
        emitOp("jmp", bodyP);
    }
    emitLabel(endP);
}

// Returns the am1 label of a goto label of the current function, made on
// first mention, since a goto may come before its label.
static const char *
gotoLabel(const char *nameP)
{
GotoLabel *gP;

    for( gP = gGotoP; gP; gP = gP->nextP )
    {
        if( strcmp(gP->nameP, nameP) == 0 )
        {
            return gP->labelP;
        }
    }
    gP = treeAlloc(sizeof(GotoLabel));
    gP->nameP = nameP;
    gP->labelP = newLabel();
    gP->nextP = gGotoP;
    gGotoP = gP;
    return gP->labelP;
}

// Finds the case and default labels of a switch's body, each given an am1
// label.
// A switch inside it keeps its labels.
static void
collectCases(SwitchGen *sP, Node *nP)
{
CaseLabel *cP;

    for( ; nP; nP = nP->nextP )
    {
        if( nP->kind == N_SWITCH )
        {
            continue;
        }
        if( nP->kind == N_CASE )
        {
            if( sP->count >= sP->cap )
            {
                sP->cap = (sP->cap * 2) + 16;
                sP->casesP = realloc(sP->casesP, (sP->cap * sizeof(CaseLabel)));
                if( !sP->casesP )
                {
                    diagFatal("out of memory");
                }
            }
            cP = &sP->casesP[sP->count];
            cP->nodeP = nP;
            cP->labelP = newLabel();
            cP->value = taToValue(typeTaKind(nP->typeP), nP->bits);
            sP->count++;
        }
        else if( nP->kind == N_DEFAULT )
        {
            sP->defaultP = newLabel();
        }
        collectCases(sP, nP->aP);
        collectCases(sP, nP->bP);
        collectCases(sP, nP->cP);
        collectCases(sP, nP->dP);
    }
}

// Keeps a line of a jump table, written after the function's frame.
static void
tableLine(const char *fmtP, const char *aP)
{
TextLine *lP;

    lP = treeAlloc(sizeof(TextLine));
    lP->textP = textOf(fmtP, aP);
    if( gFnP->tablesTailP )
    {
        gFnP->tablesTailP->nextP = lP;
    }
    else
    {
        gFnP->tablesP = lP;
    }
    gFnP->tablesTailP = lP;
}

// Returns nonzero when a switch's cases are dense enough for a jump table,
// at least four cases, and a range of values no more than three times
// their count.
static int
useTable(long long count, long long range)
{
    return ( (count >= 4) && (range <= (3 * count)) );
}

// Returns nonzero when a switch has a case of 0.
static int
switchHasZero(const SwitchGen *sP)
{
int i;

    for( i = 0; i < sP->count; i++ )
    {
        if( sP->casesP[i].value == 0 )
        {
            return 1;
        }
    }
    return 0;
}

// Returns nonzero when a switch's value xP needs no add [0], and counts
// the add [0] left out.
// safe says whether its dispatch reads a -0 as it reads +0.
static int
switchSpares(Node *xP, const SwitchGen *sP, int safe)
{
    if( (gGenOpt == OPT_O0) || !gGenEqConst || !safe || (sP->count == 0) )
    {
        return 0;
    }
    if( !isPair(xP) && may(xP) && !gGenNoNormalize )
    {
        gEqConstDropped++;
    }
    return 1;
}

// Jumps on the value in AC through a table of jmp instructions, one for
// each value from min to max, a value with no case going to otherwise.
static void
genJumpTable(SwitchGen *sP, long long min, long long max, const char *otherwiseP)
{
Insn *jumpP;
const char *tableP;
const char *tP;
const char *targetP;
long long range;
long long v;
char text[64];
int i;

    // The bounds check's v - min overflows only when v is far below or
    // above the range.
    // Otherwise a negative difference is below it, and a difference of
    // range or more above it.
    range = (max - min) + 1;
    tableP = newLabel();
    if( min != 0 )
    {
        emitOp("sub", literal(bitsOf(min)));
        // szo clears the flag, and skips when the subtract did not overflow.
        emitSkip("szo", NULL);
        emitOp("jmp", otherwiseP);
    }
    emitSkip("spa", NULL);
    emitOp("jmp", otherwiseP);
    emitOp("sub", literal((TaBits)range));
    emitSkip("sma", NULL);
    emitOp("jmp", otherwiseP);
    // The difference less range, plus the table's address and range, is
    // the address of its entry.
    snprintf(text, sizeof(text), "[%s+0%llo]", tableP, range);
    emitOp("add", text);
    tP = tempGet();
    emitOp("dac", tP);
    emitOp("jmp i", tP);
    // The table is not in the list, so the flow graph learns its labels
    // from the jump.
    jumpP = emitLast();
    jumpP->targetsPP = treeAlloc((size_t)range * sizeof(const char *));
    jumpP->targetCount = 0;
    tempFree();
    tableLine("%s,", tableP);
    for( v = min; v <= max; v++ )
    {
        targetP = otherwiseP;
        for( i = 0; i < sP->count; i++ )
        {
            if( sP->casesP[i].value == v )
            {
                targetP = sP->casesP[i].labelP;
                break;
            }
        }
        tableLine("    jmp %s", targetP);
        jumpP->targetsPP[jumpP->targetCount++] = targetP;
    }
}

// Sends a long switch's value, made +0 if it may be -0, to its case
// through a chain comparing both words with each case's, then to
// otherwiseP.
static void
genLongChain(SwitchGen *sP, Node *valueP, const char *otherwiseP)
{
const char *tP;
const char *nextP;
TaBits bits;
int i;

    genExpr(valueP, 1);
    if( may(valueP) )
    {
        longUnary("__lnz");
    }
    tP = tempPair();
    emitOp("dac", tP);
    emitOp("dio", offsetText(tP, 1));
    for( i = 0; i < sP->count; i++ )
    {
        bits = sP->casesP[i].nodeP->bits;
        nextP = newLabel();
        // sas passes over the jmp when the high words match, sad over the
        // case's jmp when the low words differ.
        emitOp("lac", tP);
        emitSkip("sas", literal((bits >> 18) & 0777777));
        emitOp("jmp", nextP);
        emitOp("lac", offsetText(tP, 1));
        emitSkip("sad", literal(bits & 0777777));
        emitOp("jmp", sP->casesP[i].labelP);
        emitLabel(nextP);
    }
    emitOp("jmp", otherwiseP);
    tempFree();
    tempFree();
}

// Generates switch, the value, made +0 if it may be -0, going to its case
// through a chain of sad jumps or a jump table, as useTable chooses.
// A value with no case goes to default, or past the body when there is
// none.
static void
genSwitch(Node *nP, int tail)
{
SwitchGen sw;
const char *endP;
const char *otherwiseP;
const char *oldBreakP;
long long min;
long long max;
int i;

    sw.casesP = NULL;
    sw.count = 0;
    sw.cap = 0;
    sw.defaultP = NULL;
    sw.outerP = gSwitchP;
    collectCases(&sw, nP->bP);
    endP = newLabel();
    otherwiseP = sw.defaultP?sw.defaultP:endP;
    if( !checkType(nP->aP) )
    {
        free(sw.casesP);
        return;
    }
    min = 0;
    max = 0;
    for( i = 0; i < sw.count; i++ )
    {
        if( (i == 0) || (sw.casesP[i].value < min) )
        {
            min = sw.casesP[i].value;
        }
        if( (i == 0) || (sw.casesP[i].value > max) )
        {
            max = sw.casesP[i].value;
        }
    }
    // A long's goes through genLongChain, and a __word's, whose bits are
    // its value, through the chain alone.
    if( isPair(nP->aP) )
    {
        genLongChain(&sw, nP->aP, otherwiseP);
    }
    else if( (sw.count > 0) && (valClass(nP->aP->typeP) != VC_WORD) && !(isUns(nP->aP->typeP) && (max > 0377777)) && useTable(sw.count, ((max - min) + 1)) )
    {
        genExpr(nP->aP, 1);
        // The table's sub [min] makes a -0 what +0 makes it, except for a
        // min of 0.
        if( !switchSpares(nP->aP, &sw, (min != 0)) )
        {
            normalize(nP->aP);
        }
        genJumpTable(&sw, min, max, otherwiseP);
    }
    else
    {
        genExpr(nP->aP, 1);
        // A -0 matches no case but 0.
        if( !switchSpares(nP->aP, &sw, !switchHasZero(&sw)) )
        {
            normalize(nP->aP);
        }
        // sad skips when AC differs, so each jmp runs on its case's value.
        for( i = 0; i < sw.count; i++ )
        {
            emitSkip("sad", literal(sw.casesP[i].nodeP->bits));
            emitOp("jmp", sw.casesP[i].labelP);
        }
        emitOp("jmp", otherwiseP);
    }
    gSwitchP = &sw;
    oldBreakP = gBreakP;
    gBreakP = endP;
    // break leaves for the switch's end, so the body's last statement is in
    // tail position when the switch is.
    gInTail = tail;
    genStmt(nP->bP);
    gBreakP = oldBreakP;
    gSwitchP = sw.outerP;
    emitLabel(endP);
    free(sw.casesP);
}

// Returns the label of a case of the current switch.
static const char *
caseLabel(Node *nP)
{
int i;

    for( i = 0; gSwitchP && (i < gSwitchP->count); i++ )
    {
        if( gSwitchP->casesP[i].nodeP == nP )
        {
            return gSwitchP->casesP[i].labelP;
        }
    }
    return NULL;
}

// Generates return, the value in AC.
// A struct is copied to the caller's block, whose address F<n>p0 then goes
// back in AC.
static void
genReturn(Node *nP)
{
char *p0P;

    if( gInlP )
    {
        genInlineReturn(nP);
        return;
    }

    if( nP->aP && typeIsStructOrUnion(gFnP->defP->typeP->baseP) )
    {
        p0P = treeAlloc(24);
        snprintf(p0P, 24, "F%dp0", gFnP->number);
        genCopyFrom(NULL, p0P, nP->aP);
        emitOp("lac", p0P);
    }
    else if( nP->aP )
    {
        // return f(...) with no conversion between the call's type and the
        // function's may be a tail call, whose callee returns straight to
        // this function's caller.
        gTailCallP = ( (nP->aP->kind == N_CALL)?nP->aP:NULL );
        gTailMade = 0;
        genExpr(nP->aP, !typeIsVoid(gFnP->defP->typeP->baseP));
        gTailCallP = NULL;
        if( gTailMade )
        {
            gTailMade = 0;
            return;
        }
        // A float result, computed at double's precision, becomes a float
        // here, unless it already is one.
        if( isFloatType(gFnP->defP->typeP->baseP) && isFloat27(gFnP->defP->typeP->baseP) && !(roundOnce() && floatIsRounded(nP->aP)) )
        {
            floatRound();
        }
    }
    if( gBlockExitP )
    {
        emitOp("jmp", gBlockExitP);
        return;
    }
    emitOp("jmp i", returnWord());
}

// Returns the am1 text of one __asm line's code, each '\001' replaced by
// the symbol of the next object in *identPP, which moves on.
// Each object is added to *usesPP.
static const char *
asmLineText(FuncInfo *fnP, int fileIndex, const char *codeP, size_t len, Node **identPP, AsmUse **usesPP, SrcLoc loc)
{
char addr[256];
char *outP;
const char *textP;
size_t size;
size_t used;
size_t addrLen;
size_t i;
AsmUse *uP;

    size = len + 1;
    outP = malloc(size);
    if( !outP )
    {
        diagFatal("out of memory");
    }
    used = 0;
    for( i = 0; i < len; i++ )
    {
        if( codeP[i] != '\001' )
        {
            outP[used++] = codeP[i];
            continue;
        }
        if( !*identPP || !layoutObjectAddr(fnP, fileIndex, *identPP, 0, addr, sizeof(addr)) )
        {
            unsupported(loc, "this __asm name is");
            free(outP);
            return NULL;
        }
        uP = treeAlloc(sizeof(AsmUse));
        uP->labelP = treeStrdup(addr);
        uP->nameP = (*identPP)->symP->nameP;
        uP->loc = loc;
        uP->nextP = *usesPP;
        *usesPP = uP;
        *identPP = (*identPP)->nextP;
        addrLen = strlen(addr);
        size += addrLen;
        outP = realloc(outP, size);
        if( !outP )
        {
            diagFatal("out of memory");
        }
        memcpy(outP + used, addr, addrLen);
        used += addrLen;
    }
    outP[used] = '\0';
    textP = treeStrdup(outP);
    free(outP);
    return textP;
}

// Returns a copy of [textP, textP + len) in the compiler's memory.
static const char *
asmCopy(const char *textP, size_t len)
{
char *outP;

    outP = treeAlloc(len + 1);
    memcpy(outP, textP, len);
    outP[len] = '\0';
    return outP;
}

// Returns nonzero when [nameP, nameP + len) is a label of the block whose
// text is blockP, which am1 takes as the block's, not the am1 file's.
static int
asmBlockLabel(const char *blockP, const char *nameP, size_t len)
{
AsmLine line;
const char *startP;
const char *pP;

    for( startP = blockP; ; startP = pP + 1 )
    {
        for( pP = startP; *pP && (*pP != '\n'); pP++ )
        {
        }
        treeAsmLine(startP, (size_t)(pP - startP), &line);
        if( (line.labelLen == len) && (strncmp(line.labelP, nameP, len) == 0) )
        {
            return 1;
        }
        if( !*pP )
        {
            return 0;
        }
    }
}

// Adds to usesP each label of the am1 files on the command line that one
// __asm line's code names bare, once each, and returns the list.
// A %name is '\001' in the code, so it is never taken for one, and a
// string, a number and a label of the block itself are skipped.
static AsmUse *
asmUnitUses(const char *codeP, size_t len, const char *blockP, AsmUse *usesP, SrcLoc loc)
{
const char *labelP;
AsmUse *uP;
size_t i;
size_t j;

    i = 0;
    while( i < len )
    {
        if( codeP[i] == '"' )
        {
            for( i++; (i < len) && (codeP[i] != '"'); i++ )
            {
            }
            i++;
            continue;
        }
        if( !isalnum((unsigned char)codeP[i]) && (codeP[i] != '_') )
        {
            i++;
            continue;
        }
        for( j = i; (j < len) && (isalnum((unsigned char)codeP[j]) || (codeP[j] == '_')); j++ )
        {
        }
        labelP = NULL;
        if( !isdigit((unsigned char)codeP[i]) && !asmBlockLabel(blockP, codeP + i, j - i) )
        {
            labelP = unitLabel(codeP + i, j - i);
        }
        for( uP = usesP; labelP && uP; uP = uP->nextP )
        {
            if( uP->unit && (uP->labelP == labelP) )
            {
                labelP = NULL;
            }
        }
        if( labelP )
        {
            uP = treeAlloc(sizeof(AsmUse));
            uP->labelP = labelP;
            uP->nameP = labelP;
            uP->loc = loc;
            uP->unit = 1;
            uP->nextP = usesP;
            usesP = uP;
        }
        i = j;
    }
    return usesP;
}

// Returns the am1 text of one line's code of blockP, the text of a placed
// block in the file fileIndex, as genAsm writes a line in a function.
// Returns NULL, reported, when a name in it cannot be written.
// What it names is added to *usesPP, and *identPP moves past its objects.
const char *
genAsmText(const char *codeP, size_t len, const char *blockP, Node **identPP, AsmUse **usesPP, int fileIndex, SrcLoc loc)
{
const char *textP;

    textP = asmLineText(NULL, fileIndex, codeP, len, identPP, usesPP, loc);
    *usesPP = asmUnitUses(codeP, len, blockP, *usesPP, loc);
    return textP;
}

// Generates __asm("..."), its lines as they stand, each %name its object's
// symbol and each statement on a separate line.
// check.c made each ';' a line's end.
// AC and IO hold nothing c1 needs across it, as every statement stores.
static void
genAsm(Node *nP)
{
AsmLine line;
Node *identP;
AsmUse *usesP;
char *localP;
const char *textP;
const char *startP;
const char *pP;
size_t size;
int any;

    // The labels are made local to the block by am1's local and endloc, so
    // each copy of the function has its labels.
    size = strlen(nP->nameP) + 8;
    localP = treeAlloc(size);
    strcpy(localP, "local ");
    any = 0;
    for( startP = nP->nameP; ; startP = pP + 1 )
    {
        for( pP = startP; *pP && (*pP != '\n'); pP++ )
        {
        }
        treeAsmLine(startP, (size_t)(pP - startP), &line);
        if( line.labelLen > 0 )
        {
            if( any )
            {
                strcat(localP, ", ");
            }
            strncat(localP, line.labelP, line.labelLen);
            any = 1;
        }
        if( !*pP )
        {
            break;
        }
    }
    if( any )
    {
        emitRaw(localP, 0, NULL);
    }
    identP = nP->aP;
    for( startP = nP->nameP; ; startP = pP + 1 )
    {
        for( pP = startP; *pP && (*pP != '\n'); pP++ )
        {
        }
        treeAsmLine(startP, (size_t)(pP - startP), &line);
        if( line.labelLen > 0 )
        {
            emitLabel(asmCopy(line.labelP, line.labelLen));
        }
        if( line.codeLen > 0 )
        {
            usesP = NULL;
            textP = asmLineText(gFnP, gSrcP->fileIndex, line.codeP, line.codeLen, &identP, &usesP, nP->loc);
            if( !textP )
            {
                return;
            }
            usesP = asmUnitUses(line.codeP, line.codeLen, nP->nameP, usesP, nP->loc);
            emitRaw(textP, 1, usesP);
        }
        if( !*pP )
        {
            break;
        }
    }
    if( any )
    {
        emitRaw("endloc", 0, NULL);
    }
    // No word follows the block, so the overflow flag, clear before it, is
    // the block's to clear again if it may set it, and a skip on its last
    // line passes over whatever word comes next.
    // The control switch's fault writes a clear after the block.
    if( gGenAsmClear )
    {
        emitOp(CLEAR_OV, NULL);
    }
}

// A source file's lines, read once for the comments.
typedef struct SrcFile
{
    const char *nameP;
    char **linesPP;
    int count;
    struct SrcFile *nextP;
} SrcFile;

static SrcFile *gSrcFilesP = NULL;

#define COMMENT_TEXT_MAX 120    // a source line's characters in a comment

// Returns the text of line line of file fileP, or NULL when it cannot be
// read.
static const char *
sourceLine(const char *fileP, int line)
{
SrcFile *sP;
FILE *inP;
char buffer[4096];
size_t len;
int cap;

    for( sP = gSrcFilesP; sP; sP = sP->nextP )
    {
        if( strcmp(sP->nameP, fileP) == 0 )
        {
            break;
        }
    }
    if( !sP )
    {
        sP = treeAlloc(sizeof(SrcFile));
        sP->nameP = treeStrdup(fileP);
        sP->nextP = gSrcFilesP;
        gSrcFilesP = sP;
        cap = 0;
        if( (inP = fopen(fileP, "r")) )
        {
            while( fgets(buffer, sizeof(buffer), inP) )
            {
                len = strlen(buffer);
                while( (len > 0) && ((buffer[len - 1] == '\n') || (buffer[len - 1] == '\r')) )
                {
                    buffer[--len] = '\0';
                }
                if( sP->count >= cap )
                {
                    cap = (cap * 2) + 256;
                    sP->linesPP = realloc(sP->linesPP, (size_t)cap * sizeof(char *));
                    if( !sP->linesPP )
                    {
                        diagFatal("out of memory");
                    }
                }
                sP->linesPP[sP->count] = (char *)treeStrdup(buffer);
                sP->count++;
            }
            fclose(inP);
        }
    }
    if( (line < 1) || (line > sP->count) )
    {
        return NULL;
    }
    return sP->linesPP[line - 1];
}

// Writes, before a statement's code, the C line it starts on as an am1
// comment, once per line.
// It is "file.c:42: text" for the function's first and when the file
// changes, "42: text" otherwise.
static void
genLineComment(SrcLoc loc)
{
char text[COMMENT_TEXT_MAX + 1];
char comment[COMMENT_TEXT_MAX + 160];
const char *lineP;
const char *baseP;
size_t n;
int c;

    if( !loc.fileP || (loc.line <= 0) )
    {
        return;
    }
    if( gCmtFileP && (strcmp(gCmtFileP, loc.fileP) == 0) && (gCmtLine == loc.line) )
    {
        return;
    }
    // A character am1 might misread, a control character or one above
    // 0176, is written as ?, and a tab as a blank.
    // The line is cut to COMMENT_TEXT_MAX characters, its trailing blanks
    // dropped.
    // A backslash left at its end is made ?, since am1's preprocessor joins
    // a line ending in a backslash to the next.
    lineP = sourceLine(loc.fileP, loc.line);
    n = 0;
    if( lineP )
    {
        while( (*lineP == ' ') || (*lineP == '\t') )
        {
            lineP++;
        }
        for( ; *lineP && (n < COMMENT_TEXT_MAX); lineP++ )
        {
            c = (unsigned char)*lineP;
            if( c == '\t' )
            {
                c = ' ';
            }
            else if( (c < 040) || (c > 0176) )
            {
                c = '?';
            }
            text[n++] = (char)c;
        }
    }
    while( (n > 0) && (text[n - 1] == ' ') )
    {
        n--;
    }
    if( (n > 0) && (text[n - 1] == '\\') )
    {
        text[n - 1] = '?';
    }
    text[n] = '\0';
    if( gCmtFileP && (strcmp(gCmtFileP, loc.fileP) == 0) )
    {
        snprintf(comment, sizeof(comment), "%d: %s", loc.line, text);
    }
    else
    {
        baseP = strrchr(loc.fileP, '/');
        baseP = baseP?(baseP + 1):loc.fileP;
        snprintf(comment, sizeof(comment), "%.100s:%d: %s", baseP, loc.line, text);
    }
    gCmtFileP = loc.fileP;
    gCmtLine = loc.line;
    emitComment(comment);
}

static void genStmtCode(Node *nP);

// Generates a statement, each instruction it writes tagged with it until
// an expression or a statement inside it tags its instructions.
static void
genStmt(Node *nP)
{
Node *savedP;

    savedP = gIrNodeP;
    if( nP )
    {
        gIrNodeP = nP;
    }
    genStmtCode(nP);
    gIrNodeP = savedP;
}

// Generates a statement, in tail position when gInTail is set, which it
// clears.
static void
genStmtCode(Node *nP)
{
const char *labelP;
Node *exprP;
int tail;

    // Tail position is the last statement of the body, of each branch of
    // an if, of a switch's body, and the statement of a label in tail
    // position.
    // A loop's body never is.
    tail = gInTail;
    gInTail = 0;
    if( !nP )
    {
        return;
    }
    // A statement that writes no code, such as a declaration of nothing to
    // initialize, gets no comment.
    // Its comment would only be replaced by the next (emitComment), and the
    // file's name, written with the first in a function, lost with it.
    if( (nP->kind != N_COMPOUND) && (nP->kind != N_NULLSTMT) && (nP->kind != N_TAGDEF)
        && !((nP->kind == N_DECL) && (!nP->aP || (nP->symP->kind != SYM_VAR) || (nP->symP->storage == SC_EXTERN) || (nP->symP->storage == SC_STATIC))) )
    {
        genLineComment(nP->loc);
    }
    switch( nP->kind )
    {
    case N_COMPOUND:
        for( nP = nP->aP; nP; nP = nP->nextP )
        {
            gInTail = ( tail && !nP->nextP );
            genStmt(nP);
        }
        break;
    case N_DECL:
        genDecl(nP);
        break;
    case N_TAGDEF:
    case N_NULLSTMT:
        break;
    case N_EXPRSTMT:
        if( nP->aP )
        {
            // A call whose value is dropped, in tail position, may be a
            // tail call.
            exprP = nP->aP;
            while( (exprP->kind == N_CONV) && (exprP->op == CV_VOID) )
            {
                exprP = exprP->aP;
            }
            gTailCallP = ( (tail && (exprP->kind == N_CALL))?exprP:NULL );
            genExpr(nP->aP, 0);
            gTailCallP = NULL;
            gTailMade = 0;
        }
        break;
    case N_ASM:
        genAsm(nP);
        break;
    case N_IF:
        genIf(nP, tail);
        break;
    case N_WHILE:
    case N_DO:
    case N_FOR:
        genLoop(nP);
        break;
    case N_BREAK:
        emitOp("jmp", gBreakP);
        break;
    case N_CONTINUE:
        emitOp("jmp", gContinueP);
        break;
    case N_RETURN:
        genReturn(nP);
        break;
    case N_SWITCH:
        genSwitch(nP, tail);
        break;
    case N_CASE:
        labelP = caseLabel(nP);
        if( labelP )
        {
            emitLabel(labelP);
        }
        gInTail = tail;
        genStmt(nP->aP);
        break;
    case N_DEFAULT:
        if( gSwitchP && gSwitchP->defaultP )
        {
            emitLabel(gSwitchP->defaultP);
        }
        gInTail = tail;
        genStmt(nP->aP);
        break;
    case N_LABEL:
        emitLabel(gotoLabel(nP->nameP));
        gInTail = tail;
        genStmt(nP->aP);
        break;
    case N_GOTO:
        emitOp("jmp", gotoLabel(nP->nameP));
        break;
    default:
        unsupported(nP->loc, "this statement is");
        break;
    }
}

// Writes the pointer entry F<n>i of a function whose address is taken.
// The entry saves the return address, copies the arguments from __args
// into the frame, and joins the ordinary entry with the return address in
// AC again.
static void
genPtrEntry(FuncInfo *fnP)
{
Type *typeP;
Param *pP;
const char *entryP;
int recursive;
int words;
int slot;
int k;

    entryP = progEntryLabel(fnP);
    typeP = fnP->defP->typeP;
    recursive = fnP->recursive;
    slot = 0;
    // A function with no parameters and no hidden word needs nothing
    // copied, so its F<n>i is its ordinary entry.
    if( !recursive && (fnP->paramCount == 0) && !typeIsStructOrUnion(typeP->baseP) && !typeP->isVariadic )
    {
        emitLabel(entryP);
        return;
    }
    emitLabel(entryP);
    // A recursive function's F<n>i cannot know whether its caller is in its
    // cycle, so it saves its frame, and its return address, on the
    // recursion stack before copying the arguments, calls the ordinary
    // entry, and restores both.
    if( recursive )
    {
        emitOp("dac", "__stmp");
        genPush(frameWord(fnP, "r"), frameWord(fnP, "z"));
        genPush("__stmp", "__stmp+1");
    }
    else
    {
        emitOp("dac", returnWord());
    }
    if( typeIsStructOrUnion(typeP->baseP) )
    {
        emitOp("lac", argsWord(slot));
        emitOp("dac", paramOf(fnP, 0));
        slot++;
    }
    // A struct parameter's words are copied from the address in its slot,
    // a long's two words from two slots.
    pP = typeP->paramsP;
    for( k = 1; k <= fnP->paramCount; k++ )
    {
        if( pP && typeIsStructOrUnion(pP->typeP) )
        {
            genCopy(paramOf(fnP, k), NULL, NULL, argsWord(slot), layoutWords(pP->typeP));
        }
        else if( pP && isFloatType(pP->typeP) )
        {
            // A floating parameter's words, each in a separate slot.
            for( words = 0; words < layoutWords(pP->typeP); words++ )
            {
                if( words > 0 )
                {
                    slot++;
                }
                emitOp("lac", argsWord(slot));
                emitOp("dac", offsetText(paramOf(fnP, k), words));
            }
        }
        else
        {
            emitOp("lac", argsWord(slot));
            emitOp("dac", paramOf(fnP, k));
            if( pP && isPairClass(valClass(pP->typeP)) )
            {
                // A long's low word, in the next slot.
                slot++;
                emitOp("lac", argsWord(slot));
                emitOp("dac", offsetText(paramOf(fnP, k), 1));
            }
        }
        slot++;
        pP = pP?pP->nextP:NULL;
    }
    if( typeP->isVariadic )
    {
        emitOp("lac", argsWord(slot));
        emitOp("dac", paramOf(fnP, (fnP->paramCount + 1)));
        slot++;
    }
    if( slot > gProgram.argsWords )
    {
        gProgram.argsWords = slot;
    }
    if( !recursive )
    {
        emitOp("lac", returnWord());
        return;
    }
    emitOp("jsp", fnP->labelP);
    // A struct result is kept in F<n>s over the restore, since the caller's
    // block may be in the frame restored.
    words = 0;
    if( typeIsStructOrUnion(typeP->baseP) )
    {
        words = layoutWords(typeP->baseP);
        emitOp("dac", frameWord(fnP, "b"));
        genCopy(frameWord(fnP, "s"), NULL, NULL, frameWord(fnP, "b"), words);
    }
    else if( !typeIsVoid(typeP->baseP) )
    {
        emitOp("dac", "__sac");
    }
    genPop(0, frameWord(fnP, "q"), textOf("%s+1", frameWord(fnP, "q")));
    genPop(0, frameWord(fnP, "r"), frameWord(fnP, "z"));
    if( words > 0 )
    {
        genCopy(NULL, frameWord(fnP, "b"), frameWord(fnP, "s"), NULL, words);
        emitOp("lac", frameWord(fnP, "b"));
    }
    emitOp("jmp i", frameWord(fnP, "q"));
}

// The words a break handler shares.

// A static object the break level is seen to write, by its label.
// A static local, whose label layout.c gives it when its function is
// generated, is kept by its symbol.
typedef struct SharedObj
{
    const char *labelP;
    Symbol *symP;
} SharedObj;

static int gSharedReady = 0;
static int gSharedAll = 0;      // the break level writes what cannot be seen
static SharedObj *gSharedP = NULL;
static int gSharedCount = 0;
static int gSharedCap = 0;

// Notes the static object identP names as written at break level.
// An automatic or a parameter belongs to the break-level copy alone.
static void
sharedAdd(Node *identP, FuncInfo *fnP)
{
Symbol *symP;

    symP = identP->symP;
    if( (symP->kind != SYM_VAR) || symP->isParam || !(progIsStatic(symP) || (symP->storage == SC_STATIC)) )
    {
        return;
    }
    if( gSharedCount >= gSharedCap )
    {
        gSharedCap = (gSharedCap * 2) + 16;
        gSharedP = realloc(gSharedP, (size_t)gSharedCap * sizeof(SharedObj));
        if( !gSharedP )
        {
            diagFatal("out of memory");
        }
    }
    gSharedP[gSharedCount].symP = symP;
    gSharedP[gSharedCount].labelP = progIsStatic(symP)?progSymLabel(symP, fnP->fileIndex):NULL;
    gSharedCount++;
}

static void sharedTarget(Node *nP, FuncInfo *fnP);

// Notes the object a pointer expression points into as written.
// One that cannot be seen makes every static word shared.
static void
sharedPointee(Node *nP, FuncInfo *fnP)
{
    while( (nP->kind == N_CONV) || (nP->kind == N_CAST) )
    {
        if( nP->op == CV_DECAY )
        {
            sharedTarget(nP->aP, fnP);
            return;
        }
        nP = nP->aP;
    }
    if( nP->kind == N_ADDR )
    {
        sharedTarget(nP->aP, fnP);
    }
    else if( ((nP->kind == N_ADD) || (nP->kind == N_SUB)) && nP->aP && typeIsPointer(nP->aP->typeP) )
    {
        sharedPointee(nP->aP, fnP);
    }
    else if( (nP->kind == N_ADD) && nP->bP && typeIsPointer(nP->bP->typeP) )
    {
        sharedPointee(nP->bP, fnP);
    }
    else
    {
        gSharedAll = 1;
    }
}

// Notes the object an lvalue written at break level is in.
static void
sharedTarget(Node *nP, FuncInfo *fnP)
{
    if( nP->kind == N_IDENT )
    {
        sharedAdd(nP, fnP);
    }
    else if( (nP->kind == N_MEMBER) && (nP->aP->kind == N_DEREF) )
    {
        sharedPointee(nP->aP->aP, fnP);
    }
    else if( nP->kind == N_MEMBER )
    {
        sharedTarget(nP->aP, fnP);
    }
    else if( nP->kind == N_DEREF )
    {
        sharedPointee(nP->aP, fnP);
    }
    else
    {
        gSharedAll = 1;
    }
}

// Walks a break-level function's tree, and every list in it, for what it
// writes, an assignment's or a step's target.
// An object whose address is taken by & or an array's decay counts too,
// since it may be written through the address.
static void
sharedScan(Node *nP, FuncInfo *fnP)
{
    for( ; nP; nP = nP->nextP )
    {
        switch( nP->kind )
        {
        case N_ASM:
            gSharedAll = 1;
            break;
        case N_ASSIGN:
        case N_OPASSIGN:
        case N_PREINC:
        case N_PREDEC:
        case N_POSTINC:
        case N_POSTDEC:
        case N_ADDR:
            sharedTarget(nP->aP, fnP);
            break;
        case N_CONV:
        case N_CAST:
            if( nP->op == CV_DECAY )
            {
                sharedTarget(nP->aP, fnP);
            }
            break;
        default:
            break;
        }
        sharedScan(nP->aP, fnP);
        sharedScan(nP->bP, fnP);
        sharedScan(nP->cP, fnP);
        sharedScan(nP->dP, fnP);
    }
}

// Returns nonzero for a frame word, F<n> and a lowercase letter, or a
// run-time word, __name, of which each level has a separate one.
static int
levelOwnWord(const char *wordP)
{
const char *pP;

    if( (wordP[0] == '_') && (wordP[1] == '_') )
    {
        return 1;
    }
    if( wordP[0] != 'F' )
    {
        return 0;
    }
    for( pP = wordP + 1; (*pP >= '0') && (*pP <= '9'); pP++ )
    {
    }
    return ( (pP > (wordP + 1)) && (*pP >= 'a') && (*pP <= 'z') );
}

// Answers emit.c's question for a program with a break handler.
// Returns nonzero for a word no fact may be kept about, one the break
// level may write.
static int
genSharedWord(const char *wordP)
{
char base[256];
size_t len;
int i;

    len = strcspn(wordP, "+");
    if( len >= sizeof(base) )
    {
        return 1;
    }
    memcpy(base, wordP, len);
    base[len] = '\0';
    if( gSharedAll )
    {
        return !levelOwnWord(base);
    }
    for( i = 0; i < gSharedCount; i++ )
    {
        if( gSharedP[i].labelP && (strcmp(gSharedP[i].labelP, base) == 0) )
        {
            return 1;
        }
        if( !gSharedP[i].labelP && gSharedP[i].symP->asmNameP && (strcmp(gSharedP[i].symP->asmNameP, base) == 0) )
        {
            return 1;
        }
    }
    return 0;
}

// Finds, once a program, the static words the break level or a signal
// handler writes, and has emit.c keep no fact about them.
// They may change at any point, a signal handler's at any division,
// floating op or call.
static void
genSharedSetUp(void)
{
FuncInfo *fnP;

    if( gSharedReady )
    {
        return;
    }
    gSharedReady = 1;
    gEmitSharedP = NULL;
    if( !progHasHandler() && !gProgram.needSignal )
    {
        return;
    }
    // A handler's frames and the run-time words it may change are pushed
    // around its call and popped back, so they are not shared, as the
    // break level's are not.
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->reachable && fnP->defP && (fnP->atBreak || fnP->sigSet) )
        {
            sharedScan(fnP->defP->aP, fnP);
        }
    }
    gEmitSharedP = genSharedWord;
}

// Rewrites each compound literal of a function's subtree, innermost first,
// as *(init, &object), in place, so a second generation of the function
// finds it done.
// Every analysis before generation has seen the literal.
static void
lowerComplits(Node *nP)
{
Node *initP;
Node *addrP;
Node *commaP;

    // GN_INIT writes the unnamed object's words, a block of the frame, each
    // time the expression is evaluated (C99 6.5.2.5p16), and the
    // dereference of its address is an lvalue every path of the generator
    // already reads, writes, decays and takes members of.
    for( ; nP; nP = nP->nextP )
    {
        lowerComplits(nP->aP);
        lowerComplits(nP->bP);
        lowerComplits(nP->cP);
        lowerComplits(nP->dP);
        if( (nP->kind != N_COMPLIT) || nP->op )
        {
            continue;
        }
        initP = treeNew(GN_INIT, nP->loc);
        initP->typeP = typeBasic(TY_VOID);
        initP->symP = nP->symP;
        initP->aP = nP->aP;
        addrP = treeNew(N_ADDR, nP->loc);
        addrP->typeP = typePointer(nP->typeP);
        addrP->aP = nP->bP;
        commaP = treeNew(N_COMMA, nP->loc);
        commaP->typeP = addrP->typeP;
        commaP->aP = initP;
        commaP->bP = addrP;
        nP->kind = N_DEREF;
        nP->aP = commaP;
        nP->bP = NULL;
        nP->symP = NULL;
    }
}

// Reserves fnP's activation block on the recursion stack at its entry, the
// block's base being the stack's next free word, the stack moving past its
// words.
// The code is inline, so every pass reads it as it reads any code.
static void
genBlockReserve(FuncInfo *fnP)
{
char text[16];

    // Under -stackcheck __schk then compares the stack with its end, as a
    // push does, and stops in __fault with code 2 at its jsp when the block
    // went past it (stack.am1).
    // In a program that reaches longjmp the block's tag, its count of
    // words, goes above it once the check has passed, so longjmp's walk can
    // drop it.
    // The release, which sets __stp back to the base, drops the tag with
    // the block.
    // The tag is stored by jsp __stag, its count in the data word after the
    // call, since a store through __stp, a bank-0 word, cannot be made from
    // another bank.
    emitOp("lac", "__stp");
    emitOp("dac", nameOf(fnP->blockBaseP));
    emitOp("add", literal(bitsOf(fnP->blockWords)));
    emitOp("dac", "__stp");
    if( gGenStackCheck )
    {
        emitOp("jsp", "__schk");
    }
    if( genStackTagged() )
    {
        emitOp("jsp", "__stag");
        snprintf(text, sizeof(text), "0%o", (unsigned)bitsOf(fnP->blockWords));
        emitWord(text);
    }
}

// Writes fnP's one exit, which every return jumps to, releasing the
// activation block after the result is computed, since computing it may
// call deeper.
// AC is kept in __sac across it, IO untouched, so every result survives.
static void
genBlockRelease(FuncInfo *fnP)
{
int value;

    value = !typeIsVoid(fnP->defP->typeP->baseP);
    emitLabel(gBlockExitP);
    if( value )
    {
        emitOp("dac", "__sac");
    }
    emitOp("lac", nameOf(fnP->blockBaseP));
    emitOp("dac", "__stp");
    if( value )
    {
        emitOp("lac", "__sac");
    }
    emitOp("jmp i", returnWord());
}

// Generates one function's code, kept on the function for genPasses and
// genProgram.
// The entry stores the return address, the body follows, and falling off
// the end returns.
void
genFunction(FuncInfo *fnP)
{
Type *resultP;
Param *pP;
Flow *flowP;

    gFnP = fnP;
    gSrcP = fnP;
    gInlP = NULL;
    gTempDepth = 0;
    gFloatConstsP = NULL;
    gDivShare.valid = 0;
    gLdivShare.valid = 0;
    gBreakP = NULL;
    gContinueP = NULL;
    gGotoP = NULL;
    gSwitchP = NULL;
    gInTail = 0;
    gTailCallP = NULL;
    gTailMade = 0;
    gCycleTails = 0;
    gSkipCombined = 0;
    gEqConstDropped = 0;
    gEqSwapped = 0;
    gElemOperands = 0;
    gBodyLabelP = NULL;
    gCmtFileP = NULL;
    gCmtLine = 0;
    gRunsP = NULL;
    gLoopsP = NULL;
    genSharedSetUp();
    // The symbols name the frame words of whichever copy of the definition
    // was generated last.
    // This copy names its frame words.
    if( fnP->twinP )
    {
        layoutForgetNames(fnP->twinP);
    }
    resultP = fnP->defP->typeP->baseP;
    // A break-level copy's definition has been checked with main's.
    if( !(fnP->atBreak && fnP->twinP) )
    {
        if( !typeIsVoid(resultP) && (valClass(resultP) == VC_NONE) && !isFloatType(resultP) && !(typeIsStructOrUnion(resultP) && layoutSupported(resultP)) )
        {
            diagError(fnP->defP->loc, "function result type '%s' is not supported", typeName(resultP));
        }
        for( pP = fnP->defP->typeP->paramsP; pP; pP = pP->nextP )
        {
            if( (valClass(pP->typeP) == VC_NONE) && !isFloatType(pP->typeP) && !(typeIsStructOrUnion(pP->typeP) && layoutSupported(pP->typeP)) )
            {
                diagError(pP->loc, "type '%s' of parameter '%s' is not supported", typeName(pP->typeP), pP->nameP?pP->nameP:"");
            }
        }
    }
    emitBegin();
    // The entry and the return belong to the definition.
    gIrNodeP = fnP->defP;
    if( fnP->addrTaken )
    {
        genPtrEntry(fnP);
    }
    emitLabel(fnP->labelP);
    emitOp("dac", returnWord());
    gEntryP = emitLast();
    gBlockExitP = NULL;
    if( fnP->blockWords > 0 )
    {
        genBlockReserve(fnP);
        gBlockExitP = newLabel();
    }
    lowerComplits(fnP->defP->aP);
    // The body's last statement is in tail position.
    gInTail = 1;
    genStmt(fnP->defP->aP);
    if( gBlockExitP )
    {
        genBlockRelease(fnP);
        gBlockExitP = NULL;
    }
    else
    {
        emitOp("jmp i", returnWord());
    }
    fnP->codeP = emitEnd();
    gIrNodeP = NULL;
    // The graph is built for every function, so every build checks it.
    // The dump shows the code as written here, with every analysis.
    flowP = irBuildFlow(fnP->labelP, fnP->number, fnP->codeP);
    if( gIrDump )
    {
        DfFunc *dP;

        dP = dfAnalyze(flowP);
        optAvailForDump(dP);
        irDumpFunction(flowP, dP);
    }
    framesDumpReserve(fnP);
    fnP->genRunsP = gRunsP;
    fnP->genLoopsP = gLoopsP;
    fnP->cycleTails = gCycleTails;
    fnP->skipCombined = gSkipCombined;
    fnP->eqConstDropped = gEqConstDropped;
    fnP->eqSwapped = gEqSwapped;
    fnP->elemOperands = gElemOperands;
    fnP->irTablesP = irTables();
    gFnP = NULL;
}

// Runs the passes on one function's generated code.
// genAll runs it callees first, once every function's code is generated,
// so the state the code was generated with is the function's again.
static void
genPasses(FuncInfo *fnP)
{
    // Those on the IR above -O0 come before the peephole pass, then the
    // frame's slots, on the code as it will be written, after the peephole,
    // whose deleted stores lengthen what a word holds.
    gFnP = fnP;
    gRunsP = fnP->genRunsP;
    gLoopsP = fnP->genLoopsP;
    irUseTables(fnP->irTablesP);
    if( fnP->twinP )
    {
        layoutForgetNames(fnP->twinP);
    }
    layoutRestoreNames(fnP);
    optFunction(fnP->labelP, fnP->number, fnP->codeP);
    emitPeephole(fnP->codeP);
    if( gGenOpt != OPT_O0 )
    {
        // Each instruction's loop weight ranks the functions for bank 0's
        // room.
        // At -O0 every one weighs 1.
        loopsWeigh(fnP->labelP, fnP->number, fnP->codeP);
    }
    framesColor(fnP);
    optCountsSet(fnP->labelP, OPT_CYCLE_TAIL, fnP->cycleTails);
    optCountsSet(fnP->labelP, OPT_SKIP_COMBINED, fnP->skipCombined);
    optCountsSet(fnP->labelP, OPT_EQ_CONST_NORMAL, fnP->eqConstDropped);
    optCountsSet(fnP->labelP, OPT_EQ_SWAPPED, fnP->eqSwapped);
    optCountsSet(fnP->labelP, OPT_ELEM_OPERAND, fnP->elemOperands);
    gRunsP = NULL;
    gLoopsP = NULL;
    gFnP = NULL;
}

// Gives the "may be used uninitialized" warning, from the frame liveness
// the frames' slots read on the code as it will be written.
// It runs after every function's passes, in the order the code was
// generated, which is source order.
static void
genWarnings(FuncInfo *fnP)
{
    gFnP = fnP;
    irUseTables(fnP->irTablesP);
    if( fnP->twinP )
    {
        layoutForgetNames(fnP->twinP);
    }
    // The last call leaves the symbols and the operand records as the last
    // generation left them, for banks.c.
    layoutRestoreNames(fnP);
    framesWarnUninit(fnP);
    gFnP = NULL;
}

// Runs the IO parking's late pass, opt.c's optParkLate, once the frames
// are shared and their copies coalesced.
// It parks each value the parking left to coalescing that coalescing did
// not take.
void
genParkLate(void)
{
FuncInfo *fnP;
FuncInfo *lastP;
int any;

    // It works on each function's code with its operand records and names,
    // as its passes had them.
    // The last function's are then put back, as genWarnings left them for
    // banks.c.
    // It does nothing at -O0, where nothing is left.
    if( gGenOpt == OPT_O0 )
    {
        return;
    }
    lastP = NULL;
    any = 0;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !fnP->reachable || !fnP->defP )
        {
            continue;
        }
        lastP = fnP;
        if( !fnP->codeP || !optParkMarked(fnP->codeP) )
        {
            continue;
        }
        any = 1;
        gFnP = fnP;
        irUseTables(fnP->irTablesP);
        if( fnP->twinP )
        {
            layoutForgetNames(fnP->twinP);
        }
        layoutRestoreNames(fnP);
        optParkLate(fnP->labelP, fnP->number, fnP->codeP, fnP);
        gFnP = NULL;
    }
    if( any && lastP )
    {
        irUseTables(lastP->irTablesP);
        if( lastP->twinP )
        {
            layoutForgetNames(lastP->twinP);
        }
        layoutRestoreNames(lastP);
    }
}

// The empty saved runs.

// The member whose calls findEmptyRuns is walking, and whether every call
// it makes within its cycle is still a tail call.
static FuncInfo *gRunFnP = NULL;
static int gRunAllTail = 1;

// Checks a call of gRunFnP met by the walk, in tail position when tail is
// set.
// genCall makes it a tail call when tailAllowed would allow it and, for
// another member, that member's run is empty.
static void
runCall(Node *nP, int tail)
{
FuncInfo *calleeP;

    if( progIsBuiltinCall(nP) )
    {
        return;
    }
    // A call through a pointer may enter the cycle and is never a tail
    // call.
    if( progIsPtrCall(nP) )
    {
        gRunAllTail = 0;
        return;
    }
    calleeP = progCalleeAt(nP, gRunFnP);
    if( !calleeP || !progSameCycle(gRunFnP, calleeP) )
    {
        return;
    }
    if( !tail || !calleeP->defP || progIsVariadicCall(calleeP, nP) || typeIsStructOrUnion(nP->typeP) || ovlCallText(gRunFnP, calleeP) )
    {
        gRunAllTail = 0;
        return;
    }
    if( (calleeP != gRunFnP) && !calleeP->runEmpty )
    {
        gRunAllTail = 0;
    }
}

// Walks every call in nP and below, not nP's followers, tailCallP being
// the one in tail position, or NULL.
// A list below, such as a call's arguments, an initializer's elements or a
// block's statements, is walked whole.
static void
runWalk(Node *nP, Node *tailCallP)
{
Node *kidsP[4];
Node *kP;
int k;

    if( !nP )
    {
        return;
    }
    if( nP->kind == N_CALL )
    {
        runCall(nP, (nP == tailCallP));
    }
    kidsP[0] = nP->aP;
    kidsP[1] = nP->bP;
    kidsP[2] = nP->cP;
    kidsP[3] = nP->dP;
    for( k = 0; k < 4; k++ )
    {
        for( kP = kidsP[k]; kP; kP = kP->nextP )
        {
            runWalk(kP, tailCallP);
        }
    }
}

// Walks a statement of gRunFnP, in tail position when tail is set, as
// genStmtCode and genReturn find it.
static void
runStmt(Node *nP, int tail)
{
Node *sP;
Node *exprP;

    // Tail position is the last statement of a block, each branch of an
    // if, a switch's body and a label's statement.
    // A call in tail position is that of an expression statement, through
    // a cast to void, or of a return whose value is the call's, in a
    // function with no struct result.
    if( !nP )
    {
        return;
    }
    switch( nP->kind )
    {
    case N_COMPOUND:
        for( sP = nP->aP; sP; sP = sP->nextP )
        {
            runStmt(sP, (tail && !sP->nextP));
        }
        return;
    case N_EXPRSTMT:
        exprP = nP->aP;
        while( exprP && (exprP->kind == N_CONV) && (exprP->op == CV_VOID) )
        {
            exprP = exprP->aP;
        }
        runWalk(nP->aP, (tail && exprP && (exprP->kind == N_CALL))?exprP:NULL);
        return;
    case N_RETURN:
        exprP = nP->aP;
        runWalk(exprP, (exprP && (exprP->kind == N_CALL) && !typeIsStructOrUnion(gRunFnP->defP->typeP->baseP))?exprP:NULL);
        return;
    case N_IF:
        runWalk(nP->aP, NULL);
        runStmt(nP->bP, tail);
        runStmt(nP->cP, tail);
        return;
    case N_SWITCH:
        runWalk(nP->aP, NULL);
        runStmt(nP->bP, tail);
        return;
    case N_CASE:
    case N_DEFAULT:
    case N_LABEL:
        runStmt(nP->aP, tail);
        return;
    default:
        runWalk(nP, NULL);
        return;
    }
}

// Finds the members of cycles whose saved run is empty, those whose every
// call within the cycle genCall will make a tail call.
// It runs before any function is generated, since a caller's code depends
// on its callee's.
static void
findEmptyRuns(void)
{
FuncInfo *fnP;
int changed;

    // A run is never empty at -O0, under -fno-push-live, or at break level.
    // Nor is it for a function whose address is taken, whose pointer entry
    // pushes its run, or one with an activation block, which makes no tail
    // call.
    // A member's call to another is a tail call only when the other's run
    // is empty, so all are taken empty first and any with a call that is
    // not made one is dropped, until none changes.
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        fnP->runEmpty = ( gGenPushLive && (gGenOpt != OPT_O0) && fnP->recursive && fnP->reachable && fnP->defP && !fnP->atBreak
                          && !fnP->addrTaken && !fnP->blockWords );
        // The frames of an earlier generation are not this one's.
        fnP->framesP = NULL;
    }
    do
    {
        changed = 0;
        for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
        {
            if( !fnP->runEmpty )
            {
                continue;
            }
            gRunFnP = fnP;
            gRunAllTail = 1;
            runStmt(fnP->defP->aP, 1);
            if( !gRunAllTail )
            {
                fnP->runEmpty = 0;
                changed = 1;
            }
        }
    } while( changed );
    gRunFnP = NULL;
}

// Copies a run-time source into the output.
// Returns nonzero when it cannot be read.
int
genPasteRuntime(FILE *outP, const char *dirP, const char *fileP)
{
char pathText[4096];
char line[1024];
char *cutP;
FILE *inP;

    snprintf(pathText, sizeof(pathText), "%s/%s", dirP, fileP);
    inP = fopen(pathText, "r");
    if( !inP )
    {
        fprintf(stderr, "c1: cannot read the run-time file %s\n", pathText);
        return 1;
    }
    fprintf(outP, "\n// run-time: %s\n", fileP);
    while( fgets(line, sizeof(line), inP) )
    {
        // The control switch -fcontrol-home-bank0 writes [NAME:.] as [NAME],
        // whose value is an address in bank 0.
        while( gGenHomeBank0 && (cutP = strstr(line, ":.]")) )
        {
            memmove(cutP, (cutP + 2), (strlen(cutP + 2) + 1));
        }
        fputs(line, outP);
    }
    fclose(inP);
    return 0;
}

// The break level's run-time copies.
// A run-time source whose routines keep words, such as block.am1's counts,
// long.am1's operands and display.am1's return words, is one set.
// A break that comes while main is inside a routine must not use the same
// words.
// When both levels use such a source, the break level gets a copy of it in
// bank 0 with every label it defines renamed, __x to __Bx and c_x to
// __Bc_x, and the break level's code names the copy.
// The decimal conversions' copy, whose routines return to the caller's full
// address, may go above bank 0 (genSetFcvBreakBank).
// The others return by a jmp within their bank, so they stay with bank 0's
// run-time.
// bytes.am1 has none, since the break level reads and writes chars inline
// (inlineLoadByte).

// The run-time directory, which the driver sets before genAll.
const char *gGenRuntimeDirP = NULL;

// The labels one run-time source defines.
typedef struct LabelSet
{
    const char **namesPP;
    int count;
    int cap;
    int read;                   // the source has been read
} LabelSet;

// fconv.am1 names nothing outside itself, so it is a separate set, and the
// break level gets a copy of the conversions only when both levels reach
// one, apart from float.am1's.
static const struct
{
    int bit;
    const char *fileP;
} gBreakFiles[] =
{
    { BRK_BLOCK, "block.am1" },
    { BRK_LONG, "long.am1" },
    { BRK_DISPLAY, "display.am1" },
    { BRK_FLOAT, "float.am1" },
    { BRK_FCONV, "fconv.am1" },
    { 0, NULL }
};

static LabelSet gBreakLabels[5];

// The bank main's decimal conversions, fconv.am1, are pasted in, 0, after
// float.am1, unless banks.c places them in a separate bank.
static int gFcvBank = 0;

// The bank the break level's copy of the conversions is pasted in, 0, with
// bank 0's run-time, unless banks.c places it in a bank above.
static int gFcvBreakBank = 0;

// The bank of the signal handlers' save table (genWriteSigTable), 0 for
// bank 0, where it follows __sgpush and __sgpop, unless banks.c places it
// in a bank above.
static int gSgtBank = 0;

// Notes the bank banks.c gives the decimal conversions, 0 for bank 0.
void
genSetFcvBank(int bank)
{
    gFcvBank = bank;
}

// Notes the bank banks.c gives the break level's copy of the conversions,
// 0 for bank 0.
void
genSetFcvBreakBank(int bank)
{
    gFcvBreakBank = bank;
}

// Returns nonzero when c can start an am1 name.
static int
amNameStart(int c)
{
    return ( ((c >= 'a') && (c <= 'z')) || ((c >= 'A') && (c <= 'Z')) || (c == '_') );
}

// Returns nonzero when c can continue an am1 name, or a number.
static int
amNameChar(int c)
{
    return ( amNameStart(c) || ((c >= '0') && (c <= '9')) );
}

// Adds to the set the labels a run-time source defines, each a name at the
// start of a line, followed by a comma.
// Returns nonzero when it cannot be read.
static int
readLabels(const char *fileP, LabelSet *setP)
{
char pathText[4096];
char line[1024];
FILE *inP;
size_t len;
char *nameP;

    snprintf(pathText, sizeof(pathText), "%s/%s", gGenRuntimeDirP, fileP);
    inP = fopen(pathText, "r");
    if( !inP )
    {
        fprintf(stderr, "c1: cannot read the run-time file %s\n", pathText);
        return 1;
    }
    while( fgets(line, sizeof(line), inP) )
    {
        if( !amNameStart(line[0]) )
        {
            continue;
        }
        for( len = 1; amNameChar(line[len]); len++ )
        {
        }
        if( line[len] != ',' )
        {
            continue;
        }
        if( setP->count >= setP->cap )
        {
            setP->cap = (setP->cap * 2) + 32;
            setP->namesPP = realloc(setP->namesPP, (setP->cap * sizeof(const char *)));
            if( !setP->namesPP )
            {
                diagFatal("out of memory");
            }
        }
        nameP = treeAlloc(len + 1);
        memcpy(nameP, line, len);
        setP->namesPP[setP->count] = nameP;
        setP->count++;
    }
    fclose(inP);
    return 0;
}

// Returns nonzero when the name of len chars at nameP is in the set.
static int
inLabels(const LabelSet *setP, const char *nameP, size_t len)
{
int i;

    for( i = 0; i < setP->count; i++ )
    {
        if( (strlen(setP->namesPP[i]) == len) && (strncmp(setP->namesPP[i], nameP, len) == 0) )
        {
            return 1;
        }
    }
    return 0;
}

// Returns nonzero when the am1 text names a label of the set.
static int
namesLabel(const LabelSet *setP, const char *textP)
{
const char *pP;
size_t len;

    for( pP = textP; *pP; )
    {
        if( (pP[0] == '/') && (pP[1] == '/') )
        {
            return 0;
        }
        if( !amNameChar(*pP) )
        {
            pP++;
            continue;
        }
        for( len = 1; amNameChar(pP[len]); len++ )
        {
        }
        if( amNameStart(*pP) && inLabels(setP, pP, len) )
        {
            return 1;
        }
        pP += len;
    }
    return 0;
}

// Returns the am1 text with each label of the set renamed for the break
// level, __x becoming __Bx and c_x __Bc_x.
// A comment after // is left as it is.
static char *
renameLabels(const LabelSet *setP, const char *textP)
{
const char *pP;
char *outP;
size_t used;
size_t len;

    // Each name grows by at most three chars, and is at least one long.
    outP = treeAlloc((strlen(textP) * 4) + 1);
    used = 0;
    for( pP = textP; *pP; )
    {
        if( (pP[0] == '/') && (pP[1] == '/') )
        {
            strcpy(outP + used, pP);
            return outP;
        }
        if( !amNameChar(*pP) )
        {
            outP[used] = *pP;
            used++;
            pP++;
            continue;
        }
        for( len = 1; amNameChar(pP[len]); len++ )
        {
        }
        if( amNameStart(*pP) && inLabels(setP, pP, len) )
        {
            memcpy(outP + used, "__B", 3);
            used += 3;
            if( (pP[0] == '_') && (pP[1] == '_') )
            {
                memcpy(outP + used, pP + 2, (len - 2));
                used += (len - 2);
            }
            else
            {
                memcpy(outP + used, pP, len);
                used += len;
            }
        }
        else
        {
            memcpy(outP + used, pP, len);
            used += len;
        }
        pP += len;
    }
    outP[used] = '\0';
    return outP;
}

// Returns nonzero when a function of the level, atBreak, names a label of
// the set.
static int
levelUses(const LabelSet *setP, int atBreak)
{
FuncInfo *fnP;
Insn *iP;

    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !fnP->reachable || !fnP->defP || fnP->dropped || (fnP->atBreak != atBreak) )
        {
            continue;
        }
        for( iP = fnP->codeP; iP; iP = iP->nextP )
        {
            if( !iP->deleted && iP->argP && namesLabel(setP, iP->argP) )
            {
                return 1;
            }
        }
    }
    return 0;
}

// Renames, for each run-time source both levels use, its labels in the
// break level's code, and notes the copy for genPasteBank0Runtime.
// Returns nonzero when a source cannot be read.
static int
genBreakRename(void)
{
FuncInfo *fnP;
Insn *iP;
LabelSet *setP;
const char *baseP;
int i;

    gProgram.breakCopies = 0;
    if( !gProgram.handlerP || gGenShareBreak )
    {
        return 0;
    }
    for( i = 0; gBreakFiles[i].fileP; i++ )
    {
        setP = &gBreakLabels[i];
        if( !setP->read )
        {
            if( readLabels(gBreakFiles[i].fileP, setP) )
            {
                return 1;
            }
            setP->read = 1;
        }
        if( !levelUses(setP, 1) || !levelUses(setP, 0) )
        {
            continue;
        }
        gProgram.breakCopies |= gBreakFiles[i].bit;
        for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
        {
            if( !fnP->reachable || !fnP->defP || !fnP->atBreak )
            {
                continue;
            }
            for( iP = fnP->codeP; iP; iP = iP->nextP )
            {
                if( iP->argP && namesLabel(setP, iP->argP) )
                {
                    baseP = ( (iP->operandP && iP->operandP->baseP)?iP->operandP->baseP:NULL );
                    if( baseP && namesLabel(setP, baseP) )
                    {
                        baseP = renameLabels(setP, baseP);
                    }
                    emitRenameArg(iP, renameLabels(setP, iP->argP), baseP);
                }
            }
        }
    }
    return 0;
}

// Copies the run-time source fileP into the output with the labels of
// gBreakFiles[index]'s set renamed for the break level.
// Returns nonzero when it cannot be read.
static int
genPasteBreakCopy(FILE *outP, const char *dirP, int index, const char *fileP)
{
char pathText[4096];
char line[1024];
char *textP;
char *cutP;
FILE *inP;

    snprintf(pathText, sizeof(pathText), "%s/%s", dirP, fileP);
    inP = fopen(pathText, "r");
    if( !inP )
    {
        fprintf(stderr, "c1: cannot read the run-time file %s\n", pathText);
        return 1;
    }
    fprintf(outP, "\n// run-time: %s, the break level's copy\n", fileP);
    // A signal's raise point is main's alone, so float.am1's copy raises
    // nothing.
    if( gProgram.needSignal )
    {
        fprintf(outP, "#define C1_BRKCOPY\n");
    }
    // The conversions' copy carries its bank, wherever main's conversions
    // are.
    if( gBreakFiles[index].bit == BRK_FCONV )
    {
        fprintf(outP, "#undef C1_FCVBANK\n#define C1_FCVBANK 0%o\n", bankNumber(gFcvBreakBank));
    }
    while( fgets(line, sizeof(line), inP) )
    {
        textP = renameLabels(&gBreakLabels[index], line);
        // The control switch -fcontrol-fcvcopy-bank0 writes the copy's two
        // addresses with no bank, [__BfcL], so a copy above bank 0 reads
        // bank 0's words.
        // am1 would refuse a bank of 0, [__BfcL:0].
        if( gGenFcvCopyBank0 && (gBreakFiles[index].bit == BRK_FCONV) )
        {
            while( (cutP = strstr(textP, ":C1_FCVBANK]")) )
            {
                memmove(cutP, (cutP + 11), (strlen(cutP + 11) + 1));
            }
        }
        fputs(textP, outP);
    }
    if( gBreakFiles[index].bit == BRK_FCONV )
    {
        fprintf(outP, "#undef C1_FCVBANK\n#define C1_FCVBANK 0%o\n", bankNumber(gFcvBank));
    }
    if( gProgram.needSignal )
    {
        fprintf(outP, "#undef C1_BRKCOPY\n");
    }
    fclose(inP);
    return 0;
}

// Pastes the break level's copy of the conversions, for banks.c's writeBank
// when it placed the copy above bank 0.
// Returns nonzero when it cannot be read.
int
genPasteFcvBreakCopy(FILE *outP, const char *runtimeDirP)
{
int i;

    for( i = 0; gBreakFiles[i].fileP; i++ )
    {
        if( gBreakFiles[i].bit == BRK_FCONV )
        {
            return genPasteBreakCopy(outP, runtimeDirP, i, gBreakFiles[i].fileP);
        }
    }
    return 0;
}

// Writes the sequence break's fixed words in bank 0, 0 to 3, when the
// program has a handler.
// The break keeps AC, the PC and IO in 0 to 2 and runs 3, which goes to
// sbs.am1's __brk.
// Under sbs16 each channel with a handler has four such words, from 4 times
// its number, and goes to its routine (genWriteChannels).
// A program with a home bank puts nothing of its tape in bank 0, and
// sbs_on writes the way to __brk there (sbs.am1's __sbbrg).
void
genWriteBreakVector(FILE *outP)
{
int channel;

    if( !gProgram.handlerP || (gHomeBank > 0) )
    {
        return;
    }
    if( gProgram.sbs16 )
    {
        for( channel = 0; channel < SBS_CHANNELS; channel++ )
        {
            if( gProgram.channelsPP[channel] )
            {
                fprintf(outP, "%o/\n", (4 * channel));
                fprintf(outP, "    0                           // AC at channel %d's break\n", channel);
                fprintf(outP, "    0                           // the PC, extend mode and the overflow flag\n");
                fprintf(outP, "    0                           // IO at the break\n");
                fprintf(outP, "    jmp __brc%d\n", channel);
            }
        }
        return;
    }
    fprintf(outP, "0/\n");
    fprintf(outP, "    0                           // AC at the break\n");
    fprintf(outP, "    0                           // the PC, extend mode and the overflow flag\n");
    fprintf(outP, "    0                           // IO at the break\n");
    fprintf(outP, "    jmp __brk\n");
}

// Writes, for each channel with a handler, one line of a run-time routine,
// formatP with the channel's number.
static void
writeEachChannel(FILE *outP, const char *formatP)
{
int channel;

    for( channel = 0; channel < SBS_CHANNELS; channel++ )
    {
        if( gProgram.channelsPP[channel] )
        {
            fprintf(outP, formatP, channel);
        }
    }
}

// Writes the parts of a home bank's bridge under sbs16 that differ by
// channel.
// They are __brk, where the bridge comes for every channel, and __sbchs, which
// __sbbrg calls.
// Notes:
// - __brk stores nothing, since a higher channel can break in on it.
// - __sbchs never disables a channel the program has enabled, even for a
//   moment, since a device's request made then would be lost.
static void
writeHomeChannels(FILE *outP)
{
int channel;
int left;
int leave;

    left = 0;
    for( channel = 0; channel < SBS_CHANNELS; channel++ )
    {
        left += ( gProgram.channelsPP[channel] != NULL );
    }
    fprintf(outP, "\n// goes to the channel's routine, by the return address its jsp left in AC\n__brk,\n");
    if( left > 1 )
    {
        fprintf(outP, "    and [0177]\n");
    }
    for( channel = 0; channel < SBS_CHANNELS; channel++ )
    {
        if( gProgram.channelsPP[channel] )
        {
            left--;
            if( left > 0 )
            {
                fprintf(outP, "    sad [0%o]\n", ((4 * channel) + 4));
            }
            fprintf(outP, "    jmp __brc%d\n", channel);
        }
    }
    fprintf(outP, "\n// writes each channel's words in bank 0, and enables the channels the program\n");
    fprintf(outP, "// has enabled and no other, called via jsp with breaks off\n__sbchs,\n    dac __sbasr\n");
    fprintf(outP, "    lac [jsp __SBBRG]\n");
    for( channel = 0; channel < SBS_CHANNELS; channel++ )
    {
        if( gProgram.channelsPP[channel] )
        {
            fprintf(outP, "    dac i [0%o]\n", ((4 * channel) + 3));
        }
    }
    leave = 3;
    for( channel = 0; channel < SBS_CHANNELS; channel++ )
    {
        if( gProgram.channelsPP[channel] )
        {
            fprintf(outP, "    lac [jmp i 0%o]\n    dac i [__SBBRG + 0%o]\n", ((4 * channel) + 1), leave);
            leave++;
        }
    }
    for( channel = 0; channel < SBS_CHANNELS; channel++ )
    {
        if( !gProgram.channelsPP[channel] )
        {
            fprintf(outP, "    dsc 0%o\n", (unsigned)(channel << 6));
        }
        else if( channelsKept() )
        {
            fprintf(outP, "    lac __sbd%d\n    sza                         // skip if it is enabled\n    dsc 0%o\n", channel,
                    (unsigned)(channel << 6));
            fprintf(outP, "    sza i                       // skip if it is disabled\n    asc 0%o\n", (unsigned)(channel << 6));
        }
        else
        {
            fprintf(outP, "    asc 0%o\n", (unsigned)(channel << 6));
        }
    }
    fprintf(outP, "    jmp i __sbasr\n");
}

// Writes sbs.am1's channel routines under sbs16, after that file.
// They are each channel's __brc<n>, as sbs.am1's header has it, and the
// routines with a line for each channel, __sbasc, __sbagn and __sbfgt, and
// with a home bank __brk and __sbchs.
static void
genWriteChannels(FILE *outP)
{
FuncInfo *fnP;
int channel;
int leave;

    leave = 3;
    for( channel = 0; channel < SBS_CHANNELS; channel++ )
    {
        fnP = gProgram.channelsPP[channel];
        if( !fnP )
        {
            continue;
        }
        fprintf(outP, "\n// channel %d's breaks, by %s\n", channel, fnP->nameP);
        if( gProgram.breakOff )
        {
            fprintf(outP, "    isb 0%o\n__brh%d, nop\n", (unsigned)(channel << 6), channel);
        }
        fprintf(outP, "__brc%d,\n    lsm\n    jsp __brkin\n", channel);
        if( gProgram.multiBank && (fnP->bank != 0) )
        {
            fprintf(outP, "    jsp i [%s:%o]\n", fnP->labelP, bankNumber(fnP->bank));
        }
        else
        {
            fprintf(outP, "    jsp %s\n", fnP->labelP);
        }
        fprintf(outP, "#if defined(C1_SIGNAL) || defined(C1_LONGJMP)\n    jsp __brkout\n#endif\n");
        if( gHomeBank > 0 )
        {
            // The channels leave by the bridge's last words, in order.
            fprintf(outP, "    lio i [0%o]\n    lac i [0%o]\n    esm\n    jmp i [__SBBRG + 0%o]\n", ((4 * channel) + 2),
                    (4 * channel), leave);
            leave++;
        }
        else
        {
            fprintf(outP, "    lio 0%o\n    lac 0%o\n    esm\n    jmp i 0%o\n", ((4 * channel) + 2), (4 * channel),
                    ((4 * channel) + 1));
        }
    }
    fprintf(outP, "\n// enables each channel with a handler, called via jsp\n__sbasc,\n    dac __sbasr\n");
    for( channel = 0; channel < SBS_CHANNELS; channel++ )
    {
        if( gProgram.channelsPP[channel] )
        {
            fprintf(outP, "    asc 0%o\n", (unsigned)(channel << 6));
        }
    }
    if( channelsKept() )
    {
        writeEachChannel(outP, "    dzm __sbd%d\n");
    }
    fprintf(outP, "    jmp i __sbasr\n__sbasr, 0\n");
    if( channelsKept() )
    {
        writeEachChannel(outP, "__sbd%d, 0                       // not 0 while the program has it disabled\n");
    }
    if( gHomeBank > 0 )
    {
        writeHomeChannels(outP);
    }
    if( gProgram.breakOff )
    {
        fprintf(outP, "\n// asks again for each break noted, and forgets it, called via jsp with breaks off\n");
        fprintf(outP, "__sbagn,\n    dac __sbfgr\n");
        writeEachChannel(outP, "    xct __brh%d\n");
        fprintf(outP, "    jmp __sbfg1\n");
        fprintf(outP, "\n// forgets each break noted, called via jsp\n");
        fprintf(outP, "__sbfgt,\n    dac __sbfgr\n__sbfg1,\n    lac [nop]\n");
        writeEachChannel(outP, "    dac __brh%d\n");
        fprintf(outP, "    jmp i __sbfgr\n__sbfgr, 0\n");
    }
}

// The order genAll runs the passes in, by component, which Tarjan's search
// numbers callees first (callgraph.c).
// A function's callees outside its cycle have then had their passes.
// Within a component, and among functions with none, the order is the
// list's.
typedef struct PassAt
{
    FuncInfo *fnP;
    int index;                  // its place in the list
} PassAt;

// Compares two PassAt entries for qsort, by component, then by place in
// the list, returning -1, 0 or 1.
static int
passOrder(const void *aP, const void *bP)
{
const PassAt *xP;
const PassAt *yP;
int cx;
int cy;

    xP = aP;
    yP = bP;
    cx = ( (xP->fnP->component > 0)?xP->fnP->component:INT_MAX );
    cy = ( (yP->fnP->component > 0)?yP->fnP->component:INT_MAX );
    if( cx != cy )
    {
        return ( (cx < cy)?-1:1 );
    }
    return ( (xP->index < yP->index)?-1:((xP->index > yP->index)?1:0) );
}

// Generates fnP again from the start, naming the same words in the same
// order up to its first inlined call, with the calls inlineChoose chose
// written as their callees' bodies.
static void
genAgain(FuncInfo *fnP)
{
    layoutResetFunction(fnP);
    fnP->labelCount = 0;
    fnP->codeP = NULL;
    fnP->tablesP = NULL;
    fnP->tablesTailP = NULL;
    // Its calls were noted for the constant parameters the first time.
    gNoteOff = 1;
    genFunction(fnP);
    gNoteOff = 0;
}

// String literals as tails.

// Shares string literals' words above -O0, each literal whose text ends
// another's becoming that one's tail.
// Every instruction, jump table line and data word naming it names its
// root's address instead.
static void
genStringTails(void)
{
char text[512];
FuncInfo *fnP;
Insn *iP;
TextLine *lP;
IrTables *savedP;
const char *badP;
int tails;
int r;

    layoutStringsUnmerge();
    optCountsSet("(strings)", OPT_STRING_TAILS, 0);
    optCountsSet("(strings)", OPT_STRING_WORDS, 0);
    if( (gGenOpt == OPT_O0) || !gGenStrTails )
    {
        return;
    }
    // The data words are made first, so the literals only they name are
    // shared too.
    layoutStringsEnterData();
    if( layoutStringsMerge() == 0 )
    {
        return;
    }
    // A tail named in a form layoutTailText does not know keeps its words.
    // First every text is tried, so a tail named in an unknown form gets
    // its words back before any text names its root.
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !fnP->reachable || !fnP->defP || fnP->dropped )
        {
            continue;
        }
        for( iP = fnP->codeP; iP; iP = iP->nextP )
        {
            if( !iP->raw && iP->argP && (layoutTailText(iP->argP, text, sizeof(text), &badP) < 0) )
            {
                layoutStringOwn(badP);
            }
        }
        for( lP = fnP->tablesP; lP; lP = lP->nextP )
        {
            if( layoutTailText(lP->textP, text, sizeof(text), &badP) < 0 )
            {
                layoutStringOwn(badP);
            }
        }
    }
    layoutStringsTailData(0);
    layoutStringsTailData(1);
    savedP = irTables();
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !fnP->reachable || !fnP->defP || fnP->dropped )
        {
            continue;
        }
        irUseTables(fnP->irTablesP);
        for( iP = fnP->codeP; iP; iP = iP->nextP )
        {
            if( !iP->raw && iP->argP )
            {
                r = layoutTailText(iP->argP, text, sizeof(text), &badP);
                if( r > 0 )
                {
                    emitSetInsn(iP, iP->opP, treeStrdup(text));
                }
            }
        }
        for( lP = fnP->tablesP; lP; lP = lP->nextP )
        {
            if( layoutTailText(lP->textP, text, sizeof(text), &badP) > 0 )
            {
                lP->textP = treeStrdup(text);
            }
        }
    }
    irUseTables(savedP);
    optCountsSet("(strings)", OPT_STRING_WORDS, layoutStringsSaved(&tails));
    optCountsSet("(strings)", OPT_STRING_TAILS, tails);
}

// Forgets every function's code, before genAll generates it again.
// Each then names the same frame words as the first time, in the same
// order.
static void
genForget(void)
{
FuncInfo *fnP;

    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->reachable && fnP->defP )
        {
            layoutResetFunction(fnP);
            fnP->labelCount = 0;
            fnP->codeP = NULL;
            fnP->tablesP = NULL;
            fnP->tablesTailP = NULL;
        }
    }
}

// Generates every reachable function, its code in the order of the list,
// which fixes its literals' and static locals' labels.
// The passes run callees first, then the warnings.
// Returns nonzero on any error, which is reported.
int
genAll(void)
{
FuncInfo *fnP;
PassAt *orderP;
FuncInfo **membersPP;
int members;
int count;
int i;

    findEmptyRuns();
    progCallsReset();
    inlineReset();
    optFloatReset();
    gStaticPtrs = 0;
    count = 0;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->reachable && fnP->defP )
        {
            genFunction(fnP);
            count++;
        }
    }
    // The passes take nearly all of a compile's time, so a program its
    // words show too big for bank 0 is made for several banks before them.
    if( bankPlan() )
    {
        gProgram.multiBank = 1;
        if( gStaticPtrs > 0 )
        {
            // Code that goes through a static word serves bank 0 alone.
            genForget();
            return genAll();
        }
    }
    gGenAllowed = inlineAllowed();
    gGenFloatAllowed = optFloatAllowed();
    orderP = treeAlloc((size_t)(count + 1) * sizeof(PassAt));
    i = 0;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->reachable && fnP->defP )
        {
            orderP[i].fnP = fnP;
            orderP[i].index = i;
            i++;
        }
    }
    qsort(orderP, (size_t)count, sizeof(PassAt), passOrder);
    // Each component's members, then its summary, before any caller's
    // passes use it.
    progSummariesReset();
    membersPP = treeAlloc((size_t)(count + 1) * sizeof(FuncInfo *));
    members = 0;
    for( i = 0; i < count; i++ )
    {
        // The calls chosen for inlining, its callees' passes done, are
        // written by generating the function again.
        // Its size, after its passes, decides its callers'.
        if( (gErrorCount == 0) && inlineChoose(orderP[i].fnP) )
        {
            genAgain(orderP[i].fnP);
        }
        progConstDecide(orderP[i].fnP);
        genPasses(orderP[i].fnP);
        progConstDone(orderP[i].fnP);
        progSummaryOwn(orderP[i].fnP);
        inlineSized(orderP[i].fnP);
        membersPP[members++] = orderP[i].fnP;
        if( (i + 1 == count) || (orderP[i + 1].fnP->component != orderP[i].fnP->component) || (orderP[i].fnP->component <= 0) )
        {
            progSummaryJoin(membersPP, members);
            members = 0;
        }
    }
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->reachable && fnP->defP )
        {
            genWarnings(fnP);
        }
    }
    // A function whose every call is inlined has its code not written.
    inlineDrop();
    if( genBreakRename() )
    {
        return 1;
    }
    genStringTails();
    return ( gErrorCount > 0 );
}

// Notes an indirect through a static word that a pass made in the
// generation for bank 0, by opt.c's copy rename, as pointerWordOf notes
// the generator's.
// That code cannot be kept for several banks (genAgainForBanks).
void
genNoteStaticPtr(void)
{
    gStaticPtrs++;
}

// Leaves the program generated for several banks, where no static word is
// gone through by an indirect (pointerWordOf).
// Every reachable function is generated again, unless doing so would only
// make the same code.
// Returns nonzero on an error.
int
genAgainForBanks(void)
{
int same;

    // A generation made for several banks serves as it is, and so does one
    // for bank 0 that went through no static word.
    // The caller kept it unwritten, as the write's passes change it.
    // Its literals are named as that generation found them, before their
    // tails were merged, which may differ from a generation made with the
    // merges known by a word or so either way.
    // It is not the same when inlining has been turned on or off since, as
    // bankPlace does, unless it is now off and nothing was inlined.
    // The inline loads and stores of doubles are turned off in the same way.
    same = ( (gGenAllowed == inlineAllowed()) || (!inlineAllowed() && !inlineMade()) );
    same &= ( (gGenFloatAllowed == optFloatAllowed()) || (!optFloatAllowed() && !optFloatMade()) );
    if( same && (gProgram.multiBank || (gStaticPtrs == 0)) )
    {
        gProgram.multiBank = 1;
        return 0;
    }
    gProgram.multiBank = 1;
    genForget();
    return genAll();
}

// Generates every reachable function again, for bank 0 alone, after a
// generation for several banks that bank 0 may hold after all.
int
genAgainForZero(void)
{
    gProgram.multiBank = 0;
    genForget();
    return genAll();
}

// The jda entries.

// The functions that may take a jda entry, sorted by label, for the scans
// of every instruction's operand.
static FuncInfo **gJdaPP = NULL;
static int gJdaCount = 0;
static int *gJdaMergesP = NULL;     // [k]: gJdaPP[k]'s calls a jda takes

// Compares two functions for qsort by label, as strcmp does.
static int
jdaOrder(const void *aP, const void *bP)
{
    return strcmp((*(FuncInfo *const *)aP)->labelP, (*(FuncInfo *const *)bP)->labelP);
}

// Returns the index in gJdaPP of the function whose label is the len
// characters at nameP, or -1.
static int
jdaIndex(const char *nameP, size_t len)
{
int lo;
int hi;
int mid;
int c;

    lo = 0;
    hi = gJdaCount - 1;
    while( lo <= hi )
    {
        mid = (lo + hi) / 2;
        c = strncmp(gJdaPP[mid]->labelP, nameP, len);
        if( (c == 0) && (gJdaPP[mid]->labelP[len] != '\0') )
        {
            c = 1;
        }
        if( c == 0 )
        {
            return mid;
        }
        if( c < 0 )
        {
            lo = mid + 1;
        }
        else
        {
            hi = mid - 1;
        }
    }
    return -1;
}

// Returns the index in gJdaPP of the function the len characters at nameP
// name by its label, or by its break-level copy's, or -1.
// The copy's is genBreakRename's __Bc_x for c_x, with *copyP then set.
// The copy has the entry when the routine has it.
static int
jdaLookup(const char *nameP, size_t len, int *copyP)
{
char text[256];
int k;

    *copyP = 0;
    if( (k = jdaIndex(nameP, len)) >= 0 )
    {
        return k;
    }
    if( (len > 5) && (len < (sizeof(text) - 2)) && (strncmp(nameP, "__Bc_", 5) == 0) )
    {
        snprintf(text, sizeof(text), "c_%.*s", (int)(len - 5), (nameP + 5));
        k = jdaIndex(text, strlen(text));
        if( (k >= 0) && gJdaPP[k]->runtimeFileP )
        {
            *copyP = 1;
            return k;
        }
    }
    return -1;
}

// Returns the word calleeP's first parameter is stored in by a call of it,
// or with copy set of the break level's copy of it, where __x_p1 is
// renamed __Bx_p1.
static const char *
jdaParamWord(FuncInfo *calleeP, int copy)
{
const char *p1P;
char *textP;

    p1P = layoutParam(calleeP, 1);
    if( !copy )
    {
        return p1P;
    }
    textP = treeAlloc(strlen(p1P) + 4);
    sprintf(textP, "__B%s", (p1P + 2));
    return textP;
}

// Takes the jda entry from every function of gJdaPP the text names.
// One named anywhere but as the whole operand of a call or a tail call,
// such as in an __asm line, a jump table or an address, may be entered at
// its label.
static void
jdaDropNamed(const char *textP)
{
const char *pP;
const char *startP;
int copy;
int k;

    pP = textP;
    while( *pP )
    {
        if( amNameStart(*pP) )
        {
            startP = pP;
            while( amNameChar(*pP) )
            {
                pP++;
            }
            if( (k = jdaLookup(startP, (size_t)(pP - startP), &copy)) >= 0 )
            {
                gJdaPP[k]->jdaEntry = 0;
            }
        }
        else if( amNameChar(*pP) )
        {
            while( amNameChar(*pP) )
            {
                pP++;
            }
        }
        else
        {
            pP++;
        }
    }
}

// Returns nonzero for a call of a function, or a tail call's jmp to one,
// an instruction whose whole operand is the entry's label.
static int
jdaCallInsn(const Insn *iP)
{
    return ( iP->opP && iP->argP && !iP->raw
             && ((strcmp(iP->opP, "jsp") == 0) || ((iP->flags & INSN_TAIL) && (strcmp(iP->opP, "jmp") == 0))) );
}

// Returns the next instruction after iP that is not deleted or a comment,
// an instruction, a word or a label.
static Insn *
jdaNext(Insn *iP)
{
    for( iP = iP->nextP; iP && (iP->deleted || iP->commentP); iP = iP->nextP )
    {
    }
    return iP;
}

// Returns nonzero when the call iP of calleeP, in fnP's code, can be made
// one jda with lastP, the word before it, prevP the word before lastP.
// copy says the call is of the break level's copy of a run-time routine
// (jdaLookup).
static int
jdaMergeable(const FuncInfo *fnP, const Insn *iP, const FuncInfo *calleeP, const Insn *lastP, const Insn *prevP,
                        int labelSince, int copy)
{
const char *p1P;
int calleeBank;

    // lastP must be dac F<n>p1, with no label between them (labelSince 0).
    // prevP must be neither a skip, which would then skip the jda, nor an
    // __asm word.
    // Neither lastP nor the call can be KEEP.
    if( (iP->flags & INSN_TAIL) || !lastP || labelSince || lastP->raw || (lastP->flags & INSN_KEEP) || (iP->flags & INSN_KEEP) )
    {
        return 0;
    }
    if( (strcmp(lastP->opP, "dac") != 0) || !lastP->argP || (prevP && (prevP->isSkip || prevP->raw)) )
    {
        return 0;
    }
    // Caller and callee must be in one bank, the caller in no overlay,
    // since a jda reaches its target only in the bank it runs in.
    // A break level's copy is in bank 0 wherever main's routine is, except
    // the conversions', which is in the bank gFcvBreakBank names.
    if( copy )
    {
        calleeBank = 0;
        if( calleeP->runtimeFileP && (strcmp(calleeP->runtimeFileP, "fconv.am1") == 0) )
        {
            calleeBank = gFcvBreakBank;
        }
    }
    else
    {
        calleeBank = calleeP->bank;
    }
    if( (fnP->bank != calleeBank) || fnP->ovlP || fnP->copied )
    {
        return 0;
    }
    p1P = jdaParamWord((FuncInfo *)calleeP, copy);
    return ( strcmp(lastP->argP, p1P) == 0 );
}

// Finds the parts of fnP's entry as gen.c wrote it, its label (*labelPP),
// then dac F<n>r (*dacPP), and for a function whose address is taken, its
// pointer entry's lac F<n>r just before the label (*beforePP).
// Returns nonzero when found, or 0 when the entry is not so.
static int
jdaEntryParts(FuncInfo *fnP, Insn **labelPP, Insn **dacPP, Insn **beforePP)
{
Insn *iP;
Insn *labelP;
Insn *dacP;
Insn *beforeP;
char returnName[32];

    snprintf(returnName, sizeof(returnName), "F%dr", fnP->number);
    labelP = NULL;
    beforeP = NULL;
    for( iP = fnP->codeP; iP; iP = iP->nextP )
    {
        if( iP->deleted || iP->commentP )
        {
            continue;
        }
        if( !iP->opP && iP->labelP && (strcmp(iP->labelP, fnP->labelP) == 0) )
        {
            labelP = iP;
            break;
        }
        beforeP = ( iP->opP?iP:NULL );
    }
    if( !labelP )
    {
        return 0;
    }
    dacP = jdaNext(labelP);
    if( !dacP || !dacP->opP || dacP->raw || (strcmp(dacP->opP, "dac") != 0) || !dacP->argP || (strcmp(dacP->argP, returnName) != 0) )
    {
        return 0;
    }
    if( fnP->addrTaken
        && (!beforeP || beforeP->raw || (strcmp(beforeP->opP, "lac") != 0) || !beforeP->argP || (strcmp(beforeP->argP, returnName) != 0)) )
    {
        return 0;
    }
    *labelPP = labelP;
    *dacPP = dacP;
    *beforePP = beforeP;
    return 1;
}

// Returns nonzero when fnP's entry becomes a jda one, its code having the
// shape jdaEntryParts reads and its first parameter's word able to go to
// the entry (framesTakeWord).
// gain is the count of calls a jda would take.
static int
jdaTakeEntry(FuncInfo *fnP, int gain)
{
Insn *labelP;
Insn *dacP;
Insn *beforeP;

    // A run-time routine's word is in its source (gJdaRuntime).
    if( fnP->runtimeFileP )
    {
        return 1;
    }
    return ( jdaEntryParts(fnP, &labelP, &dacP, &beforeP) && framesTakeWord(fnP, layoutParam(fnP, 1), gain) );
}

// Writes fnP's jda entry, once every function's is decided, every label of
// its first parameter's word (framesEntryWord) after its label, then the
// word.
static void
jdaWriteEntry(FuncInfo *fnP)
{
Insn *labelP;
Insn *dacP;
Insn *beforeP;
Insn *afterP;
const FrameSlot *slotsP;
char *bodyP;
int count;
int k;

    // A run-time routine's entry is in its source, under the define
    // genWriteHeader writes.
    if( fnP->runtimeFileP )
    {
        return;
    }
    if( !jdaEntryParts(fnP, &labelP, &dacP, &beforeP) )
    {
        diagFatal("internal error: %s's jda entry lost its shape", fnP->labelP);
    }
    slotsP = framesEntryWord(fnP, layoutParam(fnP, 1), &count);
    afterP = labelP;
    for( k = 0; k < count; k++ )
    {
        emitLabelAfter(afterP, slotsP[k].labelP);
        afterP = afterP->nextP;
    }
    emitInsertAfter(afterP, "", "0");
    // The pointer entry jumps past the entry's dac, since it would
    // otherwise run into the word.
    // The jump costs 5 us and no word, against its lac F<n>r.
    if( fnP->addrTaken )
    {
        fnP->labelCount++;
        bodyP = treeAlloc(32);
        snprintf(bodyP, 32, "F%dL%d", fnP->number, fnP->labelCount);
        emitLabelAfter(dacP, bodyP);
        emitSetInsn(beforeP, "jmp", bodyP);
    }
}

// Scans every call of a function of gJdaPP whose entry is still to be a
// jda one (jdaEntry).
// With apply set, each call jdaMergeable allows becomes one jda and every
// other enters at c_f+01.
// Otherwise the calls are counted in gJdaMergesP[k].
static void
jdaScan(int apply)
{
FuncInfo *fnP;
FuncInfo *calleeP;
Insn *iP;
Insn *lastP;
Insn *prevP;
char *textP;
int labelSince;
int merged;
int copy;
int k;

    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !fnP->reachable || !fnP->codeP || fnP->dropped || fnP->runtimeFileP )
        {
            continue;
        }
        merged = 0;
        lastP = NULL;
        prevP = NULL;
        labelSince = 0;
        for( iP = fnP->codeP; iP; iP = iP->nextP )
        {
            if( iP->deleted || iP->commentP )
            {
                continue;
            }
            if( !iP->opP )
            {
                labelSince = 1;
                continue;
            }
            if( jdaCallInsn(iP) && ((k = jdaLookup(iP->argP, strlen(iP->argP), &copy)) >= 0) && gJdaPP[k]->jdaEntry )
            {
                calleeP = gJdaPP[k];
                if( jdaMergeable(fnP, iP, calleeP, lastP, prevP, labelSince, copy) )
                {
                    gJdaMergesP[k]++;
                    if( apply )
                    {
                        // dac F<n>p1 / jsp c_f becomes one jda, of c_f's
                        // copy, by its label, when the call is of the copy.
                        lastP->deleted = 1;
                        emitSetInsn(iP, "jda", iP->argP);
                        merged++;
                        lastP = prevP;
                        prevP = NULL;
                    }
                }
                else if( apply )
                {
                    textP = treeAlloc(strlen(iP->argP) + 8);
                    sprintf(textP, "%s+01", iP->argP);
                    emitSetInsn(iP, iP->opP, textP);
                }
            }
            prevP = lastP;
            lastP = iP;
            labelSince = 0;
        }
        if( apply && fnP->labelP )
        {
            optCountsSet(fnP->labelP, OPT_JDA_CALLS, (long)merged);
        }
    }
}

// Compares two functions for qsort in the order jdaTakeEntry is tried in,
// the most calls a jda takes first, then by label.
// Of two functions whose first parameters share a slot only the first
// moves it, at no cost, the other taking a separate word.
static int
jdaGainOrder(const void *aP, const void *bP)
{
int a;
int b;

    a = *(const int *)aP;
    b = *(const int *)bP;
    if( gJdaMergesP[a] != gJdaMergesP[b] )
    {
        return ( (gJdaMergesP[a] > gJdaMergesP[b])?-1:1 );
    }
    return ( (a < b)?-1:((a > b)?1:0) );
}

// Makes the jda entries, once the program is placed and its frames shared,
// on the code as it will be written.
// Each function that can take its first argument by jda does so, the most
// calls gained first.
void
genJdaEntries(void)
{
FuncInfo *fnP;
TextLine *lP;
Insn *iP;
int *orderP;
int copy;
int n;
int k;

    // A candidate is a function jdaCandidate allows, named only by calls
    // and tail calls, with at least one call a jda would take, and whose
    // entry jdaTakeEntry can make.
    // A run-time routine of gJdaRuntime is chosen the same way, its calls
    // in C scanned alike, the break level's copy's with them.
    // Its entry is in its source, under the define genWriteHeader writes,
    // so the header is written after this.
    // The counts are -opt-counts' jda-functions and jda-calls.
    n = 0;
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        fnP->jdaEntry = 0;
        fnP->slotMovedP = NULL;
        fnP->jdaWordMoved = 0;
        fnP->jdaSplit = 0;
        if( fnP->reachable && fnP->labelP )
        {
            optCountsSet(fnP->labelP, OPT_JDA_FUNCS, 0L);
            optCountsSet(fnP->labelP, OPT_JDA_CALLS, 0L);
        }
        if( fnP->reachable && (fnP->runtimeFileP || (fnP->defP && fnP->codeP)) && jdaCandidate(fnP) )
        {
            fnP->jdaEntry = 1;
            n++;
        }
    }
    gJdaCount = 0;
    if( n == 0 )
    {
        return;
    }
    gJdaPP = treeAlloc((size_t)(n + 1) * sizeof(FuncInfo *));
    gJdaMergesP = treeAlloc((size_t)(n + 1) * sizeof(int));
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->jdaEntry )
        {
            gJdaPP[gJdaCount++] = fnP;
        }
    }
    qsort(gJdaPP, (size_t)gJdaCount, sizeof(FuncInfo *), jdaOrder);

    // A function named other than by a call keeps its entry.
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !fnP->reachable || !fnP->codeP || fnP->dropped )
        {
            continue;
        }
        for( iP = fnP->codeP; iP; iP = iP->nextP )
        {
            if( iP->deleted || iP->commentP )
            {
                continue;
            }
            if( iP->raw )
            {
                jdaDropNamed(iP->opP);
            }
            else if( iP->argP && !(jdaCallInsn(iP) && (jdaLookup(iP->argP, strlen(iP->argP), &copy) >= 0)) )
            {
                jdaDropNamed(iP->argP);
            }
        }
        for( lP = fnP->tablesP; lP; lP = lP->nextP )
        {
            jdaDropNamed(lP->textP);
        }
    }

    // The entries are decided first, the most calls gained first, and then
    // the calls.
    // A function whose parameter takes a separate word (framesTakeWord)
    // pays that word with its first merged call, so no entry costs a word
    // or a microsecond.
    jdaScan(0);
    orderP = treeAlloc((size_t)(gJdaCount + 1) * sizeof(int));
    for( k = 0; k < gJdaCount; k++ )
    {
        orderP[k] = k;
    }
    qsort(orderP, (size_t)gJdaCount, sizeof(int), jdaGainOrder);
    for( k = 0; k < gJdaCount; k++ )
    {
        fnP = gJdaPP[orderP[k]];
        if( fnP->jdaEntry )
        {
            fnP->jdaEntry = ( (gJdaMergesP[orderP[k]] > 0) && jdaTakeEntry(fnP, gJdaMergesP[orderP[k]]) );
            optCountsSet(fnP->labelP, OPT_JDA_FUNCS, fnP->jdaEntry?1L:0L);
        }
    }
    // The entries are written once all are decided.
    for( k = 0; k < gJdaCount; k++ )
    {
        if( gJdaPP[k]->jdaEntry )
        {
            jdaWriteEntry(gJdaPP[k]);
        }
    }
    for( k = 0; k < gJdaCount; k++ )
    {
        gJdaMergesP[k] = 0;
    }
    // Each call whose last word before the jsp is the dac of the argument,
    // in the same bank, with no label between and no skip before the dac,
    // becomes one jda, a word and 5 us less.
    // Every other call and tail call enters after the word (c_f+01), at no
    // extra cost, the word holding what the parameter's slot held.
    jdaScan(1);
}

static void genWriteDeviceHeader(FILE *outP);

// Returns nonzero when the function with this label is reached from main.
static int
genReaches(const char *labelP)
{
FuncInfo *fnP;

    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->reachable && (strcmp(fnP->labelP, labelP) == 0) )
        {
            return 1;
        }
    }
    return 0;
}

// Returns the data word with this label when it is reached, or NULL.
static DataInfo *
genReachedData(const char *labelP)
{
DataInfo *dP;

    for( dP = gProgram.dataP; dP; dP = dP->nextP )
    {
        if( dP->reachable && (strcmp(dP->labelP, labelP) == 0) )
        {
            return dP;
        }
    }
    return NULL;
}

// Returns a label of bank bank as a value written in bank 0, or in the home
// bank, its full address.
// A bank 0 label is itself.
static const char *
fullText(const char *labelP, int bank)
{
char *textP;
size_t size;

    if( !gProgram.multiBank || (bank == 0) )
    {
        return bankHomeText(labelP);
    }
    size = strlen(labelP) + 16;
    textP = treeAlloc(size);
    snprintf(textP, size, "%s:%o", labelP, bankNumber(bank));
    return textP;
}

// Writes #define NAME as the reached data word's address, by its full
// address when the word is outside bank 0.
// It writes nothing when the word is not reached.
static void
genWriteDataDefine(FILE *outP, const char *nameP, const char *labelP)
{
DataInfo *dP;

    dP = genReachedData(labelP);
    if( !dP )
    {
        return;
    }
    fprintf(outP, "#define %s %s\n", nameP, fullText(dP->labelP, dP->bank));
}

// A run-time entry and the name of the section that holds it.
typedef struct SectEntry
{
    const char *labelP;
    const char *defineP;
} SectEntry;

// long.am1's entries, each with the name of the section that holds it.
// __lrem is left out, since gProgram.needLrem writes C1_LREM at every
// level.
static const SectEntry gLongEntries[] =
{
    { "__ladd", "C1_LADD" },
    { "__lsub", "C1_LSUB" },
    { "__lneg", "C1_LNEG" },
    { "__lnz", "C1_LNZ" },
    { "__luadd", "C1_LUADD" },
    { "__lusub", "C1_LUSUB" },
    { "__luneg", "C1_LUNEG" },
    { "__lu", "C1_LU" },
    { "__lucmp", "C1_LUCMP" },
    { "__lushl", "C1_LUSHL" },
    { "__lushr", "C1_LUSHR" },
    { "__lumul", "C1_LUMUL" },
    { "__ludiv", "C1_LUDIV" },
    { "__lumod", "C1_LUMOD" },
    { "__lcmp", "C1_LCMP" },
    { "__lshl", "C1_LSHL" },
    { "__lshr", "C1_LSHR" },
    { "__lmul", "C1_LMUL" },
    { "__ldiv", "C1_LDIV" },
    { "__lmod", "C1_LMOD" },
    { "__ludivs", "C1_LUDIVS" },
    { "__lumods", "C1_LUMODS" },
    { "__ldivs", "C1_LDIVS" },
    { "__lmods", "C1_LMODS" },
    { NULL, NULL }
};

// float.am1's operation entries, each with the name of the section that
// holds it, those taking FB and those taking the double at A.
static const SectEntry gFloatOpEntries[] =
{
    { "__fadd", "C1_FOADD" },
    { "__fsub", "C1_FOSUB" },
    { "__frsb", "C1_FORSB" },
    { "__fcmp", "C1_FOCMP" },
    { "__fmul", "C1_FOMUL" },
    { "__fquo", "C1_FOQUO" },
    { "__frqu", "C1_FORQU" },
    { "__faddm", "C1_FMADD" },
    { "__fsubm", "C1_FMSUB" },
    { "__frsbm", "C1_FMRSB" },
    { "__fcmpm", "C1_FMCMP" },
    { "__fmulm", "C1_FMMUL" },
    { "__fquom", "C1_FMQUO" },
    { "__frqum", "C1_FMRQU" },
    { "__faddi", "C1_FIADD" },
    { "__fsubi", "C1_FISUB" },
    { "__frsbi", "C1_FIRSB" },
    { "__fcmpi", "C1_FICMP" },
    { "__fmuli", "C1_FIMUL" },
    { "__fquoi", "C1_FIQUO" },
    { "__frqui", "C1_FIRQU" },
    { NULL, NULL }
};

// float.am1's loads, stores, __fneg and __fzro, read as gFloatOpEntries
// are, under C1_FGSECT.
// float.am1 derives its shared parts' defines from them.
static const SectEntry gFloatLdEntries[] =
{
    { "__fld", "C1_FLD" },
    { "__fldi", "C1_FLDI" },
    { "__flb", "C1_FLB" },
    { "__flbi", "C1_FLBI" },
    { "__fst", "C1_FST" },
    { "__fsti", "C1_FSTI" },
    { "__fneg", "C1_FNEG" },
    { "__fzro", "C1_FZRO" },
    { NULL, NULL }
};

// float.am1's entries within the float format's and the conversions'
// sections, and __fone, under C1_FG2.
static const SectEntry gFloatG2Entries[] =
{
    { "__ffld", "C1_FFLD" },
    { "__ffldi", "C1_FFLDI" },
    { "__fflb", "C1_FFLB" },
    { "__fflbi", "C1_FFLBI" },
    { "__ffst", "C1_FFST" },
    { "__ffsti", "C1_FFSTI" },
    { "__frnd", "C1_FRND" },
    { "__fitof", "C1_FITOF" },
    { "__fltof", "C1_FLTOF" },
    { "__fftoi", "C1_FFTOI" },
    { "__fftol", "C1_FFTOL" },
    { "__fone", "C1_FONE" },
    { NULL, NULL }
};

// Returns nonzero, above -O0 unless -fno-rt-sect, when the console's, DCS2's,
// the typewriter's and fconv.am1's halves, float.am1's shared parts and the
// sections are linked by what the written code names.
static int
rtSectOn(void)
{
    return ( (gGenOpt != OPT_O0) && gGenRtSect );
}

// Writes C1_FCVSECT and a define for each half of fconv.am1 the call graph
// reached, the read half for strtod's family and the write half for printf's
// %e, %f and %g, or nothing where the unit is assembled whole.
void
genFconvDefines(FILE *outP)
{
    if( !rtSectOn() )
    {
        return;
    }
    fprintf(outP, "#define C1_FCVSECT\n");
    if( gProgram.needFloat & FL_CVRD )
    {
        fprintf(outP, "#define C1_FCVRD\n");
    }
    if( gProgram.needFloat & FL_CVWR )
    {
        fprintf(outP, "#define C1_FCVWR\n");
    }
}

// Marks in usedP each entry of entriesP the text names, as a name standing
// alone, __ladd but not __laddx.
// The break level's copy, __Bladd, counts as the entry it copies.
static void
entriesIn(const char *textP, const SectEntry *entriesP, unsigned char *usedP)
{
const char *pP;
const char *nameP;
size_t len;
int i;

    if( !textP )
    {
        return;
    }
    for( pP = textP; *pP; )
    {
        if( !amNameStart(*pP) || ((pP > textP) && amNameChar(pP[-1])) )
        {
            pP++;
            continue;
        }
        for( len = 1; amNameChar(pP[len]); len++ )
        {
        }
        nameP = pP;
        if( (len > 3) && (strncmp(nameP, "__B", 3) == 0) )
        {
            // __Bladd is __ladd, so it is compared from its "l" with "__"
            // put back.
            for( i = 0; entriesP[i].labelP; i++ )
            {
                if( ((len - 1) == strlen(entriesP[i].labelP)) && (strncmp(nameP + 3, entriesP[i].labelP + 2, len - 3) == 0) )
                {
                    usedP[i] = 1;
                }
            }
        }
        for( i = 0; entriesP[i].labelP; i++ )
        {
            if( (len == strlen(entriesP[i].labelP)) && (strncmp(nameP, entriesP[i].labelP, len) == 0) )
            {
                usedP[i] = 1;
            }
        }
        pP += len;
    }
}

// Returns nonzero when fnP's code is read for the run-time's sections.
// It is read when reachable and, with the sections on, not dropped, since a
// dropped function's code is never written (inlineDrop).
static int
sectReads(const FuncInfo *fnP)
{
    if( !fnP->reachable )
    {
        return 0;
    }
    if( rtSectOn() && fnP->dropped )
    {
        return 0;
    }
    return 1;
}

// Writes the define sectP and the section name of each entry of entriesP
// the finished code names, so the run-time file assembles only those
// entries and what they reach (long.am1's C1_LSECT, float.am1's C1_FSECT).
// The code is read as it will be written, after every pass, so an entry a
// pass removed or renamed is judged by what is left.
// An __asm line is read as its text.
static void
genWriteSections(FILE *outP, const char *sectP, const SectEntry *entriesP)
{
unsigned char used[32];
FuncInfo *fnP;
Insn *iP;
int i;

    memset(used, 0, sizeof(used));
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !sectReads(fnP) )
        {
            continue;
        }
        for( iP = fnP->codeP; iP; iP = iP->nextP )
        {
            if( iP->deleted )
            {
                continue;
            }
            entriesIn(iP->opP, entriesP, used);
            entriesIn(iP->argP, entriesP, used);
        }
    }
    fprintf(outP, "#define %s\n", sectP);
    for( i = 0; entriesP[i].labelP; i++ )
    {
        if( used[i] )
        {
            fprintf(outP, "#define %s\n", entriesP[i].defineP);
        }
    }
}

// float.am1's entries in the sections that code generation sets (FL_), each
// with its flag in gFloatFlBits.
// An entry in two sections names both flags.
static const SectEntry gFloatFlEntries[] =
{
    { "__fmul", "" }, { "__fmulm", "" }, { "__fmuli", "" },
    { "__fquo", "" }, { "__frqu", "" }, { "__fquom", "" }, { "__frqum", "" },
    { "__fquoi", "" }, { "__frqui", "" },
    { "__ffld", "" }, { "__ffldi", "" }, { "__fflb", "" }, { "__fflbi", "" },
    { "__ffst", "" }, { "__ffsti", "" }, { "__frnd", "" },
    { "__fltou", "" }, { "__fltof", "" }, { "__fitof", "" },
    { "__fftoul", "" }, { "__fftol", "" }, { "__fftoi", "" },
    { "__fftou", "" },
    { NULL, NULL }
};
static const int gFloatFlBits[] =
{
    FL_MUL, FL_MUL, FL_MUL,
    FL_DIV, FL_DIV, FL_DIV, FL_DIV,
    FL_DIV, FL_DIV,
    FL_F27, FL_F27, FL_F27, FL_F27,
    FL_F27, FL_F27, FL_F27,
    (FL_FROMI | FL_FROMUL), FL_FROMI, FL_FROMI,
    (FL_TOI | FL_TOUL), FL_TOI, FL_TOI,
    FL_TOU
};

// Returns needFloat less each section of gFloatFlBits that no code read for
// the sections names, when the sections are on.
// Notes:
// - A section is set as the code is generated, so a call that a later pass
//   removed, or a dropped function's call, would otherwise keep it.
static int
floatSectionsWritten(void)
{
unsigned char used[32];
FuncInfo *fnP;
Insn *iP;
int all;
int keep;
int i;

    if( !rtSectOn() )
    {
        return gProgram.needFloat;
    }
    memset(used, 0, sizeof(used));
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !sectReads(fnP) )
        {
            continue;
        }
        for( iP = fnP->codeP; iP; iP = iP->nextP )
        {
            if( iP->deleted )
            {
                continue;
            }
            entriesIn(iP->opP, gFloatFlEntries, used);
            entriesIn(iP->argP, gFloatFlEntries, used);
        }
    }
    all = 0;
    keep = 0;
    for( i = 0; gFloatFlEntries[i].labelP; i++ )
    {
        all |= gFloatFlBits[i];
        if( used[i] )
        {
            keep |= gFloatFlBits[i];
        }
    }
    return ( gProgram.needFloat & (~all | keep) );
}

// Returns nonzero when the function labelP is reached.
// With the sections on, a run-time entry, having no definition, is reached
// only when code read for the sections names it, or when its address is
// taken.
static int
rtNamed(const char *labelP)
{
SectEntry one[2];
unsigned char used[32];
FuncInfo *fnP;
Insn *iP;

    if( !rtSectOn() )
    {
        return genReaches(labelP);
    }
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( strcmp(fnP->labelP, labelP) == 0 )
        {
            break;
        }
    }
    if( !fnP || !fnP->reachable )
    {
        return 0;
    }
    if( fnP->defP )
    {
        return 1;
    }
    // When the entry's address is taken, in code or in a data initializer,
    // its pointer entry (genWritePtrEntries) names it and its parameter
    // words.
    // This scan does not read the pointer entry.
    if( fnP->addrTaken )
    {
        return 1;
    }
    one[0].labelP = labelP;
    one[0].defineP = "";
    one[1].labelP = NULL;
    one[1].defineP = NULL;
    memset(used, 0, sizeof(used));
    for( fnP = gProgram.funcsP; fnP && !used[0]; fnP = fnP->nextP )
    {
        if( !sectReads(fnP) )
        {
            continue;
        }
        for( iP = fnP->codeP; iP && !used[0]; iP = iP->nextP )
        {
            if( iP->deleted )
            {
                continue;
            }
            entriesIn(iP->opP, one, used);
            entriesIn(iP->argP, one, used);
        }
    }
    return used[0];
}

// Writes the run-time's section define defineP when the sections are off,
// or when one of the labels l1P to l3P is reached.
// l2P and l3P are NULL when absent.
static void
rtSectDefine(FILE *outP, const char *defineP, const char *l1P, const char *l2P, const char *l3P)
{
    if( !rtSectOn() || rtNamed(l1P) || (l2P && rtNamed(l2P)) || (l3P && rtNamed(l3P)) )
    {
        fprintf(outP, "#define %s\n", defineP);
    }
}

// Writes the program's title, the generator's line and the run-time's
// configuration, as #defines the run-time sources test.
void
genWriteHeader(FILE *outP, const char *titleP)
{
FuncInfo *fnP;
DataInfo *dP;

    // am1 takes the first line as the program's title.
    fprintf(outP, "%s\n", titleP);
    fprintf(outP, "// Generated by c1, the C cross compiler for the PDP-1.\n");
    if( gHomeBank > 0 )
    {
        fprintf(outP, "#define C1_HOMEBANK 0%o\n", gHomeBank);
    }
    if( gProgram.needConsole )
    {
        static const char *const startNames[] = { "AUTO", "PUNCH", "TTY", "DCS" };

        // A console that may start on DCS2 needs it whether or not the
        // program ever names it.
        if( (gGenConsole == CONS_AUTO) || (gGenConsole == CONS_DCS) )
        {
            gProgram.needDcs = 1;
        }
        fprintf(outP, "#define C1_CONSOLE\n");
        fprintf(outP, "#define C1_CONS_%s\n", startNames[gGenConsole]);
        // console.am1's read half, its switches and its block write's
        // entries, each where it is reached.
        // devio.am1's __c1_ttyget calls __c1_getc, and dcs.am1's
        // console_auto jumps to console_tty.
        rtSectDefine(outP, "C1_CONGETC", "c___c1_getc", "c___c1_ttyget", NULL);
        rtSectDefine(outP, "C1_CONPUNCH", "c_console_punch", NULL, NULL);
        rtSectDefine(outP, "C1_CONTTY", "c_console_tty", gProgram.needDcs ? "c_console_auto" : NULL, NULL);
        rtSectDefine(outP, "C1_CONWHICH", "c_console_which", NULL, NULL);
        rtSectDefine(outP, "C1_CONWRC", "c_console_write", NULL, NULL);
        rtSectDefine(outP, "C1_CONRUN", "c___c1_conrun", NULL, NULL);
        // Only a program that reads the console clears program flag 1 at
        // the start, so every other program's tape stays as it was.
        // console_ready and console_getc read sense switch 3 as
        // __c1_getc does.
        // Each is tested by rtNamed, as are the read halves they call, so a
        // call left only in dropped code links none of them.
        // devio.am1's __c1_ttyget calls __c1_getc, which the written code
        // need not name, so __c1_ttyget is tested also, as for C1_CONGETC.
        if( rtNamed("c___c1_getc") || rtNamed("c___c1_ttyget") || rtNamed("c_console_ready")
            || rtNamed("c_console_getc") )
        {
            fprintf(outP, "#define C1_GETC\n");
            // The read waits test the alarm (signal.am1's __c1_alwait).
            // -fcontrol-no-alarm-wait drops the test, for a control leg.
            if( gProgram.needAlarm && !gGenNoAlarmWait )
            {
                fprintf(outP, "#define C1_ALWAIT\n");
            }
        }
        if( gProgram.needDcs )
        {
            fprintf(outP, "#define C1_DCS\n");
            // -fcontrol-dcsput-blind's fault makes __dcsput ignore a failed
            // send.
            if( gGenDcsPutBlind )
            {
                fprintf(outP, "#define C1_CTL_DCSPUT_BLIND\n");
            }
        }
        // dcs.am1's public entries, each linked only when reached.
        // console_getc calls __dcsget, whose C1_DCSGET is tested by rtNamed,
        // so these are tested the same way.
        // Otherwise a call left only in dropped code would link console_getc
        // without __dcsget.
        if( rtNamed("c_console_ready") )
        {
            fprintf(outP, "#define C1_CONSRDY\n");
        }
        if( rtNamed("c_console_getc") )
        {
            fprintf(outP, "#define C1_CONSGETC\n");
        }
        // dcs.am1's read half, __dcsget, and its switches, each where it
        // is reached.
        // console.am1's __c1_getc, reached itself or by devio.am1's
        // __c1_ttyget, calls __dcsget, as console_getc does.
        // console_auto jumps to console_dcs.
        if( gProgram.needDcs )
        {
            rtSectDefine(outP, "C1_DCSGET", "c___c1_getc", "c___c1_ttyget", "c_console_getc");
            rtSectDefine(outP, "C1_CONDCS", "c_console_dcs", "c_console_auto", NULL);
            rtSectDefine(outP, "C1_CONAUTO", "c_console_auto", NULL, NULL);
        }
        // console.am1's block write, console_write and the library's
        // __c1_conrun sharing one loop.
        if( genReaches("c_console_write") || genReaches("c___c1_conrun") )
        {
            fprintf(outP, "#define C1_CONWRITE\n");
        }
        // A console write looks for a ^C in a program whose console may be
        // the typewriter or DCS2 and that does not reach console_getc,
        // which reads ^C as data under the curses' raw.
        // A "dcs" stream on line 0 reads a char a write held first (fd.c's
        // dcsGet).
        // The console's choices are read, not needDcs, which a "dcs"
        // stream alone sets in a program whose console stays the punch.
        // -fcontrol-intrwrite= breaks it on purpose, for control legs only.
        if( (gGenIntrWriteCtl != INTRW_CTL_OFF)
            && ((gGenIntrWriteCtl == INTRW_CTL_ALL) || !genReaches("c_console_getc"))
            && ((gGenConsole != CONS_PUNCH) || genReaches("c_console_dcs") || genReaches("c_console_tty")
                || genReaches("c_console_auto")) )
        {
            fprintf(outP, "#define C1_INTRW\n");
            if( gGenIntrWriteCtl == INTRW_CTL_DROP )
            {
                fprintf(outP, "#define C1_CTL_IWDROP\n");
            }
        }
    }
    if( gProgram.needFault )
    {
        fprintf(outP, "#define C1_FAULT\n");
    }
    // The recursion stack (stack.am1), its first word and the word after
    // its last, by full address.
    // In bank 0 it runs from the label __stack, after bank 0's words, to
    // the read-in loader, or to the drum text's window (bankZeroEnd).
    if( gProgram.recursive )
    {
        fprintf(outP, "#define C1_STACK\n");
        if( gProgram.stackFirst >= 0 )
        {
            fprintf(outP, "#define C1_STFIRST 0%o\n#define C1_STEND 0%o\n", gProgram.stackFirst,
                    (gProgram.stackFirst + gProgram.stackSize));
        }
        else
        {
            fprintf(outP, "#define C1_STFIRST %s\n#define C1_STEND 0%o\n", bankHomeText("__stack"),
                    ((gHomeBank << 12) + bankZeroEnd()));
        }
        if( gGenStackCheck )
        {
            fprintf(outP, "#define C1_STACKCHECK\n");
            // __schk is linked only where an activation block is reserved,
            // so every other program's tape stays as it was.
            if( genBlockReserved() )
            {
                fprintf(outP, "#define C1_SCHK\n");
            }
        }
    }
    if( gGenRestartable )
    {
        fprintf(outP, "#define C1_RESTART\n");
    }
    // The sections of float.am1 the program uses.
    if( gProgram.needFloat )
    {
        // Its operation entries the code calls, above -O0 (floatFb).
        if( floatFb() )
        {
            genWriteSections(outP, "C1_FSECT", gFloatOpEntries);
            // The loads, stores and the entries within the sections, and
            // with them the shared parts float.am1 derives.
            if( rtSectOn() )
            {
                genWriteSections(outP, "C1_FGSECT", gFloatLdEntries);
                genWriteSections(outP, "C1_FG2", gFloatG2Entries);
            }
        }
        if( floatSectionsWritten() & FL_MUL )
        {
            fprintf(outP, "#define C1_FMUL\n");
        }
        if( floatSectionsWritten() & FL_DIV )
        {
            fprintf(outP, "#define C1_FDIV\n");
        }
        if( floatSectionsWritten() & FL_F27 )
        {
            fprintf(outP, "#define C1_F27\n");
        }
        if( floatSectionsWritten() & FL_FROMI )
        {
            fprintf(outP, "#define C1_FFROMI\n");
        }
        if( floatSectionsWritten() & FL_TOI )
        {
            fprintf(outP, "#define C1_FTOI\n");
        }
        if( floatSectionsWritten() & FL_TOU )
        {
            fprintf(outP, "#define C1_FTOU\n");
        }
        if( floatSectionsWritten() & FL_FROMUL )
        {
            fprintf(outP, "#define C1_FFROMUL\n");
        }
        if( floatSectionsWritten() & FL_TOUL )
        {
            fprintf(outP, "#define C1_FTOUL\n");
        }
        // fconv.am1's bank, which its two addresses used as values carry.
        if( gProgram.needFloat & FL_CONV )
        {
            fprintf(outP, "#define C1_FCVBANK 0%o\n", bankNumber(gFcvBank));
            genFconvDefines(outP);
        }
        // -fpcheck's stops, C1_FPJ for their code and C1_FPCHECK for each
        // condition's stop at once.
        // A program with signals gets no C1_FPCHECK, since __fret raises
        // SIGFPE first and stops only under SIG_DFL.
        if( gGenFpCheck )
        {
            fprintf(outP, "#define C1_FPJ\n");
            if( !gProgram.needSignal )
            {
                fprintf(outP, "#define C1_FPCHECK\n");
            }
        }
        // <fenv.h>'s flags, Lib/fenv.c's __c1_fexc, by its full address,
        // when the program reaches it.
        // Under -fpcheck every condition stops instead, so none is raised,
        // unless a handler may take it.
        dP = genReachedData("c___c1_fexc");
        if( dP && (!gGenFpCheck || gProgram.needSignal) )
        {
            fprintf(outP, "#define C1_FENV %s\n", fullText(dP->labelP, dP->bank));
        }
    }
    if( gProgram.needExit )
    {
        fprintf(outP, "#define C1_EXIT\n");
    }
    // errno by its full address, when the program links it, for IO at the
    // final halt (crt0.am1's and fault.am1's).
    // Without it IO is 0 there.
    dP = genReachedData("c_errno");
    if( dP )
    {
        fprintf(outP, "#define C1_ERRNO %s\n", fullText(dP->labelP, dP->bank));
    }
    // stdout and stderr by their full addresses, in a program that reaches
    // freopen, the one call that moves them, so the start-up code sets their
    // descriptors at every start.
    // The console's word that a ^C at a write is data (termios.c's
    // __c1_tiointr), by its full address, for console.am1's write check.
    // Nothing is written when tcsetattr is not reached.
    genWriteDataDefine(outP, "C1_TIOINTR", "c___c1_tiointr");
    if( genReaches("c_freopen") )
    {
        genWriteDataDefine(outP, "C1_STDOUT", "c___c1_stdout");
        genWriteDataDefine(outP, "C1_STDERR", "c___c1_stderr");
    }
    if( gProgram.needAbort )
    {
        fprintf(outP, "#define C1_ABORT\n");
    }
    if( gProgram.needHeapFault )
    {
        fprintf(outP, "#define C1_HEAPFAULT\n");
    }
    // Signals' raise points and the handlers' dispatch, which reads the
    // dispositions, Lib/signal.c's __c1_sigdisp, by its full address.
    // Then raise's fault.
    if( gProgram.needSignal )
    {
        fprintf(outP, "#define C1_SIGNAL\n");
        dP = genReachedData("c___c1_sigdisp");
        if( dP )
        {
            fprintf(outP, "#define C1_SIGDISP %s\n", fullText(dP->labelP, dP->bank));
        }
    }
    if( gProgram.needSigDie )
    {
        fprintf(outP, "#define C1_SIGDIE\n");
    }
    // The alarm, in signal.am1 with raise's dispatch.
    if( gProgram.needAlarm )
    {
        fprintf(outP, "#define C1_ALARM\n");
        // Its time left, only for the timed waits that reach it.
        if( genReaches("c___c1_alleft") )
        {
            fprintf(outP, "#define C1_ALLEFT\n");
        }
    }
    // setjmp.am1's longjmp, only where it is reached.
    // With it come the tags on the recursion stack (stack.am1), and the
    // deliberate faults that leave out its walk or its store of ovActive.
    if( genStackTagged() )
    {
        fprintf(outP, "#define C1_LONGJMP\n");
        // __stag, which stores a block's tag, likewise only where
        // a block is reserved.
        if( genBlockReserved() )
        {
            fprintf(outP, "#define C1_STAG\n");
        }
        if( gGenNoTagPops )
        {
            fprintf(outP, "#define C1_LJNOPOP\n");
        }
        if( gGenNoOvActive )
        {
            fprintf(outP, "#define C1_LJNOOV\n");
        }
        if( gGenNoSigAct )
        {
            fprintf(outP, "#define C1_LJNOSIG\n");
        }
    }
    // atexit's functions, which the start-up code runs at main's return and
    // at exit through the library's __c1_atexitrun, by its full address
    // when it is outside bank 0.
    fnP = gProgram.atexitP;
    if( fnP )
    {
        if( gProgram.multiBank && (fnP->bank != 0) )
        {
            fprintf(outP, "#define C1_FARATEXIT\n#define C1_ATEXIT %s:%o\n", fnP->labelP, bankNumber(fnP->bank));
        }
        else
        {
            fprintf(outP, "#define C1_ATEXIT %s\n", fnP->labelP);
        }
    }
    // For main with its command line, the start-up code calls the
    // library's __c1_argsmain in its place, by its full address when it
    // is outside bank 0.
    fnP = gProgram.argsP;
    if( fnP )
    {
        if( gProgram.multiBank && (fnP->bank != 0) )
        {
            fprintf(outP, "#define C1_FARARGS\n#define C1_ARGS %s:%o\n", fnP->labelP, bankNumber(fnP->bank));
        }
        else
        {
            fprintf(outP, "#define C1_ARGS %s\n", fnP->labelP);
        }
    }
    // The BBN clock is enabled at the start when its counter is read, the
    // alarm's included, and clock's start taken by the library's
    // __c1_clockstart, by its full address when it is outside bank 0.
    if( genReaches("c_clock") || genReaches("c_clk_ms") || gProgram.needAlarm )
    {
        fprintf(outP, "#define C1_CLOCKON\n");
    }
    fnP = gProgram.clockP;
    if( fnP )
    {
        if( gProgram.multiBank && (fnP->bank != 0) )
        {
            fprintf(outP, "#define C1_FARCLOCK\n#define C1_CLOCK %s:%o\n", fnP->labelP, bankNumber(fnP->bank));
        }
        else
        {
            fprintf(outP, "#define C1_CLOCK %s\n", fnP->labelP);
        }
    }
    // The functions #pragma atstart names, which the start-up code calls
    // through __atstrt (genWriteAtStart).
    if( gProgram.atStartCount > 0 )
    {
        fprintf(outP, "#define C1_ATSTART\n");
    }
    // long.am1's unsigned routines.
    if( gProgram.needLong && gProgram.needULong )
    {
        fprintf(outP, "#define C1_ULONG\n");
    }
    // long.am1's __lrem, a long's % sharing a /.
    if( gProgram.needLong && gProgram.needLrem )
    {
        fprintf(outP, "#define C1_LREM\n");
    }
    // long.am1's shifts by a count not constant, 9 places a turn while 9 or
    // more remain, under -O alone.
    if( gProgram.needLong && (gGenOpt == OPT_SPEED) )
    {
        fprintf(outP, "#define C1_LSHIFT9\n");
    }
    // long.am1's faster divide by more than 17 bits, whose words -O0 and -Os
    // do without.
    if( gProgram.needLong && ((gGenOpt == OPT_DEFAULT) || (gGenOpt == OPT_SPEED)) )
    {
        fprintf(outP, "#define C1_LDVFAST\n");
    }
    // long.am1's entries the code calls, above -O0.
    if( gProgram.needLong && (gGenOpt != OPT_O0) && gGenLongSect )
    {
        genWriteSections(outP, "C1_LSECT", gLongEntries);
    }
    // long.am1's entries taking a's low word in IO, as every call above
    // -O0 leaves it (longIo).
    if( gProgram.needLong && longIo() )
    {
        fprintf(outP, "#define C1_LIO\n");
    }
    // The run-time routines taking their first argument by jda
    // (genJdaEntries).
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->reachable && fnP->jdaEntry && jdaRuntimeDefine(fnP) )
        {
            fprintf(outP, "#define %s\n", jdaRuntimeDefine(fnP));
        }
    }
    // sbs.am1's __brk calls the break handler, by its full address when it
    // is outside bank 0, and the start-up code and __fault turn breaks off.
    if( gProgram.handlerP )
    {
        fprintf(outP, "#define C1_BREAK\n");
        if( gProgram.breakOff )
        {
            fprintf(outP, "#define C1_BRKOFF\n");
        }
        // Under sbs16 genWriteChannels writes each handler's call.
        if( gProgram.sbs16 )
        {
            fprintf(outP, "#define C1_SBS16\n");
        }
        else if( gProgram.multiBank && (gProgram.handlerP->bank != 0) )
        {
            fprintf(outP, "#define C1_FARHANDLER\n#define C1_HANDLER %s:%o\n", gProgram.handlerP->labelP,
                    bankNumber(gProgram.handlerP->bank));
        }
        else
        {
            fprintf(outP, "#define C1_HANDLER %s\n", gProgram.handlerP->labelP);
        }
    }
    genWriteDeviceHeader(outP);
}

// Writes the device drivers' run-time sections (devio.am1, dcs.am1's
// line-0 entries) as #defines.
// It writes also the library's __c1_closeall, which the start-up code and
// __fault call at each end, and its __c1_dkfsblock, which the disk's
// file-system layer calls.
static void
genWriteDeviceHeader(FILE *outP)
{
static const struct
{
    int section;
    const char *nameP;
} sections[] =
{
    { RT_TTYIO, "C1_TTYIO" },
    { RT_PTPIO, "C1_PTPIO" },
    { RT_PTRIO, "C1_PTRIO" },
    { RT_DCSIO, "C1_DCSIO" },
    { RT_DCS0IO, "C1_DCS0IO" },
    { RT_DRUMIO, "C1_DRUMIO" },
    { RT_DRUMTEXT, "C1_DRUMTEXT" },
    { RT_MTIO, "C1_MTIO" },
    { RT_FSIO, "C1_FSIO" },
    { RT_DISKIO, "C1_DISKIO" },
    { RT_PENAP, "C1_PENAP" },
    { RT_T340, "C1_T340" },
    { RT_T33, "C1_T33" },
    { RT_T33TAB, "C1_T33TAB" },
    { RT_FIOCODE, "C1_FIOCODE" },
    { 0, NULL }
};
FuncInfo *fnP;
int i;

    for( i = 0; sections[i].nameP; i++ )
    {
        if( gProgram.needDevio & sections[i].section )
        {
            fprintf(outP, "#define %s\n", sections[i].nameP);
        }
    }
    // The typewriter's two halves, each where it is reached.
    if( gProgram.needDevio & RT_TTYIO )
    {
        rtSectDefine(outP, "C1_TTYPUT", "c___c1_ttyput", NULL, NULL);
        rtSectDefine(outP, "C1_TTYGET", "c___c1_ttyget", NULL, NULL);
    }
    if( gProgram.needDevio & RT_FSIO )
    {
        devFsDefines(outP);
    }
    // A program that may start the 340 stops it at every end.
    if( genReaches("c_t340_start") )
    {
        fprintf(outP, "#define C1_T340END\n");
    }
    // __c1_closeall by its full address when it is outside bank 0.
    fnP = gProgram.closeP;
    if( fnP )
    {
        if( gProgram.multiBank && (fnP->bank != 0) )
        {
            fprintf(outP, "#define C1_FARCLOSE\n#define C1_CLOSEALL %s:%o\n", fnP->labelP, bankNumber(fnP->bank));
        }
        else
        {
            fprintf(outP, "#define C1_CLOSEALL %s\n", fnP->labelP);
        }
    }
    // The library's __c1_dkfsblock and its two parameters, which
    // devio.am1's disk layer stores and calls inside __c1_fscall, by their
    // full addresses when it is outside bank 0.
    fnP = gProgram.dkfsP;
    if( fnP && (gProgram.needDevio & RT_FSIO) )
    {
        if( gProgram.multiBank && (fnP->bank != 0) )
        {
            fprintf(outP, "#define C1_FARDKFS\n#define C1_DKFS %s:%o\n#define C1_DKFSP1 %s:%o\n#define C1_DKFSP2 %s:%o\n",
                    fnP->labelP, bankNumber(fnP->bank), layoutParam(fnP, 1), bankNumber(fnP->bank), layoutParam(fnP, 2),
                    bankNumber(fnP->bank));
        }
        else
        {
            fprintf(outP, "#define C1_DKFS %s\n#define C1_DKFSP1 %s\n#define C1_DKFSP2 %s\n",
                    fnP->labelP, layoutParam(fnP, 1), layoutParam(fnP, 2));
        }
    }
}

// The words a signal handler may change.

// One run of words __sgpush pushes and __sgpop pops back, its first word,
// by its full address, and its count.
typedef struct SigRun
{
    const char *firstP;
    int words;
} SigRun;

// Notes a run, into runsP when it is not NULL.
static void
sigAdd(SigRun *runsP, int *countP, int *wordsP, const char *firstP, int words)
{
    if( runsP )
    {
        runsP[*countP].firstP = firstP;
        runsP[*countP].words = words;
    }
    (*countP)++;
    *wordsP += words;
}

// Puts the runs a handler's call pushes, in order, into runsP when it is
// not NULL.
// Returns their count, with their words in *wordsP.
static int
sigRuns(SigRun *runsP, int *wordsP)
{
FuncInfo *fnP;
char *labelP;
int count;
int k;

    // signal.am1's two words first, then the rest, but not under the
    // control switch -fcontrol-no-sigsave.
    count = 0;
    *wordsP = 0;
    sigAdd(runsP, &count, wordsP, "__sgret", 2);
    if( gGenNoSigSave )
    {
        return count;
    }
    // The frame of every function a handler can reach, F<n>f to F<n>e
    // (layoutWriteFrame).
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->sigSet && fnP->reachable && fnP->defP && !fnP->dropped )
        {
            labelP = treeAlloc(32);
            snprintf(labelP, 32, "F%df", fnP->number);
            sigAdd(runsP, &count, wordsP, fullText(labelP, fnP->bank), layoutFrameWords(fnP));
        }
    }
    // FA and FB, and __fi to the three words __fret raises from
    // (float.am1).
    if( gProgram.needFloat )
    {
        sigAdd(runsP, &count, wordsP, "__faE", 6);
        sigAdd(runsP, &count, wordsP, "__fi", 6);
    }
    // A long's operands, __la to __lb1 (long.am1), which the code may have
    // stored before a division.
    if( gProgram.needLong )
    {
        sigAdd(runsP, &count, wordsP, "__la", 4);
    }
    // __args's first word, the handler's argument.
    sigAdd(runsP, &count, wordsP, "__args", 1);
    // Each parameter word of a run-time function a handler can reach, by
    // its bank, since the decimal conversions' may be above bank 0.
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->sigSet && fnP->reachable && fnP->runtimeFileP )
        {
            for( k = 1; k <= fnP->paramCount; k++ )
            {
                sigAdd(runsP, &count, wordsP, fullText(layoutParam(fnP, k), fnP->bank), 1);
            }
        }
    }
    return count;
}

// Returns the words a handler's call pushes on the recursion stack, which
// banks.c adds to its size, each run's two tag words included in a program
// that reaches longjmp.
// Returns 0 in a program without signals.
int
genSigSaveWords(void)
{
int words;
int count;

    if( !gProgram.needSignal )
    {
        return 0;
    }
    count = sigRuns(NULL, &words);
    if( genStackTagged() )
    {
        words += ( 2 * count );
    }
    return words;
}

// Returns the recursion stack's words, given recursionWords for the
// recursion's words, #pragma stack's or the least.
// Notes:
// - The need is those words plus a handler's saved words.
// - It is the larger of the two where no handler can run while a
//   recursive call is active, the stack then being empty when the save is
//   pushed.
// - It is the larger also where #pragma stack's signals says its words
//   hold the saved words.
//   banks.c refuses a pragma with fewer.
int
genStackNeed(int recursionWords)
{
int saveWords;

    saveWords = genSigSaveWords();
    if( gProgram.sigStackApart || gProgram.stackSignals )
    {
        return ( (saveWords > recursionWords)?saveWords:recursionWords );
    }
    return ( recursionWords + saveWords );
}

// Returns the words of the save table, 2 a run, which banks.c places.
// Returns 0 in a program without signals.
int
genSigTableWords(void)
{
int words;

    if( !gProgram.needSignal )
    {
        return 0;
    }
    return ( 2 * sigRuns(NULL, &words) );
}

// Notes the bank banks.c gives the save table, 0 for bank 0.
void
genSetSigTableBank(int bank)
{
    gSgtBank = bank;
}

// Returns the bank the save table is written in, 0 for bank 0.
int
genSigTableBank(void)
{
    return gSgtBank;
}

// Returns the save table's words in bank 0, 0 when it is above bank 0 or
// the program has no signals.
// It puts in *funcsP the count of functions a handler can reach, whose
// frames the table names.
int
genSigTableZero(int *funcsP)
{
FuncInfo *fnP;

    *funcsP = 0;
    if( !gProgram.needSignal || (gSgtBank != 0) )
    {
        return 0;
    }
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->sigSet && fnP->reachable && fnP->defP && !fnP->dropped )
        {
            (*funcsP)++;
        }
    }
    return genSigTableWords();
}

// Returns labelP as bank's code names it.
// A label with no bank is bank 0's, which fullText leaves bare, and in
// another bank it gets its bank, since each bank has separate symbols.
static const char *
sigInBank(const char *labelP, int bank)
{
char *textP;
size_t size;

    if( strchr(labelP, ':') )
    {
        return labelP;
    }
    if( bank == 0 )
    {
        return bankHomeText(labelP);
    }
    size = strlen(labelP) + 4;
    textP = treeAlloc(size);
    snprintf(textP, size, "%s:%o", labelP, gHomeBank);
    return textP;
}

// Writes the save table into bank's part of the program.
// Each run's entry is its first word's full address, then minus its count,
// the two words __push and __pop take inline.
// __sgtab is the first entry, __sgtbl the last.
void
genWriteSigTable(FILE *outP, int bank)
{
SigRun *runsP;
int count;
int words;
int i;

    count = sigRuns(NULL, &words);
    runsP = treeAlloc((size_t)count * sizeof(SigRun));
    sigRuns(runsP, &words);
    fprintf(outP, "\n// c1's: the words a signal handler may change, %d in %d runs\n", words, count);
    for( i = 0; i < count; i++ )
    {
        fprintf(outP, "%s    %s\n    0%o\n", (i == 0)?"__sgtab,\n":((i == count - 1)?"__sgtbl,\n":""),
                sigInBank(runsP[i].firstP, bank), (0777777 - runsP[i].words));
    }
}

// Writes one of the walkers over the save table, labelP's.
// It sets each entry's two words after its jsp __push or jsp __pop (opP)
// as that word's operands and calls it, forward from the first entry, else
// back from the last.
// The operands are run-time words in bank 0, set from the table as a
// pointer is, so c1's code still never changes an instruction.
static void
sigWriteWalker(FILE *outP, const char *labelP, const char *opP, int forward, int count, const char *tableP)
{
    // The count is minus the runs', by law when it fits its 12 bits.
    fprintf(outP, "%s,\n    dac __sgpr\n    lac [%s]\n    dac __sgtp\n", labelP, tableP);
    if( count <= 07777 )
    {
        fprintf(outP, "    law i 0%o\n", count);
    }
    else
    {
        fprintf(outP, "    lac [0%o]\n", (0777777 - count));
    }
    fprintf(outP, "    dac __sgtk\n%s1,\n", labelP);
    fprintf(outP, "    lac i __sgtp            // the run's first word\n    dac %sa\n    idx __sgtp\n", labelP);
    fprintf(outP, "    lac i __sgtp            // minus its words\n    dac %sb\n", labelP);
    if( forward )
    {
        fprintf(outP, "    idx __sgtp              // the next entry\n");
    }
    else
    {
        fprintf(outP, "    lac __sgtp\n    sub [3]\n    dac __sgtp              // the entry before\n");
    }
    fprintf(outP, "    jsp %s\n%sa, 0\n%sb, 0\n    isp __sgtk\n    jmp %s1\n    jmp i __sgpr\n",
            opP, labelP, labelP, labelP);
}

// Writes __sgpush and __sgpop, which signal.am1 calls around a handler's
// call, walkers over the save table.
// Each run is pushed by stack.am1's __push first to last and popped back
// by __pop last to first.
// The table follows, unless banks.c placed it above bank 0.
static void
genWriteSigSave(FILE *outP)
{
char firstText[64];
char lastText[64];
int count;
int words;

    // The handler's argument goes through __args.
    if( gProgram.argsWords < 1 )
    {
        gProgram.argsWords = 1;
    }
    count = sigRuns(NULL, &words);
    // The table's first and last entries by their full addresses, read with
    // extend mode on as every frame word is.
    if( gSgtBank == 0 )
    {
        snprintf(firstText, sizeof(firstText), "%s", bankHomeText("__sgtab"));
        snprintf(lastText, sizeof(lastText), "%s", bankHomeText((count > 1)?"__sgtbl":"__sgtab"));
    }
    else
    {
        snprintf(firstText, sizeof(firstText), "__sgtab:%o", bankNumber(gSgtBank));
        snprintf(lastText, sizeof(lastText), "%s:%o", (count > 1)?"__sgtbl":"__sgtab", bankNumber(gSgtBank));
    }
    fprintf(outP, "\n// c1's: the walkers over the save table of the words a signal handler may change\n");
    sigWriteWalker(outP, "__sgpush", "__push", 1, count, firstText);
    sigWriteWalker(outP, "__sgpop", "__pop", 0, count, lastText);
    fprintf(outP, "__sgpr, 0\n__sgtp, 0                   // the entry's full address\n__sgtk, 0                   // minus the runs left\n");
    if( gSgtBank == 0 )
    {
        genWriteSigTable(outP, 0);
    }
}

// Writes the run-time sources that live in bank 0 whatever the layout,
// after the start-up code.
// Returns nonzero when one cannot be read.
int
genPasteBank0Runtime(FILE *outP, const char *runtimeDirP)
{
int failed;

    failed = 0;
    if( gProgram.needConsole )
    {
        failed |= genPasteRuntime(outP, runtimeDirP, "console.am1");
    }
    if( gProgram.needDcs )
    {
        failed |= genPasteRuntime(outP, runtimeDirP, "dcs.am1");
    }
    if( gProgram.needFault )
    {
        failed |= genPasteRuntime(outP, runtimeDirP, "fault.am1");
    }
    if( gProgram.needDevio & (RT_TTYIO | RT_PTPIO | RT_PTRIO | RT_DCSIO | RT_DRUMIO | RT_MTIO | RT_FSIO | RT_DISKIO) )
    {
        failed |= genPasteRuntime(outP, runtimeDirP, "devio.am1");
    }
    if( gProgram.needDevio & (RT_PENAP | RT_T340 | RT_T33) )
    {
        failed |= genPasteRuntime(outP, runtimeDirP, "display.am1");
    }
    if( gProgram.needLong )
    {
        failed |= genPasteRuntime(outP, runtimeDirP, "long.am1");
    }
    if( gProgram.needFloat )
    {
        failed |= genPasteRuntime(outP, runtimeDirP, "float.am1");
    }
    // The decimal conversions (fconv.am1), a separate unit, here unless
    // banks.c gave them a bank above.
    if( (gProgram.needFloat & FL_CONV) && (gFcvBank == 0) )
    {
        failed |= genPasteRuntime(outP, runtimeDirP, "fconv.am1");
    }
    if( gProgram.recursive )
    {
        failed |= genPasteRuntime(outP, runtimeDirP, "stack.am1");
    }
    // raise's dispatch, and with signal the handlers'.
    if( gProgram.needSigRaise )
    {
        failed |= genPasteRuntime(outP, runtimeDirP, "signal.am1");
        if( gProgram.needSignal )
        {
            genWriteSigSave(outP);
        }
    }
    if( gProgram.needSetjmp )
    {
        failed |= genPasteRuntime(outP, runtimeDirP, "setjmp.am1");
    }
    // The break routine, and the break level's renamed copies, the
    // conversions' unless banks.c gave it a bank above.
    if( gProgram.handlerP )
    {
        int i;

        failed |= genPasteRuntime(outP, runtimeDirP, "sbs.am1");
        if( gProgram.sbs16 )
        {
            genWriteChannels(outP);
        }
        for( i = 0; gBreakFiles[i].fileP; i++ )
        {
            if( (gBreakFiles[i].bit == BRK_FCONV) && (gFcvBreakBank != 0) )
            {
                continue;
            }
            if( gProgram.breakCopies & gBreakFiles[i].bit )
            {
                failed |= genPasteBreakCopy(outP, runtimeDirP, i, gBreakFiles[i].fileP);
            }
        }
    }
    return failed;
}

// Returns nonzero when the pointer entry of the run-time routine fnP
// stores its parameter k.
// It always does except for the first of a routine with a jda entry under
// the control switch -fcontrol-jda-ptr-no-store.
int
genPtrEntryStores(const FuncInfo *fnP, int k)
{
    return !( gGenJdaPtrNoStore && (k == 1) && fnP->jdaEntry );
}

// Writes, in bank 0, the pointer entry __<name>_i of each run-time function
// whose address is taken, which copies the arguments from __args into the
// function's parameter words.
// Then it writes __args itself, when anything uses it.
void
genWritePtrEntries(FILE *outP)
{
FuncInfo *fnP;
const char *entryP;
int k;

    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( !fnP->reachable || !fnP->addrTaken || !fnP->runtimeFileP )
        {
            continue;
        }
        entryP = progEntryLabel(fnP);
        fprintf(outP, "\n// the pointer entry of the run-time's %s\n", fnP->nameP);
        if( fnP->paramCount == 0 )
        {
            fprintf(outP, "%s,\n    jmp %s\n", entryP, fnP->labelP);
            continue;
        }
        fprintf(outP, "%s,\n    dac %sr\n", entryP, entryP);
        for( k = 1; k <= fnP->paramCount; k++ )
        {
            if( genPtrEntryStores(fnP, k) )
            {
                fprintf(outP, "    lac %s\n    dac %s\n", argsWord(k - 1), layoutParam(fnP, k));
            }
        }
        // The function is entered with the return address in AC.
        // A routine with a jda entry is entered after its first parameter's
        // word (genJdaEntries).
        fprintf(outP, "    lac %sr\n    jmp %s%s\n%sr, 0\n", entryP, fnP->labelP, fnP->jdaEntry?"+01":"", entryP);
        if( fnP->paramCount > gProgram.argsWords )
        {
            gProgram.argsWords = fnP->paramCount;
        }
    }
    if( gProgram.argsWords == 1 )
    {
        fprintf(outP, "\n// the arguments of a call through a function pointer\n__args, 0\n");
    }
    else if( gProgram.argsWords > 1 )
    {
        fprintf(outP, "\n// the arguments of a call through a function pointer, %d words\n__args,\n    table 0%o\n",
                gProgram.argsWords, gProgram.argsWords);
    }
}

// Writes __atstrt, which the start-up code calls under C1_ATSTART.
// __atstrt calls each function #pragma atstart names, in order, by its full
// address when it is outside bank 0, and returns.
// Notes:
// - __atstrt goes in bank 0, where the start-up code's jsp reaches it.
void
genWriteAtStart(FILE *outP)
{
FuncInfo *fnP;
int i;

    if( gProgram.atStartCount == 0 )
    {
        return;
    }
    fprintf(outP, "\n// the functions #pragma atstart names, called before main\n__atstrt,\n    dac __atsrt\n");
    for( i = 0; i < gProgram.atStartCount; i++ )
    {
        fnP = gProgram.atStartPP[i];
        if( gProgram.multiBank && (fnP->bank != 0) )
        {
            fprintf(outP, "    jsp i [%s:%o]\n", fnP->labelP, bankNumber(fnP->bank));
        }
        else
        {
            fprintf(outP, "    jsp %s\n", fnP->labelP);
        }
    }
    fprintf(outP, "    jmp i __atsrt\n__atsrt, 0\n");
}

// Writes the program, already generated by genAll, as one am1 file in
// bank 0, or in the home bank.
// Returns nonzero on any error, which is reported.
int
genProgram(FILE *outP, const char *titleP, const char *runtimeDirP)
{
FuncInfo *fnP;
TextLine *lP;
int failed;

    // Every run-time package is in bank 0 here, the conversions, their
    // break copy and the save table too.
    gFcvBank = 0;
    gFcvBreakBank = 0;
    gSgtBank = 0;
    // The drum text's window at bank 0's top, which the heap and the stack
    // there end below.
    bankDrumTextZero();
    // The heap goes in the empty banks above bank 0 unless named there.
    if( bankZeroPlace() )
    {
        return 1;
    }
    // The frames share one area (frames.c), and a first parameter's slot
    // may then move to its jda entry, before the header names the run-time
    // routines that take one.
    framesShare(1, 1);
    genParkLate();
    genJdaEntries();
    factorProgram();
    genWriteHeader(outP, titleP);
    bankWriteZeroTableDefines(outP);
    genWriteBreakVector(outP);
    if( gHomeBank > 0 )
    {
        fprintf(outP, "bank %o\n", gHomeBank);
    }
    fprintf(outP, "100/\n");
    failed = genPasteRuntime(outP, runtimeDirP, "crt0.am1");
    // Each function is followed by its frame, unless the frames share one
    // area after the last.
    for( fnP = gProgram.funcsP; fnP; fnP = fnP->nextP )
    {
        if( fnP->reachable && fnP->defP && !fnP->dropped )
        {
            fprintf(outP, "\n// %s\n", fnP->nameP);
            if( gHomeBank > 0 )
            {
                bankWriteHomeCode(outP, fnP->codeP);
            }
            else
            {
                emitWriteCode(outP, fnP->codeP);
            }
            if( !framesInArea(fnP) )
            {
                layoutWriteFrame(outP, fnP);
            }
            for( lP = fnP->tablesP; lP; lP = lP->nextP )
            {
                fprintf(outP, "%s\n", lP->textP);
            }
        }
    }
    framesWriteArea(outP, 0);
    if( unitCount() > 0 )
    {
        unitWriteText(outP);
    }
    failed |= genPasteBank0Runtime(outP, runtimeDirP);
    if( gProgram.needBytes )
    {
        failed |= genPasteRuntime(outP, runtimeDirP, "bytes.am1");
    }
    if( gProgram.needBlock )
    {
        failed |= genPasteRuntime(outP, runtimeDirP, "block.am1");
    }
    genWriteAtStart(outP);
    genWritePtrEntries(outP);
    fprintf(outP, "\n");
    layoutWriteData(outP, gGenRestartable);
    layoutWriteStrings(outP);
    bankWriteHeapTable(outP);
    fprintf(outP, "    constants\n");
    bankWriteDrumTextZero(outP);
    bankWriteZeroTail(outP);
    placedWrite(outP);
    fprintf(outP, "start %s\n", bankHomeText("__start"));
    return ( failed || (gErrorCount > 0) );
}
