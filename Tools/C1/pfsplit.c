// pfsplit.c - c1's printf with a literal format.
// A call of printf, sprintf or fprintf whose format is a string literal is
// rewritten, once the program is linked and before what it reaches is
// found, as a comma expression of calls of lib/printf.c's __pf_ entries.
// The sink is chosen, each run of the format's characters written, each
// conversion written with its flags and width as constants, and the count
// taken only when the call's value is used.
// A program none of whose calls keeps a format read at run time then never
// reaches format.
//
// A split call writes each piece in turn, where the call computed every
// argument before the first character, so a conversion's argument must
// give the same value when it is computed later.
// So no call, no store, no division (a fault would come after some
// output), no floating conversion to an integer, nothing volatile.
// For sprintf, whose output is memory, an argument also reads no memory but
// a variable whose address is not taken and that no other file can name,
// an automatic or a static.
// A call with any other argument is kept, as is a format with *, a
// precision outside the floating forms, a conversion format would write
// out as it stands, or an argument of the wrong kind for its conversion.
//
// Whether a program's calls are split at all is driver.c's choice.
// It is never at -O0 or under -fno-printf-split, always under -O, and at
// the default and -Os when trial builds show the program's words do not
// grow.
//

#include <stdio.h>
#include <string.h>

#include "check.h"
#include "gen.h"
#include "opt.h"
#include "symbols.h"

// A conversion's how, as lib/printf.c reads it, its letter and its flags.
#define PF_LEFT 0200
#define PF_ZERO 0400
#define PF_PLUS 01000
#define PF_SPACE 02000
#define PF_ALT 04000
#define PF_LONG 010000

#define MAX_PIECES 128
#define MAX_WIDTH 99999

int gPfSplit = 0;               // the program's calls are split (driver.c)
int gPfSplitAllowed = 1;        // -fno-printf-split clears it
int gPfSplitNoWidth = 0;        // -fcontrol-split-no-width drops the width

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
    PIECE_INT,                  // __pf_int
    PIECE_STR,                  // __pf_s
    PIECE_LONG,                 // __pf_long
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
static Plan gPlan;              // the call being planned; static as it is
                                // large, and the walk that plans recurses

// A split call's place and the function the program called there, so a
// break-level refusal names printf, not the entry that reached a device.
typedef struct SplitAt
{
    SrcLoc loc;
    const char *nameP;
    struct SplitAt *nextP;
} SplitAt;

static SplitAt *gSplitAtP;

// The string literal a format argument is, through its decay and its
// conversions to const char *, or NULL.
static StrLit *literalOf(Node *nP)
{
    while( nP && ((nP->kind == N_CONV) || (nP->kind == N_CAST)) &&
           ((nP->op == CV_DECAY) || (nP->op == CV_PTR) || (nP->op == CV_NONE)) )
    {
        nP = nP->aP;
    }
    return ( (nP && (nP->kind == N_STRING))?nP->strP:NULL );
}

// The identifier a call's function expression names directly, or NULL.
static Node *calleeIdent(Node *fP)
{
    while( fP && ((fP->kind == N_CONV) || (fP->kind == N_CAST)) && (fP->op == CV_FUNC2PTR) )
    {
        fP = fP->aP;
    }
    return ( (fP && (fP->kind == N_IDENT) && fP->symP && (fP->symP->kind == SYM_FUNC))?fP:NULL );
}

// Nonzero when an operand's type is an integer or a pointer, so no
// floating routine (which may fault under -fpcheck) computes it.
static int notFloating(Node *nP)
{
    return ( nP && nP->typeP && !typeIsFloating(nP->typeP) );
}

// Nonzero when nP gives the same value computed after some of the call's
// output as before all of it (see the file header); strict for sprintf.
static int lateSafe(Node *nP, int strict)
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
        // untaken once the file is checked; another file may take an
        // external one's.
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

// Add a piece to planP.
// Returns 0 when it has no room.
static int addPiece(Plan *planP, PieceKind kind, int start, int len)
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

// Read the format as lib/printf.c's format reads it, its conversions
// taking argsPP[0 .. argCount).
// Returns 1 when every piece is one a split call writes the same, its
// arguments safe to compute late.
static int planFormat(Plan *planP, Node **argsPP, int argCount)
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
            else if( floating && (i < len) && (cP[i] == '+') )
            {
                how |= PF_PLUS;
            }
            else if( floating && (i < len) && (cP[i] == ' ') )
            {
                how |= PF_SPACE;
            }
            else if( floating && (i < len) && (cP[i] == '#') )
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
        if( floating && (i < len) && (cP[i] == '.') )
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
            // The + space # flags and a precision belong to the floating
            // forms alone; format reads them and ignores them elsewhere,
            // which the split does not copy.
            if( (how & (PF_PLUS | PF_SPACE | PF_ALT)) || (prec >= 0) )
            {
                return 0;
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

// Plan callP.
// Returns 1 when it is a call of the library's printf, sprintf or fprintf
// that can be split, *planP then its pieces.
static int planCall(Node *callP, Plan *planP)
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

// Note the names the program's own files (not the library's) define.
static void noteOwn(Node *itemsP)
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

// An identifier for the library's entry nameP, or NULL when the library
// has none (it was compiled without __C1_PF_ENTRIES, or without the
// conversions' section).
static Node *entryIdent(const char *nameP, SrcLoc loc)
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

// An int constant.
static Node *intConst(long long value, SrcLoc loc)
{
    TaBits bits;
    Type *typeP;

    typeP = typeBasic(TY_INT);
    taFromValue(typeTaKind(typeP), value, &bits);
    return treeConst(loc, typeP, bits);
}

// The call of entry nameP with the arguments argsPP[0 .. count), or NULL
// when the library has no such entry.
static Node *entryCall(const char *nameP, Node **argsPP, int count, SrcLoc loc)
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

// The call writing the text run [start, start + len) of the format.
// One char is written by __pf_chr, more as a string literal by __pf_str.
static Node *textCall(const StrLit *fmtP, int start, int len, SrcLoc loc)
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

// The call writing one piece.
static Node *pieceCall(const Plan *planP, const Piece *pP, SrcLoc loc)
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
    switch( pP->kind )
    {
    case PIECE_INT:
        return entryCall("__pf_int", argsPP, 3, loc);
    case PIECE_STR:
        return entryCall("__pf_s", argsPP, 3, loc);
    case PIECE_LONG:
        return entryCall("__pf_long", argsPP, 3, loc);
    default:
        argsPP[3] = intConst(pP->prec, loc);
        return entryCall("__pf_flt", argsPP, 4, loc);
    }
}

// Rewrite callP, planned, as its pieces' calls joined by commas, with the
// count when its value is used (and always for sprintf, whose end writes
// the terminating zero).
// Returns 0, callP untouched, when the library lacks an entry.
static int rewriteCall(Node *callP, Plan *planP, int unused)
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

static void visitList(Node *nP)
{
    for( ; nP; nP = nP->nextP )
    {
        visitNode(nP, 0);
    }
}

// Find the calls to split under nP, whose value is unused when the context
// discards it; rewrite them under gRewrite, else count them.
static void visitNode(Node *nP, int unused)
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

// Each function of one of the program's own files.
static void visitUnit(Node *itemsP)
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

// Whether any call of the program's own files may be split, read before
// the library is compiled.
// Returns the count of such calls.
int pfSplitCandidates(void)
{
    gOwnPrintf = 0;
    gOwnSprintf = 0;
    gOwnFprintf = 0;
    progEachOwnUnit(noteOwn);
    gCandidates = 0;
    gRewrite = 0;
    progEachOwnUnit(visitUnit);
    return gCandidates;
}

// Split every call that can be, in the program's own files.
// progLink calls it before main's reach is found, when gPfSplit is set.
void pfSplitRewrite(void)
{
    gSplitCount = 0;
    gRewrite = 1;
    progEachOwnUnit(visitUnit);
    gRewrite = 0;
    optCountsAdd("printf", OPT_PRINTF_SPLIT, gSplitCount);
}

// The function the program called where a call was split at loc's line,
// or NULL when none was, for callgraph.c's break-level refusals.
const char *pfSplitCallName(SrcLoc loc)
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

// printf's C99 forms and freopen's putchar.

static int gC99Found;           // a literal holding a C99 form was seen

// Nonzero when the conversion of the format text cP[i ..), just past its
// '%', uses a form lib/printf.c compiles only on demand.
// Those are the length hh, z, j or t, and the conversion p or n.
static int specIsC99(const unsigned short *cP, int len, int i)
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

// Nonzero when the literal holds a conversion specIsC99 accepts.
static int literalIsC99(const StrLit *strP)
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
        if( specIsC99(strP->charsP, strP->len, (i + 1)) )
        {
            return 1;
        }
    }
    return 0;
}

// Look for such a literal anywhere under nP, initializers included.
static void scanC99(Node *nP)
{
    for( ; nP && !gC99Found; nP = nP->nextP )
    {
        if( (nP->kind == N_STRING) && nP->strP && literalIsC99(nP->strP) )
        {
            gC99Found = 1;
            return;
        }
        scanC99(nP->aP);
        scanC99(nP->bP);
        scanC99(nP->cP);
        scanC99(nP->dP);
    }
}

// Nonzero when a string literal of the program's own files holds a
// conversion with C99's hh, z, j or t, or a %p or %n.
// It sets lib/printf.c's __C1_PF_C99 (devices.c), read before the library
// is compiled.
// A literal never used as a format may count too, at the cost of the code.
int pfFormatsC99(void)
{
    gC99Found = 0;
    progEachOwnUnit(scanC99);
    return gC99Found;
}

static Symbol *gSputcharP;      // the library's __c1_sputchar

// Make each use of the external putchar under nP name gSputcharP.
static void redirectNode(Node *nP)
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

// In a program that names freopen, make its own calls of putchar (the
// run-time's, which writes the console) calls of the library's
// __c1_sputchar, which writes stdout wherever it is.
// The library's calls stay the console's.
void pfRedirectPutchar(void)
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
