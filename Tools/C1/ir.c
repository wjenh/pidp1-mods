// ir.c - c1's intermediate form.
// It holds the opcode table, the operand records and their recognizer, the
// blocks and the flow graph, and -dump-ir.
//
// gen.c's operand helpers record what each word they build names, such as a
// frame word, a static object or a pool constant, as they build its text.
// emit.c decodes every instruction appended, its opcode by the table and its
// operand by those records.
// A text no helper recorded is classified by the recognizer, which knows
// the fixed forms c1 writes (F3a2, c_x, [0177], law i 07, 9s, F3r-F3z).
// What it does not know is opaque, and every analysis treats an
// instruction with an opaque operand as reading and writing every word, so
// a missed record costs a missed rule, never wrong code.
// The census of -dump-ir counts them.

#include <stdlib.h>
#include <string.h>

#include "dataflow.h"
#include "emit.h"
#include "gen.h"
#include "ir.h"
#include "symbols.h"

int gIrNoRecognize = 0;
int gIrNoSetjmpEdges = 0;
int gIrAbsDirect = 0;
int gIrAsmByText = 0;
struct Insn *const *gIrEntriesPP = NULL;
int gIrEntries = 0;
int gIrDump = 0;
Node *gIrNodeP = NULL;

// The opcode table.

// The cycle times are the PDP-1 handbook's (F15D), 10 microseconds for an
// instruction that refers to memory once more than its fetch, 5 for a jump,
// law, the operate group, a skip or a shift, 5 more for each level of
// indirection.
// mul takes about 20 and div about 35.
// An IOT, a data word and an overlay call have no time here.
#define A LOC_AC
#define I LOC_IO
#define V LOC_OV
#define M LOC_MEM
static const OpInfo gOps[] =
{
    // name       words time reads      writes     flags                 role
    // The memory reference group.
    { "lac",      1,  10,  M,         A,         0,                    ROLE_MEM },
    { "dac",      1,  10,  A,         M,         0,                    ROLE_MEM },
    // dap and dip store part of AC and keep the rest of the word, so each
    // reads the word it writes.
    { "dap",      1,  10,  A|M,       M,         0,                    ROLE_MEM },
    { "dip",      1,  10,  A|M,       M,         0,                    ROLE_MEM },
    { "add",      1,  10,  A|M,       A|V,       0,                    ROLE_MEM },
    { "sub",      1,  10,  A|M,       A|V,       0,                    ROLE_MEM },
    { "and",      1,  10,  A|M,       A,         0,                    ROLE_MEM },
    { "ior",      1,  10,  A|M,       A,         0,                    ROLE_MEM },
    { "xor",      1,  10,  A|M,       A,         0,                    ROLE_MEM },
    { "lio",      1,  10,  M,         I,         0,                    ROLE_MEM },
    { "dio",      1,  10,  I,         M,         0,                    ROLE_MEM },
    { "dzm",      1,  10,  0,         M,         0,                    ROLE_MEM },
    { "idx",      1,  10,  M,         A|M,       0,                    ROLE_MEM },
    { "isp",      1,  10,  M,         A|M,       OPF_SKIP,             ROLE_MEM },
    { "sad",      1,  10,  A|M,       0,         OPF_SKIP,             ROLE_MEM },
    { "sas",      1,  10,  A|M,       0,         OPF_SKIP,             ROLE_MEM },
    { "mul",      1,  20,  A|M,       A|I,       0,                    ROLE_MEM },
    { "div",      1,  35,  A|I|M,     A|I,       OPF_SKIP,             ROLE_MEM },
    { "law",      1,   5,  0,         A,         0,                    ROLE_IMM },
    // The transfers.
    // jsp leaves the return in AC, jda stores AC at its routine's first
    // word.
    // The analyses give a call's effects.
    { "jmp",      1,   5,  0,         0,         OPF_JUMP,             ROLE_TARGET },
    { "jmp i",    1,  10,  M,         0,         OPF_JUMP|OPF_INDIRECT, ROLE_MEM },
    { "jsp",      1,   5,  0,         A,         OPF_CALL,             ROLE_TARGET },
    { "jsp i",    1,  10,  M,         A,         OPF_CALL|OPF_INDIRECT, ROLE_MEM },
    { "jda",      1,  10,  A,         A,         OPF_CALL,             ROLE_TARGET },
    { "%%ovcall", 4,  -1,  0,         A,         OPF_CALL,             ROLE_OVCALL },
    { "",         1,  -1,  0,         0,         0,                    ROLE_DATA },
    // The operate group.
    { "cla",      1,   5,  0,         A,         0,                    ROLE_NONE },
    { "cli",      1,   5,  0,         I,         0,                    ROLE_NONE },
    { "cma",      1,   5,  A,         A,         0,                    ROLE_NONE },
    { "clc",      1,   5,  0,         A,         0,                    ROLE_NONE },
    { "nop",      1,   5,  0,         0,         0,                    ROLE_NONE },
    { "hlt",      1,   5,  0,         0,         OPF_JUMP,             ROLE_NONE },
    // The PDP-1D's lai, AC from IO, and lia, IO from AC.
    { "lai",      1,   5,  I,         A,         0,                    ROLE_NONE },
    { "lia",      1,   5,  A,         I,         0,                    ROLE_NONE },
    // The skips, as written and as the peephole inverts them.
    // szo clears the flag it tests.
    { "sza",      1,   5,  A,         0,         OPF_SKIP,             ROLE_NONE },
    { "sza i",    1,   5,  A,         0,         OPF_SKIP,             ROLE_NONE },
    { "spa",      1,   5,  A,         0,         OPF_SKIP,             ROLE_NONE },
    { "spa i",    1,   5,  A,         0,         OPF_SKIP,             ROLE_NONE },
    { "sma",      1,   5,  A,         0,         OPF_SKIP,             ROLE_NONE },
    { "sma i",    1,   5,  A,         0,         OPF_SKIP,             ROLE_NONE },
    // The combined skip of a comparison skips on AC 0 or below, -0 by its
    // sign.
    // With i it skips on AC above 0.
    { "sza sma",  1,   5,  A,         0,         OPF_SKIP,             ROLE_NONE },
    { "sza sma i", 1,  5,  A,         0,         OPF_SKIP,             ROLE_NONE },
    { "szo",      1,   5,  V,         V,         OPF_SKIP,             ROLE_NONE },
    { "szo i",    1,   5,  V,         V,         OPF_SKIP,             ROLE_NONE },
    { "spi",      1,   5,  I,         0,         OPF_SKIP,             ROLE_NONE },
    { "spi i",    1,   5,  I,         0,         OPF_SKIP,             ROLE_NONE },
    { "szf",      1,   5,  0,         0,         OPF_SKIP,             ROLE_NONE },
    { "szs",      1,   5,  0,         0,         OPF_SKIP,             ROLE_NONE },
    // The one-word flag clear (gen.c's CLEAR_OV).
    // No AC fails both spa and sma, so with i it never skips, and szo
    // clears the flag.
    // It is not a skip.
    // The passes give it szo's clear by its first word.
    { "szo i spa sma", 1, 5, 0,         V,         0,                    ROLE_NONE },
    // The shifts and rotates.
    { "ral",      1,   5,  A,         A,         0,                    ROLE_SHIFT },
    { "rar",      1,   5,  A,         A,         0,                    ROLE_SHIFT },
    { "sal",      1,   5,  A,         A,         0,                    ROLE_SHIFT },
    { "sar",      1,   5,  A,         A,         0,                    ROLE_SHIFT },
    { "ril",      1,   5,  I,         I,         0,                    ROLE_SHIFT },
    { "rir",      1,   5,  I,         I,         0,                    ROLE_SHIFT },
    { "sil",      1,   5,  I,         I,         0,                    ROLE_SHIFT },
    { "sir",      1,   5,  I,         I,         0,                    ROLE_SHIFT },
    { "rcl",      1,   5,  A|I,       A|I,       0,                    ROLE_SHIFT },
    { "rcr",      1,   5,  A|I,       A|I,       0,                    ROLE_SHIFT },
    { "scl",      1,   5,  A|I,       A|I,       0,                    ROLE_SHIFT },
    { "scr",      1,   5,  A|I,       A|I,       0,                    ROLE_SHIFT },
    // The IOTs of the clock and switches, the sequence break system and the
    // Type 30 display.
    // Each reads and writes everything.
    { "cks",      1,  -1,  LOC_ALL,   LOC_ALL,   OPF_IOT,              ROLE_NONE },
    { "esm",      1,  -1,  LOC_ALL,   LOC_ALL,   OPF_IOT,              ROLE_NONE },
    { "lsm",      1,  -1,  LOC_ALL,   LOC_ALL,   OPF_IOT,              ROLE_NONE },
    { "cbs",      1,  -1,  LOC_ALL,   LOC_ALL,   OPF_IOT,              ROLE_NONE },
    { "isb",      1,  -1,  LOC_ALL,   LOC_ALL,   OPF_IOT,              ROLE_FIELD },
    { "asc",      1,  -1,  LOC_ALL,   LOC_ALL,   OPF_IOT,              ROLE_FIELD },
    { "dsc",      1,  -1,  LOC_ALL,   LOC_ALL,   OPF_IOT,              ROLE_FIELD },
    { "dpy",      1,  -1,  LOC_ALL,   LOC_ALL,   OPF_IOT,              ROLE_FIELD },
    { "dpy-i",    1,  -1,  LOC_ALL,   LOC_ALL,   OPF_IOT,              ROLE_FIELD },
    { NULL,       0,   0,  0,         0,         0,                    ROLE_NONE }
};
#undef A
#undef I
#undef V
#undef M

// Returns the table's row for a mnemonic, or NULL when it has none.
const OpInfo *
irOpInfo(const char *opP)
{
int i;

    for( i = 0; gOps[i].nameP; i++ )
    {
        if( strcmp(gOps[i].nameP, opP) == 0 )
        {
            return &gOps[i];
        }
    }
    return NULL;
}

// Names.

// What a structured name is, its class and, for a frame word, its
// function, part and number.
typedef struct NameInfo
{
    NameClass nameClass;
    int fn;
    char part;
    int index;
} NameInfo;

// Returns nonzero for a char an am1 name may start with.
static int
nameStart(int c)
{
    return ( ((c >= 'A') && (c <= 'Z')) || ((c >= 'a') && (c <= 'z')) || (c == '_') );
}

// Returns nonzero for a char an am1 name may hold.
static int
nameChar(int c)
{
    return ( nameStart(c) || ((c >= '0') && (c <= '9')) );
}

// Returns the digits at *pPP, read in decimal, and advances past them.
// Returns -1 when there are none.
static int
decimalAt(const char **pPP)
{
const char *pP;
int value;

    pP = *pPP;
    if( (*pP < '0') || (*pP > '9') )
    {
        return -1;
    }
    for( value = 0; (*pP >= '0') && (*pP <= '9'); pP++ )
    {
        value = (value * 10) + (*pP - '0');
    }
    *pPP = pP;
    return value;
}

// Returns nonzero when textP is prefixP followed by decimal digits and
// nothing else.
static int
prefixDigits(const char *textP, const char *prefixP)
{
size_t len;
const char *pP;

    len = strlen(prefixP);
    if( strncmp(textP, prefixP, len) != 0 )
    {
        return 0;
    }
    pP = textP + len;
    return ( (decimalAt(&pP) >= 0) && (*pP == '\0') );
}

// Classifies one of the names that layout.c, gen.c and the run-time write.
// A name it does not know is NAME_NONE.
static void
classifyName(const char *nameP, NameInfo *infoP)
{
const char *pP;
const char *tailP;
int fn;
int index;

    infoP->nameClass = NAME_NONE;
    infoP->fn = -1;
    infoP->part = 0;
    infoP->index = 0;
    if( prefixDigits(nameP, "Fio") || prefixDigits(nameP, "T3") )
    {
        infoP->nameClass = NAME_FIODEC;
        return;
    }
    if( prefixDigits(nameP, "Str") )
    {
        infoP->nameClass = NAME_STRING;
        return;
    }
    if( nameP[0] == 'S' )
    {
        // A function's static, S<k> and its C name.
        pP = nameP + 1;
        if( (decimalAt(&pP) >= 0) && layoutNameTail(pP) )
        {
            infoP->nameClass = NAME_STATIC;
            return;
        }
    }
    if( nameP[0] == 'F' )
    {
        pP = nameP + 1;
        fn = decimalAt(&pP);
        if( fn < 0 )
        {
            return;
        }
        infoP->fn = fn;
        if( ((*pP == 'r') || (*pP == 'q') || (*pP == 'b') || (*pP == 's') || (*pP == 'z')) && (pP[1] == '\0') )
        {
            infoP->nameClass = NAME_FRAME;
            infoP->part = *pP;
            return;
        }
        if( (*pP == 'i') && (pP[1] == '\0') )
        {
            // The function's pointer entry.
            infoP->nameClass = NAME_ENTRY;
            return;
        }
        if( (*pP == 'p') || (*pP == 'a') || (*pP == 't') || (*pP == 'L') )
        {
            infoP->part = *pP;
            pP++;
            index = decimalAt(&pP);
            // A parameter's or an automatic's label may carry its C name.
            if( (index >= 0) && (((infoP->part == 'p') || (infoP->part == 'a'))?layoutNameTail(pP):(*pP == '\0')) )
            {
                infoP->index = index;
                infoP->nameClass = ( (infoP->part == 'L')?NAME_LABEL:NAME_FRAME );
            }
        }
        if( infoP->nameClass == NAME_NONE )
        {
            infoP->fn = -1;
            infoP->part = 0;
        }
        return;
    }
    if( (strncmp(nameP, "c_", 2) == 0) && nameP[2] )
    {
        infoP->nameClass = NAME_STATIC;
        return;
    }
    if( strncmp(nameP, "cs", 2) == 0 )
    {
        pP = nameP + 2;
        if( (decimalAt(&pP) >= 0) && (*pP == '_') && pP[1] )
        {
            infoP->nameClass = NAME_STATIC;
        }
        return;
    }
    if( (strncmp(nameP, "ci", 2) == 0) || (strncmp(nameP, "Bci", 3) == 0) )
    {
        // A file's inline definition of a function, ci<file>_name
        // (callgraph.c's callLabel), or its break-level copy.
        pP = nameP + ( (nameP[0] == 'B')?3:2 );
        if( (decimalAt(&pP) >= 0) && (*pP == '_') && pP[1] )
        {
            infoP->nameClass = NAME_ENTRY;
        }
        return;
    }
    if( (strncmp(nameP, "Bc_", 3) == 0) || (strncmp(nameP, "Bcs", 3) == 0) )
    {
        // A function's break-level copy (callgraph.c).
        infoP->nameClass = NAME_ENTRY;
        return;
    }
    if( (nameP[0] == '_') && (nameP[1] == '_') && nameP[2] )
    {
        // A run-time function's parameter, __name_p<k>, its pointer entry,
        // __name_i, or one of the run-time's words or routines.
        tailP = strrchr(nameP, '_');
        if( (tailP > nameP + 2) && (tailP[1] == 'p') )
        {
            pP = tailP + 2;
            index = decimalAt(&pP);
            if( (index >= 0) && (*pP == '\0') )
            {
                infoP->nameClass = NAME_FRAME;
                infoP->part = 'p';
                infoP->index = index;
                return;
            }
        }
        if( (tailP > nameP + 2) && (strcmp(tailP, "_i") == 0) )
        {
            infoP->nameClass = NAME_ENTRY;
            return;
        }
        infoP->nameClass = NAME_RUNTIME;
    }
}

// Address expressions.

// An address expression linear in one name, coef * name + konst, with coef
// 0 for a number, 1 for a word address, 2 for a byte address.
typedef struct Linear
{
    const char *nameP;
    size_t nameLen;
    long coef;
    long konst;
} Linear;

static int parseSum(const char **pPP, Linear *lP);

// Parses a factor, which is an octal number, a name, a parenthesized sum,
// or a negated factor.
// Returns 1 on success, 0 when the text is not one.
static int
parseFactor(const char **pPP, Linear *lP)
{
const char *pP;
char *endP;

    pP = *pPP;
    if( *pP == '(' )
    {
        pP++;
        if( !parseSum(&pP, lP) || (*pP != ')') )
        {
            return 0;
        }
        *pPP = pP + 1;
        return 1;
    }
    if( *pP == '-' )
    {
        pP++;
        if( !parseFactor(&pP, lP) )
        {
            return 0;
        }
        lP->coef = -lP->coef;
        lP->konst = -lP->konst;
        *pPP = pP;
        return 1;
    }
    if( (*pP >= '0') && (*pP <= '7') )
    {
        lP->nameP = NULL;
        lP->nameLen = 0;
        lP->coef = 0;
        lP->konst = strtol(pP, &endP, 8);
        if( nameChar(*endP) )
        {
            return 0;
        }
        *pPP = endP;
        return 1;
    }
    if( nameStart(*pP) )
    {
        lP->nameP = pP;
        while( nameChar(*pP) )
        {
            pP++;
        }
        lP->nameLen = (size_t)(pP - lP->nameP);
        lP->coef = 1;
        lP->konst = 0;
        *pPP = pP;
        return 1;
    }
    return 0;
}

// Parses factors joined by * and /, each product or quotient by a number.
// Returns 1 on success, 0 when the text is not one.
static int
parseProduct(const char **pPP, Linear *lP)
{
Linear r;
char op;

    if( !parseFactor(pPP, lP) )
    {
        return 0;
    }
    while( (**pPP == '*') || (**pPP == '/') )
    {
        op = **pPP;
        (*pPP)++;
        if( !parseFactor(pPP, &r) )
        {
            return 0;
        }
        if( op == '*' )
        {
            if( r.coef == 0 )
            {
                lP->coef *= r.konst;
                lP->konst *= r.konst;
            }
            else if( lP->coef == 0 )
            {
                r.coef *= lP->konst;
                r.konst *= lP->konst;
                *lP = r;
            }
            else
            {
                return 0;
            }
        }
        else
        {
            // (X*2)/2 and (X*2+1)/2 are X, since am1's division drops the
            // remainder and X is a whole word address.
            if( (r.coef != 0) || (r.konst <= 0) || ((lP->coef % r.konst) != 0) || (lP->konst < 0) )
            {
                return 0;
            }
            lP->coef /= r.konst;
            lP->konst /= r.konst;
        }
    }
    return 1;
}

// Parses products joined by + and -, in one name at most.
// Returns 1 on success, 0 when the text is not one.
static int
parseSum(const char **pPP, Linear *lP)
{
Linear r;
char op;

    if( !parseProduct(pPP, lP) )
    {
        return 0;
    }
    while( (**pPP == '+') || (**pPP == '-') )
    {
        op = **pPP;
        (*pPP)++;
        if( !parseProduct(pPP, &r) )
        {
            return 0;
        }
        if( op == '-' )
        {
            r.coef = -r.coef;
            r.konst = -r.konst;
        }
        if( (r.coef != 0) && (lP->coef != 0) )
        {
            if( (r.nameLen != lP->nameLen) || (strncmp(r.nameP, lP->nameP, r.nameLen) != 0) )
            {
                return 0;
            }
        }
        if( lP->coef == 0 )
        {
            lP->nameP = r.nameP;
            lP->nameLen = r.nameLen;
        }
        lP->coef += r.coef;
        lP->konst += r.konst;
    }
    return 1;
}

// Parses the whole of textP as a linear address expression.
// Returns 1 on success, 0 when textP is not one.
static int
parseLinear(const char *textP, Linear *lP)
{
const char *pP;

    pP = textP;
    if( !parseSum(&pP, lP) || (*pP != '\0') )
    {
        return 0;
    }
    if( lP->coef == 0 )
    {
        lP->nameP = NULL;
        lP->nameLen = 0;
    }
    return 1;
}

// Returns 18 bits of a value, a negative one as its magnitude's complement.
static unsigned long
wordBits(long value)
{
    if( value < 0 )
    {
        return ( (~(unsigned long)(-value)) & 0777777UL );
    }
    return ( (unsigned long)value & 0777777UL );
}

// The intern tables.

#define IR_BUCKETS 1024

// The helpers' records by text, and every operand decoded by role and
// text, both for one function.
// The tables in use are the function's being generated, or the one
// genAll's passes are on.
struct IrTables
{
    Operand *notesPP[IR_BUCKETS];
    Operand *internPP[IR_BUCKETS];
};

static IrTables gFirstTables;
static IrTables *gTablesP = &gFirstTables;
static Operand **gNotesPP = gFirstTables.notesPP;
static Operand **gInternPP = gFirstTables.internPP;

// Returns the bucket of a text and role in the intern tables.
static unsigned
hashText(const char *textP, int role)
{
unsigned h;

    h = 5381u + (unsigned)role;
    while( *textP )
    {
        h = (h * 33u) ^ (unsigned char)*textP;
        textP++;
    }
    return ( h % IR_BUCKETS );
}

// Returns the record of a text and role in tablePP, or NULL when it has
// none.
static Operand *
findIn(Operand **tablePP, const char *textP, int role)
{
Operand *oP;

    for( oP = tablePP[hashText(textP, role)]; oP; oP = oP->nextP )
    {
        if( ((int)oP->role == role) && (strcmp(oP->textP, textP) == 0) )
        {
            return oP;
        }
    }
    return NULL;
}

// Adds a record to tablePP.
static void
addTo(Operand **tablePP, Operand *oP)
{
unsigned h;

    h = hashText(oP->textP, (int)oP->role);
    oP->nextP = tablePP[h];
    tablePP[h] = oP;
}

// Returns a new record for an operand, with no function.
static Operand *
newOperand(const char *textP, OpRole role, OperandKind kind)
{
Operand *oP;

    oP = treeAlloc(sizeof(Operand));
    oP->textP = treeStrdup(textP);
    oP->role = role;
    oP->kind = kind;
    oP->fn = -1;
    return oP;
}

// Starts a new function's records, empty.
void
irBeginFunction(void)
{
    irUseTables(treeAlloc(sizeof(IrTables)));
}

// Returns the current function's records, to keep on it.
IrTables *
irTables(void)
{
    return gTablesP;
}

// Makes tP's records the ones decoding uses again.
void
irUseTables(IrTables *tP)
{
    gTablesP = tP;
    gNotesPP = tP->notesPP;
    gInternPP = tP->internPP;
}

// Puts the C object's properties on a word's record.
static void
noteObject(Operand *oP, Symbol *symP)
{
    oP->symP = symP;
    if( symP )
    {
        oP->isVolatile = ( symP->typeP && (symP->typeP->quals & Q_VOLATILE) );
        oP->addrTaken = symP->addressTaken;
    }
    if( (oP->kind == OPND_STATIC) && gEmitSharedP && gEmitSharedP(oP->textP) )
    {
        oP->shared = 1;
    }
}

// Fills a word's kind and name from the name it is built on.
static void
wordFromName(Operand *oP, const char *nameP, size_t len)
{
NameInfo info;
char *baseP;

    baseP = treeAlloc(len + 1);
    memcpy(baseP, nameP, len);
    baseP[len] = '\0';
    classifyName(baseP, &info);
    oP->baseP = baseP;
    oP->nameClass = info.nameClass;
    oP->fn = info.fn;
    oP->part = info.part;
    oP->index = info.index;
    switch( info.nameClass )
    {
    case NAME_FRAME:
        oP->kind = OPND_FRAME;
        break;
    case NAME_STATIC:
    case NAME_STRING:
    case NAME_FIODEC:
        oP->kind = OPND_STATIC;
        break;
    case NAME_RUNTIME:
        oP->kind = OPND_RUNTIME;
        break;
    default:
        oP->kind = OPND_OPAQUE;
        break;
    }
}

// Records that textP is a word of a frame, a static object or the run-time,
// named by a name alone, symP its C object or NULL.
void
irNoteWord(const char *textP, Symbol *symP)
{
Operand *oP;

    if( !textP )
    {
        return;
    }
    if( (oP = findIn(gNotesPP, textP, ROLE_MEM)) )
    {
        // A word first recorded without its object, such as a callee's
        // parameter stored by a call, learns it where a variable names it.
        if( !oP->symP && symP && !oP->indirect && (oP->offset == 0) )
        {
            noteObject(oP, symP);
        }
        return;
    }
    oP = newOperand(textP, ROLE_MEM, OPND_OPAQUE);
    wordFromName(oP, textP, strlen(textP));
    oP->recorded = 1;
    noteObject(oP, symP);
    addTo(gNotesPP, oP);
}

// Records that textP is a pool literal holding bits.
void
irNoteConst(const char *textP, unsigned long bits)
{
Operand *oP;

    if( !textP || findIn(gNotesPP, textP, ROLE_MEM) )
    {
        return;
    }
    oP = newOperand(textP, ROLE_MEM, OPND_CONST);
    oP->bits = (bits & 0777777UL);
    oP->recorded = 1;
    addTo(gNotesPP, oP);
}

// Puts in *opPP and argP the form that loads bits into AC with no memory
// reference, cla, law n, or law i n, whose n is the complement, so -0 is
// law i 0.
// Returns 1 for a form, 0 when none does and the pattern needs a pool word.
int
irLoadForm(unsigned long bits, const char **opPP, char *argP, size_t size)
{
unsigned long n;

    bits &= 0777777UL;
    n = ( (~bits) & 0777777UL );
    if( bits == 0 )
    {
        *opPP = "cla";
        argP[0] = '\0';
    }
    else if( bits <= 07777 )
    {
        *opPP = "law";
        snprintf(argP, size, "0%lo", bits);
    }
    else if( n <= 07777 )
    {
        *opPP = "law";
        snprintf(argP, size, "i 0%lo", n);
    }
    else
    {
        return 0;
    }
    return 1;
}

// Records that textP is the word `words` past the recorded word baseP.
void
irNoteOffset(const char *textP, const char *baseP, int words)
{
Operand *bP;
Operand *oP;

    if( !textP || !baseP || findIn(gNotesPP, textP, ROLE_MEM) || !(bP = findIn(gNotesPP, baseP, ROLE_MEM)) || (bP->kind == OPND_CONST) || bP->indirect )
    {
        return;
    }
    oP = treeAlloc(sizeof(Operand));
    *oP = *bP;
    oP->textP = treeStrdup(textP);
    oP->offset = bP->offset + words;
    if( (oP->kind == OPND_STATIC) && gEmitSharedP )
    {
        oP->shared = gEmitSharedP(oP->textP);
    }
    addTo(gNotesPP, oP);
}

// Records that textP, "i W", reads or writes through the recorded word
// wordP.
void
irNoteIndirect(const char *textP, const char *wordP)
{
Operand *bP;
Operand *oP;

    if( !textP || !wordP || findIn(gNotesPP, textP, ROLE_MEM) || !(bP = findIn(gNotesPP, wordP, ROLE_MEM)) || (bP->kind == OPND_CONST) || bP->indirect )
    {
        return;
    }
    oP = treeAlloc(sizeof(Operand));
    *oP = *bP;
    oP->textP = treeStrdup(textP);
    oP->indirect = 1;
    addTo(gNotesPP, oP);
}

// The recognizer.

// Gives a name used in an address the C object of its recorded word.
static void
addressObject(Operand *oP)
{
Operand *nP;

    if( oP->baseP && (nP = findIn(gNotesPP, oP->baseP, ROLE_MEM)) && !nP->indirect && (nP->offset == 0) )
    {
        oP->symP = nP->symP;
        oP->isVolatile = nP->isVolatile;
        oP->addrTaken = nP->addrTaken;
    }
}

// Fills in an address constant, coef * name + konst, as an OPND_ADDR or a
// number.
static void
addressOf(Operand *oP, const Linear *lP)
{
NameInfo info;
char *baseP;

    if( lP->coef == 0 )
    {
        oP->kind = OPND_IMM;
        oP->bits = wordBits(lP->konst);
        return;
    }
    if( (lP->coef != 1) && (lP->coef != 2) )
    {
        return;
    }
    baseP = treeAlloc(lP->nameLen + 1);
    memcpy(baseP, lP->nameP, lP->nameLen);
    baseP[lP->nameLen] = '\0';
    classifyName(baseP, &info);
    if( info.nameClass == NAME_NONE )
    {
        return;
    }
    oP->kind = OPND_ADDR;
    oP->baseP = baseP;
    oP->nameClass = info.nameClass;
    oP->fn = info.fn;
    oP->part = info.part;
    oP->index = info.index;
    oP->byte = ( lP->coef == 2 );
    oP->offset = lP->konst;
    addressObject(oP);
}

// Recognizes a memory operand, a pool literal or a word, at times through
// "i ".
static void
recognizeMem(Operand *oP, const char *textP)
{
Linear lin;
char inner[256];
size_t len;

    if( (textP[0] == 'i') && (textP[1] == ' ') )
    {
        oP->indirect = 1;
        textP += 2;
    }
    len = strlen(textP);
    if( (textP[0] == '[') && (len >= 2) && (textP[len - 1] == ']') && (len - 2 < sizeof(inner)) )
    {
        memcpy(inner, textP + 1, len - 2);
        inner[len - 2] = '\0';
        if( oP->indirect || !parseLinear(inner, &lin) )
        {
            return;
        }
        if( lin.coef == 0 )
        {
            oP->kind = OPND_CONST;
            oP->bits = wordBits(lin.konst);
            return;
        }
        addressOf(oP, &lin);
        return;
    }
    if( !parseLinear(textP, &lin) )
    {
        return;
    }
    if( lin.coef == 0 )
    {
        oP->kind = OPND_ABS;
        oP->bits = wordBits(lin.konst);
        return;
    }
    if( lin.coef != 1 )
    {
        return;
    }
    wordFromName(oP, lin.nameP, lin.nameLen);
    if( oP->kind == OPND_OPAQUE )
    {
        oP->baseP = NULL;
        return;
    }
    oP->offset = lin.konst;
    addressObject(oP);
    if( (oP->kind == OPND_STATIC) && gEmitSharedP && gEmitSharedP(oP->textP + (oP->indirect?2:0)) )
    {
        oP->shared = 1;
    }
}

// Returns the operand text for an instruction written in the given bank that
// reads or writes the word at a constant address, a number or a sum of them.
// Any other operand comes back as argP.
// Notes:
// - An instruction's own 12 bits reach only its bank, and more bits than
//   that would change the instruction itself.
//   So an address in another bank goes through a pool word, "i [N]", and one
//   in this bank keeps its low 12 bits alone.
// - Bank -1 stands for a bank not known yet, which no address is in.
// - An indirect already goes through its word, so one through a word in
//   another bank cannot be written.
//   No pass makes one, since each copies such a pointer to the frame first.
const char *
irConstOperand(const char *opP, const char *argP, int bank)
{
const OpInfo *infoP;
const char *wordP;
Linear lin;
char text[32];
unsigned addr;
int indirect;

    if( gIrAbsDirect || !argP )
    {
        return argP;
    }
    indirect = ( (argP[0] == 'i') && (argP[1] == ' ') );
    wordP = argP + (indirect?2:0);
    // Nearly every operand starts with a name or a bracket.
    if( (wordP[0] < '0') || (wordP[0] > '7') )
    {
        return argP;
    }
    infoP = irOpInfo(opP);
    if( !infoP || (infoP->role != ROLE_MEM) || !parseLinear(wordP, &lin) || (lin.coef != 0) )
    {
        return argP;
    }
    addr = (unsigned)(wordBits(lin.konst) & 0177777);
    if( (int)(addr >> 12) == bank )
    {
        if( lin.konst == (long)(addr & 07777) )
        {
            return argP;
        }
        snprintf(text, sizeof(text), "%s0%o", (indirect?"i ":""), (addr & 07777));
        return treeStrdup(text);
    }
    if( indirect || (infoP->flags & OPF_INDIRECT) )
    {
        diagFatal("internal error: %s %s goes through a word in another bank", opP, argP);
    }
    snprintf(text, sizeof(text), "i [0%o]", addr);
    return treeStrdup(text);
}

// Recognizes a transfer's target, a label of the function, a function's
// entry, or a run-time routine.
static void
recognizeTarget(Operand *oP, const char *textP)
{
NameInfo info;

    classifyName(textP, &info);
    switch( info.nameClass )
    {
    case NAME_LABEL:
        oP->kind = OPND_LABEL;
        break;
    case NAME_ENTRY:
    case NAME_STATIC:
        oP->kind = OPND_ENTRY;
        break;
    case NAME_RUNTIME:
        oP->kind = OPND_ROUTINE;
        break;
    default:
        return;
    }
    oP->baseP = oP->textP;
    oP->nameClass = info.nameClass;
    oP->fn = info.fn;
    oP->index = info.index;
}

// Returns nonzero when textP is an octal number alone, with its value in
// *valueP.
static int
octalNumber(const char *textP, long *valueP)
{
char *endP;

    if( (*textP < '0') || (*textP > '7') )
    {
        return 0;
    }
    *valueP = strtol(textP, &endP, 8);
    return ( *endP == '\0' );
}

// Recognizes a word of data after a call, a number, an address, or a count
// of words, "A-B" or "A-(B)".
static void
recognizeData(Operand *oP, const char *textP)
{
Linear lin;
Linear lo;
char left[256];
const char *minusP;
const char *rightP;
size_t len;
long value;

    if( octalNumber(textP, &value) )
    {
        oP->kind = OPND_IMM;
        oP->bits = wordBits(value);
        return;
    }
    if( parseLinear(textP, &lin) )
    {
        addressOf(oP, &lin);
        return;
    }
    // The first '-' outside parentheses splits the count's two addresses.
    minusP = strchr(textP, '-');
    if( !minusP || (minusP == textP) || ((size_t)(minusP - textP) >= sizeof(left)) )
    {
        return;
    }
    len = (size_t)(minusP - textP);
    memcpy(left, textP, len);
    left[len] = '\0';
    rightP = minusP + 1;
    if( parseLinear(left, &lin) && (lin.coef == 1) && parseLinear(rightP, &lo) && (lo.coef == 1) )
    {
        addressOf(oP, &lin);
        if( oP->kind == OPND_ADDR )
        {
            oP->kind = OPND_COUNT;
        }
    }
}

// Fills in what an operand is, by the recognizer.
static void
recognize(Operand *oP, const char *textP)
{
Linear lin;
long value;
const char *commaP;

    switch( oP->role )
    {
    case ROLE_NONE:
        break;
    case ROLE_MEM:
        recognizeMem(oP, textP);
        break;
    case ROLE_IMM:
        if( (textP[0] == 'i') && (textP[1] == ' ') && octalNumber(textP + 2, &value) )
        {
            oP->kind = OPND_IMM;
            oP->bits = ( (~(unsigned long)value) & 0777777UL );
        }
        else if( parseLinear(textP, &lin) )
        {
            addressOf(oP, &lin);
        }
        break;
    case ROLE_SHIFT:
        if( (textP[0] >= '1') && (textP[0] <= '9') && (textP[1] == 's') && (textP[2] == '\0') )
        {
            oP->kind = OPND_SHIFT;
            oP->bits = (unsigned long)(textP[0] - '0');
        }
        break;
    case ROLE_TARGET:
        // A call through a pointer, jsp i W, is written with the i in its
        // operand, the word W holding the target.
        if( (textP[0] == 'i') && (textP[1] == ' ') )
        {
            recognizeMem(oP, textP);
        }
        else
        {
            recognizeTarget(oP, textP);
        }
        break;
    case ROLE_DATA:
        recognizeData(oP, textP);
        break;
    case ROLE_FIELD:
        if( octalNumber(textP, &value) )
        {
            oP->kind = OPND_FIELD;
            oP->bits = wordBits(value);
        }
        break;
    case ROLE_OVCALL:
        // "overlay, entry"
        commaP = strchr(textP, ',');
        if( commaP && (commaP[1] == ' ') )
        {
            recognizeTarget(oP, commaP + 2);
            if( oP->kind == OPND_ENTRY )
            {
                oP->baseP = treeStrdup(commaP + 2);
            }
            else
            {
                oP->kind = OPND_OPAQUE;
                oP->baseP = NULL;
            }
        }
        break;
    }
}

// Decoding.

// Returns the interned record for an operand of role, from the helpers'
// records, else the recognizer, else opaque.
static const Operand *
operandFor(const char *textP, OpRole role)
{
Operand *oP;

    if( !textP )
    {
        return NULL;
    }
    if( (role == ROLE_MEM) && (oP = findIn(gNotesPP, textP, ROLE_MEM)) )
    {
        return oP;
    }
    if( (oP = findIn(gInternPP, textP, (int)role)) )
    {
        return oP;
    }
    oP = newOperand(textP, role, OPND_OPAQUE);
    if( !gIrNoRecognize )
    {
        recognize(oP, oP->textP);
    }
    addTo(gInternPP, oP);
    return oP;
}

// Decodes an instruction just appended or changed into its row of the table
// and its operand's record.
// A label, a comment and an __asm line have neither.
void
irDecode(Insn *iP)
{
    if( !iP->opP || iP->raw || iP->commentP )
    {
        iP->infoP = NULL;
        iP->operandP = NULL;
        return;
    }
    iP->infoP = irOpInfo(iP->opP);
    if( !iP->infoP )
    {
        // A mnemonic the table does not have is an error in c1.
        diagFatal("internal error: the instruction '%s' is not in the opcode table", iP->opP);
    }
    iP->operandP = operandFor(iP->argP, iP->infoP->role);
}

// Returns a record like oP for its operand renamed to textP, its name to
// baseP.
// It is the break level's rename, which changes no kind.
const Operand *
irRenamed(const Operand *oP, const char *textP, const char *baseP)
{
Operand *nP;

    nP = treeAlloc(sizeof(Operand));
    *nP = *oP;
    nP->textP = textP;
    nP->baseP = baseP;
    nP->nextP = NULL;
    return nP;
}

// An __asm statement's text.

// Returns the row of the instruction an __asm line's text starts with, and
// puts the text after its mnemonic in *argPP.
// A text that is a row's name as it stands, such as szo i spa sma, is that
// row.
// Returns NULL for a number, an IOT or any other text the table has no row
// for, and for an operate instruction with more after its name.
static const OpInfo *
asmOp(const char *textP, const char **argPP)
{
const OpInfo *infoP;
const char *pP;
char op[16];
size_t len;

    while( (*textP == ' ') || (*textP == '\t') )
    {
        textP++;
    }
    *argPP = "";
    if( (infoP = irOpInfo(textP)) != NULL )
    {
        return infoP;
    }
    for( pP = textP; nameChar((unsigned char)*pP); pP++ )
    {
    }
    len = (size_t)(pP - textP);
    if( (len == 0) || (len >= sizeof(op)) )
    {
        return NULL;
    }
    memcpy(op, textP, len);
    op[len] = '\0';
    while( (*pP == ' ') || (*pP == '\t') )
    {
        pP++;
    }
    *argPP = pP;
    infoP = irOpInfo(op);
    return ( (infoP && (infoP->role != ROLE_NONE))?infoP:NULL );
}

// Returns nonzero when an __asm line's text is operate instructions alone,
// one or several on the line, such as stf 3 or cla cma.
// They assemble to one word of the operate group, which never skips.
// The names are all of am1's, most of which gen.c never writes and the
// table has no row for.
static int
asmOperate(const char *textP)
{
static const char *const namesPP[] = { "cla", "cli", "cma", "cmi", "nop", "hlt", "lat", "lap", "lai", "lia", "swp", "clf", "stf", NULL };
const char *pP;
size_t len;
int words;
int flag;
int i;

    words = 0;
    pP = textP;
    for( ;; )
    {
        while( (*pP == ' ') || (*pP == '\t') )
        {
            pP++;
        }
        if( *pP == '\0' )
        {
            return ( words > 0 );
        }
        for( len = 0; nameChar((unsigned char)pP[len]); len++ )
        {
        }
        for( i = 0; namesPP[i] && ((strlen(namesPP[i]) != len) || (strncmp(namesPP[i], pP, len) != 0)); i++ )
        {
        }
        if( !namesPP[i] )
        {
            return 0;
        }
        flag = ( (strcmp(namesPP[i], "clf") == 0) || (strcmp(namesPP[i], "stf") == 0) );
        pP += len;
        if( flag )
        {
            // The flag's number, 1 to 6, or 7 for all of them.
            while( (*pP == ' ') || (*pP == '\t') )
            {
                pP++;
            }
            if( (*pP < '0') || (*pP > '7') )
            {
                return 0;
            }
            pP++;
        }
        if( (*pP != ' ') && (*pP != '\t') && (*pP != '\0') )
        {
            return 0;
        }
        words++;
    }
}

// Returns nonzero when the __asm statement from firstP to lastP may pass
// over the word after it.
// A skip, a call, an IOT and a line that is neither a row's (asmOp) nor
// operate instructions (asmOperate) may, as its last word.
// A jmp to a label does not, since a block jumps only to its labels.
// One to a place past a label or the jmp, such as jmp .+2, may.
int
irAsmSkips(const Insn *firstP, const Insn *lastP)
{
const OpInfo *infoP;
const Insn *wordP;
const Insn *iP;
const char *argP;

    wordP = NULL;
    for( iP = firstP; iP; iP = iP->nextP )
    {
        if( iP->opP && !iP->deleted && (iP->raw == 1) )
        {
            wordP = iP;
        }
        if( iP == lastP )
        {
            break;
        }
    }
    if( !wordP )
    {
        return 1;
    }
    if( asmOperate(wordP->opP) )
    {
        return 0;
    }
    if( !(infoP = asmOp(wordP->opP, &argP)) )
    {
        return 1;
    }
    if( strcmp(infoP->nameP, "jmp") == 0 )
    {
        return ( strchr(argP, '+') || ((argP[0] == 'i') && ((argP[1] == ' ') || (argP[1] == '\t'))) );
    }
    return ( (infoP->flags & (OPF_SKIP | OPF_CALL | OPF_IOT)) != 0 );
}

// Returns nonzero when an __asm line's text names labelP only as the word
// its instruction loads, stores or goes through, labelP or labelP+n.
// Any other use, such as law labelP or [labelP], may take its address.
int
irAsmOperand(const char *textP, const char *labelP)
{
const OpInfo *infoP;
const char *argP;
size_t len;

    infoP = asmOp(textP, &argP);
    if( !infoP || (infoP->role != ROLE_MEM) )
    {
        return 0;
    }
    if( (argP[0] == 'i') && ((argP[1] == ' ') || (argP[1] == '\t')) )
    {
        for( argP++; (*argP == ' ') || (*argP == '\t'); argP++ )
        {
        }
    }
    len = strlen(labelP);
    if( strncmp(argP, labelP, len) != 0 )
    {
        return 0;
    }
    argP += len;
    if( *argP == '+' )
    {
        for( argP++; (*argP >= '0') && (*argP <= '9'); argP++ )
        {
        }
    }
    return ( *argP == '\0' );
}

// The flow graph.

// One unit of the flow is an instruction with the data words after it when
// it is a call, or an __asm statement's lines, each with the labels before
// it.
// A unit can also be labels at the list's end with nothing after them.
typedef struct Unit
{
    Insn *firstP;               // its first entry, its first label if any
    Insn *insnP;                // its instruction, an __asm statement's
                                // first line, or NULL for labels alone
    Insn *lastP;                // its last entry
    int isAsm;
    int labeled;
    int leader;                 // a block starts at it
    int setjmpRet;              // a setjmp returns to it
    Block *blockP;
} Unit;

// A label and the unit it is on, for the jumps.
typedef struct LabelAt
{
    const char *labelP;
    int unit;
} LabelAt;

// Grows a malloc'ed array of count items of size to hold one more.
// Returns the array, which may have moved.
static void *
growArray(void *arrayP, size_t *capP, size_t count, size_t size)
{
    if( count < *capP )
    {
        return arrayP;
    }
    *capP = ( (*capP == 0)?64:(*capP * 2) );
    arrayP = realloc(arrayP, *capP * size);
    if( !arrayP )
    {
        diagFatal("out of memory");
    }
    return arrayP;
}

// Returns nonzero when the unit may skip the next instruction, as a skip,
// an instruction gen.c wrote as one (jsp __ldiv) or an __asm statement may.
static int
unitSkips(const Unit *uP)
{
    if( gIrAsmByText && uP->isAsm )
    {
        return irAsmSkips(uP->insnP, uP->lastP);
    }
    return ( uP->insnP && (uP->isAsm || uP->insnP->isSkip || (uP->insnP->infoP->flags & OPF_SKIP)) );
}

// Returns nonzero when nothing after the unit runs unless it is a label, as
// after a jump, a return, a tail call or a halt.
static int
unitJumps(const Unit *uP)
{
    return ( uP->insnP && !uP->isAsm && (uP->insnP->infoP->flags & OPF_JUMP) );
}

// Returns nonzero when the unit is one machine word, so a skip before it
// lands on the unit after it.
static int
unitOneWord(const Unit *uP)
{
    return ( uP->insnP && !uP->isAsm && (uP->lastP == uP->insnP) && (uP->insnP->infoP->words == 1) );
}

// Returns nonzero when the unit is a call whose target's name is nameP,
// directly or through a pool word ("jsp i [c___setjmp:0]").
static int
unitCallsName(const Unit *uP, const char *nameP)
{
const char *argP;
const char *atP;
size_t len;

    if( !uP->insnP || uP->isAsm || !(uP->insnP->infoP->flags & OPF_CALL) || !(argP = uP->insnP->argP) )
    {
        return 0;
    }
    len = strlen(nameP);
    for( atP = strstr(argP, nameP); atP; atP = strstr(atP + 1, nameP) )
    {
        if( ((atP == argP) || !nameChar((unsigned char)atP[-1])) && !nameChar((unsigned char)atP[len]) )
        {
            return 1;
        }
    }
    return 0;
}

// Returns nonzero when the unit is a direct call of a function that never
// returns by callgraph.c's finding, "jsp NAME", "jda NAME" or
// "jsp i [NAME:0]" through a pool word.
// Nothing after such a call is reached from it.
static int
unitNoReturn(const Unit *uP)
{
char label[128];
const char *argP;
size_t len;

    if( !uP->insnP || uP->isAsm || !(uP->insnP->infoP->flags & OPF_CALL) || (uP->insnP->flags & INSN_TAIL) || !(argP = uP->insnP->argP) )
    {
        return 0;
    }
    if( (argP[0] == 'i') && (argP[1] == ' ') )
    {
        argP += 2;
    }
    if( *argP == '[' )
    {
        argP++;
    }
    for( len = 0; nameChar((unsigned char)argP[len]) && (len + 1 < sizeof(label)); len++ )
    {
        label[len] = argP[len];
    }
    label[len] = '\0';
    return ( (len > 0) && progNoReturnLabel(label) );
}

// Returns nonzero when the unit calls <setjmp.h>'s __setjmp.
static int
unitIsSetjmp(const Unit *uP)
{
    return unitCallsName(uP, "c___setjmp");
}

// Returns nonzero when a longjmp may be made during the unit, a call, which
// may reach one or raise SIGFPE, whose handler may.
// jsp __fdiv and the other floating and long routines raise SIGFPE.
static int
unitMayLongjmp(const Unit *uP)
{
// Not a call of setjmp itself, nor of the routines that call nothing
// and raise nothing, the bytes', the stack's, the block copy's and the
// break system's, each by its name or its break-level copy's.
static const char *const quietPP[] = { "__ldb", "__stb", "__push", "__pop", "__popx", "__schk", "__stag", "__mcpy", "__mclr", "__sbbrg",
                                       "__sbon", "__sbclr", "__sbbon", "__sbbof", NULL };
char name[16];
int k;

    if( !uP->insnP || uP->isAsm || !(uP->insnP->infoP->flags & OPF_CALL) || unitIsSetjmp(uP) )
    {
        return 0;
    }
    for( k = 0; quietPP[k]; k++ )
    {
        snprintf(name, sizeof(name), "__B%s", quietPP[k] + 2);
        if( unitCallsName(uP, quietPP[k]) || unitCallsName(uP, name) )
        {
            return 0;
        }
    }
    return 1;
}

// Returns the unit a label is on, or -1 when it is on none.
static int
labelUnit(const LabelAt *labelsP, size_t count, const char *labelP)
{
size_t i;

    for( i = 0; i < count; i++ )
    {
        if( strcmp(labelsP[i].labelP, labelP) == 0 )
        {
            return labelsP[i].unit;
        }
    }
    return -1;
}

// Adds sP to the successors being gathered in succPP, once.
static void
addSucc(Block **succPP, int *countP, Block *sP)
{
int i;

    for( i = 0; i < *countP; i++ )
    {
        if( succPP[i] == sP )
        {
            return;
        }
    }
    succPP[(*countP)++] = sP;
}

// Compares two blocks by id, for qsort.
static int
byBlockId(const void *aP, const void *bP)
{
    return ( (*(Block *const *)aP)->id - (*(Block *const *)bP)->id );
}

// Adds to bP's successors each of the rets blocks a setjmp returns to,
// once.
static void
addSetjmpSuccs(Block *bP, Block **retsPP, int rets)
{
Block **succPP;
int count;
int i;

    succPP = treeAlloc((size_t)(bP->succCount + rets + 1) * sizeof(Block *));
    memcpy(succPP, bP->succPP, (size_t)bP->succCount * sizeof(Block *));
    count = bP->succCount;
    for( i = 0; i < rets; i++ )
    {
        addSucc(succPP, &count, retsPP[i]);
    }
    qsort(succPP, (size_t)count, sizeof(Block *), byBlockId);
    bP->succCount = count;
    bP->succPP = succPP;
}

// Adds the successor through unit k of units, or the exit past the list's
// end.
static void
addUnitSucc(Block *bP, Block **succPP, int *countP, const Unit *unitsP, size_t units, size_t k)
{
    if( k < units )
    {
        addSucc(succPP, countP, unitsP[k].blockP);
    }
    else
    {
        bP->toExit = 1;
    }
}

// Sets the successors of block bP, whose last unit is k.
static void
blockSuccs(const char *nameP, Block *bP, Unit *unitsP, size_t units, size_t k, const LabelAt *labelsP, size_t labels)
{
Block **succPP;
const Operand *oP;
Insn *iP;
int count;
int u;
int i;

    iP = unitsP[k].insnP;
    count = 0;
    succPP = malloc((size_t)(((iP && iP->targetCount) ? iP->targetCount : 0) + 2) * sizeof(Block *));
    if( !succPP )
    {
        diagFatal("out of memory");
    }
    if( !iP )
    {
        // Labels at the list's end go to whatever follows the function.
        bP->toExit = 1;
    }
    else if( unitNoReturn(&unitsP[k]) )
    {
        // A call that never returns goes nowhere, as a halt.
        // A longjmp from its callee still goes to each setjmp's return,
        // added below.
    }
    else if( unitJumps(&unitsP[k]) )
    {
        oP = iP->operandP;
        if( strcmp(iP->opP, "hlt") == 0 )
        {
            // A halt goes nowhere.
        }
        else if( iP->flags & INSN_TAIL )
        {
            // In a tail call the callee returns to this function's caller.
            bP->toExit = 1;
        }
        else if( strcmp(iP->opP, "jmp") == 0 )
        {
            u = ( iP->argP?labelUnit(labelsP, labels, iP->argP):-1 );
            if( u < 0 )
            {
                diagFatal("internal error: in '%s', 'jmp %s' goes to no label of the function", nameP, iP->argP?iP->argP:"");
            }
            addSucc(succPP, &count, unitsP[u].blockP);
        }
        else if( iP->targetCount > 0 )
        {
            // A switch's jump table goes to each of its labels.
            for( i = 0; i < iP->targetCount; i++ )
            {
                if( (u = labelUnit(labelsP, labels, iP->targetsPP[i])) < 0 )
                {
                    diagFatal("internal error: in '%s', the jump table's '%s' is no label of the function", nameP, iP->targetsPP[i]);
                }
                addSucc(succPP, &count, unitsP[u].blockP);
            }
        }
        else if( oP && (oP->kind == OPND_FRAME) && !oP->indirect && (oP->offset == 0) && ((oP->part == 'r') || (oP->part == 'q')) )
        {
            // The return, through the return word or a pointer entry's.
            bP->toExit = 1;
        }
        else
        {
            diagFatal("internal error: in '%s', '%s %s' is neither a return nor a jump table", nameP, iP->opP, iP->argP?iP->argP:"");
        }
    }
    else if( unitSkips(&unitsP[k]) )
    {
        addUnitSucc(bP, succPP, &count, unitsP, units, k + 1);
        if( (k + 1 < units) && !unitOneWord(&unitsP[k + 1]) )
        {
            // A skip lands inside what follows it.
            // gen.c never writes one.
            // An __asm statement's skip, if it has one, is the author's.
            if( !unitsP[k].isAsm )
            {
                diagFatal("internal error: in '%s', '%s' skips an instruction of more than one word", nameP, iP->opP);
            }
        }
        else
        {
            addUnitSucc(bP, succPP, &count, unitsP, units, k + 2);
        }
    }
    else
    {
        addUnitSucc(bP, succPP, &count, unitsP, units, k + 1);
    }
    qsort(succPP, (size_t)count, sizeof(Block *), byBlockId);
    bP->succCount = count;
    bP->succPP = treeAlloc((size_t)(count + 1) * sizeof(Block *));
    memcpy(bP->succPP, succPP, (size_t)count * sizeof(Block *));
    free(succPP);
}

// Splits a function's list into units, each an instruction and its call's
// data words or an __asm statement's lines, with the labels before it.
// Returns the units, with their count in *unitCountP, the labels and the
// unit each is on in *labelsPP, and their count in *labelCountP.
static Unit *
flowUnits(const char *nameP, Insn *firstP, size_t *unitCountP, LabelAt **labelsPP, size_t *labelCountP)
{
Unit *unitsP;
LabelAt *labelsP;
size_t units;
size_t unitCap;
size_t labels;
size_t labelCap;
Insn *iP;
Insn *jP;
Insn *pendingP;
Insn *lastLabelP;
Insn *lastRawP;
Unit *uP;

    unitsP = NULL;
    labelsP = NULL;
    units = 0;
    unitCap = 0;
    labels = 0;
    labelCap = 0;
    pendingP = NULL;
    lastLabelP = NULL;
    for( iP = firstP; iP; iP = iP->nextP )
    {
        if( iP->commentP || iP->deleted )
        {
            // A pass's deleted entry is no part of the flow.
            continue;
        }
        if( !iP->opP )
        {
            if( !pendingP )
            {
                pendingP = iP;
            }
            lastLabelP = iP;
            labelsP = growArray(labelsP, &labelCap, labels, sizeof(LabelAt));
            labelsP[labels].labelP = iP->labelP;
            labelsP[labels].unit = (int)units;
            labels++;
            continue;
        }
        if( (iP->opP[0] == '\0') && !iP->raw )
        {
            // A data word is the call's before it.
            if( pendingP || (units == 0) || !unitsP[units - 1].insnP || unitsP[units - 1].isAsm || !(unitsP[units - 1].insnP->infoP->flags & OPF_CALL) )
            {
                diagFatal("internal error: in '%s', the data word '%s' follows no call", nameP, iP->argP?iP->argP:"");
            }
            unitsP[units - 1].lastP = iP;
            continue;
        }
        unitsP = growArray(unitsP, &unitCap, units, sizeof(Unit));
        uP = &unitsP[units];
        memset(uP, 0, sizeof(Unit));
        uP->firstP = ( pendingP?pendingP:iP );
        uP->labeled = ( pendingP != NULL );
        uP->insnP = iP;
        uP->lastP = iP;
        pendingP = NULL;
        if( iP->raw )
        {
            // An __asm statement takes its lines and the labels among them.
            uP->isAsm = 1;
            lastRawP = iP;
            for( jP = iP->nextP; jP; jP = jP->nextP )
            {
                if( jP->commentP || !jP->opP )
                {
                    continue;
                }
                if( !jP->raw )
                {
                    break;
                }
                lastRawP = jP;
            }
            for( jP = iP->nextP; jP != lastRawP->nextP; jP = jP->nextP )
            {
                if( !jP->opP && !jP->commentP )
                {
                    labelsP = growArray(labelsP, &labelCap, labels, sizeof(LabelAt));
                    labelsP[labels].labelP = jP->labelP;
                    labelsP[labels].unit = (int)units;
                    labels++;
                }
            }
            uP->lastP = lastRawP;
            iP = lastRawP;
        }
        units++;
    }
    if( pendingP )
    {
        unitsP = growArray(unitsP, &unitCap, units, sizeof(Unit));
        uP = &unitsP[units];
        memset(uP, 0, sizeof(Unit));
        uP->firstP = pendingP;
        uP->labeled = 1;
        uP->lastP = lastLabelP;
        units++;
    }
    *unitCountP = units;
    *labelsPP = labelsP;
    *labelCountP = labels;
    return unitsP;
}

// Builds the flow graph of a function's list, as gen.c wrote it or as a
// pass has changed it, its deleted entries left out.
// Returns the graph.
Flow *
irBuildFlow(const char *nameP, int fn, Insn *firstP)
{
Flow *flowP;
Unit *unitsP;
LabelAt *labelsP;
Block **retsPP;
Block **workPP;
char *reachedP;
int work;
size_t units;
size_t labels;
size_t k;
Block *bP;
Block *sP;
Insn *iP;
int count;
int rets;
int i;
int u;

    unitsP = flowUnits(nameP, firstP, &units, &labelsP, &labels);
    count = 0;
    // A block starts at a label, at the function's start, and after a jump,
    // a skip, a return, a tail call or an __asm statement.
    // After a skip the instruction after the next also starts one, the
    // skip's second successor.
    // A call does not end a block, since it returns past its data words,
    // but a direct call of a function that never returns ends its block,
    // with no successor.
    for( k = 0; k < units; k++ )
    {
        if( (k == 0) || unitsP[k].labeled || !unitsP[k].insnP || unitsP[k].isAsm )
        {
            unitsP[k].leader = 1;
        }
        if( unitJumps(&unitsP[k]) || unitSkips(&unitsP[k]) || unitNoReturn(&unitsP[k]) || unitsP[k].isAsm )
        {
            if( k + 1 < units )
            {
                unitsP[k + 1].leader = 1;
            }
            if( unitSkips(&unitsP[k]) && (k + 2 < units) )
            {
                unitsP[k + 2].leader = 1;
            }
        }
    }
    // In a function that calls setjmp a longjmp returns again to where the
    // setjmp returned, from any call the function makes and any operation
    // of the function that can raise SIGFPE, each of which is a call.
    // The unit after each setjmp therefore starts a block, as does the unit
    // after each call during which a longjmp may be made.
    // That call's block also goes to every setjmp's return, its effects
    // applied first.
    // Whatever is read after a setjmp is then live across each such call,
    // and a fact holds there only when it holds on every way in.
    rets = 0;
    for( k = 0; !gIrNoSetjmpEdges && (k + 1 < units); k++ )
    {
        if( unitIsSetjmp(&unitsP[k]) )
        {
            unitsP[k + 1].leader = 1;
            unitsP[k + 1].setjmpRet = 1;
            rets++;
        }
    }
    for( k = 0; (rets > 0) && (k + 1 < units); k++ )
    {
        if( unitMayLongjmp(&unitsP[k]) )
        {
            unitsP[k + 1].leader = 1;
        }
    }
    for( k = 0; k < units; k++ )
    {
        count += unitsP[k].leader;
    }
    flowP = treeAlloc(sizeof(Flow));
    flowP->nameP = nameP;
    flowP->fn = fn;
    flowP->codeP = firstP;
    flowP->count = count;
    flowP->blocksPP = treeAlloc((size_t)(count + 1) * sizeof(Block *));
    bP = NULL;
    count = 0;
    for( k = 0; k < units; k++ )
    {
        if( unitsP[k].leader )
        {
            bP = treeAlloc(sizeof(Block));
            bP->id = count;
            bP->firstP = unitsP[k].firstP;
            bP->isAsm = unitsP[k].isAsm;
            bP->setjmpRet = unitsP[k].setjmpRet;
            flowP->blocksPP[count++] = bP;
        }
        bP->lastP = unitsP[k].lastP;
        unitsP[k].blockP = bP;
    }
    if( count > 0 )
    {
        // The function is entered at its start, which is a pointer entry's
        // code when it has one, and at its label.
        flowP->blocksPP[0]->isEntry = 1;
        if( (u = labelUnit(labelsP, labels, nameP)) >= 0 )
        {
            unitsP[u].blockP->isEntry = 1;
        }
        // A cut list's other ways in mark the unit holding each entry.
        // An entry deleted or a comment between units marks the next unit.
        for( k = 0, iP = firstP; (gIrEntries > 0) && iP && (k < units); iP = iP->nextP )
        {
            for( i = 0; i < gIrEntries; i++ )
            {
                if( gIrEntriesPP[i] == iP )
                {
                    unitsP[k].blockP->isEntry = 1;
                }
            }
            if( iP == unitsP[k].lastP )
            {
                k++;
            }
        }
    }
    for( k = 0; k < units; k++ )
    {
        if( (k + 1 == units) || unitsP[k + 1].leader )
        {
            blockSuccs(nameP, unitsP[k].blockP, unitsP, units, k, labelsP, labels);
        }
    }
    if( rets > 0 )
    {
        // Each call during which a longjmp may be made ends its block.
        retsPP = malloc((size_t)rets * sizeof(Block *));
        if( !retsPP )
        {
            diagFatal("out of memory");
        }
        // A longjmp can come only during a call made after a setjmp has
        // returned, so only a call whose block the setjmps' returns reach
        // by the ordinary edges gets them.
        // A call before every setjmp, which no loop brings round again,
        // gets none.
        // The blocks the returns reach, the returns' included.
        reachedP = calloc((size_t)count, 1);
        workPP = malloc((size_t)count * sizeof(Block *));
        if( !reachedP || !workPP )
        {
            diagFatal("out of memory");
        }
        rets = 0;
        work = 0;
        for( k = 0; k < units; k++ )
        {
            if( unitsP[k].setjmpRet )
            {
                bP = unitsP[k].blockP;
                retsPP[rets++] = bP;
                if( !reachedP[bP->id] )
                {
                    reachedP[bP->id] = 1;
                    workPP[work++] = bP;
                }
            }
        }
        while( work > 0 )
        {
            bP = workPP[--work];
            for( u = 0; u < bP->succCount; u++ )
            {
                sP = bP->succPP[u];
                if( !reachedP[sP->id] )
                {
                    reachedP[sP->id] = 1;
                    workPP[work++] = sP;
                }
            }
        }
        for( k = 0; k < units; k++ )
        {
            if( unitMayLongjmp(&unitsP[k]) && reachedP[unitsP[k].blockP->id] )
            {
                addSetjmpSuccs(unitsP[k].blockP, retsPP, rets);
            }
        }
        free(workPP);
        free(reachedP);
        free(retsPP);
    }
    // The predecessors, by id.
    for( i = 0; i < count; i++ )
    {
        bP = flowP->blocksPP[i];
        for( u = 0; u < bP->succCount; u++ )
        {
            bP->succPP[u]->predCount++;
        }
    }
    for( i = 0; i < count; i++ )
    {
        bP = flowP->blocksPP[i];
        bP->predPP = treeAlloc((size_t)(bP->predCount + 1) * sizeof(Block *));
        bP->predCount = 0;
    }
    for( i = 0; i < count; i++ )
    {
        bP = flowP->blocksPP[i];
        for( u = 0; u < bP->succCount; u++ )
        {
            sP = bP->succPP[u];
            sP->predPP[sP->predCount++] = bP;
        }
    }
    free(unitsP);
    free(labelsP);
    return flowP;
}

// -dump-ir.

// Returns the dump's name for an operand kind.
const char *
irKindName(OperandKind kind)
{
static const char *const namesPP[] =
{
    "none", "frame", "static", "runtime", "abs", "const", "imm", "addr",
    "label", "entry", "routine", "shift", "count", "field", "opaque"
};

    return namesPP[kind];
}

// One function's dump, kept until the program is written.
// A function generated again, for several banks, replaces its first dump.
typedef struct IrDump
{
    const char *nameP;
    char *textP;
    struct IrDump *nextP;
} IrDump;

static IrDump *gDumpsP = NULL;
static IrDump *gDumpsTailP = NULL;

// Writes an operand's description, its kind and what the kind knows.
static void
dumpOperand(FILE *outP, const Operand *oP)
{
    fprintf(outP, "  [%s", irKindName(oP->kind));
    if( oP->indirect )
    {
        fprintf(outP, " i");
    }
    switch( oP->kind )
    {
    case OPND_FRAME:
    case OPND_STATIC:
    case OPND_RUNTIME:
    case OPND_ADDR:
    case OPND_COUNT:
        fprintf(outP, " %s", oP->baseP);
        if( oP->offset != 0 )
        {
            fprintf(outP, "+0%lo", oP->offset);
        }
        if( oP->byte )
        {
            fprintf(outP, " byte");
        }
        break;
    case OPND_ABS:
    case OPND_CONST:
    case OPND_IMM:
    case OPND_SHIFT:
    case OPND_FIELD:
        fprintf(outP, " 0%lo", oP->bits);
        break;
    case OPND_LABEL:
    case OPND_ENTRY:
    case OPND_ROUTINE:
        fprintf(outP, " %s", oP->baseP);
        break;
    default:
        break;
    }
    if( oP->symP )
    {
        fprintf(outP, " '%s'", oP->symP->nameP);
    }
    if( oP->isVolatile )
    {
        fprintf(outP, " volatile");
    }
    if( oP->addrTaken )
    {
        fprintf(outP, " addr-taken");
    }
    if( oP->shared )
    {
        fprintf(outP, " shared");
    }
    fprintf(outP, "]");
}

// Writes a block's line, "block NAME.N", entry, asm, its predecessors after
// "<-", and its successors after "->".
// The successors include "exit" when the block may leave the function, and
// are "none" when it has no successor at all.
static void
dumpBlock(FILE *outP, const char *nameP, const Block *bP)
{
int i;

    fprintf(outP, "block %s.%d", nameP, bP->id);
    if( bP->isEntry )
    {
        fprintf(outP, " entry");
    }
    if( bP->isAsm )
    {
        fprintf(outP, " asm");
    }
    if( bP->predCount > 0 )
    {
        fprintf(outP, " <-");
        for( i = 0; i < bP->predCount; i++ )
        {
            fprintf(outP, " %d", bP->predPP[i]->id);
        }
    }
    fprintf(outP, " ->");
    for( i = 0; i < bP->succCount; i++ )
    {
        fprintf(outP, " %d", bP->succPP[i]->id);
    }
    if( bP->toExit )
    {
        fprintf(outP, " exit");
    }
    if( (bP->succCount == 0) && !bP->toExit )
    {
        fprintf(outP, " none");
    }
    fprintf(outP, "\n");
}

// Records the dump of a function's code as gen.c wrote it, before the
// peephole pass, with its blocks, each instruction, its operand's record
// and its tree node, and the blocks' live and reaching sets when dfP has them.
void
irDumpFunction(const Flow *flowP, const DfFunc *dfP)
{
IrDump *dP;
FILE *outP;
const char *nameP;
char *textP;
size_t size;
Insn *iP;
int b;

    nameP = flowP->nameP;
    textP = NULL;
    size = 0;
    outP = open_memstream(&textP, &size);
    if( !outP )
    {
        diagFatal("out of memory");
    }
    fprintf(outP, "ir %s\n", nameP);
    b = 0;
    for( iP = flowP->codeP; iP; iP = iP->nextP )
    {
        if( (b < flowP->count) && (iP == flowP->blocksPP[b]->firstP) )
        {
            dumpBlock(outP, nameP, flowP->blocksPP[b]);
            if( dfP )
            {
                dfDumpBlock(outP, dfP, flowP->blocksPP[b]);
            }
            b++;
        }
        if( iP->commentP )
        {
            continue;
        }
        if( !iP->opP )
        {
            fprintf(outP, "%s,\n", iP->labelP);
            continue;
        }
        if( iP->raw )
        {
            fprintf(outP, "    %s  [asm]\n", iP->opP);
            continue;
        }
        if( iP->opP[0] == '\0' )
        {
            fprintf(outP, "    %s", iP->argP);
        }
        else if( iP->argP )
        {
            fprintf(outP, "    %s %s", iP->opP, iP->argP);
        }
        else
        {
            fprintf(outP, "    %s", iP->opP);
        }
        if( iP->operandP )
        {
            dumpOperand(outP, iP->operandP);
        }
        if( iP->nodeP )
        {
            fprintf(outP, "  {%s:%d}", treeNodeName(iP->nodeP->kind), iP->nodeP->loc.line);
        }
        fprintf(outP, "\n");
    }
    fclose(outP);
    for( dP = gDumpsP; dP; dP = dP->nextP )
    {
        if( strcmp(dP->nameP, nameP) == 0 )
        {
            free(dP->textP);
            dP->textP = textP;
            return;
        }
    }
    dP = treeAlloc(sizeof(IrDump));
    dP->nameP = treeStrdup(nameP);
    dP->textP = textP;
    if( gDumpsTailP )
    {
        gDumpsTailP->nextP = dP;
    }
    else
    {
        gDumpsP = dP;
    }
    gDumpsTailP = dP;
}

// Writes every function's dump, in the order first generated.
void
irDumpWrite(FILE *outP)
{
IrDump *dP;

    for( dP = gDumpsP; dP; dP = dP->nextP )
    {
        fputs(dP->textP, outP);
    }
}
