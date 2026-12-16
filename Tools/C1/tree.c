// tree.c - c1's tree, with node construction, the compiler's memory, and
// the -dump-tree listing.
// Memory is never freed.
// c1 runs once over a program and exits, so every allocation lives until
// then.
// The dump writes one line per declaration or statement, indented by
// nesting, with expressions as S-expressions carrying their types.
// Its lines are compared as text, so its format is kept stable.

#include <stdlib.h>
#include <string.h>

#include "tree.h"
#include "symbols.h"

// Returns size bytes of zeroed memory.
// Out of memory is fatal.
void *
treeAlloc(size_t size)
{
void *P;

    P = calloc(1, size);
    if( !P )
    {
        diagFatal("out of memory");
    }
    return P;
}

// Returns a copy of the string, allocated by treeAlloc.
char *
treeStrdup(const char *sP)
{
char *copyP;
size_t len;

    len = strlen(sP);
    copyP = treeAlloc(len + 1);
    memcpy(copyP, sP, len + 1);
    return copyP;
}

// Returns a new node of the kind at loc, every other field zero.
Node *
treeNew(NodeKind kind, SrcLoc loc)
{
Node *nP;

    nP = treeAlloc(sizeof(Node));
    nP->kind = kind;
    nP->loc = loc;
    return nP;
}

// Returns an integer constant of the type, holding the pattern bits.
Node *
treeConst(SrcLoc loc, Type *typeP, TaBits bits)
{
Node *nP;

    nP = treeNew(N_CONST, loc);
    nP->typeP = typeP;
    nP->bits = bits;
    return nP;
}

// Splits one line of an __asm text, [lineP, lineP + len), into its label
// and its code, as an AsmLine.
// A label is a name, then blanks, then a comma, as am1 writes one.
void
treeAsmLine(const char *lineP, size_t len, AsmLine *outP)
{
const char *endP;
const char *pP;
const char *nameEndP;

    endP = lineP + len;
    for( pP = lineP; (pP + 1) < endP; pP++ )
    {
        if( (pP[0] == '/') && (pP[1] == '/') )
        {
            endP = pP;
            break;
        }
    }
    while( (lineP < endP) && ((*lineP == ' ') || (*lineP == '\t')) )
    {
        lineP++;
    }
    while( (endP > lineP) && ((endP[-1] == ' ') || (endP[-1] == '\t')) )
    {
        endP--;
    }
    outP->labelP = lineP;
    outP->labelLen = 0;
    for( pP = lineP; (pP < endP) && (((*pP >= 'a') && (*pP <= 'z')) || ((*pP >= 'A') && (*pP <= 'Z')) || (*pP == '_')
                                      || ((pP > lineP) && (*pP >= '0') && (*pP <= '9'))); pP++ )
    {
    }
    nameEndP = pP;
    while( (pP < endP) && ((*pP == ' ') || (*pP == '\t')) )
    {
        pP++;
    }
    if( (nameEndP > lineP) && (pP < endP) && (*pP == ',') )
    {
        outP->labelLen = (size_t)(nameEndP - lineP);
        lineP = pP + 1;
        while( (lineP < endP) && ((*lineP == ' ') || (*lineP == '\t')) )
        {
            lineP++;
        }
    }
    outP->codeP = lineP;
    outP->codeLen = (size_t)(endP - lineP);
}

// Returns the list listP with itemP added at its end.
// Either can be NULL.
Node *
treeAppend(Node *listP, Node *itemP)
{
Node *nP;

    if( !listP )
    {
        return itemP;
    }
    for( nP = listP; nP->nextP; nP = nP->nextP )
    {
    }
    nP->nextP = itemP;
    return listP;
}

// Returns treeAppend's result for the parser's file and block item lists,
// which grow only at their end.
// *kP holds the last list appended to and its last node, so the next item
// of that list is linked there without a walk to its end.
Node *
treeAppendTail(Node *listP, Node *itemP, TreeTail *kP)
{
Node *nP;

    if( !listP )
    {
        listP = itemP;
        nP = itemP;
    }
    else
    {
        if( (listP == kP->headP) && kP->tailP && !kP->tailP->nextP )
        {
            nP = kP->tailP;
        }
        else
        {
            for( nP = listP; nP->nextP; nP = nP->nextP )
            {
            }
        }
        nP->nextP = itemP;
    }
    kP->headP = listP;
    kP->tailP = nP;
    if( nP )
    {
        while( kP->tailP->nextP )
        {
            kP->tailP = kP->tailP->nextP;
        }
    }
    return listP;
}

// Writes a constant as its octal pattern and its value, "0777776 (-1)".
// A floating constant, a float included, is folded as a double.
// It is written as the double's three words and its value,
// "0000001 0200000 0000000 (1)".
static void
treeDumpConstText(FILE *outP, Type *typeP, TaBits bits)
{
TaKind kind;

    kind = typeTaKind(typeP);
    if( (kind == TA_F35) || (kind == TA_F27) )
    {
        fprintf(outP, "0%06llo 0%06llo 0%06llo (%.12Lg)", (bits >> 36) & 0777777ULL, (bits >> 18) & 0777777ULL, bits & 0777777ULL, taFloatHost(bits));
        return;
    }
    if( bits == 0 )
    {
        fprintf(outP, "0");
    }
    else
    {
        fprintf(outP, "0%llo", bits);
    }
    if( taIsNegZero(kind, bits) )
    {
        fprintf(outP, " (-0)");
    }
    else
    {
        fprintf(outP, " (%lld)", taToValue(kind, bits));
    }
}

// Returns the dump's name for an expression node kind.
static const char *
treeKindName(NodeKind kind)
{
static const char *namesP[] =
{
    "const", "string", "fiodec", "type340", "ident", "neg", "compl", "not", "addr",
    "deref", "preinc", "predec", "postinc", "postdec", "mul", "div", "mod",
    "add", "sub", "shl", "shr", "lt", "gt", "le", "ge", "eq", "ne", "and",
    "xor", "or", "land", "lor", "assign", "opassign", "cond", "comma",
    "call", "dpy", "dpyi", "sbs", "rotl", "rotr", "member", "complit",
    "cast", "conv"
};

    if( (int)kind <= (int)N_CONV )
    {
        return namesP[kind];
    }
    return "?";
}

// Returns the name of any node kind, statements included, for -dump-ir's
// tags.
// The two kinds after the last are gen.c's operand and object-initializing
// nodes, declared in gen.h.
const char *
treeNodeName(NodeKind kind)
{
static const char *namesP[] =
{
    "exprstmt", "compound", "if", "while", "do", "for", "switch", "case",
    "default", "label", "goto", "break", "continue", "return", "nullstmt",
    "asm", "decl", "tagdef", "funcdef", "desiginit", "desigmember",
    "desigindex", "initlist", "operand", "init"
};

    if( (int)kind <= (int)N_CONV )
    {
        return treeKindName(kind);
    }
    if( (int)kind <= ((int)N_INITLIST + 2) )
    {
        return namesP[(int)kind - (int)N_EXPRSTMT];
    }
    return "?";
}

// Returns the dump's name for a conversion kind.
static const char *
treeConvName(int op)
{
static const char *namesP[] =
{
    "none", "int", "ptr", "byte2word", "word2byte", "int2ptr", "ptr2int",
    "decay", "func2ptr", "void", "int2float", "float2int", "float2float"
};

    return namesP[op];
}

// Writes string characters, escaping all but printable ASCII.
static void
treeDumpChars(FILE *outP, StrLit *strP)
{
int i;
unsigned c;

    fputc('"', outP);
    for( i = 0; i < strP->len; i++ )
    {
        c = strP->charsP[i];
        if( (c == '"') || (c == '\\') )
        {
            fprintf(outP, "\\%c", (int)c);
        }
        else if( (c >= 040) && (c < 0177) )
        {
            fputc((int)c, outP);
        }
        else
        {
            fprintf(outP, "\\%03o", c);
        }
    }
    fputc('"', outP);
}

// Writes an expression as an S-expression, (kind 'type' operands...).
static void
treeDumpExpr(FILE *outP, Node *nP)
{
Node *argP;

    if( !nP )
    {
        fprintf(outP, "-");
        return;
    }
    if( nP->kind == N_DESIGINIT )
    {
        // A designated element is written as its source wrote it, as in
        // (desig .pos[2] init).
        fprintf(outP, "(desig ");
        for( argP = nP->aP; argP; argP = argP->nextP )
        {
            if( argP->kind == N_DESIGMEMBER )
            {
                fprintf(outP, ".%s", argP->nameP);
            }
            else
            {
                fputc('[', outP);
                treeDumpExpr(outP, argP->aP);
                fputc(']', outP);
            }
        }
        fputc(' ', outP);
        treeDumpExpr(outP, nP->bP);
        fputc(')', outP);
        return;
    }
    if( nP->kind > N_CONV )
    {
        // An initializer list, the one non-expression an initializer holds.
        // A subobject nothing initializes is (zero), and a union's list
        // names its member, (list .b ...).
        if( nP->op == INIT_GAP )
        {
            fprintf(outP, "(zero)");
            return;
        }
        fprintf(outP, "(list");
        if( nP->memberP )
        {
            fprintf(outP, " .%s", nP->memberP->nameP);
        }
        for( argP = nP->aP; argP; argP = argP->nextP )
        {
            fputc(' ', outP);
            treeDumpExpr(outP, argP);
        }
        fputc(')', outP);
        return;
    }
    switch( nP->kind )
    {
    case N_CONST:
        if( nP->nameP )
        {
            fprintf(outP, "(error)");
            return;
        }
        fprintf(outP, "(const '%s' ", typeName(nP->typeP));
        treeDumpConstText(outP, nP->typeP, nP->bits);
        fputc(')', outP);
        return;
    case N_STRING:
    case N_FIODEC:
    case N_TYPE340:
        fprintf(outP, "(%s '%s' ", treeKindName(nP->kind), typeName(nP->typeP));
        treeDumpChars(outP, nP->strP);
        fputc(')', outP);
        return;
    case N_IDENT:
        fprintf(outP, "(ident %s '%s')", nP->symP->nameP, typeName(nP->typeP));
        return;
    case N_MEMBER:
        fprintf(outP, "(member %s '%s' ", nP->memberP->nameP, typeName(nP->typeP));
        treeDumpExpr(outP, nP->aP);
        fputc(')', outP);
        return;
    case N_COMPLIT:
        fprintf(outP, "(complit '%s' size %d%s ", typeName(nP->typeP), typeSize(nP->typeP), nP->op?" static":"");
        treeDumpExpr(outP, nP->aP);
        fputc(')', outP);
        return;
    case N_CAST:
    case N_CONV:
        fprintf(outP, "(%s:%s '%s' ", treeKindName(nP->kind), treeConvName(nP->op), typeName(nP->typeP));
        treeDumpExpr(outP, nP->aP);
        fputc(')', outP);
        return;
    case N_OPASSIGN:
        fprintf(outP, "(assign-%s '%s' ", treeKindName((NodeKind)nP->op), typeName(nP->typeP));
        treeDumpExpr(outP, nP->aP);
        fputc(' ', outP);
        treeDumpExpr(outP, nP->bP);
        fputc(')', outP);
        return;
    case N_CALL:
        fprintf(outP, "(call '%s' ", typeName(nP->typeP));
        treeDumpExpr(outP, nP->aP);
        for( argP = nP->bP; argP; argP = argP->nextP )
        {
            fputc(' ', outP);
            treeDumpExpr(outP, argP);
        }
        fputc(')', outP);
        return;
    default:
        fprintf(outP, "(%s '%s'", treeKindName(nP->kind), typeName(nP->typeP));
        if( nP->aP )
        {
            fputc(' ', outP);
            treeDumpExpr(outP, nP->aP);
        }
        if( nP->bP )
        {
            fputc(' ', outP);
            treeDumpExpr(outP, nP->bP);
        }
        if( nP->cP )
        {
            fputc(' ', outP);
            treeDumpExpr(outP, nP->cP);
        }
        fputc(')', outP);
        return;
    }
}

// Writes depth levels of indentation.
static void
treeIndent(FILE *outP, int depth)
{
int i;

    for( i = 0; i < depth; i++ )
    {
        fputs("  ", outP);
    }
}

// Returns the dump's name for a storage class, with a leading space, or "".
static const char *
treeStorageText(int storage)
{
    switch( storage )
    {
    case SC_EXTERN:
        return " extern";
    case SC_STATIC:
        return " static";
    case SC_AUTO:
        return " auto";
    case SC_REGISTER:
        return " register";
    default:
        return "";
    }
}

// Writes one declaration of an object, function, typedef or enumeration
// constant, with its size and its initializer.
static void
treeDumpDecl(FILE *outP, Node *nP, int depth)
{
Symbol *symP;

    symP = nP->symP;
    treeIndent(outP, depth);
    switch( symP->kind )
    {
    case SYM_TYPEDEF:
        fprintf(outP, "typedef %s: %s\n", symP->nameP, typeName(symP->typeP));
        return;
    case SYM_ENUMCONST:
        fprintf(outP, "enumconst %s: int = ", symP->nameP);
        treeDumpConstText(outP, typeBasic(TY_INT), symP->enumBits);
        fputc('\n', outP);
        return;
    case SYM_FUNC:
        fprintf(outP, "function-decl %s: %s%s\n", symP->nameP, typeName(symP->typeP), treeStorageText(symP->storage));
        return;
    default:
        break;
    }
    fprintf(outP, "object %s: %s size %d%s", symP->nameP, typeName(symP->typeP), typeSize(symP->typeP), treeStorageText(symP->storage));
    if( nP->aP && (nP->aP->kind == N_CONST) && !nP->aP->nameP )
    {
        fprintf(outP, " init ");
        treeDumpConstText(outP, nP->aP->typeP, nP->aP->bits);
        fputc('\n', outP);
        return;
    }
    fputc('\n', outP);
    if( nP->aP )
    {
        treeIndent(outP, depth + 1);
        fprintf(outP, "init ");
        treeDumpExpr(outP, nP->aP);
        fputc('\n', outP);
    }
}

// Writes a struct or union's layout, or an enum's name.
static void
treeDumpTag(FILE *outP, Tag *tagP, int depth)
{
Member *mP;

    treeIndent(outP, depth);
    if( tagP->kind == TY_ENUM )
    {
        fprintf(outP, "%s\n", typeName(tagP->typeP));
        return;
    }
    fprintf(outP, "%s size %d\n", typeName(tagP->typeP), tagP->size);
    for( mP = tagP->membersP; mP; mP = mP->nextP )
    {
        treeIndent(outP, depth + 1);
        if( mP->isField )
        {
            // A field's bits lie in the word at its offset, bit 0 the high
            // end.
            fprintf(outP, "field %s: %s offset %d bit %d width %d\n", mP->nameP?mP->nameP:"(unnamed)", typeName(mP->typeP), mP->offset, mP->bitPos, mP->bitWidth);
            continue;
        }
        fprintf(outP, "member %s: %s offset %d size %d\n", mP->nameP, typeName(mP->typeP), mP->offset, typeSize(mP->typeP));
    }
}

static void treeDumpStmt(FILE *outP, Node *nP, int depth);

// Writes a line naming a statement, with an optional expression after it.
static void
treeDumpLine(FILE *outP, int depth, const char *wordP, Node *exprP)
{
    treeIndent(outP, depth);
    fputs(wordP, outP);
    if( exprP )
    {
        fputc(' ', outP);
        treeDumpExpr(outP, exprP);
    }
    fputc('\n', outP);
}

// Writes a statement and everything inside it.
static void
treeDumpStmt(FILE *outP, Node *nP, int depth)
{
Node *itemP;

    if( !nP )
    {
        return;
    }
    switch( nP->kind )
    {
    case N_EXPRSTMT:
        treeDumpLine(outP, depth, "expr", nP->aP);
        return;
    case N_COMPOUND:
        treeDumpLine(outP, depth, "compound", NULL);
        for( itemP = nP->aP; itemP; itemP = itemP->nextP )
        {
            treeDumpStmt(outP, itemP, depth + 1);
        }
        return;
    case N_IF:
        treeDumpLine(outP, depth, "if", nP->aP);
        treeDumpStmt(outP, nP->bP, depth + 1);
        if( nP->cP )
        {
            treeDumpLine(outP, depth, "else", NULL);
            treeDumpStmt(outP, nP->cP, depth + 1);
        }
        return;
    case N_WHILE:
        treeDumpLine(outP, depth, "while", nP->aP);
        treeDumpStmt(outP, nP->bP, depth + 1);
        return;
    case N_DO:
        treeDumpLine(outP, depth, "do", NULL);
        treeDumpStmt(outP, nP->bP, depth + 1);
        treeDumpLine(outP, depth, "do-while", nP->aP);
        return;
    case N_FOR:
        treeDumpLine(outP, depth, "for", NULL);
        treeDumpLine(outP, depth + 1, "for-init", nP->aP);
        treeDumpLine(outP, depth + 1, "for-cond", nP->bP);
        treeDumpLine(outP, depth + 1, "for-step", nP->cP);
        treeDumpStmt(outP, nP->dP, depth + 1);
        return;
    case N_SWITCH:
        treeDumpLine(outP, depth, "switch", nP->aP);
        treeDumpStmt(outP, nP->bP, depth + 1);
        return;
    case N_CASE:
        treeIndent(outP, depth);
        fprintf(outP, "case ");
        treeDumpConstText(outP, nP->typeP, nP->bits);
        fputc('\n', outP);
        treeDumpStmt(outP, nP->aP, depth + 1);
        return;
    case N_DEFAULT:
        treeDumpLine(outP, depth, "default", NULL);
        treeDumpStmt(outP, nP->aP, depth + 1);
        return;
    case N_LABEL:
        treeIndent(outP, depth);
        fprintf(outP, "label %s\n", nP->nameP);
        treeDumpStmt(outP, nP->aP, depth + 1);
        return;
    case N_GOTO:
        treeIndent(outP, depth);
        fprintf(outP, "goto %s\n", nP->nameP);
        return;
    case N_BREAK:
        treeDumpLine(outP, depth, "break", NULL);
        return;
    case N_CONTINUE:
        treeDumpLine(outP, depth, "continue", NULL);
        return;
    case N_RETURN:
        treeDumpLine(outP, depth, "return", nP->aP);
        return;
    case N_NULLSTMT:
        treeDumpLine(outP, depth, "null", NULL);
        return;
    case N_ASM:
        treeIndent(outP, depth);
        fprintf(outP, "asm ");
        treeDumpChars(outP, nP->strP);
        fputc('\n', outP);
        for( itemP = nP->aP; itemP; itemP = itemP->nextP )
        {
            treeDumpLine(outP, depth + 1, "asm-name", itemP);
        }
        return;
    case N_DECL:
        // A file-scope compound literal's object is skipped.
        // Its complit node shows the object where it is written.
        if( nP->symP && nP->symP->isComplit )
        {
            return;
        }
        treeDumpDecl(outP, nP, depth);
        return;
    case N_TAGDEF:
        treeDumpTag(outP, nP->tagP, depth);
        return;
    default:
        treeDumpLine(outP, depth, "?", NULL);
        return;
    }
}

// Writes a function definition with its type, its parameters and its body.
// The node's type is the definition's, whose parameters are the ones the
// body sees.
// The symbol's type can be an earlier prototype's.
static void
treeDumpFunction(FILE *outP, Node *nP)
{
Symbol *symP;
Param *pP;

    symP = nP->symP;
    fprintf(outP, "function %s: %s%s\n", symP->nameP, typeName(nP->typeP), treeStorageText(symP->storage));
    for( pP = nP->typeP->paramsP; pP; pP = pP->nextP )
    {
        fprintf(outP, "  param %s: %s size %d\n", pP->nameP?pP->nameP:"-", typeName(pP->typeP), typeSize(pP->typeP));
    }
    treeDumpStmt(outP, nP->aP, 1);
}

// Writes the -dump-tree listing of a translation unit's external
// declarations, in order.
void
treeDumpUnit(FILE *outP, Node *unitP)
{
Node *nP;

    for( nP = unitP; nP; nP = nP->nextP )
    {
        if( nP->kind == N_FUNCDEF )
        {
            treeDumpFunction(outP, nP);
        }
        else
        {
            treeDumpStmt(outP, nP, 0);
        }
    }
}
