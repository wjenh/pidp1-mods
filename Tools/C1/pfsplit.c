// pfsplit.c - c1's printf with a literal format.
// A call of printf, sprintf or fprintf whose format is a string literal is
// rewritten, once the program is linked and before what it reaches is
// found, as a comma expression of calls of Lib/printf.c's __pf_ entries.
// The sink is chosen, each run of the format's characters written, each
// conversion written with its flags and width as constants, and the count
// taken only when the call's value is used.
// A program none of whose calls keeps a format read at run time then never
// reaches format.
//
// A split call writes each piece in turn, where the call computed every
// argument before the first character, so a conversion's argument must
// give the same value when it is computed later.
// An argument therefore holds no call, no store, no division, since a
// fault would come after some output, no floating conversion to an
// integer, and nothing volatile.
// For sprintf, whose output is memory, an argument also reads no memory but
// a variable whose address is not taken and that no other file can name,
// an automatic or a static.
// A call with any other argument is kept.
// So is a call with any of these:
// - a format with *
// - a precision outside the floating forms, unless the library writes it
//   (__C1_PF_PREC, pfFormatsPrec)
// - the +, space or # flag, likewise (__C1_PF_FLAGS, pfFormatsFlags)
// - a conversion format would write out as it stands
// - an argument of the wrong kind for its conversion
//
// Whether a program's calls are split at all is c1.c's choice (pfChoose).
// It is never at -O0 or under -fno-printf-split, always under -O, and at
// the default and -Os when trial builds show the program's words do not
// grow.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "gen.h"
#include "opt.h"
#include "symbols.h"

// A conversion's how, as Lib/printf.c reads it, its letter and its flags.
#define PF_LEFT 0200
#define PF_ZERO 0400
#define PF_PLUS 01000
#define PF_SPACE 02000
#define PF_ALT 04000
#define PF_LONG 010000

#define MAX_PIECES 128
#define MAX_WIDTH 99999

int gPfSplit = 0;               // main.c's choice to split the calls
int gPfSplitAllowed = 1;        // -fno-printf-split clears it
int gPfSplitNoWidth = 0;        // -fcontrol-split-no-width drops the width
int gPfPrecOff = 0;             // -fcontrol-no-pf-prec: pfFormatsPrec is 0
int gPfFlagsOff = 0;            // -fcontrol-no-pf-flags: pfFormatsFlags is 0

typedef enum PfKind
{
    PF_PRINTF,
    PF_SPRINTF,
    PF_FPRINTF
} PfKind;

typedef enum PieceKind
{
    PIECE_TEXT,                 // format chars [start, start + len)
    PIECE_PERCENT,              // %%, a '%' of the text
    PIECE_INT,                  // __pf_int, __pf_ip with a precision
    PIECE_STR,                  // __pf_s, __pf_sp with a precision
    PIECE_LONG,                 // __pf_long, __pf_lp with a precision
    PIECE_FLT                   // __pf_flt
} PieceKind;

typedef struct Piece
{
    PieceKind kind;
    int start;
    int len;
    int how;
    int width;
    int prec;
    Node *argP;
} Piece;

// One call's plan.
typedef struct Plan
{
    PfKind kind;
    Node *firstP;               // sprintf's buffer, fprintf's stream
    StrLit *fmtP;
    Piece pieces[MAX_PIECES];
    int count;
} Plan;

// The names a program's files define, which then are not the library's.
static int gOwnPrintf;
static int gOwnSprintf;
static int gOwnFprintf;
static int gCandidates;
static int gSplitCount;
static int gRewrite;            // the walk rewrites, rather than counts
static int gPrecOn;             // the library has __C1_PF_PREC's entries,
                                // by pfFormatsPrec, read for each walk
static int gFlagsOn;            // the library has __C1_PF_FLAGS's flags,
                                // by pfFormatsFlags, likewise
static Plan gPlan;              // the call being planned, static as it is
                                // large and the walk that plans recurses

// A split call's place and the function the program called there, so a
// break-level refusal names printf, not the entry that reached a device.
typedef struct SplitAt
{
    SrcLoc loc;
    const char *nameP;
    struct SplitAt *nextP;
} SplitAt;

static SplitAt *gSplitAtP;

// Returns the string literal a format argument is, through its decay and
// its conversions to const char *, or NULL when it is none.
static StrLit *
literalOf(Node *nP)
{
    while( nP && ((nP->kind == N_CONV) || (nP->kind == N_CAST)) &&
           ((nP->op == CV_DECAY) || (nP->op == CV_PTR) || (nP->op == CV_NONE)) )
    {
        nP = nP->aP;
    }
    return ( (nP && (nP->kind == N_STRING))?nP->strP:NULL );
}

// Returns the identifier a call's function expression names directly, or
// NULL when it names none.
static Node *
calleeIdent(Node *fP)
{
    while( fP && ((fP->kind == N_CONV) || (fP->kind == N_CAST)) && (fP->op == CV_FUNC2PTR) )
    {
        fP = fP->aP;
    }
    return ( (fP && (fP->kind == N_IDENT) && fP->symP && (fP->symP->kind == SYM_FUNC))?fP:NULL );
}

// Returns nonzero when an operand's type is an integer or a pointer, so no
// floating routine, which may fault under -fpcheck, computes it.
static int
notFloating(Node *nP)
{
    return ( nP && nP->typeP && !typeIsFloating(nP->typeP) );
}

// Returns nonzero when nP gives the same value computed after some of the
// call's output as before all of it, as the file header describes.
// strict is set for sprintf.
static int
lateSafe(Node *nP, int strict)
{
Symbol *symP;

    if( !nP || !nP->typeP || (nP->typeP->quals & Q_VOLATILE) )
    {
        return 0;
    }
    switch( nP->kind )
    {
    case N_CONST:
    case N_STRING:
        return 1;
    case N_IDENT:
        symP = nP->symP;
        if( !symP || (symP->kind != SYM_VAR) || (nP->typeP->kind == TY_ARRAY) )
        {
            // A function's, an enumeration constant's or an array's
            // address, read from no word.
            return 1;
        }
        if( !strict )
        {
            return 1;
        }
        // sprintf's buffer could be this word only through its address.
        // An automatic's, or a static's of this file alone, is known
        // untaken once the file is checked.
        // Another file may take an external one's.
        return ( !symP->addressTaken && (symP->linkage != LINK_EXTERNAL) && (symP->storage != SC_EXTERN) );
    case N_CONV:
    case N_CAST:
        if( nP->op == CV_F2I )
        {
            return 0;
        }
        return lateSafe(nP->aP, strict);
    case N_ADDR:
        return ( nP->aP && (nP->aP->kind == N_IDENT) );
    case N_NEG:
    case N_COMPL:
    case N_NOT:
        return ( notFloating(nP->aP) && lateSafe(nP->aP, strict) );
    case N_MUL:
    case N_ADD:
    case N_SUB:
    case N_SHL:
    case N_SHR:
    case N_LT:
    case N_GT:
    case N_LE:
    case N_GE:
    case N_EQ:
    case N_NE:
    case N_BAND:
    case N_BXOR:
    case N_BOR:
    case N_LAND:
    case N_LOR:
        return ( notFloating(nP->aP) && notFloating(nP->bP) && lateSafe(nP->aP, strict) &&
                 lateSafe(nP->bP, strict) );
    case N_COND:
        return ( notFloating(nP) && lateSafe(nP->aP, strict) && lateSafe(nP->bP, strict) &&
                 lateSafe(nP->cP, strict) );
    case N_DEREF:
    case N_MEMBER:
        return ( !strict && lateSafe(nP->aP, strict) );
    default:
        return 0;
    }
}

// Adds a piece to planP.
// Returns 1, or 0 when it has no room.
static int
addPiece(Plan *planP, PieceKind kind, int start, int len)
{
Piece *pP;

    if( planP->count >= MAX_PIECES )
    {
        return 0;
    }
    pP = &planP->pieces[planP->count];
    planP->count++;
    memset(pP, 0, sizeof(*pP));
    pP->kind = kind;
    pP->start = start;
    pP->len = len;
    pP->prec = -1;
    return 1;
}

// Reads the format as Lib/printf.c's format reads it, its conversions
// taking argsPP[0 .. argCount).
// Returns 1 when every piece is one a split call writes the same, its
// arguments safe to compute late, else 0.
static int
planFormat(Plan *planP, Node **argsPP, int argCount)
{
const unsigned short *cP;
int len;
int i;
int run;
int next;
int how;
int width;
int prec;
int digits;
int isLong;
int floating;
int c;
Node *argP;
Type *typeP;
Piece *pP;

    cP = planP->fmtP->charsP;
    len = planP->fmtP->len;
    next = 0;
    run = 0;
    i = 0;
    while( i < len )
    {
        if( cP[i] != '%' )
        {
            i++;
            continue;
        }
        if( (i > run) && !addPiece(planP, PIECE_TEXT, run, (i - run)) )
        {
            return 0;
        }
        i++;
        how = 0;
        width = 0;
        prec = -1;
        isLong = 0;
        floating = progUsesFloat();
        for( ;; )
        {
            if( (i < len) && (cP[i] == '-') )
            {
                how |= PF_LEFT;
            }
            else if( (i < len) && (cP[i] == '0') )
            {
                how |= PF_ZERO;
            }
            else if( (floating || gFlagsOn) && (i < len) && (cP[i] == '+') )
            {
                how |= PF_PLUS;
            }
            else if( (floating || gFlagsOn) && (i < len) && (cP[i] == ' ') )
            {
                how |= PF_SPACE;
            }
            else if( (floating || gFlagsOn) && (i < len) && (cP[i] == '#') )
            {
                how |= PF_ALT;
            }
            else
            {
                break;
            }
            i++;
        }
        if( (i < len) && (cP[i] == '*') )
        {
            return 0;
        }
        digits = 0;
        while( (i < len) && (cP[i] >= '0') && (cP[i] <= '9') )
        {
            width = ((width * 10) + (cP[i] - '0'));
            digits++;
            i++;
            if( width > MAX_WIDTH )
            {
                return 0;
            }
        }
        if( (floating || gPrecOn) && (i < len) && (cP[i] == '.') )
        {
            i++;
            prec = 0;
            if( (i < len) && (cP[i] == '*') )
            {
                return 0;
            }
            while( (i < len) && (cP[i] >= '0') && (cP[i] <= '9') )
            {
                prec = ((prec * 10) + (cP[i] - '0'));
                i++;
                if( prec > MAX_WIDTH )
                {
                    return 0;
                }
            }
        }
        if( floating && (i < len) && (cP[i] == 'L') )
        {
            // Read only before a floating conversion here, where format
            // ignores it before any.
            if( !((i + 1 < len) && strchr("efgEG", (char)cP[i + 1])) )
            {
                return 0;
            }
            i++;
        }
        if( (i < len) && (cP[i] == 'h') )
        {
            i++;
        }
        if( progUsesLong() && (i < len) && (cP[i] == 'l') )
        {
            isLong = 1;
            i++;
        }
        if( i >= len )
        {
            // format stops at a conversion cut off by the format's end.
            return 0;
        }
        c = cP[i];
        i++;
        run = i;
        if( c == '%' )
        {
            if( !addPiece(planP, PIECE_PERCENT, 0, 0) )
            {
                return 0;
            }
            continue;
        }
        if( !strchr("diuoxXcsefgEG", c) || (c > 0177) )
        {
            return 0;
        }
        if( next >= argCount )
        {
            return 0;
        }
        argP = argsPP[next];
        next++;
        typeP = argP->typeP;
        if( !typeP || !lateSafe(argP, (planP->kind == PF_SPRINTF)) )
        {
            return 0;
        }
        if( strchr("efgEG", c) )
        {
            if( !floating || ((typeP->kind != TY_DOUBLE) && (typeP->kind != TY_LDOUBLE)) )
            {
                return 0;
            }
            if( !addPiece(planP, PIECE_FLT, 0, 0) )
            {
                return 0;
            }
        }
        else
        {
            // The + space # flags belong to the floating forms alone
            // but under __C1_PF_FLAGS, where the entries take them in how
            // and write them as format does.
            // Without it format reads them and ignores them elsewhere,
            // which the split does not copy.
            // A precision is the same, but under __C1_PF_PREC, where %s
            // and the integers' entries with a precision write it and %c
            // ignores it, as format does.
            if( (how & (PF_PLUS | PF_SPACE | PF_ALT)) && !gFlagsOn )
            {
                return 0;
            }
            if( prec >= 0 )
            {
                if( !gPrecOn )
                {
                    return 0;
                }
                if( c == 'c' )
                {
                    prec = -1;
                }
            }
            if( isLong && strchr("diuoxX", c) )
            {
                if( (typeP->kind != TY_LONG) && (typeP->kind != TY_ULONG) )
                {
                    return 0;
                }
                how |= PF_LONG;
                if( !addPiece(planP, PIECE_LONG, 0, 0) )
                {
                    return 0;
                }
            }
            else if( c == 's' )
            {
                // Plain char only, as __pf_s's const char * takes it
                // without the signedness warning another char type draws.
                if( (typeP->kind != TY_POINTER) || !typeP->baseP || (typeP->baseP->kind != TY_CHAR) )
                {
                    return 0;
                }
                if( !addPiece(planP, PIECE_STR, 0, 0) )
                {
                    return 0;
                }
            }
            else
            {
                if( (typeP->kind != TY_INT) && (typeP->kind != TY_UINT) )
                {
                    return 0;
                }
                if( !addPiece(planP, PIECE_INT, 0, 0) )
                {
                    return 0;
                }
            }
        }
        pP = &planP->pieces[planP->count - 1];
        pP->how = (how | c);
        pP->width = ( gPfSplitNoWidth?0:width );
        pP->prec = prec;
        pP->argP = argP;
        (void)digits;
    }
    if( (len > run) && !addPiece(planP, PIECE_TEXT, run, (len - run)) )
    {
        return 0;
    }
    // An argument no conversion takes is computed by the call and by
    // nothing in a split one, so the call is kept.
    return ( next == argCount );
}

// Plans callP.
// Returns 1 when it is a call of the library's printf, sprintf or fprintf
// that can be split, with its pieces in *planP, else 0.
static int
planCall(Node *callP, Plan *planP)
{
Node *identP;
Node *argsPP[MAX_PIECES + 2];
Node *argP;
const char *nameP;
int count;
int fmtIndex;

    identP = calleeIdent(callP->aP);
    if( !identP || (identP->symP->linkage != LINK_EXTERNAL) )
    {
        return 0;
    }
    nameP = identP->symP->nameP;
    if( (strcmp(nameP, "printf") == 0) && !gOwnPrintf )
    {
        planP->kind = PF_PRINTF;
        fmtIndex = 0;
    }
    else if( (strcmp(nameP, "sprintf") == 0) && !gOwnSprintf )
    {
        planP->kind = PF_SPRINTF;
        fmtIndex = 1;
    }
    else if( (strcmp(nameP, "fprintf") == 0) && !gOwnFprintf )
    {
        planP->kind = PF_FPRINTF;
        fmtIndex = 1;
    }
    else
    {
        return 0;
    }
    count = 0;
    for( argP = callP->bP; argP; argP = argP->nextP )
    {
        if( count >= (MAX_PIECES + 2) )
        {
            return 0;
        }
        argsPP[count] = argP;
        count++;
    }
    if( count <= fmtIndex )
    {
        return 0;
    }
    planP->firstP = ( fmtIndex?argsPP[0]:NULL );
    planP->fmtP = literalOf(argsPP[fmtIndex]);
    planP->count = 0;
    if( !planP->fmtP )
    {
        return 0;
    }
    return planFormat(planP, (argsPP + fmtIndex + 1), (count - fmtIndex - 1));
}

// Notes the names the program's files, not the library's, define.
static void
noteOwn(Node *itemsP)
{
Node *nP;
const char *nameP;

    for( nP = itemsP; nP; nP = nP->nextP )
    {
        if( (nP->kind != N_FUNCDEF) || !nP->symP )
        {
            continue;
        }
        nameP = nP->symP->nameP;
        gOwnPrintf |= (strcmp(nameP, "printf") == 0);
        gOwnSprintf |= (strcmp(nameP, "sprintf") == 0);
        gOwnFprintf |= (strcmp(nameP, "fprintf") == 0);
    }
}

// The rewrite.

// Returns an identifier for the library's entry nameP, or NULL when the
// library has none because it was compiled without __C1_PF_ENTRIES or
// without the conversions' section.
static Node *
entryIdent(const char *nameP, SrcLoc loc)
{
char label[64];
FuncInfo *fnP;
Node *nP;

    snprintf(label, sizeof(label), "c_%s", nameP);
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

// Returns an int constant.
static Node *
intConst(long long value, SrcLoc loc)
{
TaBits bits;
Type *typeP;

    typeP = typeBasic(TY_INT);
    taFromValue(typeTaKind(typeP), value, &bits);
    return treeConst(loc, typeP, bits);
}

// Returns the call of entry nameP with the arguments argsPP[0 .. count),
// or NULL when the library has no such entry.
static Node *
entryCall(const char *nameP, Node **argsPP, int count, SrcLoc loc)
{
Node *fnP;
Node *listP;
Node *argP;
Node *convP;
Param *pP;
int i;

    fnP = entryIdent(nameP, loc);
    if( !fnP )
    {
        return NULL;
    }
    listP = NULL;
    pP = fnP->typeP->paramsP;
    for( i = 0; i < count; i++ )
    {
        argP = argsPP[i];
        argP->nextP = NULL;
        // A struct pointer (fprintf's FILE *) names its file's tag, which
        // the library's file declares apart.
        // It is the same struct, so the pointer is passed as the entry's
        // parameter type.
        if( pP && typeIsPointer(argP->typeP) && typeIsPointer(pP->typeP) && argP->typeP->baseP &&
            typeIsStructOrUnion(argP->typeP->baseP) && !typeCompatible(argP->typeP, pP->typeP) )
        {
            convP = treeNew(N_CONV, loc);
            convP->op = CV_PTR;
            convP->typeP = pP->typeP;
            convP->aP = argP;
            argP = convP;
        }
        listP = treeAppend(listP, argP);
        pP = ( pP?pP->nextP:NULL );
    }
    return exprCall(fnP, listP, loc);
}

// Returns the call writing the text run [start, start + len) of the
// format, or NULL when the library has no entry for it.
// One char is written by __pf_chr, more as a string literal by __pf_str.
static Node *
textCall(const StrLit *fmtP, int start, int len, SrcLoc loc)
{
StrLit *strP;
Node *argsPP[1];

    if( len == 1 )
    {
        argsPP[0] = intConst(fmtP->charsP[start], loc);
        return entryCall("__pf_chr", argsPP, 1, loc);
    }
    strP = treeAlloc(sizeof(StrLit));
    strP->charsP = treeAlloc((size_t)(len + 1) * sizeof(unsigned short));
    memcpy(strP->charsP, (fmtP->charsP + start), (size_t)len * sizeof(unsigned short));
    strP->charsP[len] = 0;
    strP->len = len;
    argsPP[0] = exprString(strP, loc);
    return entryCall("__pf_str", argsPP, 1, loc);
}

// Returns the call writing one piece, or NULL when the library has no
// entry for it.
static Node *
pieceCall(const Plan *planP, const Piece *pP, SrcLoc loc)
{
Node *argsPP[4];

    switch( pP->kind )
    {
    case PIECE_TEXT:
        return textCall(planP->fmtP, pP->start, pP->len, loc);
    case PIECE_PERCENT:
        argsPP[0] = intConst('%', loc);
        return entryCall("__pf_chr", argsPP, 1, loc);
    default:
        break;
    }
    argsPP[0] = pP->argP;
    argsPP[1] = intConst(pP->how, loc);
    argsPP[2] = intConst(pP->width, loc);
    argsPP[3] = intConst(pP->prec, loc);
    // A precision outside the floating forms goes to the entry that takes
    // one, so the others keep their three arguments.
    switch( pP->kind )
    {
    case PIECE_INT:
        return ( (pP->prec >= 0)?entryCall("__pf_ip", argsPP, 4, loc):entryCall("__pf_int", argsPP, 3, loc) );
    case PIECE_STR:
        return ( (pP->prec >= 0)?entryCall("__pf_sp", argsPP, 4, loc):entryCall("__pf_s", argsPP, 3, loc) );
    case PIECE_LONG:
        return ( (pP->prec >= 0)?entryCall("__pf_lp", argsPP, 4, loc):entryCall("__pf_long", argsPP, 3, loc) );
    default:
        return entryCall("__pf_flt", argsPP, 4, loc);
    }
}

// Rewrites callP, planned, as its pieces' calls joined by commas, with the
// count when its value is used, and always for sprintf, whose end writes
// the terminating zero.
// Returns 1, or 0 with callP untouched when the library lacks an entry.
static int
rewriteCall(Node *callP, Plan *planP, int unused)
{
Node *partsPP[MAX_PIECES + 2];
Node *argsPP[1];
Node *rootP;
Node *nextP;
SplitAt *atP;
SrcLoc loc;
int count;
int i;

    loc = callP->loc;
    count = 0;
    switch( planP->kind )
    {
    case PF_PRINTF:
        partsPP[count] = entryCall("__pf_con", argsPP, 0, loc);
        break;
    case PF_SPRINTF:
        argsPP[0] = planP->firstP;
        partsPP[count] = entryCall("__pf_buf", argsPP, 1, loc);
        break;
    default:
        argsPP[0] = planP->firstP;
        partsPP[count] = entryCall("__pf_file", argsPP, 1, loc);
        break;
    }
    count++;
    for( i = 0; i < planP->count; i++ )
    {
        partsPP[count] = pieceCall(planP, &planP->pieces[i], loc);
        count++;
    }
    if( planP->kind == PF_SPRINTF )
    {
        partsPP[count] = entryCall("__pf_sz", argsPP, 0, loc);
        count++;
    }
    else if( !unused )
    {
        partsPP[count] = entryCall( (planP->kind == PF_PRINTF)?"__pf_cnt":"__pf_fend", argsPP, 0, loc);
        count++;
    }
    for( i = 0; i < count; i++ )
    {
        if( !partsPP[i] || (partsPP[i]->kind == N_CONST && partsPP[i]->nameP) )
        {
            return 0;
        }
    }
    rootP = partsPP[0];
    for( i = 1; i < count; i++ )
    {
        rootP = exprComma(rootP, partsPP[i], loc);
    }
    nextP = callP->nextP;
    *callP = *rootP;
    callP->nextP = nextP;
    callP->loc = loc;
    gSplitCount++;
    atP = treeAlloc(sizeof(SplitAt));
    atP->loc = loc;
    if( planP->kind == PF_PRINTF )
    {
        atP->nameP = "printf";
    }
    else if( planP->kind == PF_SPRINTF )
    {
        atP->nameP = "sprintf";
    }
    else
    {
        atP->nameP = "fprintf";
    }
    atP->nextP = gSplitAtP;
    gSplitAtP = atP;
    return 1;
}

static void visitNode(Node *nP, int unused);

// Visits each node of a list, its values used.
static void
visitList(Node *nP)
{
    for( ; nP; nP = nP->nextP )
    {
        visitNode(nP, 0);
    }
}

// Finds the calls to split under nP, whose value is unused when the context
// discards it.
// It rewrites them under gRewrite, else counts them.
static void
visitNode(Node *nP, int unused)
{
    if( !nP )
    {
        return;
    }
    if( (nP->kind == N_CALL) && planCall(nP, &gPlan) )
    {
        gCandidates++;
        if( !gRewrite || rewriteCall(nP, &gPlan, unused) )
        {
            // Its arguments are safe to compute late, so hold no call.
            return;
        }
    }
    switch( nP->kind )
    {
    case N_EXPRSTMT:
        visitNode(nP->aP, 1);
        return;
    case N_CONV:
    case N_CAST:
        visitNode(nP->aP, (nP->op == CV_VOID));
        return;
    case N_COMMA:
        visitNode(nP->aP, 1);
        visitNode(nP->bP, unused);
        return;
    case N_FOR:
        if( nP->aP && (nP->aP->kind <= N_CONV) )
        {
            visitNode(nP->aP, 1);
        }
        else
        {
            visitList(nP->aP);
        }
        visitNode(nP->bP, 0);
        visitNode(nP->cP, 1);
        visitList(nP->dP);
        return;
    default:
        visitList(nP->aP);
        visitList(nP->bP);
        visitList(nP->cP);
        visitList(nP->dP);
        return;
    }
}

// Visits each function of one of the program's files.
static void
visitUnit(Node *itemsP)
{
Node *nP;

    for( nP = itemsP; nP; nP = nP->nextP )
    {
        if( nP->kind == N_FUNCDEF )
        {
            visitNode(nP->aP, 0);
        }
    }
}

// Counts the calls of the program's files that may be split, read before
// the library is compiled.
// Returns the count, 0 when none may be.
int
pfSplitCandidates(void)
{
    gOwnPrintf = 0;
    gOwnSprintf = 0;
    gOwnFprintf = 0;
    progEachOwnUnit(noteOwn);
    gPrecOn = pfFormatsPrec();
    gFlagsOn = pfFormatsFlags();
    gCandidates = 0;
    gRewrite = 0;
    progEachOwnUnit(visitUnit);
    return gCandidates;
}

// Splits every call that can be split in the program's files.
// progLink calls it before main's reach is found, when gPfSplit is set.
void
pfSplitRewrite(void)
{
    gSplitCount = 0;
    gPrecOn = pfFormatsPrec();
    gFlagsOn = pfFormatsFlags();
    gRewrite = 1;
    progEachOwnUnit(visitUnit);
    gRewrite = 0;
    optCountsAdd("printf", OPT_PRINTF_SPLIT, gSplitCount);
}

// Returns the function the program called where a call was split at loc's
// line, or NULL when none was, for callgraph.c's break-level refusals.
const char *
pfSplitCallName(SrcLoc loc)
{
SplitAt *atP;

    for( atP = gSplitAtP; atP; atP = atP->nextP )
    {
        if( (atP->loc.line == loc.line) && atP->loc.fileP && loc.fileP && !strcmp(atP->loc.fileP, loc.fileP) )
        {
            return atP->nameP;
        }
    }
    return NULL;
}

// printf's C99 forms, its precision and its +, space and # flags outside
// the floating forms, and freopen's putchar.
//
// Each of the three printf forms is compiled into the library only when a
// literal of the program's files holds one.
// The scan is narrow, counting only the literals that are formats, when
// the program's every format can be seen.
// Every format can be seen when each call of a format function has as its
// format a literal, a null pointer, or the format parameter of the
// function it is in, untouched there.
// A format function is one of the library's printf family, or a function
// of the program's or a package's that passes its format parameter
// straight on to one.
// Otherwise, or under #pragma formats(all), the scan is broad and counts
// every literal of the program's files.

#define FAMILY_MAX 8

// The library's printf family, each with its format's argument, from 0.
static const struct
{
    const char *nameP;
    int fmtIndex;
} gFamily[FAMILY_MAX] = {
    { "printf", 0 }, { "fprintf", 1 }, { "sprintf", 1 }, { "snprintf", 2 },
    { "vprintf", 0 }, { "vfprintf", 1 }, { "vsprintf", 1 }, { "vsnprintf", 2 }
};

// A function of the program's or a package's files.
typedef struct FmtDef
{
    Node *defP;                 // its N_FUNCDEF
    Node *unitP;                // its file's items, which alone see a static
    int fmtIndex;               // its format parameter's argument, from 0,
                                // or -1 when it passes no format on
} FmtDef;

// A format function, a library one of gFamily or one of the FmtDefs.
typedef struct FmtFunc
{
    const char *nameP;
    int isStatic;               // seen by unitP's file alone
    Node *unitP;
    int fmtIndex;
} FmtFunc;

// One check of the program's formats.
typedef struct FmtScan
{
    FmtDef *defsP;              // every function of the program and packages
    int defCount;
    int defCap;
    FmtFunc *funcsP;            // the format functions found so far
    int funcCount;
    int funcCap;
    StrLit **litsPP;            // the formats of the program's files
    int litCount;
    int litCap;
    Node *unitP;                // the file being walked
    int own;                    // the file is the program's, not a package's
    FmtDef *inP;                // the function being walked, or NULL
    int finding;                // the walk looks for functions passing a
                                // format on, rather than checking each call
    int changed;                // the finding walk found one
    int broad;                  // a format the walk cannot see was found
    int (*specP)(const unsigned short *cP, int len, int i); // the broad scan's test
    int found;                  // the broad scan found a literal it accepts
} FmtScan;

static FmtScan gScan;           // static, as progEachOwnUnit's visitors
                                // take only a file's items

// Grows an array of count items of size bytes to hold one more.
// Returns the array, which may have moved.
static void *
growArray(void *arrayP, int count, int *capP, size_t size)
{
    if( count < *capP )
    {
        return arrayP;
    }
    *capP = ((*capP * 2) + 32);
    arrayP = realloc(arrayP, ((size_t)*capP * size));
    if( !arrayP )
    {
        diagFatal("out of memory");
    }
    return arrayP;
}

// Adds a format function.
static void
addFmtFunc(FmtScan *sP, const char *nameP, int isStatic, Node *unitP, int fmtIndex)
{
FmtFunc *fP;

    sP->funcsP = growArray(sP->funcsP, sP->funcCount, &sP->funcCap, sizeof(FmtFunc));
    fP = &sP->funcsP[sP->funcCount];
    sP->funcCount++;
    fP->nameP = nameP;
    fP->isStatic = isStatic;
    fP->unitP = unitP;
    fP->fmtIndex = fmtIndex;
}

// Notes each function a file of the program or a package defines.
static void
noteDefs(Node *itemsP)
{
FmtScan *sP;
Node *nP;
FmtDef *dP;

    sP = &gScan;
    for( nP = itemsP; nP; nP = nP->nextP )
    {
        if( (nP->kind != N_FUNCDEF) || !nP->symP )
        {
            continue;
        }
        sP->defsP = growArray(sP->defsP, sP->defCount, &sP->defCap, sizeof(FmtDef));
        dP = &sP->defsP[sP->defCount];
        sP->defCount++;
        dP->defP = nP;
        dP->unitP = itemsP;
        dP->fmtIndex = -1;
    }
}

// Returns the format function an identifier in the file unitP names, or
// NULL when it names none.
static FmtFunc *
fmtFuncOf(FmtScan *sP, Node *identP)
{
Symbol *symP;
int i;
FmtFunc *fP;

    symP = identP->symP;
    if( !symP || (symP->kind != SYM_FUNC) )
    {
        return NULL;
    }
    for( i = 0; i < sP->funcCount; i++ )
    {
        fP = &sP->funcsP[i];
        if( strcmp(fP->nameP, symP->nameP) != 0 )
        {
            continue;
        }
        if( fP->isStatic )
        {
            if( (symP->linkage == LINK_INTERNAL) && (fP->unitP == sP->unitP) )
            {
                return fP;
            }
        }
        else if( symP->linkage != LINK_INTERNAL )
        {
            return fP;
        }
    }
    return NULL;
}

// Returns nonzero when the tree under nP stores to the parameter symP.
static int
storesTo(Node *nP, Symbol *symP)
{
Node *lvalP;

    for( ; nP; nP = nP->nextP )
    {
        switch( nP->kind )
        {
        case N_ASSIGN:
        case N_OPASSIGN:
        case N_PREINC:
        case N_PREDEC:
        case N_POSTINC:
        case N_POSTDEC:
            lvalP = nP->aP;
            while( lvalP && ((lvalP->kind == N_CONV) || (lvalP->kind == N_CAST)) )
            {
                lvalP = lvalP->aP;
            }
            if( lvalP && (lvalP->kind == N_IDENT) && (lvalP->symP == symP) )
            {
                return 1;
            }
            break;
        default:
            break;
        }
        if( storesTo(nP->aP, symP) || storesTo(nP->bP, symP) || storesTo(nP->cP, symP) ||
            storesTo(nP->dP, symP) )
        {
            return 1;
        }
    }
    return 0;
}

// Returns the parameter of the function being walked that a format
// argument is, through its conversions, when the function never changes
// it, else NULL.
static Symbol *
paramOf(FmtScan *sP, Node *nP)
{
    while( nP && ((nP->kind == N_CONV) || (nP->kind == N_CAST)) &&
           ((nP->op == CV_PTR) || (nP->op == CV_NONE)) )
    {
        nP = nP->aP;
    }
    if( !sP->inP || !nP || (nP->kind != N_IDENT) || !nP->symP || !nP->symP->isParam ||
        (nP->symP->paramIndex < 1) )
    {
        return NULL;
    }
    if( nP->symP->addressTaken || storesTo(sP->inP->defP->aP, nP->symP) )
    {
        return NULL;
    }
    return nP->symP;
}

// Returns nonzero when a format argument is a null pointer constant,
// through its conversions.
// err(1, NULL) writes no format.
static int
isNullFormat(Node *nP)
{
    while( nP && ((nP->kind == N_CONV) || (nP->kind == N_CAST)) &&
           ((nP->op == CV_PTR) || (nP->op == CV_NONE) || (nP->op == CV_INT2PTR) || (nP->op == CV_INT)) )
    {
        nP = nP->aP;
    }
    return ( nP && (nP->kind == N_CONST) && (nP->bits == 0) && !nP->nameP );
}

// Checks the format of callP, a call of the format function fP.
static void
checkFormat(FmtScan *sP, Node *callP, const FmtFunc *fP)
{
Node *argP;
StrLit *litP;
Symbol *paramP;
int i;

    argP = callP->bP;
    for( i = 0; argP && (i < fP->fmtIndex); i++ )
    {
        argP = argP->nextP;
    }
    litP = ( argP?literalOf(argP):NULL );
    if( sP->finding )
    {
        // A function passing its format parameter on is a format
        // function at that parameter.
        paramP = ( (argP && !litP)?paramOf(sP, argP):NULL );
        if( paramP && (sP->inP->fmtIndex < 0) )
        {
            sP->inP->fmtIndex = (paramP->paramIndex - 1);
            addFmtFunc(sP, sP->inP->defP->symP->nameP, (sP->inP->defP->symP->linkage == LINK_INTERNAL),
                       sP->inP->unitP, sP->inP->fmtIndex);
            sP->changed = 1;
        }
        return;
    }
    if( litP )
    {
        // A package's literals are not counted, as the broad scan does not.
        if( sP->own )
        {
            sP->litsPP = growArray(sP->litsPP, sP->litCount, &sP->litCap, sizeof(StrLit *));
            sP->litsPP[sP->litCount] = litP;
            sP->litCount++;
        }
        return;
    }
    if( argP && isNullFormat(argP) )
    {
        return;
    }
    paramP = ( argP?paramOf(sP, argP):NULL );
    if( paramP && ((paramP->paramIndex - 1) == sP->inP->fmtIndex) )
    {
        // Its callers' formats are checked at their calls.
        return;
    }
    sP->broad = 1;
}

// Walks the tree under nP, checking each call of a format function, or
// under finding looking for the functions that pass a format on.
static void
checkTree(FmtScan *sP, Node *nP)
{
Node *identP;
FmtFunc *fP;

    for( ; nP && !sP->broad; nP = nP->nextP )
    {
        if( nP->kind == N_CALL )
        {
            identP = calleeIdent(nP->aP);
            fP = ( identP?fmtFuncOf(sP, identP):NULL );
            if( fP )
            {
                checkFormat(sP, nP, fP);
                checkTree(sP, nP->bP);
                continue;
            }
        }
        else if( (nP->kind == N_IDENT) && !sP->finding && fmtFuncOf(sP, nP) )
        {
            // Its address is taken, and a call through it is not seen.
            sP->broad = 1;
            return;
        }
        checkTree(sP, nP->aP);
        checkTree(sP, nP->bP);
        checkTree(sP, nP->cP);
        checkTree(sP, nP->dP);
    }
}

// Walks one file's items.
static void
checkUnit(FmtScan *sP, Node *itemsP)
{
Node *nP;
int i;

    sP->unitP = itemsP;
    for( nP = itemsP; nP && !sP->broad; nP = nP->nextP )
    {
        sP->inP = NULL;
        if( nP->kind == N_FUNCDEF )
        {
            for( i = 0; i < sP->defCount; i++ )
            {
                if( sP->defsP[i].defP == nP )
                {
                    sP->inP = &sP->defsP[i];
                    break;
                }
            }
            if( sP->finding && sP->inP && (sP->inP->fmtIndex >= 0) )
            {
                continue;
            }
            checkTree(sP, nP->aP);
        }
        else if( !sP->finding )
        {
            // A file-scope object's initializer, a table naming printf.
            checkTree(sP, nP->aP);
        }
    }
}

// Walks one of the program's files.
static void
checkOwnUnit(Node *itemsP)
{
    gScan.own = 1;
    checkUnit(&gScan, itemsP);
}

// Walks one of a package's files.
static void
checkPackageUnit(Node *itemsP)
{
    gScan.own = 0;
    checkUnit(&gScan, itemsP);
}

// Returns nonzero when the program's every format can be seen, with the
// formats of its files in sP->litsPP.
static int
formatsSeen(FmtScan *sP)
{
int i;
int j;
int shadowed;

    sP->defCount = 0;
    sP->funcCount = 0;
    sP->litCount = 0;
    sP->broad = 0;
    progEachOwnUnit(noteDefs);
    progEachPackageUnit(noteDefs);
    // A library function is not the library's where the program or a
    // package defines its name.
    for( i = 0; i < FAMILY_MAX; i++ )
    {
        shadowed = 0;
        for( j = 0; j < sP->defCount; j++ )
        {
            if( (sP->defsP[j].defP->symP->linkage != LINK_INTERNAL) &&
                (strcmp(sP->defsP[j].defP->symP->nameP, gFamily[i].nameP) == 0) )
            {
                shadowed = 1;
            }
        }
        if( !shadowed )
        {
            addFmtFunc(sP, gFamily[i].nameP, 0, NULL, gFamily[i].fmtIndex);
        }
    }
    // The functions passing a format on, each found raising the next.
    sP->finding = 1;
    do
    {
        sP->changed = 0;
        progEachOwnUnit(checkOwnUnit);
        progEachPackageUnit(checkPackageUnit);
    } while( sP->changed );
    sP->finding = 0;
    progEachOwnUnit(checkOwnUnit);
    if( !sP->broad )
    {
        progEachPackageUnit(checkPackageUnit);
    }
    return !sP->broad;
}

// Returns nonzero when the conversion of the format text cP[i ..), just
// past its '%', uses a form Lib/printf.c compiles only on demand.
// Those are the length hh, z, j or t, and the conversion p or n.
static int
specIsC99(const unsigned short *cP, int len, int i)
{
    while( (i < len) && cP[i] && (cP[i] < 0200) && strchr("-+ #0123456789.*", (char)cP[i]) )
    {
        i++;
    }
    if( i >= len )
    {
        return 0;
    }
    if( (cP[i] == 'h') && ((i + 1) < len) && (cP[i + 1] == 'h') )
    {
        return 1;
    }
    if( (cP[i] == 'z') || (cP[i] == 'j') || (cP[i] == 't') )
    {
        return 1;
    }
    if( (cP[i] == 'h') || (cP[i] == 'l') || (cP[i] == 'L') )
    {
        i++;
    }
    return ( (i < len) && ((cP[i] == 'p') || (cP[i] == 'n')) );
}

// Returns nonzero when the conversion of the format text cP[i ..), just
// past its '%', has a precision and is one whose precision Lib/printf.c
// compiles only on demand.
// Those are %s, %c and an integer's, with a length between allowed.
static int
specHasPrec(const unsigned short *cP, int len, int i)
{
int dot;

    dot = 0;
    while( (i < len) && cP[i] && (cP[i] < 0200) && strchr("-+ #0123456789.*", (char)cP[i]) )
    {
        dot |= (cP[i] == '.');
        i++;
    }
    while( (i < len) && cP[i] && (cP[i] < 0200) && strchr("hlLzjt", (char)cP[i]) )
    {
        i++;
    }
    return ( dot && (i < len) && cP[i] && (cP[i] < 0200) && strchr("cdiouxXs", (char)cP[i]) );
}

// Returns nonzero when the conversion of the format text cP[i ..), just
// past its '%', has the +, space or # flag and is one whose flags
// Lib/printf.c compiles only on demand.
// Those are %s, %c and an integer's, with a width, a precision and a
// length between allowed.
// Only the flags format reads are counted, those before the width.
static int
specHasFlags(const unsigned short *cP, int len, int i)
{
int flag;

    flag = 0;
    while( (i < len) && cP[i] && (cP[i] < 0200) && strchr("-0+ #", (char)cP[i]) )
    {
        flag |= ((cP[i] != '-') && (cP[i] != '0'));
        i++;
    }
    while( (i < len) && cP[i] && (cP[i] < 0200) && strchr("0123456789.*hlLzjt", (char)cP[i]) )
    {
        i++;
    }
    return ( flag && (i < len) && cP[i] && (cP[i] < 0200) && strchr("cdiouxXs", (char)cP[i]) );
}

// Returns nonzero when the literal holds a conversion specP accepts.
static int
literalHas(const StrLit *strP, int (*specP)(const unsigned short *cP, int len, int i))
{
int i;

    for( i = 0; i < strP->len; i++ )
    {
        if( strP->charsP[i] != '%' )
        {
            continue;
        }
        if( ((i + 1) < strP->len) && (strP->charsP[i + 1] == '%') )
        {
            i++;
            continue;
        }
        if( specP(strP->charsP, strP->len, (i + 1)) )
        {
            return 1;
        }
    }
    return 0;
}

// Looks for a literal holding a conversion gScan.specP accepts anywhere
// under nP, initializers included.
static void
scanLiterals(Node *nP)
{
    for( ; nP && !gScan.found; nP = nP->nextP )
    {
        if( (nP->kind == N_STRING) && nP->strP && literalHas(nP->strP, gScan.specP) )
        {
            gScan.found = 1;
            return;
        }
        scanLiterals(nP->aP);
        scanLiterals(nP->bP);
        scanLiterals(nP->cP);
        scanLiterals(nP->dP);
    }
}

// Returns nonzero when a literal of the program's files that may be a
// format holds a conversion specP accepts.
// Only a format counts when every format can be seen and no
// #pragma formats(all) is read, else any literal counts.
static int
formatsHold(int (*specP)(const unsigned short *cP, int len, int i))
{
FmtScan *sP;
int i;

    sP = &gScan;
    if( !devFormatsAll() && formatsSeen(sP) )
    {
        for( i = 0; i < sP->litCount; i++ )
        {
            if( literalHas(sP->litsPP[i], specP) )
            {
                return 1;
            }
        }
        return 0;
    }
    sP->specP = specP;
    sP->found = 0;
    progEachOwnUnit(scanLiterals);
    return sP->found;
}

// Returns nonzero when a format of the program's files holds a conversion
// with C99's hh, z, j or t, or a %p or %n.
// devices.c sets Lib/printf.c's __C1_PF_C99 by it, before the library is
// compiled.
// Notes:
// - Where a format cannot be seen, any literal counts, at the cost of the
//   code (formatsHold).
int
pfFormatsC99(void)
{
    return formatsHold(specIsC99);
}

// Returns nonzero when a format of the program's files holds a precision on
// %s, %c or an integer's conversion.
// devices.c sets Lib/printf.c's __C1_PF_PREC by it, before the library is
// compiled, and a split call writes such a conversion only when it is set.
// Notes:
// - -fcontrol-no-pf-prec makes it 0, for testing.
// - Where a format cannot be seen, any literal counts (formatsHold).
int
pfFormatsPrec(void)
{
    if( gPfPrecOff )
    {
        return 0;
    }
    return formatsHold(specHasPrec);
}

// Returns nonzero when a format of the program's files holds the +, space
// or # flag on %s, %c or an integer's conversion.
// devices.c sets Lib/printf.c's __C1_PF_FLAGS by it, before the library is
// compiled, and a split call writes such a conversion only when it is set.
// Notes:
// - -fcontrol-no-pf-flags makes it 0, for testing.
// - Where a format cannot be seen, any literal counts (formatsHold), at
//   the cost of the code, since "100% done" holds a % d.
int
pfFormatsFlags(void)
{
    if( gPfFlagsOff )
    {
        return 0;
    }
    return formatsHold(specHasFlags);
}

static Symbol *gSputcharP;      // the library's __c1_sputchar

// Makes each use of the external putchar under nP name gSputcharP.
static void
redirectNode(Node *nP)
{
    for( ; nP; nP = nP->nextP )
    {
        if( (nP->kind == N_IDENT) && nP->symP && (nP->symP->kind == SYM_FUNC)
            && (nP->symP->linkage != LINK_INTERNAL) && (strcmp(nP->symP->nameP, "putchar") == 0) )
        {
            nP->symP = gSputcharP;
            nP->typeP = gSputcharP->typeP;
        }
        redirectNode(nP->aP);
        redirectNode(nP->bP);
        redirectNode(nP->cP);
        redirectNode(nP->dP);
    }
}

// In a program that names freopen, makes its calls of the run-time's
// putchar, which writes the console, calls of the library's __c1_sputchar,
// which writes stdout wherever it is.
// The library's calls stay the console's.
void
pfRedirectPutchar(void)
{
FuncInfo *fnP;

    // A program that defines putchar itself keeps it.
    // progLink calls this before what main reaches is found.
    fnP = progFuncByLabel("c_putchar");
    if( fnP && fnP->defP )
    {
        return;
    }
    fnP = progFuncByLabel("c___c1_sputchar");
    if( !fnP || !fnP->defP || !fnP->defP->symP )
    {
        return;
    }
    gSputcharP = fnP->defP->symP;
    progEachOwnUnit(redirectNode);
}
